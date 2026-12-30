#include "registry.hpp"

#include "registry_index.hpp"

#include "nt/camera.hpp"
#include "nt/colors.hpp"
#include "nt/keywatch.hpp"
#include "nt/nsi.hpp"
#include "roots.hpp"

#include <utility>
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <thread>

#include "boot.hpp"
#include "fs.hpp"
#include "owner.hpp"
#include "log.hpp"
#include "thread.hpp"
#include "nt/microphone.hpp"
#include "nt/sound.hpp"
#include "win32k/session.hpp"

namespace pn {

// ---- hive files ------------------------------------------------------------------------------
//
// A regf file is a 4 KB base block followed by hive bins. Every structure lives in a cell,
// addressed by its offset from the end of the base block; a cell starts with its size as a
// negative int32 when allocated.

class Hive {
public:
    static std::unique_ptr<Hive> open(const std::string& path) {
        int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return nullptr;
        struct stat sb;
        if (fstat(fd, &sb) != 0 || sb.st_size < 0x2000) {
            close(fd);
            return nullptr;
        }
        void* p = mmap(nullptr, sb.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (p == MAP_FAILED) return nullptr;
        auto h = std::unique_ptr<Hive>(new Hive());
        h->base_ = static_cast<const u8*>(p);
        h->size_ = static_cast<u64>(sb.st_size);
        if (std::memcmp(h->base_, "regf", 4) != 0) {
            logf("[registry] %s is not a hive", path.c_str());
            return nullptr;
        }
        u32 seq1 = h->u32at(4), seq2 = h->u32at(8);
        if (seq1 != seq2) logf("[registry] %s was not cleanly saved; its logs are not applied", path.c_str());
        h->root_ = h->u32at(36);
        h->minor_ = h->u32at(24);
        return h;
    }
    ~Hive() {
        if (base_) munmap(const_cast<u8*>(base_), size_);
    }

    u32 root() const { return root_; }

    // The cell's data (after the size field) and its usable length, or nullptr when out of range.
    const u8* cell(u32 off, u32* len = nullptr) const {
        u64 at = 0x1000ull + off;
        if (off == 0xFFFFFFFF || at + 4 > size_) return nullptr;
        int32_t sz = static_cast<int32_t>(u32at(at));
        u32 n = static_cast<u32>(sz < 0 ? -sz : sz);
        if (n < 4 || at + n > size_) return nullptr;
        if (len) *len = n - 4;
        return base_ + at + 4;
    }

    bool big_data() const { return minor_ >= 4; }

private:
    Hive() = default;
    u32 u32at(u64 at) const {
        u32 v;
        std::memcpy(&v, base_ + at, 4);
        return v;
    }
    const u8* base_ = nullptr;
    u64 size_ = 0;
    u32 root_ = 0;
    u32 minor_ = 0;
};

namespace {

template <typename T>
T rd(const u8* p, u32 off) {
    T v;
    std::memcpy(&v, p + off, sizeof(T));
    return v;
}

// Names are Latin-1 when the "compressed name" flag is set, UTF-16 otherwise.
std::u16string cell_name(const u8* p, u32 len, bool compressed) {
    std::u16string s;
    if (compressed) {
        s.resize(len);
        for (u32 i = 0; i < len; ++i) s[i] = p[i];
    } else {
        s.resize(len / 2);
        std::memcpy(s.data(), p, s.size() * 2);
    }
    return s;
}

// Key node ("nk") fields.
namespace nk {
constexpr u32 Flags = 0x02, LastWrite = 0x04, SubKeyCount = 0x14, SubKeyList = 0x1C, ValueCount = 0x24,
              ValueList = 0x28, ClassName = 0x30, NameLength = 0x48, ClassLength = 0x4A, Name = 0x4C;
constexpr u16 CompName = 0x20, SymLink = 0x10;
}  // namespace nk

// Value ("vk") fields.
namespace vk {
constexpr u32 NameLength = 0x02, DataSize = 0x04, DataOffset = 0x08, Type = 0x0C, Flags = 0x10, Name = 0x14;
}

void collect_subkeys(const Hive& h, u32 list, std::vector<u32>& out, int depth = 0) {
    u32 len;
    const u8* p = h.cell(list, &len);
    if (!p || len < 4 || depth > 4) return;
    u16 count = rd<u16>(p, 2);
    if ((p[0] == 'l' && (p[1] == 'f' || p[1] == 'h'))) {
        for (u32 i = 0; i < count && 4 + 8 * i + 4 <= len; ++i) out.push_back(rd<u32>(p, 4 + 8 * i));
    } else if (p[0] == 'l' && p[1] == 'i') {
        for (u32 i = 0; i < count && 4 + 4 * i + 4 <= len; ++i) out.push_back(rd<u32>(p, 4 + 4 * i));
    } else if (p[0] == 'r' && p[1] == 'i') {
        for (u32 i = 0; i < count && 4 + 4 * i + 4 <= len; ++i) collect_subkeys(h, rd<u32>(p, 4 + 4 * i), out, depth + 1);
    }
}

bool read_value(const Hive& h, u32 off, RegValue& v) {
    u32 len;
    const u8* p = h.cell(off, &len);
    if (!p || len < vk::Name || p[0] != 'v' || p[1] != 'k') return false;
    u16 nlen = rd<u16>(p, vk::NameLength);
    if (vk::Name + nlen > len) return false;
    v.name = cell_name(p + vk::Name, nlen, rd<u16>(p, vk::Flags) & 1);
    v.type = rd<u32>(p, vk::Type);
    u32 size = rd<u32>(p, vk::DataSize);
    u32 doff = rd<u32>(p, vk::DataOffset);
    v.data.clear();
    if (size & 0x80000000u) {  // stored in the offset field itself
        size &= 0x7FFFFFFF;
        size = std::min<u32>(size, 4);
        v.data.assign(p + vk::DataOffset, p + vk::DataOffset + size);
        return true;
    }
    if (!size) return true;
    u32 dlen;
    const u8* d = h.cell(doff, &dlen);
    if (!d) return true;
    if (h.big_data() && size > 16344 && dlen >= 8 && d[0] == 'd' && d[1] == 'b') {
        // Big data: a list of segments of up to 16344 bytes each.
        u16 n = rd<u16>(d, 2);
        u32 slen;
        const u8* segs = h.cell(rd<u32>(d, 4), &slen);
        if (!segs) return true;
        for (u32 i = 0; i < n && 4 * i + 4 <= slen && v.data.size() < size; ++i) {
            u32 sl;
            const u8* s = h.cell(rd<u32>(segs, 4 * i), &sl);
            if (!s) break;
            u32 take = std::min<u32>({sl, 16344u, static_cast<u32>(size - v.data.size())});
            v.data.insert(v.data.end(), s, s + take);
        }
        return true;
    }
    v.data.assign(d, d + std::min(size, dlen));
    return true;
}

// The hives of an install image name the system drive X:, the letter it had while the
// image was built; Windows Setup turns that into C: when it first boots. Same here.
void fix_system_drive(RegValue& v) {
    auto fix = [](char16_t* s, size_t n) {
        for (size_t i = 0; i + 2 < n; ++i)
            if ((s[i] == u'X' || s[i] == u'x') && s[i + 1] == u':' && s[i + 2] == u'\\' &&
                (i == 0 || !((s[i - 1] | 0x20) >= u'a' && (s[i - 1] | 0x20) <= u'z')))
                s[i] = u'C';
    };
    fix(v.name.data(), v.name.size());
    if (v.type == reg::REG_SZ || v.type == reg::REG_EXPAND_SZ || v.type == reg::REG_MULTI_SZ)
        fix(reinterpret_cast<char16_t*>(v.data.data()), v.data.size() / 2);
}

std::shared_ptr<RegNode> g_root;
std::vector<std::unique_ptr<Hive>> g_hives;
int g_journal = -1;
std::string g_set_up;  // see drive_is_set_up()
bool g_replaying = false;

bool name_less(const std::shared_ptr<RegNode>& a, const std::u16string& upname) { return upcase(a->name) < upname; }

void insert_kid(RegNode& parent, std::shared_ptr<RegNode> kid) {
    kid->parent = &parent;
    std::u16string up = upcase(kid->name);
    auto it = std::lower_bound(parent.kids.begin(), parent.kids.end(), up, name_less);
    parent.kids.insert(it, std::move(kid));
}

std::shared_ptr<RegNode> make_node(const std::u16string& name, bool is_volatile) {
    auto n = std::make_shared<RegNode>();
    n->name = name;
    n->loaded = true;
    n->is_volatile = is_volatile;
    n->last_write = system_time_100ns();
    return n;
}

std::shared_ptr<RegNode> mount_hive(RegNode& parent, const std::u16string& name, const std::string& file) {
    auto h = Hive::open(file);
    std::shared_ptr<RegNode> n;
    if (h) {
        n = std::make_shared<RegNode>();
        n->name = name;
        n->hive = h.get();
        n->nk = h->root();
        g_hives.push_back(std::move(h));
    } else {
        PN_INFO("[registry] %s not found; %s starts empty", file.c_str(), narrow(name).c_str());
        n = make_node(name, false);
    }
    insert_kid(parent, n);
    return n;
}

std::vector<std::u16string> split(const std::u16string& path) {
    std::vector<std::u16string> parts;
    std::u16string cur;
    for (char16_t ch : path) {
        if (ch == u'\\') {
            if (!cur.empty()) parts.push_back(cur);
            cur.clear();
        } else {
            cur += ch;
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

// ---- journal ---------------------------------------------------------------------------------
//
// Its records are described in registry_index.hpp.

using namespace regjournal;

// All processes of the session have the registry in their own memory and learn of each other's
// changes from the journal: before anything is read, records others have added are applied.
// Changes under volatile keys are there too, marked, and count only in the session they are from.

struct SharedRegistry {
    win32k::ShmLock lock{LOCK_REGISTRY};  // held while adding a record
    // Of the last whole record. What is before it never changes and is read without the lock; what may be behind it is
    // of a process that was killed while it wrote.
    std::atomic<u64> end{0};
    u64 session_start = ~0ull; // records before it are from earlier sessions
    u64 room = 0;              // up to where the disk has set blocks aside for it
    u64 session = 0;           // tells this session's index from an earlier one's
    u64 old_index = 0;         // sum of an earlier session's that is good
    std::atomic<u64> covered{0};           // how much of the journal the index has
    std::atomic<bool> index_wanted{false}; // now, however little that would add
    std::atomic<i32> index_keeper{0};      // the process with the thread that makes it
};
SharedRegistry& shared() { return win32k::shared_state<SharedRegistry>(win32k::SLOT_REGISTRY); }
u64 g_seen = 0;  // how much of the journal has been applied here

bool persistent(const RegNode& n) {
    for (const RegNode* p = &n; p && !p->mounted; p = p->parent)
        if (p->is_volatile) return false;
    return true;
}

// The hives that programs load, by their files. One that is unloaded is kept, with the changes that the journal has
// for it: they come back when it is loaded again, there or elsewhere. A new session starts with none loaded.
struct LoadedHive {
    std::shared_ptr<RegNode> root;
    u32 mark = 0;
    bool attached = false;
    bool kept = false;  // the user's own, which programs need even when no profile service runs
    bool first = false; // there from the start, without a record
    u32 changes = 0;    // what the index has about it, while there is no root: it is not open yet
};
std::map<std::string, LoadedHive> g_loaded;
bool g_session_begun = false;

// Tells a hive file from another one that took its place: what was changed in the first is not true of that.
u32 hive_mark(const std::string& path) {
    u8 head[512] = {};
    struct stat sb{};
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    fstat(fd, &sb);
    ssize_t n = pread(fd, head, sizeof head, 0);
    ::close(fd);
    u32 h = 2166136261u;
    auto add = [&](const void* p, size_t len) {
        for (auto* b = static_cast<const u8*>(p); len--; ++b) h = (h ^ *b) * 16777619u;
    };
    add(head, n > 0 ? static_cast<size_t>(n) : 0);
    add(&sb.st_size, sizeof sb.st_size);
    add(&sb.st_mtim.tv_sec, sizeof sb.st_mtim.tv_sec);
    return h;
}

void detach(LoadedHive& h) {
    if (!h.attached) return;
    auto& kids = h.root->parent->kids;
    kids.erase(std::find(kids.begin(), kids.end(), h.root));
    h.attached = false;
}

// After the records of earlier sessions.
void begin_session() {
    if (g_session_begun) return;
    g_session_begun = true;
    for (auto& [file, h] : g_loaded)
        if (!h.kept) detach(h);
}

void replay();
NTSTATUS load_hive(const std::u16string& path, const std::u16string& file, bool shared, u32 mark, std::shared_ptr<RegNode>& out);

// The transaction that the changes made now belong to, if any. What others have changed never does.
RegTransaction* g_transaction = nullptr;
RegTransaction* transaction() { return g_replaying ? nullptr : g_transaction; }
u32 g_uncommitted = 0;  // how many transactions have changed something and are not over
std::shared_ptr<RegNode> shared_of(RegNode* n);

// Whether a change that comes with so much data can be kept. Asked before it is made, because on a full disk a program
// has to hear of it: a change that only its own process sees, until the next start, is worse than none. The disk gives
// the room ahead of time, so that Windows goes on for a while after it is full.
constexpr u64 kRoom = 4 << 20, kSpare = 256 << 10;  // so much ahead; so much of it for those who ask at the same time
NTSTATUS room_for(size_t size) {
    if (g_replaying || g_journal < 0) return st::SUCCESS;
    // For tests: the disk is full when the journal has so many bytes.
    static const u64 limit = std::getenv("POCKETNT_JOURNAL_LIMIT") ? std::strtoull(std::getenv("POCKETNT_JOURNAL_LIMIT"), nullptr, 0) : ~0ull;
    SharedRegistry& sh = shared();
    sh.lock.lock();
    const u64 end = sh.end, need = end + size + 2 * kSpare;  // twice: the names are not in the size
    if (sh.room < need + kRoom / 2) {
        const u64 to = need + kRoom;
        if (to <= limit && (fallocate(g_journal, FALLOC_FL_KEEP_SIZE, static_cast<off_t>(end), static_cast<off_t>(to - end)) == 0 ||
                            (errno != ENOSPC && errno != EDQUOT)))
            sh.room = to;
    }
    const bool ok = need <= sh.room;
    sh.lock.unlock();
    static std::atomic<bool> said{false};
    if (!ok && !said.exchange(true)) logf("[registry] THE DISK IS FULL: changes to the registry are refused");
    if (ok) said = false;
    return ok ? st::SUCCESS : reg::NO_LOG_SPACE;
}

void append(const std::vector<u8>& rec) {
    SharedRegistry& sh = shared();
    sh.lock.lock();
    if (sh.end != g_seen) replay();
    const u64 end = sh.end;
    if (static_cast<u64>(lseek(g_journal, 0, SEEK_END)) != end) {
        PN_INFO("[registry] cutting off what a process did not finish writing");
        ftruncate(g_journal, static_cast<off_t>(end));  // with the room behind it, which the next change asks for again
        sh.room = 0;
    }
    if (write(g_journal, rec.data(), rec.size()) == static_cast<ssize_t>(rec.size())) {
        g_seen = end + rec.size();
        sh.end = g_seen;
    } else {
        logf("[registry] journal write failed: %s", strerror(errno));  // room_for() should not have let it come to this
        ftruncate(g_journal, static_cast<off_t>(end));
        sh.room = 0;
    }
    sh.lock.unlock();
}

void journal(u32 op, const RegNode& n, const std::u16string& name, u32 type, const u8* data, size_t size) {
    if (g_replaying || g_journal < 0) return;
    if (!persistent(n)) op |= kVolatile;
    std::u16string path = reg_path(n);
    std::vector<u8> rec;
    auto put32 = [&](u32 v) { rec.insert(rec.end(), reinterpret_cast<u8*>(&v), reinterpret_cast<u8*>(&v) + 4); };
    auto putstr = [&](const std::u16string& s) {
        put32(static_cast<u32>(s.size() * 2));
        rec.insert(rec.end(), reinterpret_cast<const u8*>(s.data()), reinterpret_cast<const u8*>(s.data()) + s.size() * 2);
    };
    put32(op);
    put32(type);
    putstr(path);
    putstr(name);
    put32(static_cast<u32>(size));
    if (size) rec.insert(rec.end(), data, data + size);
    if (g_transaction) {
        g_uncommitted += !g_transaction->changes();
        g_transaction->add(rec);
    } else {
        append(rec);
    }
}

// Whoever waits for such a change of the key hears of it, here and elsewhere. After journal().
void tell(RegNode& n, u32 what) {
    if (RegTransaction* t = transaction()) return t->on_commit([node = shared_of(&n), what] { if (node) tell(*node, what); });
    key_changed(n, what);
    if (!g_replaying && g_journal >= 0) tell_key_changed(n, what);
}

void tell_deleted(const std::shared_ptr<RegNode>& n) {
    if (RegTransaction* t = transaction()) return t->on_commit([n] { tell_deleted(n); });
    key_deleted(*n);
    if (!g_replaying && g_journal >= 0) tell_key_deleted(*n);
}

// Keys have moved, or a hive has gone: it is `below`.
void tell_moved(const std::shared_ptr<RegNode>& below = nullptr) {
    if (RegTransaction* t = transaction()) return t->on_commit([below] { tell_moved(below); });
    keys_moved(below.get());
    if (!g_replaying && g_journal >= 0) tell_keys_moved();
}

// Applies the records from g_seen to the end.
void replay() {
    const u64 from = g_seen, start = shared().session_start;
    std::vector<u8> buf(shared().end - from);
    size_t got = 0;
    for (ssize_t r; got < buf.size() && (r = pread(g_journal, &buf[got], buf.size() - got, static_cast<off_t>(from + got))) > 0;)
        got += static_cast<size_t>(r);
    buf.resize(got);
    g_replaying = true;
    size_t applied = 0;
    u64 at = 0;
    for (Record r; next(buf.data(), buf.size(), at, r);) {
        const std::u16string &path = r.key, &name = r.name;
        const u8* data = r.data;
        const u32 type = r.type, size = r.size;
        const u64 record = from + r.at;
        g_seen = from + at;
        u32 op = r.op;
        bool is_volatile = op & kVolatile;
        if (is_volatile && record < start) continue;
        if (record >= start) begin_session();
        op &= ~kVolatile;
        std::shared_ptr<RegNode> n;
        bool created;
        switch (op) {
            case kCreateKey:
                // Where a link leads does not matter: what is recorded is the key that was made.
                reg_create(path, (is_volatile ? reg::OPTION_VOLATILE : 0) | (type & reg::OPTION_CREATE_LINK) | reg::OPTION_OPEN_LINK, name, n, created,
                           [&](const RegNode&, const std::u16string&, std::string& sd) { return sd.assign(reinterpret_cast<const char*>(data), size), st::SUCCESS; });
                if (n) n->in_transaction = false;
                break;
            case kDeleteKey:
                if (nt_success(reg_open(path, true, n))) reg_delete(*n);
                break;
            case kSetValue:
                if (nt_success(reg_open(path, true, n))) reg_set_value(*n, name, type, data, size);
                break;
            case kDeleteValue:
                if (nt_success(reg_open(path, true, n))) reg_delete_value(*n, name);
                break;
            case kRenameKey:
                if (nt_success(reg_open(path, true, n))) reg_rename(*n, name);
                break;
            case kSetSecurity:
                if (nt_success(reg_open(path, true, n))) reg_set_security(*n, {reinterpret_cast<const char*>(data), size});
                break;
            case kLoadHive:
                load_hive(path, name, false, type, n);
                break;
            case kUnloadHive:
                reg_unload_hive(path);
                break;
        }
        ++applied;
    }
    begin_session();
    g_replaying = false;
    if (applied > 1000) PN_INFO("[registry] replayed %zu journal records", applied);
}

// ---- the index of the journal: registry_index.hpp ----

const u8* g_index = nullptr;  // the file, mapped as long as the process lives
std::vector<index::Mount> g_mounts;  // what registry_init() has loaded
u64 g_environment = 0;                // which hives those are, as they are on the disk
std::string g_index_file;

template <typename T>
const T* in_index(u32 at) { return reinterpret_cast<const T*>(g_index + at); }
std::u16string index_text(u32 at) {
    return at ? std::u16string(in_index<char16_t>(at + 4), *in_index<u32>(at) / 2) : std::u16string();
}
std::string index_bytes(u32 at) { return at ? std::string(in_index<char>(at + 4), *in_index<u32>(at)) : std::string(); }

// A link that leads nowhere yet, or no longer.
constexpr const char16_t* kNowhere = u"\\";

// Where a link leads is one of its values. v: null if the value is deleted.
void take_link(RegNode& n, const std::u16string& name, const RegValue* v) {
    if (n.link.empty() || upcase(name) != u"SYMBOLICLINKVALUE") return;
    n.link.clear();
    if (v && v->type == reg::REG_LINK) n.link.assign(reinterpret_cast<const char16_t*>(v->data.data()), v->data.size() / 2);
    while (!n.link.empty() && n.link.back() == 0) n.link.pop_back();
    if (n.link.empty()) n.link = kNowhere;
}

void change(RegNode& n);

// Notes what the index has about a key. It is done when somebody reads the key, or at once if that has happened.
void put_on(RegNode& n, u32 changes) {
    const auto& k = *in_index<index::Key>(changes);
    if (k.security) n.security = index_bytes(k.security);
    n.changes = changes;
    if (n.loaded) change(n);
}

void change(RegNode& n) {
    const auto& k = *in_index<index::Key>(std::exchange(n.changes, 0));
    const u64 time = in_index<index::Header>(0)->time;
    if (k.value_count || k.no_value_count) n.last_write = time;
    for (u32 i = 0; i < k.no_value_count; ++i) {
        const std::u16string up = index_text(in_index<u32>(k.no_values)[i]);
        std::erase_if(n.values, [&](const RegValue& v) { return upcase(v.name) == up; });
        take_link(n, up, nullptr);
    }
    const size_t had = n.values.size();
    for (u32 i = 0; i < k.value_count; ++i) {
        const auto& v = in_index<index::Value>(k.values)[i];
        RegValue now{index_text(v.name), v.type, {}};
        now.data.assign(in_index<u8>(v.data + 4), in_index<u8>(v.data + 4) + *in_index<u32>(v.data));
        take_link(n, now.name, &now);
        const std::u16string up = upcase(now.name);
        auto end = n.values.begin() + static_cast<long>(had), is = std::find_if(n.values.begin(), end, [&](const RegValue& x) { return upcase(x.name) == up; });
        if (is == end) n.values.push_back(std::move(now));
        else is->type = now.type, is->data = std::move(now.data);
    }

    // What the changed keys are based on is looked for before any of them gets another name or goes.
    std::vector<std::shared_ptr<RegNode>> kids(k.kid_count);
    for (u32 i = 0; i < k.kid_count; ++i)
        if (const u32 below = in_index<index::Key>(k.kids)[i].below) {
            const std::u16string up = index_text(below);
            auto it = std::lower_bound(n.kids.begin(), n.kids.end(), up, name_less);
            if (it != n.kids.end() && upcase((*it)->name) == up) kids[i] = *it;
        }
    if (k.no_kid_count) {
        std::set<std::u16string> gone;
        for (u32 i = 0; i < k.no_kid_count; ++i) gone.insert(index_text(in_index<u32>(k.no_kids)[i]));
        std::erase_if(n.kids, [&](const auto& kid) {
            if (!gone.count(upcase(kid->name))) return false;
            kid->deleted = std::find(kids.begin(), kids.end(), kid) == kids.end();
            return true;
        });
    }
    for (u32 i = 0; i < k.kid_count; ++i) {
        const u32 at = k.kids + i * static_cast<u32>(sizeof(index::Key));
        const auto& c = *in_index<index::Key>(at);
        std::shared_ptr<RegNode>& kid = kids[i];
        if (!kid) {
            if (!(c.flags & index::kMade)) continue;
            kid = make_node(index_text(c.name), c.flags & index::kIsVolatile || n.is_volatile);
            kid->loaded = false;
            kid->cls = index_text(c.cls);
            if (c.flags & index::kLink) kid->link = kNowhere;
            kid->security = index_bytes(c.made_with);
            n.last_write = kid->last_write = time;
        }
        const std::u16string name = index_text(c.name), up = upcase(name);
        auto place = [&] { return std::lower_bound(n.kids.begin(), n.kids.end(), up, name_less); };
        if (auto it = place(); it == n.kids.end() || *it != kid) {  // new here, or under another name
            kid->name = name;
            kid->parent = &n;
            n.kids.insert(it, kid);
        }
        put_on(*kid, at);
    }
}

std::shared_ptr<RegNode> open_hive(const std::string& file) {
    auto h = Hive::open(file);
    if (!h) return nullptr;
    auto root = std::make_shared<RegNode>();
    root->hive = h.get();
    root->nk = h->root();
    root->mounted = true;
    g_hives.push_back(std::move(h));
    return root;
}

// Leaves out what later records make pointless: values that are set again, what is below keys that are deleted
// later, and volatile keys of earlier sessions. Every process reads the journal when it starts. Only for the first
// process of a session, before there are others.
void compact_journal(const std::string& path) {
    struct stat sb;
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    std::vector<u8> in;
    if (fstat(fd, &sb) == 0) in.resize(static_cast<size_t>(sb.st_size));
    size_t got = 0;
    for (ssize_t r; got < in.size() && (r = pread(fd, &in[got], in.size() - got, static_cast<off_t>(got))) > 0;) got += static_cast<size_t>(r);
    ::close(fd);
    if (got != in.size() || got < 24) return;
    auto num = [&](size_t at) { return rd<u32>(in.data(), static_cast<u32>(at)); };
    // Again when it has doubled, and then some.
    if (num(0) == kCompacted && got < 2ull * num(4) + (1u << 20)) return;
    if (num(0) != kCompacted && got < (1u << 20)) return;

    struct Kept {
        size_t at, size;
        u32 op;
        std::u16string key, name;
        bool keep;
    };
    std::vector<Kept> all;
    u64 at = 0;
    for (Record r; next(in.data(), in.size(), at, r);) {
        r.key = upcase(r.key);
        if (r.op == kSetValue || r.op == kDeleteValue) r.name = upcase(r.name);
        if (r.op == kSetSecurity) r.name = std::u16string(1, u'\0');  // no value is called that
        const bool keep = !(r.op & kVolatile) && r.op != kCompacted && r.op != kTogether;
        all.push_back({r.at, at - r.at, r.op, std::move(r.key), std::move(r.name), keep});
    }
    // From the end: what is set or deleted again later.
    std::set<std::u16string> values, gone;  // "KEY\0VALUE"; keys that are deleted later
    auto below_gone = [&](const std::u16string& key, bool itself) {
        for (size_t n = key.size(); n != std::u16string::npos && n; n = key.rfind(u'\\', n - 1)) {
            if ((n < key.size() || itself) && gone.count(key.substr(0, n))) return true;
        }
        return false;
    };
    for (size_t i = all.size(); i-- > 0;) {
        Kept& r = all[i];
        if (!r.keep) continue;
        if (r.op == kSetValue || r.op == kDeleteValue || r.op == kSetSecurity) {
            std::u16string v = r.key + u'\0' + r.name;
            r.keep = !below_gone(r.key, true) && values.insert(v).second;
        } else if (r.op == kCreateKey) {
            r.keep = !below_gone(r.key, true);
        } else if (r.op == kDeleteKey) {
            // Also below others that go: a key with keys in it, maybe from the hive, cannot be deleted.
            r.keep = !gone.count(r.key);
            const std::u16string from = r.key + u'\0', to = r.key + u'\1';
            values.erase(values.lower_bound(from), values.lower_bound(to));
            gone.insert(r.key);
        } else {
            values.clear();
            gone.clear();
        }
    }
    // From the start: keys that are there already.
    std::set<std::u16string> made;
    for (Kept& r : all) {
        if (!r.keep) continue;
        if (r.op == kCreateKey) r.keep = made.insert(r.key).second;
        else if (r.op == kDeleteKey) made.erase(r.key);
        else if (r.op != kSetValue && r.op != kDeleteValue && r.op != kSetSecurity) made.clear();
    }
    std::vector<u8> out(20);
    for (const Kept& r : all)
        if (r.keep) out.insert(out.end(), in.begin() + static_cast<long>(r.at), in.begin() + static_cast<long>(r.at + r.size));
    const u32 head[5] = {kCompacted, static_cast<u32>(out.size()), 0, 0, 0};
    std::memcpy(out.data(), head, sizeof head);
    const std::string temp = path + ".new";
    fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    size_t put = 0;
    for (ssize_t w; fd >= 0 && put < out.size() && (w = write(fd, &out[put], out.size() - put)) > 0;) put += static_cast<size_t>(w);
    const bool ok = put == out.size() && fsync(fd) == 0;
    if (fd >= 0) ::close(fd);
    if (ok && rename(temp.c_str(), path.c_str()) == 0) PN_INFO("[registry] journal: %zu bytes became %zu", in.size(), out.size());
    else unlink(temp.c_str());
}

void set_sz(RegNode& n, const std::u16string& name, const std::u16string& s, u32 type = reg::REG_SZ) {
    std::u16string z = s;
    z.push_back(0);
    reg_set_value(n, name, type, reinterpret_cast<const u8*>(z.data()), z.size() * 2);
}

void set_dword(RegNode& n, const std::u16string& name, u32 v) {
    reg_set_value(n, name, reg::REG_DWORD, reinterpret_cast<const u8*>(&v), 4);
}

RegNode& ensure(RegNode& parent, const std::u16string& name, bool is_volatile) {
    if (RegNode* k = reg_child(parent, name)) return *k;
    auto n = make_node(name, is_volatile);
    RegNode& ref = *n;
    insert_kid(parent, n);
    return ref;
}

void build_hardware(RegNode& machine) {
    RegNode& hw = ensure(machine, u"HARDWARE", true);
    RegNode& desc = ensure(hw, u"DESCRIPTION", true);
    RegNode& sys = ensure(desc, u"System", true);
    set_sz(sys, u"Identifier", u"ARM64 Family 8 Model 0 Revision 0");
    RegNode& bios = ensure(sys, u"BIOS", true);
    set_sz(bios, u"SystemManufacturer", u"PocketNT");
    set_sz(bios, u"SystemProductName", u"Android device");
    RegNode& cp = ensure(sys, u"CentralProcessor", true);
    for (u32 i = 0; i < g_config.cpus; ++i) {
        RegNode& c = ensure(cp, widen(std::to_string(i)), true);
        set_sz(c, u"ProcessorNameString", u"ARMv8 (64-bit) Processor");
        set_sz(c, u"Identifier", u"ARMv8 (64-bit) Family 8 Model D4B Revision 0");
        set_sz(c, u"VendorIdentifier", u"ARM Limited");
        set_dword(c, u"~MHz", 2000);
    }
    ensure(sys, u"FloatingPointProcessor", true);
    ensure(hw, u"DEVICEMAP", true);
    ensure(hw, u"RESOURCEMAP", true);
}

}  // namespace

std::recursive_mutex& registry_mutex() {
    static std::recursive_mutex m;
    return m;
}

RegistryLock::RegistryLock() : lk_(registry_mutex()) {
    if (g_journal >= 0 && !g_replaying && shared().end != g_seen) replay();
}

// For what changes the registry: also keeps the other processes from changing it between the look at what is there and
// the record in the journal. Otherwise two of them make the same key, or this one ends up with another's older value.
class RegistryWriter {
public:
    RegistryWriter() : shared_(g_journal >= 0 && !g_replaying) {
        if (!shared_) return;
        shared().lock.lock();
        if (shared().end != g_seen) replay();
    }
    ~RegistryWriter() {
        if (shared_) shared().lock.unlock();
    }
    RegistryWriter(const RegistryWriter&) = delete;
private:
    RegistryLock lk_;
    const bool shared_;
};

RegTransaction::Scope::Scope(RegTransaction& t) : before_(g_transaction) { g_transaction = &t; }
RegTransaction::Scope::~Scope() { g_transaction = before_; }

NTSTATUS RegTransaction::commit() {
    RegistryWriter lk;
    if (over_) return reg::TRANSACTION_NOT_ACTIVE;
    if (NTSTATUS s = room_for(records_.size()); !nt_success(s)) return rollback(), s;
    g_uncommitted -= changes();
    over_ = true;
    // In one write. If this process dies in it, the next one that writes cuts all of it off, and so does the next
    // session if this one dies as a whole.
    if (!records_.empty() && g_journal >= 0) {
        const u32 head[5] = {kTogether, static_cast<u32>(records_.size())};
        records_.insert(records_.begin(), reinterpret_cast<const u8*>(head), reinterpret_cast<const u8*>(head + 5));
        append(records_);
    }
    undo_.clear();
    RegTransaction* const around = g_transaction;  // none, but these changes belong to no other
    g_transaction = nullptr;
    for (auto& then : then_) then();
    then_.clear();
    g_transaction = around;
    return st::SUCCESS;
}

NTSTATUS RegTransaction::rollback() {
    RegistryLock lk;
    if (over_) return reg::TRANSACTION_NOT_ACTIVE;
    g_uncommitted -= changes();
    over_ = true;
    for (auto undo = undo_.rbegin(); undo != undo_.rend(); ++undo) (*undo)();
    undo_.clear();
    then_.clear();
    return st::SUCCESS;
}

static void load_from_hive(RegNode& n) {
    const Hive& h = *n.hive;
    u32 len;
    const u8* p = h.cell(n.nk, &len);
    if (!p || len < nk::Name || p[0] != 'n' || p[1] != 'k') return;
    u16 flags = rd<u16>(p, nk::Flags);
    n.last_write = rd<u64>(p, nk::LastWrite);
    // Class name.
    u16 clen = rd<u16>(p, nk::ClassLength);
    if (clen) {
        u32 cl;
        if (const u8* cp = h.cell(rd<u32>(p, nk::ClassName), &cl)) n.cls = cell_name(cp, std::min<u32>(clen, cl), false);
    }
    // Subkeys: stubs that load themselves when touched.
    if (rd<u32>(p, nk::SubKeyCount)) {
        std::vector<u32> subs;
        collect_subkeys(h, rd<u32>(p, nk::SubKeyList), subs);
        n.kids.reserve(subs.size());
        for (u32 s : subs) {
            u32 sl;
            const u8* sp = h.cell(s, &sl);
            if (!sp || sl < nk::Name || sp[0] != 'n' || sp[1] != 'k') continue;
            u16 nl = rd<u16>(sp, nk::NameLength);
            if (nk::Name + nl > sl) continue;
            auto kid = std::make_shared<RegNode>();
            kid->name = cell_name(sp + nk::Name, nl, rd<u16>(sp, nk::Flags) & nk::CompName);
            kid->hive = n.hive;
            kid->nk = s;
            kid->parent = &n;
            n.kids.push_back(std::move(kid));
        }
        std::sort(n.kids.begin(), n.kids.end(),
                  [](const auto& a, const auto& b) { return upcase(a->name) < upcase(b->name); });
    }
    // Values.
    u32 vcount = rd<u32>(p, nk::ValueCount);
    if (vcount) {
        u32 ll;
        const u8* list = h.cell(rd<u32>(p, nk::ValueList), &ll);
        for (u32 i = 0; list && i < vcount && 4 * i + 4 <= ll; ++i) {
            RegValue v;
            if (!read_value(h, rd<u32>(list, 4 * i), v)) continue;
            fix_system_drive(v);
            n.values.push_back(std::move(v));
        }
    }
    if (flags & nk::SymLink) {
        n.link = kNowhere;
        for (auto& v : n.values) take_link(n, v.name, &v);
    }
}

void reg_load(RegNode& n) {
    if (n.loaded) return;
    n.loaded = true;
    if (n.hive) load_from_hive(n);
    if (n.changes) change(n);
}

std::u16string reg_path(const RegNode& n) {
    std::vector<const RegNode*> chain;
    for (const RegNode* p = &n; p; p = p->parent) chain.push_back(p);
    std::u16string s;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        s += u'\\';
        s += (*it)->name;
    }
    return s;
}

RegNode* reg_child(RegNode& n, const std::u16string& name) {
    reg_load(n);
    std::u16string up = upcase(name);
    if (up.find(u'\\') != std::u16string::npos) {  // a relative path, for internal callers
        RegNode* cur = &n;
        for (auto& part : split(name)) {
            cur = reg_child(*cur, part);
            if (!cur) return nullptr;
        }
        return cur;
    }
    auto it = std::lower_bound(n.kids.begin(), n.kids.end(), up, name_less);
    if (it != n.kids.end() && upcase((*it)->name) == up) return it->get();
    return nullptr;
}

namespace {
std::shared_ptr<RegNode> shared_of(RegNode* n) {
    if (!n->parent) return g_root;
    for (auto& k : n->parent->kids)
        if (k.get() == n) return k;
    return nullptr;
}
}  // namespace

static void take_out(RegNode& n) {
    auto& kids = n.parent->kids;
    kids.erase(std::find_if(kids.begin(), kids.end(), [&](auto& k) { return k.get() == &n; }));  // open handles keep it alive
}

// Walks parts[0..count) from the root. Links are followed except, when open_link, at the end.
static NTSTATUS walk(const std::vector<std::u16string>& parts, size_t count, bool open_link, RegNode*& out,
                     int depth = 0) {
    if (depth > 16) return 0xC0000034;
    if (parts.empty() || upcase(parts[0]) != u"REGISTRY") return 0xC0000033;  // OBJECT_NAME_INVALID
    RegNode* cur = g_root.get();
    for (size_t i = 1; i < count; ++i) {
        RegNode* next = reg_child(*cur, parts[i]);
        if (!next) return 0xC0000034;
        reg_load(*next);
        bool last = i + 1 == count;
        if (!next->link.empty() && !(last && open_link)) {
            if (next->link == kNowhere) return 0xC0000034;
            auto target = split(next->link);
            NTSTATUS s = walk(target, target.size(), false, next, depth + 1);
            if (!nt_success(s)) return s;
        }
        cur = next;
    }
    out = cur;
    return st::SUCCESS;
}

// Fills the store of third-party roots with the host's, when somebody first looks there.
static void load_roots(const std::u16string& path) {
    static bool done = false;
    if (done || g_replaying || path.size() < 60) return;
    std::u16string up = upcase(path);
    size_t at = up.find(u"\\SOFTWARE\\MICROSOFT\\SYSTEMCERTIFICATES\\AUTHROOT");
    if (at == std::u16string::npos || up.find(u"\\MACHINE") != at - 8) return;
    done = true;
    auto parts = split(u"\\REGISTRY\\MACHINE\\SOFTWARE\\Microsoft\\SystemCertificates\\AuthRoot");
    RegNode* store;
    if (!nt_success(walk(parts, parts.size(), false, store))) return;
    RegNode& list = ensure(*store, u"Certificates", true);
    auto roots = host_roots();
    for (Root& r : roots) {
        RegNode& n = ensure(list, widen(r.name.c_str()), true);
        if (!reg_value(n, u"Blob")) n.values.push_back({u"Blob", reg::REG_BINARY, std::move(r.blob)});
    }
    PN_INFO("[registry] %zu trusted roots of the host", roots.size());
}

NTSTATUS reg_open(const std::u16string& path, bool open_link, std::shared_ptr<RegNode>& out) {
    RegistryLock lk;
    load_roots(path);
    auto parts = split(path);
    RegNode* n;
    NTSTATUS s = walk(parts, parts.size(), open_link, n);
    if (!nt_success(s)) return s;
    out = shared_of(n);
    return out ? st::SUCCESS : 0xC0000034;
}

NTSTATUS reg_create(const std::u16string& path, u32 options, const std::u16string& cls,
                    std::shared_ptr<RegNode>& out, bool& created,
                    const KeySecurity& security) {
    RegistryWriter lk;
    created = false;
    auto parts = split(path);
    RegNode* parent;
    for (int links = 0;; ++links) {
        if (parts.size() < 2) return 0xC0000033;
        RegNode* n;
        if (nt_success(walk(parts, parts.size(), options & reg::OPTION_OPEN_LINK, n))) {
            out = shared_of(n);
            return st::SUCCESS;
        }
        if (NTSTATUS s = walk(parts, parts.size() - 1, false, parent); !nt_success(s)) return s;
        // A link that is there, but not the key that it leads to: that one is made.
        RegNode* link = reg_child(*parent, parts.back());
        if (!link) break;
        if (links == 16 || link->link == kNowhere) return 0xC0000034;
        parts = split(link->link);
    }
    if (parent->deleted) return reg::KEY_DELETED;
    if (NTSTATUS s = room_for(0); !nt_success(s)) return s;
    bool vol = (options & reg::OPTION_VOLATILE) || parent->is_volatile;
    auto node = make_node(parts.back(), vol);
    node->cls = cls;
    if (options & reg::OPTION_CREATE_LINK) node->link = kNowhere;  // target comes with SymbolicLinkValue
    if (security)
        if (NTSTATUS s = security(*parent, parts.back(), node->security); !nt_success(s)) return s;
    insert_kid(*parent, node);
    parent->last_write = node->last_write;
    if (RegTransaction* t = transaction()) {
        node->in_transaction = true;
        t->on_rollback([node] {
            if (!node->in_transaction || node->deleted) return;
            node->deleted = true;
            take_out(*node);
        });
    }
    // The type says whether it is a link. The others would take its SymbolicLinkValue for a value like any other, and what
    // they make "in" it, like in a user's Software\\Classes, would not get to where it leads (the hive UsrClass.dat).
    journal(kCreateKey, *node, cls, options & reg::OPTION_CREATE_LINK, reinterpret_cast<const u8*>(node->security.data()), node->security.size());
    tell(*parent, reg::CHANGED_NAME);
    out = node;
    created = true;
    return st::SUCCESS;
}

// The descriptor in the hive's cell of the key, or nothing.
static std::string security_in_hive(const RegNode& n) {
    if (!n.hive) return {};
    u32 len;
    const u8* p = n.hive->cell(n.nk, &len);
    if (!p || len < nk::Name || p[0] != 'n' || p[1] != 'k') return {};
    // The cell {"sk", links, uses, size, descriptor} is shared by all keys that have the same one.
    p = n.hive->cell(rd<u32>(p, 0x2C), &len);
    if (!p || len < 20 || p[0] != 's' || p[1] != 'k') return {};
    const u32 size = rd<u32>(p, 16);
    return size <= len - 20 ? std::string(reinterpret_cast<const char*>(p + 20), size) : std::string();
}

std::string reg_security(const RegNode& n) {
    // A key that was made before descriptors were kept in the journal has none of its own: then its parent's.
    for (const RegNode* k = &n; k; k = k->parent) {
        if (!k->security.empty()) return k->security;
        if (std::string sd = security_in_hive(*k); !sd.empty()) return sd;
    }
    return {};
}

NTSTATUS reg_set_security(RegNode& n, const std::string& descriptor) {
    RegistryWriter lk;
    if (n.deleted || n.security == descriptor) return st::SUCCESS;
    if (NTSTATUS s = room_for(descriptor.size()); !nt_success(s)) return s;
    if (RegTransaction* t = transaction())
        t->on_rollback([node = shared_of(&n), before = n.security, now = descriptor] {
            if (node->security == now) node->security = before;
        });
    n.security = descriptor;
    journal(kSetSecurity, n, u"", 0, reinterpret_cast<const u8*>(descriptor.data()), descriptor.size());
    tell(n, reg::CHANGED_ATTRIBUTES | reg::CHANGED_SECURITY);
    return st::SUCCESS;
}

// It goes with its hive, and not without it.
static bool is_hive_root(const RegNode& n) { return n.mounted || (n.hive && n.nk == n.hive->root()); }

NTSTATUS reg_delete(RegNode& n) {
    RegistryWriter lk;
    reg_load(n);
    if (n.deleted) return reg::KEY_DELETED;
    if (!n.parent) return st::ACCESS_DENIED;
    if (is_hive_root(n)) return st::CANNOT_DELETE;
    for (auto& k : n.kids)
        if (!k->deleted) return st::CANNOT_DELETE;
    if (NTSTATUS s = room_for(0); !nt_success(s)) return s;
    journal(kDeleteKey, n, u"", 0, nullptr, 0);
    if (RegTransaction* t = transaction())
        t->on_rollback([node = shared_of(&n)] {
            if (node->parent->deleted || reg_child(*node->parent, node->name)) return;
            node->deleted = false;
            insert_kid(*node->parent, node);
        });
    const std::shared_ptr<RegNode> self = shared_of(&n);
    n.deleted = true;
    take_out(n);
    tell_deleted(self);
    tell(*n.parent, reg::CHANGED_NAME);
    return st::SUCCESS;
}

// A hive with nothing in it but its root. (It has no security descriptor, which only Windows itself would miss.)
static bool make_hive(const std::string& path) {
    std::vector<u8> b(0x2000);
    auto put = [&](u32 at, auto v) { std::memcpy(&b[at], &v, sizeof v); };
    std::memcpy(&b[0], "regf", 4);
    for (u32 at : {4, 8, 20, 32, 44}) put(at, 1u);  // both sequence numbers, the version 1.5, the format, the cluster
    put(12, system_time_100ns());
    put(24, 5u);
    put(36, 0x20u);    // the root's cell
    put(40, 0x1000u);  // the bins
    u32 sum = 0;
    for (u32 at = 0; at < 508; at += 4) sum ^= rd<u32>(b.data(), at);
    put(508, sum);
    std::memcpy(&b[0x1000], "hbin", 4);
    put(0x1008, 0x1000u);
    constexpr u32 kKey = 0x1020, kSize = 0x58;
    put(kKey, -static_cast<int32_t>(kSize));
    u8* key = &b[kKey + 4];
    std::memcpy(key, "nk", 2);
    put(kKey + 4 + nk::Flags, static_cast<u16>(nk::CompName | 0xC));  // the root of a hive, not to be deleted
    put(kKey + 4 + nk::LastWrite, system_time_100ns());
    for (u32 at : {0x10, 0x1C, 0x20, 0x28, 0x2C, 0x30}) put(kKey + 4 + at, ~0u);  // parent, lists, security, class
    put(kKey + 4 + nk::NameLength, static_cast<u16>(4));
    std::memcpy(key + nk::Name, "ROOT", 4);
    put(kKey + kSize, 0x1000u - 0x20 - kSize);  // the rest is free
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    const bool ok = fd >= 0 && write(fd, b.data(), b.size()) == static_cast<ssize_t>(b.size());
    if (fd >= 0) ::close(fd);
    return ok;
}

namespace {

class HiveWriter {
public:
    std::vector<u8> write(RegNode& root) {
        key(root, ~0u);
        close_bin();
        std::vector<u8> out(0x1000);
        auto put = [&](u32 at, auto v) { std::memcpy(&out[at], &v, sizeof v); };
        std::memcpy(&out[0], "regf", 4);
        for (u32 at : {4, 8, 20, 32, 44}) put(at, 1u);  // both sequence numbers, the version 1.5, the format, the cluster
        put(12, system_time_100ns());
        put(24, 5u);
        put(36, 0x20u);  // the root is the first cell
        put(40, static_cast<u32>(b_.size()));
        u32 sum = 0;
        for (u32 at = 0; at < 508; at += 4) sum ^= rd<u32>(out.data(), at);
        put(508, sum == ~0u ? ~1u : sum ? sum : 1u);
        out.insert(out.end(), b_.begin(), b_.end());
        return out;
    }

private:
    std::vector<u8> b_;  // the bins
    u32 bin_ = 0, used_ = 0;  // the last one, and where in b_ the next cell goes
    std::map<std::string, u32> descriptors_;
    u32 first_ = 0, last_ = 0;  // of the ring of descriptors

    template <typename T>
    void put(u32 at, T v) { std::memcpy(&b_[at + 4], &v, sizeof v); }  // at: a cell

    // A cell does not reach from one bin into the next.
    void close_bin() {
        if (used_ < b_.size()) *reinterpret_cast<u32*>(&b_[used_]) = static_cast<u32>(b_.size() - used_);  // free
        used_ = static_cast<u32>(b_.size());
    }
    u32 cell(size_t bytes) {
        const u32 size = static_cast<u32>(align_up(bytes + 4, 8));
        if (used_ + size > b_.size()) {
            close_bin();
            bin_ = static_cast<u32>(b_.size());
            const u32 whole = static_cast<u32>(align_up(size + 0x20, 0x1000));
            b_.resize(bin_ + whole);
            std::memcpy(&b_[bin_], "hbin", 4);
            std::memcpy(&b_[bin_ + 4], &bin_, 4);
            std::memcpy(&b_[bin_ + 8], &whole, 4);
            used_ = bin_ + 0x20;
        }
        const u32 at = used_;
        const int32_t taken = -static_cast<int32_t>(size);
        std::memcpy(&b_[at], &taken, 4);
        used_ += size;
        return at;
    }
    u32 bytes(const u8* p, size_t n) {
        u32 at = cell(n);
        if (n) std::memcpy(&b_[at + 4], p, n);
        return at;
    }
    static bool narrow_name(const std::u16string& s, std::string& out) {
        out.clear();
        for (char16_t c : s) {
            if (c > 0xFF) {
                out.assign(reinterpret_cast<const char*>(s.data()), s.size() * 2);
                return false;
            }
            out += static_cast<char>(c);
        }
        return true;
    }

    u32 descriptor(const std::string& sd) {
        if (sd.empty()) return ~0u;
        auto [it, added] = descriptors_.try_emplace(sd, 0);
        if (!added) {
            put(it->second + 12, rd<u32>(&b_[it->second + 4], 12) + 1);
            return it->second;
        }
        const u32 at = it->second = cell(20 + sd.size());
        if (!first_) first_ = last_ = at;
        std::memcpy(&b_[at + 4], "sk", 2);
        put(at + 4, first_);
        put(at + 8, last_);
        put(last_ + 4, at);
        put(first_ + 8, at);
        put(at + 12, 1u);
        put(at + 16, static_cast<u32>(sd.size()));
        std::memcpy(&b_[at + 4 + 20], sd.data(), sd.size());
        last_ = at;
        return at;
    }

    u32 value(const RegValue& v) {
        std::string name;
        const bool latin = narrow_name(v.name, name);
        const u32 at = cell(vk::Name + name.size()), size = static_cast<u32>(v.data.size());
        std::memcpy(&b_[at + 4], "vk", 2);
        put(at + vk::NameLength, static_cast<u16>(name.size()));
        put(at + vk::Type, v.type);
        put(at + vk::Flags, static_cast<u16>(latin));
        std::memcpy(&b_[at + 4 + vk::Name], name.data(), name.size());
        if (size <= 4) {
            put(at + vk::DataSize, size | 0x80000000u);
            if (size) std::memcpy(&b_[at + 4 + vk::DataOffset], v.data.data(), size);
            return at;
        }
        put(at + vk::DataSize, size);
        constexpr u32 kSegment = 16344;
        u32 data;
        if (size <= kSegment) {
            data = bytes(v.data.data(), size);
        } else {
            std::vector<u32> parts;
            for (u32 from = 0; from < size; from += kSegment) parts.push_back(bytes(&v.data[from], std::min(kSegment, size - from)));
            const u32 list = bytes(reinterpret_cast<const u8*>(parts.data()), parts.size() * 4);
            data = cell(8);
            std::memcpy(&b_[data + 4], "db", 2);
            put(data + 2, static_cast<u16>(parts.size()));
            put(data + 4, list);
        }
        put(at + vk::DataOffset, data);
        return at;
    }

    u32 key(RegNode& n, u32 parent) {
        reg_load(n);
        std::string name;
        const bool latin = narrow_name(n.name, name);
        const u32 at = cell(nk::Name + name.size());
        std::memcpy(&b_[at + 4], "nk", 2);
        u16 flags = static_cast<u16>((latin ? nk::CompName : 0) | (parent == ~0u ? 0xC : 0) | (n.link.empty() ? 0 : nk::SymLink));
        put(at + nk::Flags, flags);
        put(at + nk::LastWrite, n.last_write);
        put(at + 0x10, parent == ~0u ? 0u : parent);
        for (u32 none : {nk::SubKeyList, 0x20u, nk::ValueList, nk::ClassName}) put(at + none, ~0u);
        put(at + nk::NameLength, static_cast<u16>(name.size()));
        std::memcpy(&b_[at + 4 + nk::Name], name.data(), name.size());
        const u32 sd = descriptor(reg_security(n));
        put(at + 0x2C, sd);
        if (!n.cls.empty()) {
            const u32 cls = bytes(reinterpret_cast<const u8*>(n.cls.data()), n.cls.size() * 2);
            put(at + nk::ClassName, cls);
            put(at + nk::ClassLength, static_cast<u16>(n.cls.size() * 2));
        }

        u32 longest_name = 0, longest_data = 0;
        std::vector<u32> values;
        for (const RegValue& v : n.values) {
            values.push_back(value(v));
            longest_name = std::max(longest_name, static_cast<u32>(v.name.size() * 2));
            longest_data = std::max(longest_data, static_cast<u32>(v.data.size()));
        }
        put(at + 0x3C, longest_name);
        put(at + 0x40, longest_data);
        if (!values.empty()) {
            const u32 list = bytes(reinterpret_cast<const u8*>(values.data()), values.size() * 4);
            put(at + nk::ValueCount, static_cast<u32>(values.size()));
            put(at + nk::ValueList, list);
        }

        // Subkeys, sorted by name: {cell, hash of the name}, in lists of at most 500.
        std::vector<u32> entries;
        u32 longest_kid = 0;
        for (size_t i = 0; i < n.kids.size(); ++i) {
            const std::shared_ptr<RegNode> kid = n.kids[i];
            if (kid->is_volatile || kid->deleted || kid->mounted) continue;
            u32 hash = 0;
            for (char16_t c : upcase(kid->name)) hash = hash * 37 + c;
            entries.push_back(key(*kid, at));
            entries.push_back(hash);
            longest_kid = std::max(longest_kid, static_cast<u32>(kid->name.size() * 2));
        }
        if (entries.empty()) return at;
        std::vector<u32> lists;
        for (size_t from = 0; from < entries.size(); from += 1000) {
            const size_t count = std::min<size_t>(1000, entries.size() - from);
            const u32 list = cell(4 + count * 4);
            std::memcpy(&b_[list + 4], "lh", 2);
            put(list + 2, static_cast<u16>(count / 2));
            std::memcpy(&b_[list + 8], &entries[from], count * 4);
            lists.push_back(list);
        }
        u32 list = lists[0];
        if (lists.size() > 1) {
            list = cell(4 + lists.size() * 4);
            std::memcpy(&b_[list + 4], "ri", 2);
            put(list + 2, static_cast<u16>(lists.size()));
            std::memcpy(&b_[list + 8], lists.data(), lists.size() * 4);
        }
        put(at + nk::SubKeyCount, static_cast<u32>(entries.size() / 2));
        put(at + nk::SubKeyList, list);
        put(at + 0x34, longest_kid);
        return at;
    }
};

}  // namespace

std::vector<u8> reg_save_hive(RegNode& n) {
    RegistryLock lk;
    return HiveWriter().write(n);
}

namespace {
// mark: which file it was, when the journal says so; 0 for the one that is there.
NTSTATUS load_hive(const std::u16string& path, const std::u16string& file, bool shared, u32 mark, std::shared_ptr<RegNode>& out) {
    ResolvedPath rp;
    if (NTSTATUS s = resolve_nt_path(file, rp); !nt_success(s)) return s;
    auto parts = split(path);
    RegNode* parent;
    if (parts.size() < 3) return 0xC0000033;  // OBJECT_NAME_INVALID
    if (NTSTATUS s = walk(parts, parts.size() - 1, false, parent); !nt_success(s)) return s;
    RegNode* there = reg_child(*parent, parts.back());
    auto known = g_loaded.find(rp.host);
    if (known != g_loaded.end() && known->second.attached) {
        out = known->second.root;
        if ((out.get() == there && (!g_replaying || known->second.first || known->second.mark == mark)) || shared) return st::SUCCESS;
        if (!g_replaying) return 0xC0000043;  // SHARING_VIOLATION
        // Its session was killed before it had unloaded it, and in a later one a program has loaded it here.
        detach(known->second);
        there = reg_child(*parent, parts.back());
    }
    if (there && g_replaying)
        for (auto& [other, h] : g_loaded)
            if (h.attached && h.root.get() == there) {  // the same with another file
                detach(h);
                there = nullptr;
                break;
            }
    if (there) return 0xC0000035;  // OBJECT_NAME_COLLISION
    if (!rp.exists && !g_replaying && !make_hive(rp.host)) return st::ACCESS_DENIED;
    if (!mark) mark = hive_mark(rp.host);
    if (known != g_loaded.end() && known->second.mark != mark) {
        g_loaded.erase(known);
        known = g_loaded.end();
    }
    if (known == g_loaded.end() || !known->second.root) {
        auto root = open_hive(rp.host);
        // What the journal says about one that has gone is no longer about anything.
        if (!root) return g_replaying ? st::OBJECT_NAME_NOT_FOUND : 0xC000014C;  // REGISTRY_CORRUPT
        if (known == g_loaded.end()) known = g_loaded.emplace(rp.host, LoadedHive{nullptr, mark}).first;
        known->second.root = root;
        if (u32 changes = std::exchange(known->second.changes, 0)) put_on(*root, changes);
    }
    out = known->second.root;
    out->name = parts.back();
    insert_kid(*parent, out);
    known->second.attached = true;
    journal(kLoadHive, *out, file, mark, nullptr, 0);
    tell_moved();
    tell(*parent, reg::CHANGED_NAME);
    return st::SUCCESS;
}

// "0": without. "check": see check_index(). "every=N": it is made again when the journal has grown by N bytes.
const char* index_setting(const char* what) {
    static const char* s = std::getenv("POCKETNT_INDEX");
    const char* at = s ? std::strstr(s, what) : nullptr;
    return at ? at + std::strlen(what) : nullptr;
}
bool with_index() {
    static const char* s = std::getenv("POCKETNT_INDEX");
    return !s || std::strcmp(s, "0") != 0;
}

// The first session of a phone makes the user's hives while it runs: then the processes that start find others than those
// before them, and the index that was made for the first is of no use to them.
void look_at_mounts() {
    std::string all = fs_root() + '\0' + (g_config.phone_boot ? "phone" : "");
    for (index::Mount& m : g_mounts) {
        m.mark = hive_mark(m.file);
        all += '\0' + narrow(m.key) + '\0' + m.file + '\0' + std::to_string(m.mark);
    }
    g_environment = index::sum(reinterpret_cast<const u8*>(all.data()), all.size());
}

// Maps the index if it is good for this session and this process, and takes its state for that of the journal's records
// that it covers. The first process of a session looks whether that is what they say; the others take its word.
void open_index(bool first) {
    SharedRegistry& sh = shared();
    if (!with_index()) return;
    const int fd = ::open(g_index_file.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    struct stat sb{};
    index::Header h{};
    const char* bad = nullptr;
    void* p = MAP_FAILED;
    if (fstat(fd, &sb) != 0 || pread(fd, &h, sizeof h, 0) != sizeof h || std::memcmp(h.magic, index::kMagic, sizeof h.magic) != 0 ||
        h.size != static_cast<u64>(sb.st_size))
        bad = "it is not whole";
    else if (h.environment != g_environment) bad = "it is of other hives", sh.index_wanted = true;
    else if (h.covers > sh.end) bad = "the journal is shorter";
    else if (p = mmap(nullptr, h.size, PROT_READ, MAP_PRIVATE, fd, 0); p == MAP_FAILED) bad = strerror(errno);
    ::close(fd);
    if (!bad && first) {
        constexpr u64 kSummed = offsetof(index::Header, sum) + sizeof h.sum;
        void* j = h.covers ? mmap(nullptr, h.covers, PROT_READ, MAP_PRIVATE, g_journal, 0) : nullptr;
        if (index::sum(static_cast<const u8*>(p) + kSummed, h.size - kSummed) != h.sum) bad = "it is damaged";
        else if (j == MAP_FAILED || index::sum(static_cast<const u8*>(j), h.covers) != h.journal_sum) bad = "the journal is another one";
        if (j && j != MAP_FAILED) munmap(j, h.covers);
        if (!bad) sh.old_index = h.sum, sh.covered = h.covers;
    } else if (!bad && h.session != sh.session && h.sum != sh.old_index) {
        bad = "it is of another session";
    }
    if (bad) {
        PN_INFO("[registry] the index is not used: %s", bad);
        if (p != MAP_FAILED) munmap(p, h.size);
        if (first) unlink(g_index_file.c_str());
        return;
    }
    g_index = static_cast<const u8*>(p);
    const bool of_session = h.session == sh.session;
    const index::Tree& t = of_session ? h.of_session : h.lasting;
    g_replaying = true;
    put_on(*g_root, t.root);
    for (u32 i = 0; i < t.hive_count; ++i) {
        const auto& hive = in_index<index::Hive>(t.hives)[i];
        const std::string file = index_bytes(hive.file);
        const std::u16string at = index_text(hive.at);
        auto known = g_loaded.find(file);
        if (known != g_loaded.end() && known->second.mark != hive.mark) {
            detach(known->second);
            g_loaded.erase(known);
            known = g_loaded.end();
        }
        if (known == g_loaded.end()) {
            known = g_loaded.emplace(file, LoadedHive{nullptr, hive.mark}).first;
            known->second.changes = hive.root;
        } else {
            put_on(*known->second.root, hive.root);
        }
        LoadedHive& l = known->second;
        if (at.empty()) detach(l);
        if (at.empty() || l.attached) continue;
        const auto parts = split(at);
        RegNode* parent;
        if (!nt_success(walk(parts, parts.size() - 1, false, parent)) || !(l.root = open_hive(file))) {
            g_loaded.erase(known);  // the file is gone, and what was changed in it, too
            continue;
        }
        put_on(*l.root, std::exchange(l.changes, 0));
        l.root->name = parts.back();
        insert_kid(*parent, l.root);
        l.attached = true;
    }
    g_replaying = false;
    g_seen = h.covers;
    g_session_begun = of_session;
}

// Makes the index of what the journal has now, for the processes that start from now on. It takes no lock: what is
// before the end of the journal does not change any more.
void make_index() {
    SharedRegistry& sh = shared();
    const u64 begin = win32k::now_ms();
    index::Input in{};
    in.size = sh.end;
    void* j = in.size ? mmap(nullptr, in.size, PROT_READ, MAP_PRIVATE, g_journal, 0) : MAP_FAILED;
    if (j == MAP_FAILED) return;
    in.journal = static_cast<const u8*>(j);
    in.session = sh.session;
    in.session_start = sh.session_start;
    look_at_mounts();
    in.environment = g_environment;
    in.mounts = g_mounts;
    in.host_file = [](const std::u16string& file) {
        ResolvedPath rp;
        return nt_success(resolve_nt_path(file, rp)) && rp.exists ? rp.host : std::string();
    };
    const index::Made made = index::make(in);
    munmap(j, in.size);
    const std::string temp = g_index_file + ".new";
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    size_t put = 0;
    for (ssize_t w; fd >= 0 && put < made.file.size() && (w = write(fd, &made.file[put], made.file.size() - put)) > 0;) put += static_cast<size_t>(w);
    if (fd >= 0) ::close(fd);
    // Not on the disk yet, and it need not be: the next session sees whether all of it is there.
    if (put == made.file.size() && rename(temp.c_str(), g_index_file.c_str()) == 0) {
        PN_INFO("[registry] index: %zu records are %zu keys, %zu bytes; %llu ms", made.records, made.keys, made.file.size(),
                static_cast<unsigned long long>(win32k::now_ms() - begin));
    } else {
        PN_INFO("[registry] the index cannot be written: %s", strerror(errno));
        unlink(temp.c_str());
    }
    sh.covered = in.size;  // also if it was not: not again and again on a full disk
}

// How far the journal may be ahead of the index: a sixteenth, some 5 ms for a process that starts.
bool index_is_old() {
    SharedRegistry& sh = shared();
    static const char* setting = index_setting("every=");
    static const u64 every = setting ? std::strtoull(setting, nullptr, 0) : 0;
    const u64 covered = sh.covered;
    return sh.end - covered > (every ? every : std::max<u64>(256 << 10, covered / 16));
}

// In one process of the session, see registry_init().
void keep_index() {
    block_signals();
    for (;; ::usleep(1000000))
        if (shared().index_wanted.exchange(false) || index_is_old()) make_index();
}

}  // namespace

NTSTATUS reg_load_hive(const std::u16string& path, const std::u16string& file, bool shared, std::shared_ptr<RegNode>& out) {
    RegistryWriter lk;
    if (NTSTATUS s = room_for(0); !nt_success(s)) return s;
    return load_hive(path, file, shared, 0, out);
}

NTSTATUS reg_unload_hive(const std::u16string& path) {
    RegistryWriter lk;
    std::shared_ptr<RegNode> n;
    if (NTSTATUS s = reg_open(path, false, n); !nt_success(s)) return s;
    for (auto& [file, h] : g_loaded) {
        if (h.root != n || !h.attached) continue;
        if (h.kept) return st::SUCCESS;
        journal(kUnloadHive, *n, u"", 0, nullptr, 0);
        detach(h);
        tell_moved(n);
        tell(*n->parent, reg::CHANGED_NAME);
        return st::SUCCESS;
    }
    return st::INVALID_PARAMETER;  // it is not the root of one
}

NTSTATUS reg_rename(RegNode& n, const std::u16string& name) {
    RegistryWriter lk;
    if (n.deleted) return reg::KEY_DELETED;
    if (!n.parent || is_hive_root(n)) return st::ACCESS_DENIED;
    if (reg_child(*n.parent, name)) return 0xC0000035;  // OBJECT_NAME_COLLISION
    if (NTSTATUS s = room_for(0); !nt_success(s)) return s;
    journal(kRenameKey, n, name, 0, nullptr, 0);
    auto self = shared_of(&n);
    auto call_it = [self](const std::u16string& what) {
        take_out(*self);
        self->name = what;
        insert_kid(*self->parent, self);
    };
    if (RegTransaction* t = transaction())
        t->on_rollback([=, before = n.name] {
            if (!self->deleted && self->name == name) call_it(before);
        });
    call_it(name);
    tell_moved();
    tell(*n.parent, reg::CHANGED_NAME);
    return st::SUCCESS;
}

const RegValue* reg_value(RegNode& n, const std::u16string& name) {
    reg_load(n);
    std::u16string up = upcase(name);
    for (auto& v : n.values)
        if (upcase(v.name) == up) return &v;
    return nullptr;
}

// Before a value is changed: it will be again as it is, unless somebody else changes it too. now: what it will be, or
// nothing if it is deleted.
static void restore_on_rollback(RegNode& n, const std::u16string& name, const RegValue* now) {
    RegTransaction* t = transaction();
    if (!t) return;
    const RegValue* v = reg_value(n, name);
    auto keep = [](const RegValue* x) { return x ? std::make_shared<RegValue>(*x) : nullptr; };
    t->on_rollback([node = shared_of(&n), name, before = keep(v), after = keep(now), link = n.link] {
        const RegValue* is = reg_value(*node, name);
        if (is ? !after || is->type != after->type || is->data != after->data : after != nullptr) return;
        if (is) node->values.erase(node->values.begin() + (is - node->values.data()));
        if (before) node->values.push_back(*before);
        node->link = link;
    });
}

NTSTATUS reg_set_value(RegNode& n, const std::u16string& name, u32 type, const u8* data, size_t size) {
    RegistryWriter lk;
    reg_load(n);
    if (n.deleted) return reg::KEY_DELETED;
    // What it is already changes nothing, and nobody hears of it. (With a transaction open, it may yet be taken back.)
    if (const RegValue* is = reg_value(n, name); is && !g_uncommitted && is->type == type && is->data.size() == size &&
                                                 std::equal(data, data + size, is->data.begin()))
        return st::SUCCESS;
    if (NTSTATUS s = room_for(size); !nt_success(s)) return s;
    if (transaction()) {
        const RegValue now{name, type, {data, data + size}};
        restore_on_rollback(n, name, &now);
    }
    RegValue* v = const_cast<RegValue*>(reg_value(n, name));
    if (!v) {
        n.values.push_back({name, 0, {}});
        v = &n.values.back();
    }
    v->type = type;
    v->data.assign(data, data + size);
    n.last_write = system_time_100ns();
    take_link(n, name, v);
    journal(kSetValue, n, name, type, data, size);
    tell(n, reg::CHANGED_VALUE);
    return st::SUCCESS;
}

NTSTATUS reg_delete_value(RegNode& n, const std::u16string& name) {
    RegistryWriter lk;
    reg_load(n);
    if (n.deleted) return reg::KEY_DELETED;
    std::u16string up = upcase(name);
    for (auto it = n.values.begin(); it != n.values.end(); ++it) {
        if (upcase(it->name) == up) {
            if (NTSTATUS s = room_for(0); !nt_success(s)) return s;
            journal(kDeleteValue, n, name, 0, nullptr, 0);
            restore_on_rollback(n, name, nullptr);
            n.values.erase(it);
            take_link(n, name, nullptr);
            n.last_write = system_time_100ns();
            tell(n, reg::CHANGED_VALUE);
            return st::SUCCESS;
        }
    }
    return 0xC0000034;
}

// Windows' own Wi-Fi service and ours beside it (docs/research/10-wifi.md, section 4). The image has the first switched off and does
// not know the second, whose file comes with the app. Where the file is, the drive gets what an image gets that is made with
// crates/w10m-image/profiles/wifi.toml; an image that knows the service has said all of this itself. Nothing of it is kept: what
// somebody changes in Windows, WlanSvc switched off for instance, comes after it, and without the file all is as it was.
static void wifi_services(RegNode& machine, RegNode& control_set) {
    RegNode& services = ensure(control_set, u"Services", false);
    RegNode* wlan = reg_child(services, u"WlanSvc");
    if (!wlan || reg_child(services, u"pntwifi") || access(path_on_c(u"\\Windows\\System32\\pntwifi.dll").c_str(), F_OK) != 0) return;
    RegNode* lists = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Microsoft", u"Windows NT", u"CurrentVersion", u"Svchost"}) lists = &ensure(*lists, k, false);
    auto set_list = [](RegNode& n, const std::u16string& name, std::initializer_list<std::u16string> all) {
        std::u16string z;
        for (const std::u16string& one : all) z += one + u'\0';
        z.push_back(0);
        reg_set_value(n, name, reg::REG_MULTI_SZ, reinterpret_cast<const u8*>(z.data()), z.size() * 2);
    };
    // Both into the group netsvcs, whose process runs in any case: Android counts processes.
    auto move = [&](const char16_t* list, const std::u16string& service, bool in) {
        const RegValue* v = reg_value(*lists, list);
        if (!v || v->type != reg::REG_MULTI_SZ) return;
        const std::u16string old(reinterpret_cast<const char16_t*>(v->data.data()), v->data.size() / 2);
        std::u16string now;
        for (size_t at = 0, end; at < old.size() && old[at]; at = end + 1) {
            end = std::min(old.find(u'\0', at), old.size());
            if (const std::u16string one = old.substr(at, end - at); upcase(one) != upcase(service)) now += one + u'\0';
        }
        if (in) now += service + u'\0';
        now.push_back(0);
        reg_set_value(*lists, list, reg::REG_MULTI_SZ, reinterpret_cast<const u8*>(now.data()), now.size() * 2);
    };
    const std::u16string host = u"%SystemRoot%\\system32\\svchost.exe -k netsvcs";
    move(u"LocalSystemNetworkRestricted", u"WlanSvc", false);
    move(u"netsvcs", u"WlanSvc", true);
    move(u"netsvcs", u"pntwifi", true);
    set_dword(*wlan, u"Start", 2);  // as Microsoft's package has it
    set_sz(*wlan, u"ImagePath", host, reg::REG_EXPAND_SZ);
    set_list(*wlan, u"DependOnService", {u"RpcSs"});  // without the driver nativewifip: the kernel answers in its place
    RegNode* page = &control_set;  // the Wi-Fi tile and page take their list from here
    for (const char16_t* k : {u"Control", u"NetworkUxManager", u"Windows.Networking.UX.Internal.WlanMediaManager"}) page = &ensure(*page, k, false);
    set_dword(*page, u"Active", 1);

    RegNode& ours = ensure(services, u"pntwifi", false);
    set_dword(ours, u"Type", 0x20);
    set_dword(ours, u"Start", 2);
    set_dword(ours, u"ErrorControl", 1);
    set_sz(ours, u"ImagePath", host, reg::REG_EXPAND_SZ);
    set_sz(ours, u"ObjectName", u"LocalSystem");
    set_list(ours, u"DependOnService", {u"WlanSvc"});
    set_list(ours, u"RequiredPrivileges", {u"SeChangeNotifyPrivilege", u"SeImpersonatePrivilege"});
    set_sz(ensure(ours, u"Parameters", false), u"ServiceDll", u"%SystemRoot%\\System32\\pntwifi.dll", reg::REG_EXPAND_SZ);
    // SERVICE_FAILURE_ACTIONS: when Android has ended their process, this one is started after 1 second, then 5, then every 30, and
    // WlanSvc with it, which it depends on. Without this Wi-Fi was still gone after four minutes (docs/research/10-wifi.md, 10).
    constexpr u32 kDay = 86400, kRestart = 1;
    const u32 again[] = {kDay, 0, 0, 3, 20, kRestart, 1000, kRestart, 5000, kRestart, 30000};
    reg_set_value(ours, u"FailureActions", reg::REG_BINARY, reinterpret_cast<const u8*>(again), sizeof again);
}

// The endpoint of the microphone. AudioEndpointBuilder makes endpoints for devices with a plugin (nt/sound.cpp), but only
// ones that play: it reads the direction for the name, and leaves the data flow at 0. So this one is there from the
// beginning, with what it writes for the loudspeaker, and nt/microphone.cpp announces it as one of an earlier session.
static void recording_endpoint(RegNode& machine) {
    RegNode* all = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Microsoft", u"Windows", u"CurrentVersion", u"MMDevices"}) all = &ensure(*all, k, false);
    // The service writes this at its first start, and before that removes the endpoints that it finds.
    set_sz(*all, u"DataVersion", u"10.0." + widen(std::to_string(g_config.build)));
    all = &ensure(ensure(*all, u"Audio", false), u"Capture", false);
    RegNode& endpoint = ensure(*all, microphone_plugin::kEndpoint, false);
    set_dword(endpoint, u"DeviceState", 1);  // active
    RegNode& p = ensure(endpoint, u"Properties", false);
    const std::u16string id = std::u16string(u"{0.0.1.00000000}.") + microphone_plugin::kEndpoint;
    set_sz(p, u"{a45c254e-df1c-4efd-8020-67d146a850e0},2", u"Microphone");
    set_sz(p, u"{a45c254e-df1c-4efd-8020-67d146a850e0},24", u"ROOT");
    set_sz(p, u"{b3f8fa53-0004-438e-9003-51a46e139bfc},2", u"{1}." + std::u16string(microphone_plugin::kDevice));
    set_sz(p, u"{b3f8fa53-0004-438e-9003-51a46e139bfc},6", u"Phone");
    set_sz(p, u"{259abffc-50a7-47ce-af08-68c9a7d73366},12", u"%windir%\\system32\\mmres.dll,-3014");
    set_sz(p, u"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},8", u"{DFF21BE1-F70F-11D0-B917-00A0C9223196}");  // KSNODETYPE_MICROPHONE
    set_sz(p, u"{9c119480-ddc2-4954-a150-5bd240d454ad},1", u"\\\\?\\SWD#MMDEVAPI#" + id + u"#{2eef81be-33fa-4800-9670-1cd474972c3f}");
    set_sz(p, u"{9c119480-ddc2-4954-a150-5bd240d454ad},2", u"SWD\\MMDEVAPI\\" + id);
    // The device with the plugin. The service removes an endpoint whose device it does not find.
    std::u16string device = microphone_plugin::kDevice;
    std::replace(device.begin(), device.end(), u'\\', u'#');
    set_sz(p, u"{12d83bd7-cf12-46be-8540-812710d3021c},3", u"\\\\?\\" + device + u"#{9f2f7b66-65ac-4fa6-8ae4-123c78b89313}");
    set_dword(p, u"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},0", 4);  // the form: Microphone
    set_dword(p, u"{b3f8fa53-0004-438e-9003-51a46e139bfc},0", 1);
    auto variant = [&](const char16_t* name, u32 type, std::initializer_list<u8> data) {  // as PROPVARIANTs are kept: type, 1, data
        std::vector<u8> v = {static_cast<u8>(type), 0, 0, 0, 1, 0, 0, 0};
        v.insert(v.end(), data);
        reg_set_value(p, name, reg::REG_BINARY, v.data(), static_cast<u32>(v.size()));
    };
    constexpr u32 kBool = 0xB, kBlob = 0x41, kClass = 0x48;
    variant(u"{12d83bd7-cf12-46be-8540-812710d3021c},1", kClass, {0x37, 0x4c, 0x1e, 0x8d, 0x92, 0x5a, 0x6b, 0x4f, 0xb3, 0x08, 0xe6, 0x4f, 0x21, 0x7c, 0x90, 0x5d});
    variant(u"{b3f8fa53-0004-438e-9003-51a46e139bfc},24", kBool, {0xff, 0xff, 0, 0});
    variant(u"{b3f8fa53-0004-438e-9003-51a46e139bfc},27", kBool, {0, 0, 0, 0});
    variant(u"{e4870e26-3cc5-4cd2-ba46-ca0a9a70ed04},1", kBlob, {0xa0, 0x86, 1, 0, 0, 0, 0, 0});  // a period of 10 ms
    // When it was last connected, a SYSTEMTIME: today. Without one it cannot become the default device.
    const time_t now = time(nullptr);
    tm day;
    gmtime_r(&now, &day);
    const u32 year = static_cast<u32>(day.tm_year) + 1900;
    variant(u"{b3f8fa53-0004-438e-9003-51a46e139bfc},15", kBlob,
            {static_cast<u8>(year), static_cast<u8>(year >> 8), static_cast<u8>(day.tm_mon + 1), 0, static_cast<u8>(day.tm_wday), 0,
             static_cast<u8>(day.tm_mday), 0, 0, 0, 0, 0, 0, 0, 0, 0});
    // WAVEFORMATEXTENSIBLE, 48000 Hz, stereo: what the plugin gives (16 bits), and what the engine makes of it (float). Of all,
    // and with the modes DEFAULT (2) and RAW (3), of which a recording endpoint has the second. If one is missing Audiosrv asks
    // the hardware's topology, which a plugin does not have, and refuses with "unsupported format".
    variant(u"{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0", kBlob, {0xfe, 0xff, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xee, 2, 0, 4, 0, 16, 0, 22, 0, 16, 0, 3, 0, 0, 0,
                                                                 1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71});
    for (const char16_t* name : {u"{e4870e26-3cc5-4cd2-ba46-ca0a9a70ed04},0", u"{3d6e1656-2e50-4c4c-8d85-d0acae3c6c68},2", u"{3d6e1656-2e50-4c4c-8d85-d0acae3c6c68},3",
                                 u"{624f56de-fd24-473e-814a-de40aacaed16},2", u"{624f56de-fd24-473e-814a-de40aacaed16},3"})
        variant(name, kBlob, {0xfe, 0xff, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xdc, 5, 0, 8, 0, 32, 0, 22, 0, 32, 0, 3, 0, 0, 0,
                              3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71});
}

// Media Foundation records with a buffer of 10 ms if a program wants no delay, as Camera does, and what does not fit in is lost.
// Encoding a picture of a video in software takes longer than that. This value of its own, in 100 ns, is the length instead; it
// is no delay, for the sound is still taken out as soon as it is there.
static void recording_buffer(RegNode& machine) {
    for (const bool wow32 : {false, true}) {
        RegNode* k = &ensure(machine, u"SOFTWARE", false);
        if (wow32) k = &ensure(*k, u"WowAA32Node", false);
        for (const char16_t* name : {u"Microsoft", u"Windows Media Foundation", u"Platform", u"SAC"}) k = &ensure(*k, name, false);
        set_dword(*k, u"PullModeBufferDuration", 10'000'000);
    }
}

// The hives, and what is different here from the phone that they are of. All without the journal.
static void mount_all() {
    const std::u16string user_sid = owner_sid();
    g_root = make_node(u"REGISTRY", false);
    RegNode& machine = ensure(*g_root, u"MACHINE", false);
    RegNode& user = ensure(*g_root, u"USER", false);
    ensure(*g_root, u"A", true);
    const std::string cfg = path_on_c(u"\\Windows\\System32\\config") + "/";

    auto system = mount_hive(machine, u"SYSTEM", cfg + "SYSTEM");
    mount_hive(machine, u"SOFTWARE", cfg + "SOFTWARE");
    mount_hive(machine, u"SAM", cfg + "SAM");
    mount_hive(machine, u"SECURITY", cfg + "SECURITY");
    if (access((cfg + "DRIVERS").c_str(), F_OK) == 0) mount_hive(machine, u"DRIVERS", cfg + "DRIVERS");
    // The boot configuration, which the boot loader leaves loaded. bcd.dll finds it by its name and the marks in it.
    ResolvedPath bcd;
    if (nt_success(resolve_nt_path(u"\\??\\C:\\EFIESP\\EFI\\Microsoft\\Boot\\BCD", bcd)) && bcd.exists) mount_hive(machine, u"BCD00000000", bcd.host);
    else ensure(machine, u"BCD00000000", true);
    build_hardware(machine);

    // CurrentControlSet links to the control set Select\Current names.
    u32 current = 1;
    if (RegNode* sel = reg_child(*system, u"Select"))
        if (const RegValue* v = reg_value(*sel, u"Current"); v && v->data.size() >= 4) std::memcpy(&current, v->data.data(), 4);
    char set[32];
    std::snprintf(set, sizeof(set), "ControlSet%03u", current);
    auto ccs = make_node(u"CurrentControlSet", true);
    ccs->link = u"\\REGISTRY\\MACHINE\\SYSTEM\\" + widen(set);
    reg_load(*system);
    insert_kid(*system, ccs);

    mount_hive(user, u".DEFAULT", cfg + "DEFAULT");
    auto s18 = make_node(u"S-1-5-18", true);
    s18->link = u"\\REGISTRY\\USER\\.DEFAULT";
    insert_kid(user, s18);
    // The user's, as if the profile service had loaded them. The phone starts without: there it does.
    const std::u16string home = dos_folder(owner().home);
    for (auto& [name, file] : {std::pair{user_sid, home + u"\\NTUSER.DAT"},
                               std::pair{user_sid + u"_Classes", home + u"\\AppData\\Local\\Microsoft\\Windows\\UsrClass.dat"}}) {
        ResolvedPath rp;
        resolve_nt_path(u"\\??\\" + file, rp);
        auto n = mount_hive(user, name, rp.host);
        n->mounted = true;
        g_loaded.emplace(rp.host, LoadedHive{n, hive_mark(rp.host), true, !g_config.phone_boot, true});
    }

    // The user's profile, as the profile service would have registered it. The known folders are
    // found through it.
    RegNode* pl = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Microsoft", u"Windows NT", u"CurrentVersion", u"ProfileList"}) pl = &ensure(*pl, k, false);
    RegNode& prof = ensure(*pl, user_sid, true);
    set_sz(prof, u"ProfileImagePath", dos_folder(owner().home), reg::REG_EXPAND_SZ);
    set_dword(prof, u"Flags", 0);
    set_dword(prof, u"State", 0);

    // The files come from an installation image, whose registry says setup is still running. It is
    // not: services.exe would wait for it.
    RegNode& setup = ensure(*system, u"Setup", false);
    for (const char16_t* v : {u"SystemSetupInProgress", u"OOBEInProgress", u"SetupPhase", u"SetupType", u"RestartSetup",
                              u"FactoryPreInstallInProgress", u"AuditInProgress"})
        set_dword(setup, v, 0);
    set_sz(setup, u"CmdLine", u"");
    RegNode* state = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Microsoft", u"Windows", u"CurrentVersion", u"Setup", u"State"}) state = &ensure(*state, k, false);
    set_sz(*state, u"ImageState", u"IMAGE_STATE_COMPLETE");

    // What Windows Installer finds on a computer with Windows installed. It removes the keys it leaves
    // empty, up to one it still has open, which Patches keeps it from; and it removes a program's folders
    // only when it could note in Folders that it had made them.
    RegNode* installer = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Microsoft", u"Windows", u"CurrentVersion", u"Installer"}) installer = &ensure(*installer, k, false);
    ensure(*installer, u"Folders", false);
    ensure(ensure(ensure(*installer, u"UserData", false), u"S-1-5-18", false), u"Patches", false);

    // Sound: the classes of our endpoint plugins (driver/speaker, driver/microphone), which Windows' audio service loads below its mixer.
    auto plugin = [&](const char16_t* id, const char16_t* file) {
        RegNode* cls = &machine;
        for (const char16_t* k : {u"SOFTWARE", u"Classes", u"CLSID", id, u"InprocServer32"}) cls = &ensure(*cls, k, false);
        set_sz(*cls, u"", u"%SystemRoot%\\System32\\" + std::u16string(file), reg::REG_EXPAND_SZ);
        set_sz(*cls, u"ThreadingModel", u"Both");
    };
    if (speaker_is_on_the_drive()) plugin(speaker::kClass, speaker::kFile);
    if (microphone_is_on_the_drive()) {
        plugin(microphone_plugin::kClass, microphone_plugin::kFile);
        if (speaker_is_on_the_drive() && apps_are_installed()) recording_endpoint(machine), recording_buffer(machine);
    }
    // Older kernels had a driver of their own for sound, and wrote this file for it. The image has none.
    const std::string ini = path_on_c(u"\\Windows\\system.ini");
    if (FILE* f = fopen(ini.c_str(), "re")) {
        char first[64] = {};
        const size_t n = fread(first, 1, sizeof first - 1, f);
        fclose(f);
        if (n && std::string_view(first).starts_with("[drivers]\r\nwave=pntaudio.dll\r\n")) unlink(ini.c_str());
    }

    camera_registry();

    // What the Notepad app of the Store would have registered: "Text Document" in the menu New, and the
    // name of the type.
    RegNode* classes = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Classes"}) classes = &ensure(*classes, k, false);
    RegNode& fresh = ensure(ensure(*classes, u".txt", false), u"ShellNew", false);
    set_sz(fresh, u"ItemName", u"@%SystemRoot%\\system32\\notepad.exe,-470", reg::REG_EXPAND_SZ);
    set_sz(fresh, u"NullFile", u"");
    RegNode& text = ensure(*classes, u"txtfilelegacy", false);
    set_sz(text, u"", u"Text Document");
    set_sz(text, u"FriendlyTypeName", u"@%SystemRoot%\\system32\\notepad.exe,-469", reg::REG_EXPAND_SZ);

    // Every file can go to Android's programs, from its menu. What no program here opens goes there right away.
    const bool chinese = g_config.lcid == 0x804;
    auto to_android = [&](RegNode& type, const char16_t* key, const char16_t* verb, const char16_t* title) -> RegNode& {
        RegNode& shell = ensure(type, u"shell", false);
        RegNode& v = ensure(shell, key, false);
        if (title) set_sz(v, u"MUIVerb", title);
        set_sz(ensure(v, u"command", false), u"",
               std::u16string(u"\"C:\\Windows\\System32\\pntshell.exe\" android ") + verb + u" \"%1\"");
        return shell;
    };
    RegNode& all = ensure(*classes, u"*", false);
    to_android(all, u"PocketNT.Open", u"open", chinese ? u"用 Android 应用打开" : u"Open in Android");
    to_android(all, u"PocketNT.Share", u"share", chinese ? u"用 Android 分享" : u"Share with Android");
    set_sz(to_android(ensure(*classes, u"Unknown", false), u"PocketNT.Open", u"open", nullptr), u"", u"PocketNT.Open");
    // Without Edge, Android's browser has the web's pages.
    if (access(path_on_c(u"\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe").c_str(), F_OK) != 0)
        for (const char16_t* scheme : {u"http", u"https"}) {
            set_sz(ensure(*classes, scheme, false), u"URL Protocol", u"");
            to_android(ensure(*classes, scheme, false), u"open", u"open", nullptr);
        }

    // The image's own name is the one of the machine it was made on.
    for (const char16_t* k : {u"ComputerName", u"ActiveComputerName"}) {
        RegNode& name = ensure(ensure(ensure(ensure(*system, widen(set), false), u"Control", false), u"ComputerName", false), k, false);
        set_sz(name, u"ComputerName", owner().computer);
    }

    // The user has no password, and nobody can log on from elsewhere.
    set_dword(ensure(ensure(ensure(*system, widen(set), false), u"Control", false), u"Lsa", false), u"LimitBlankPasswordUse", 0);

    // The Program Compatibility Assistant: its service does not run here, and starting an administrator's
    // program waits five seconds for it.
    RegNode* policy = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Policies", u"Microsoft", u"Windows", u"AppCompat"}) policy = &ensure(*policy, k, false);
    set_dword(*policy, u"DisablePCA", 1);

    // Edge puts its pages into app containers, whose making ends in the firewall's service, which does not
    // run here. What Chromium's sandbox does otherwise stays on.
    RegNode* edge = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Policies", u"Microsoft", u"Edge"}) edge = &ensure(*edge, k, false);
    set_dword(*edge, u"RendererAppContainerEnabled", 0);
    // The pages of its first start need services that are not there, and end the browser.
    set_dword(*edge, u"HideFirstRunExperience", 1);
    set_sz(ensure(ensure(*edge, u"WebView2", false), u"AdditionalBrowserArguments", false), u"*", u"--disable-features=RendererAppContainer");

    // The name server that answers with Android's resolver (nt/dns.cpp).
    RegNode* tcp = system.get();
    for (const std::u16string& k : {widen(set), std::u16string(u"Services"), std::u16string(u"Tcpip"), std::u16string(u"Parameters")})
        tcp = &ensure(*tcp, k, false);
    set_sz(*tcp, u"Hostname", u"PocketNT");
    set_sz(*tcp, u"NV Hostname", u"PocketNT");

    RegNode& services = ensure(ensure(*system, widen(set), false), u"Services", false);
    for (const char16_t* stack : {u"Tcpip", u"Tcpip6"}) {
        RegNode& nics = ensure(ensure(ensure(services, stack, false), u"Parameters", false), u"Interfaces", false);
        for (auto& i : interfaces(true)) {  // which of them Windows gets is not known yet
            RegNode& nic = ensure(nics, i.guid, true);
            if (i.type == 24 || stack[5]) continue;
            set_dword(nic, u"EnableDHCP", 0);
            set_sz(nic, u"NameServer", u"192.0.2.53");
        }
    }
    wifi_services(machine, ensure(*system, widen(set), false));
    // The image lets the audio services wait for somebody to start them, as without a device they are only more processes.
    // With one they start by themselves again: 2 is the value of Microsoft's packages. Anybody else's choice stays.
    if (speaker_is_on_the_drive() && apps_are_installed())
        for (const char16_t* name : {u"PhoneAudioSvc", u"AudioEndpointBuilder", u"Audiosrv"}) {
            RegNode& s = ensure(services, name, false);
            if (const RegValue* v = reg_value(s, u"Start"); v && v->data.size() == 4 && v->data[0] == 3) set_dword(s, u"Start", 2);
            // A process less: it goes into the host of its group, which runs anyway, as in Windows on computers with little
            // memory. Android ends processes of an app that has more than 32.
            if (const RegValue* v = reg_value(s, u"Type"); v && v->data.size() == 4 && v->data[0] == 0x10 && name == std::u16string_view(u"Audiosrv"))
                set_dword(s, u"Type", 0x20);
        }

    // Store app compatibility on existing and fresh drives:
    // 1. Bypass offline ClipSVC / Store licence checks for preinstalled ARM64 and ARM32 Store apps.
    for (bool wow32 : {false, true}) {
        RegNode* store = &ensure(machine, u"SOFTWARE", false);
        if (wow32) store = &ensure(*store, u"WowAA32Node", false);
        for (const char16_t* k : {u"Microsoft", u"Windows", u"CurrentVersion", u"Store"}) store = &ensure(*store, k, false);
        set_dword(*store, u"ApiBypass", 1);
    }
    // 2. Maps.exe needs MapsBroker to be demand-start (3); older images had it disabled (4).
    if (RegNode* maps = reg_child(services, u"MapsBroker")) {
        if (const RegValue* v = reg_value(*maps, u"Start"); v && v->data.size() == 4 && v->data[0] == 4)
            set_dword(*maps, u"Start", 3);
    }
    // 3. Tips (WhatsNew.Store.exe) queries DeviceTargetingInfo on startup.
    RegNode& dti = ensure(ensure(*system, u"Platform", false), u"DeviceTargetingInfo", false);
    if (!reg_value(dti, u"PhoneManufacturer")) {
        static constexpr std::pair<const char16_t*, const char16_t*> kDti[] = {
            {u"PhoneFriendlyName", u"Samsung Galaxy S8"},
            {u"PhoneManufacturer", u"Samsung"},
            {u"PhoneManufacturerDisplayName", u"Samsung"},
            {u"PhoneManufacturerModelName", u"SM-G950F"},
            {u"PhoneModelName", u"Galaxy S8 (ztOS)"},
            {u"PhoneHardwareVariant", u"dreamlte"},
            {u"PhoneHardwareRevision", u"1.0.0.0"},
            {u"PhoneFirmwareRevision", u"ztOS-Linux-7.3"},
            {u"PhoneSOCVersion", u"Exynos 8895"},
            {u"PhoneROMVersion", u"10.0.15254.603"},
            {u"PhoneMobileOperatorName", u"000-88"},
            {u"PhoneMobileOperatorDisplayName", u"Open Market"},
        };
        for (auto [k, v] : kDti) set_sz(dti, k, v);
    }
    // 4. Remove the Windows Phone sideloaded/unsigned app count limit (MaxUnsignedApp).
    RegNode* devreg = &machine;
    for (const char16_t* k : {u"SOFTWARE", u"Microsoft", u"DeviceReg", u"Install"}) devreg = &ensure(*devreg, k, false);
    set_dword(*devreg, u"MaxUnsignedApp", 0x7FFFFFFF);
}

// Whether two keys and all in them are the same. What differs is logged.
static size_t compare(RegNode& a, RegNode& b, size_t& keys) {
    reg_load(a);
    reg_load(b);
    ++keys;
    size_t bad = 0;
    auto differs = [&](const char* what, const std::u16string& which) {
        if (bad++ < 5) logf("[registry] THE INDEX IS WRONG: %s \\ %s: %s", narrow(reg_path(a)).c_str(), narrow(which).c_str(), what);
    };
    if (a.name != b.name) differs("the name", b.name);
    if (a.cls != b.cls) differs("the class", b.cls);
    if (a.link != b.link) differs("the link", b.link);
    if (a.is_volatile != b.is_volatile || a.mounted != b.mounted) differs("volatile or loaded", u"");
    if (reg_security(a) != reg_security(b)) differs("the descriptor", u"");
    for (size_t i = 0; i < std::max(a.values.size(), b.values.size()); ++i) {
        const RegValue *x = i < a.values.size() ? &a.values[i] : nullptr, *y = i < b.values.size() ? &b.values[i] : nullptr;
        if (!x || !y) differs(x ? "a value too much" : "a value is missing", (x ? x : y)->name);
        else if (x->name != y->name || x->type != y->type || x->data != y->data) differs("a value", y->name);
    }
    for (size_t i = 0, k = 0; i < a.kids.size() || k < b.kids.size();) {
        const std::u16string x = i < a.kids.size() ? upcase(a.kids[i]->name) : u"\uffff", y = k < b.kids.size() ? upcase(b.kids[k]->name) : u"\uffff";
        if (x < y) differs("a key too much", a.kids[i++]->name);
        else if (y < x) differs("a key is missing", b.kids[k++]->name);
        else bad += compare(*a.kids[i++], *b.kids[k++], keys);
    }
    return bad;
}

// POCKETNT_INDEX=check: every process does the whole journal again beside what it has from the index, and compares.
static void check_index() {
    auto change_places = [root = std::shared_ptr<RegNode>(), hives = std::vector<std::unique_ptr<Hive>>(), loaded = std::map<std::string, LoadedHive>(),
                          seen = u64{0}, begun = false]() mutable {
        std::swap(root, g_root);
        std::swap(hives, g_hives);
        std::swap(loaded, g_loaded);
        std::swap(seen, g_seen);
        std::swap(begun, g_session_begun);
    };
    const auto root = g_root;
    const auto loaded = g_loaded;
    const u64 covers = in_index<index::Header>(0)->covers;
    change_places();
    const int journal = std::exchange(g_journal, -1);
    mount_all();
    g_journal = journal;
    replay();
    size_t keys = 0, bad = compare(*root, *g_root, keys);
    // Those that are not loaded now have changes, too. (If the file is gone, nobody asks for them any more.)
    size_t hives = 0;
    for (auto& [file, h] : loaded) hives += h.root || access(file.c_str(), F_OK) == 0;
    for (auto& [file, h] : g_loaded) {
        auto other = loaded.find(file);
        if (other == loaded.end() || other->second.mark != h.mark || other->second.attached != h.attached) {
            logf("[registry] THE INDEX IS WRONG: the hive %s", file.c_str());
            ++bad;
        } else if (!h.attached) {
            RegNode none;
            std::shared_ptr<RegNode> mine = other->second.root;
            if (!mine) put_on(*(mine = open_hive(file)), other->second.changes);
            h.root->parent = mine->parent = &none;
            h.root->name = mine->name = u"HIVE";
            bad += compare(*mine, *h.root, keys);
        }
    }
    if (hives != g_loaded.size()) ++bad, logf("[registry] THE INDEX IS WRONG: %zu hives, not %zu", hives, g_loaded.size());
    logf("[registry] index check: %zu keys, %zu differences; %llu bytes from the index, %llu from the journal", keys, bad,
         static_cast<unsigned long long>(covers), static_cast<unsigned long long>(g_seen - covers));
    change_places();
}

// services.exe reads a service's triggers as TriggerInfo\\0, 1, 2 ... and stops at the first number that is not there. The image is
// made without most kinds of triggers (docs/research/01-image.md), and those that stay keep their numbers: a service that lost its
// first one has none left. This gives them the numbers from 0 on.
// SensorService is one of those. Nobody answered Windows.Devices.Sensors.dll then when it asked how the phone is held, and it went
// on with a handle that it had never set (docs/research/09-camera.md, section 12).
static void count_triggers(const std::u16string& service) {
    std::shared_ptr<RegNode> info;
    if (!nt_success(reg_open(u"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services\\" + service + u"\\TriggerInfo", false, info))) return;
    RegistryLock lock;
    reg_load(*info);
    std::map<u32, std::shared_ptr<RegNode>> by_number;
    for (const auto& k : info->kids) {
        if (k->deleted) continue;
        u32 n = 0;
        for (const char16_t d : k->name) {
            if (d < u'0' || d > u'9' || n > 9999) return;  // not what we know
            n = n * 10 + (d - u'0');
        }
        by_number[n] = k;
    }
    u32 next = 0;
    for (const auto& [n, k] : by_number) {
        if (n != next && !nt_success(reg_rename(*k, widen(std::to_string(next))))) {
            PN_INFO("[registry] trigger %u of %s cannot become number %u", n, narrow(service).c_str(), next);
            return;
        }
        ++next;
    }
}

void registry_init(const std::string& root) {
    std::lock_guard lk(registry_mutex());
    const u64 begin = system_time_100ns();
    mount_all();
    const u64 mounted = system_time_100ns();
    const std::string cfg = path_on_c(u"\\Windows\\System32\\config") + "/";
    const std::string jpath = cfg + "POCKETNT.JOURNAL";
    g_index_file = cfg + "POCKETNT.INDEX";
    for (auto& [file, h] : g_loaded) g_mounts.push_back({reg_path(*h.root), file, h.mark, h.kept});
    look_at_mounts();
    SharedRegistry& sh = shared();
    sh.lock.lock();
    const bool first = sh.session_start == ~0ull;
    if (first) compact_journal(jpath);
    g_journal = ::open(jpath.c_str(), O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (g_journal < 0) {
        PN_INFO("[registry] changes will not be kept: cannot open %s", jpath.c_str());
        sh.lock.unlock();
        return;
    }
    if (first) {
        sh.session_start = sh.end = static_cast<u64>(lseek(g_journal, 0, SEEK_END));
        sh.session = system_time_100ns() * 65537 ^ static_cast<u64>(getpid()) << 48;
    }
    open_index(first);
    replay();
    if (first) sh.session_start = sh.end = g_seen;  // without the half of a record that an earlier session may have left
    if (first && with_index() && index_is_old()) make_index();  // before the others come
    PN_TRACE("[registry] hives after %llu us, all after %llu us; the journal from %llu to %llu", static_cast<unsigned long long>(mounted - begin) / 10,
             static_cast<unsigned long long>(system_time_100ns() - begin) / 10, static_cast<unsigned long long>(g_index ? in_index<index::Header>(0)->covers : 0),
             static_cast<unsigned long long>(g_seen));
    if (g_index && index_setting("check")) check_index();
    // One process looks after the index. The first of a session does not live long, so whoever comes when that one has gone
    // takes over: wininit.exe on a phone, which lives as long as the session.
    if (const i32 keeper = sh.index_keeper; with_index() && (!keeper || kill(keeper, 0) != 0)) {
        PN_INFO("[registry] this process looks after the index");
        sh.index_keeper = getpid();
        std::thread(keep_index).detach();
    }
    sh.lock.unlock();
    if (first) camera_registry();  // what is as it has to be stays as it is
    if (first) count_triggers(u"SensorService");
    if (first) colors_tell();
    g_set_up = cfg + "POCKETNT.SETUP";
    if (first && g_seen && access(g_set_up.c_str(), F_OK) != 0)
        PN_INFO("[registry] this drive was started before, but its first start did not finish: a phone may lack its apps");
}

bool registry_flush() { return g_journal < 0 || fdatasync(g_journal) == 0; }

static void mark_drive(const std::string& file, const char* what) {
    if (access(file.c_str(), F_OK) == 0) return;
    if (g_journal >= 0) syncfs(g_journal);  // the apps' files and databases, too, before anybody counts on them
    const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) {
        PN_INFO("[registry] cannot make %s: %s", file.c_str(), strerror(errno));
        return;
    }
    ::close(fd);
    PN_INFO("[registry] %s", what);
}

void drive_is_set_up() {
    if (!g_set_up.empty()) mark_drive(g_set_up, "the first start of this drive has finished");
}

bool apps_are_installed() { return access(path_on_c(u"\\Windows\\System32\\config\\POCKETNT.APPS").c_str(), F_OK) == 0; }

// What our service has in its key.
static bool service_has(const char16_t* name) {
    RegistryLock lk;
    std::shared_ptr<RegNode> key;
    if (!nt_success(reg_open(u"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Services\\W10MApps", false, key))) return false;
    const RegValue* v = reg_value(*key, name);
    return v && v->type == reg::REG_DWORD && std::any_of(v->data.begin(), v->data.end(), [](u8 b) { return b != 0; });
}

void app_installer_ended(bool the_service) {
    if (g_set_up.empty() || access((g_set_up.substr(0, g_set_up.rfind('.')) + ".APPS").c_str(), F_OK) == 0) return;
    const bool checks = service_has(u"ChecksApps");
    if (the_service != checks) return;  // the one whose word does not count
    if (checks) {
        if (!service_has(u"AppsComplete")) {
            PN_INFO("[registry] W10MApps has ended, and has not said that all apps are there");
            return;
        }
    } else {
        const std::string packages = path_on_c(u"\\Data\\ProgramData\\Microsoft\\Windows\\AppRepository\\Packages");
        bool settings = false;
        if (DIR* d = opendir(packages.c_str())) {
            while (const dirent* e = readdir(d)) settings |= strncasecmp(e->d_name, "2a4e62d8-8809-4787-89f8-69d0f01654fb_", 37) == 0;
            closedir(d);
        }
        if (!settings) {
            PN_INFO("[registry] the installer of the apps has ended, but Settings is not in %s", packages.c_str());
            return;
        }
    }
    shared().index_wanted = true;  // most of what the journal will ever have is in it now
    mark_drive(g_set_up.substr(0, g_set_up.rfind('.')) + ".APPS", "the apps of the image have been installed");
}

bool security_database_exists() {
    RegNode* n = nullptr;  // the Administrator's account
    auto parts = split(u"\\REGISTRY\\MACHINE\\SECURITY\\SAM\\Domains\\Account\\Users\\000001F4");
    return nt_success(walk(parts, parts.size(), false, n));
}

}  // namespace pn
