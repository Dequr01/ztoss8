// The Windows Imaging format: a table of files by their SHA-1, and for each edition a tree of names that refer to
// them. In .esd files the contents are packed together in "solid" resources of large chunks.
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <mutex>
#include <thread>

#include "image.hpp"

namespace setup {

namespace {
constexpr u8 kMetadata = 2, kCompressed = 4, kSpanned = 8, kSolid = 0x10;
constexpr u64 kSolidMark = 0x100000000ull;  // the size a table entry has that is a solid resource itself
constexpr u32 kMaxChunk = 1u << 26;
}  // namespace

void fail(const char* format, ...) {
    char b[400];
    va_list a;
    va_start(a, format);
    std::vsnprintf(b, sizeof b, format, a);
    va_end(a);
    throw Error{b};
}

std::string utf8(const u8* p, size_t units) {
    std::string s;
    for (size_t i = 0; i < units; ++i) {
        u32 c = le16(p + 2 * i);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < units) {
            u32 d = le16(p + 2 * i + 2);
            if (d >= 0xDC00 && d < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00), ++i;
        }
        if (c < 0x80) s += static_cast<char>(c);
        else if (c < 0x800) s += {static_cast<char>(0xC0 | c >> 6), static_cast<char>(0x80 | (c & 63))};
        else if (c < 0x10000)
            s += {static_cast<char>(0xE0 | c >> 12), static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
        else
            s += {static_cast<char>(0xF0 | c >> 18), static_cast<char>(0x80 | (c >> 12 & 63)),
                  static_cast<char>(0x80 | (c >> 6 & 63)), static_cast<char>(0x80 | (c & 63))};
    }
    return s;
}

bool same_name(const std::string& a, const std::string& b) {
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return low(x) == low(y); });
}

const Node* Node::child(const std::string& n) const {
    for (auto& c : children)
        if (same_name(c->name, n)) return c.get();
    return nullptr;
}

Wim::Resource Wim::resource(const u8* p) {
    return {le64(p + 8), le64(p) & 0xFFFFFFFFFFFFFFull, le64(p + 16), p[7]};
}

bool Wim::unpack(Format f, const u8* in, size_t in_size, u8* out, size_t out_size) {
    if (in_size == out_size) return std::memcpy(out, in, in_size), true;  // was not worth packing
    switch (f) {
        case Xpress: return xpress(in, in_size, out, out_size);
        case Lzx: return lzx(in, in_size, out, out_size);
        case Lzms: return lzms(in, in_size, out, out_size);
        case None: break;
    }
    return false;
}

Wim::Wim(std::unique_ptr<Source> file) : file_(std::move(file)) {
    u8 h[208];
    if (file_->size() < sizeof h) fail("This is not a Windows image.");
    file_->read(0, h, sizeof h);
    if (std::memcmp(h, "MSWIM\0\0", 8) != 0) fail("This is not a Windows image.");
    const u32 flags = le32(h + 16);
    chunk_ = le32(h + 20);
    if (flags & 2) {
        format_ = flags & 0x80000 ? Lzms : flags & 0x40000 ? Lzx : flags & 0x20000 ? Xpress : None;
        if (format_ == None) fail("The image is packed in a way that is not known here.");
        if (!chunk_) chunk_ = 32768;
        if (chunk_ > kMaxChunk || (format_ != Lzms && chunk_ > 32768)) fail("The image has chunks of an unusual size.");
    }
    if (le16(h + 42) != 1) fail("The image is split into several files. One in a single file is needed.");
    read_xml(resource(h + 72));
    read_table(resource(h + 48));
    if (metadata_.size() != editions_.size()) fail("The image is damaged: it does not have what it lists.");
}

// Calls to(at, data, size) with the pieces, in order, until it returns false.
void Wim::read_resource(const Resource& r, const std::function<bool(u64, const u8*, size_t)>& to) const {
    if (r.at > file_->size() || r.packed > file_->size() - r.at) fail("The image is not complete.");
    if (!(r.flags & kCompressed)) {
        std::vector<u8> b(1 << 20);
        for (u64 at = 0; at < r.packed;) {
            const size_t n = static_cast<size_t>(std::min<u64>(b.size(), r.packed - at));
            file_->read(r.at + at, b.data(), n);
            if (!to(at, b.data(), n)) return;
            at += n;
        }
        return;
    }
    if (!r.size) return;
    const u64 count = (r.size + chunk_ - 1) / chunk_;
    const u32 width = r.size > 0xFFFFFFFFull ? 8 : 4;
    const u64 table = (count - 1) * width;
    if (table > r.packed) fail("The image is damaged.");
    std::vector<u8> t(table), in, out(static_cast<size_t>(std::min<u64>(chunk_, r.size)));
    file_->read(r.at, t.data(), t.size());
    auto start = [&](u64 i) -> u64 {
        if (!i) return 0;
        const u8* p = t.data() + (i - 1) * width;
        return width == 8 ? le64(p) : le32(p);
    };
    const u64 data = r.packed - table;
    // Several chunks at a time: they are small.
    for (u64 i = 0; i < count;) {
        u64 k = i + 1;
        while (k < count && start(k) - start(i) < (1 << 20)) ++k;
        const u64 from = start(i), end = k < count ? start(k) : data;
        if (from > end || end > data || end - from > u64(k - i) * chunk_) fail("The image is damaged.");
        in.resize(static_cast<size_t>(end - from));
        file_->read(r.at + table + from, in.data(), in.size());
        for (; i < k; ++i) {
            const u64 a = start(i), b = i + 1 < count ? start(i + 1) : data;
            const size_t n = static_cast<size_t>(std::min<u64>(chunk_, r.size - i * chunk_));
            if (a > b || a < from || b > end || !unpack(format_, in.data() + (a - from), static_cast<size_t>(b - a), out.data(), n))
                fail("The image is damaged.");
            if (!to(i * chunk_, out.data(), n)) return;
        }
    }
}

std::vector<u8> Wim::read_all(const Resource& r) const {
    if (r.size > (1u << 30)) fail("The image is damaged.");
    std::vector<u8> all(static_cast<size_t>(r.size));
    read_resource(r, [&](u64 at, const u8* p, size_t n) {
        if (at + n > all.size()) fail("The image is damaged.");
        std::memcpy(all.data() + at, p, n);
        return true;
    });
    return all;
}

void Wim::read_table(const Resource& r) {
    const std::vector<u8> t = read_all(r);
    // Solid entries in a row belong together, in any order: the resources, which count as one after another, and the
    // files in them.
    std::vector<Solid> run;
    std::vector<std::pair<Sha1, Blob>> files;
    u64 run_size = 0;
    auto end_run = [&] {
        for (auto& [hash, b] : files) {
            if (b.r.at > run_size || b.r.size > run_size - b.r.at) fail("The image is damaged.");
            blobs_[hash] = b;
        }
        if (!run.empty()) runs_.push_back(std::move(run));
        run.clear();
        files.clear();
        run_size = 0;
    };
    for (size_t i = 0; i + 50 <= t.size(); i += 50) {
        const u8* p = t.data() + i;
        Resource e = resource(p);
        if (e.flags & kSpanned) fail("The image is split into several files. One in a single file is needed.");
        if (!(e.flags & kSolid)) {
            end_run();
            if (e.flags & kMetadata) {
                metadata_.push_back(e);
                continue;
            }
            Blob b;
            b.r = e;
            Sha1 h;
            std::memcpy(h.b, p + 30, 20);
            blobs_[h] = b;
            continue;
        }
        if (e.size == kSolidMark) {
            u8 h[16];
            if (e.packed < sizeof h) fail("The image is damaged.");
            file_->read(e.at, h, sizeof h);
            Solid s;
            s.at = run_size;
            s.size = le64(h);
            s.chunk = le32(h + 8);
            const u32 f = le32(h + 12);
            if (f > 3 || !s.chunk || s.chunk > kMaxChunk || s.size > (1ull << 40)) fail("The image is damaged.");
            s.format = static_cast<Format>(f);
            const u64 count = (s.size + s.chunk - 1) / s.chunk;
            if (count * 4 + 16 > e.packed) fail("The image is damaged.");
            std::vector<u8> c(static_cast<size_t>(count) * 4);
            file_->read(e.at + 16, c.data(), c.size());
            u64 at = e.at + 16 + c.size();
            for (u64 k = 0; k < count; ++k) {
                s.chunks.push_back(at);
                if (le32(c.data() + 4 * k) > s.chunk) fail("The image is damaged.");
                at += le32(c.data() + 4 * k);
            }
            s.chunks.push_back(at);
            if (at > file_->size()) fail("The image is not complete.");
            run_size += s.size;
            run.push_back(std::move(s));
            continue;
        }
        Blob b;
        b.r = {e.at, e.packed, e.packed, e.flags};
        b.run = static_cast<int>(runs_.size());
        Sha1 h;
        std::memcpy(h.b, p + 30, 20);
        files.emplace_back(h, b);
    }
    end_run();
}

// ---- what the image says about itself -------------------------------------------------------

static std::string inside(const std::string& xml, const std::string& tag) {
    const size_t a = xml.find("<" + tag + ">");
    if (a == std::string::npos) return {};
    const size_t from = a + tag.size() + 2, b = xml.find("</" + tag + ">", from);
    return b == std::string::npos ? "" : xml.substr(from, b - from);
}

void Wim::read_xml(const Resource& r) {
    const std::vector<u8> d = read_all(r);
    const std::string xml = utf8(d.data(), d.size() / 2);
    for (size_t at = 0; (at = xml.find("<IMAGE INDEX=\"", at)) != std::string::npos;) {
        const size_t end = xml.find("</IMAGE>", at);
        if (end == std::string::npos) break;
        const std::string one = xml.substr(at, end - at);
        Edition e;
        e.index = std::atoi(one.c_str() + 14);
        const std::string windows = inside(one, "WINDOWS");
        e.id = inside(windows, "EDITIONID");
        e.kind = inside(windows, "INSTALLATIONTYPE");
        e.language = inside(windows, "DEFAULT");
        if (const std::string a = inside(windows, "ARCH"); !a.empty()) e.architecture = std::atoi(a.c_str());
        e.build = std::atoi(inside(windows, "BUILD").c_str());
        e.name = inside(one, "DISPLAYNAME");
        if (e.name.empty()) e.name = inside(one, "NAME");
        editions_.push_back(e);
        at = end;
    }
}

// ---- names ----------------------------------------------------------------------------------

std::unique_ptr<Node> Wim::read_node(const std::vector<u8>& d, u64& at, u64& below, bool& end) const {
    end = false;
    if (at + 8 > d.size()) fail("The image is damaged: a directory is cut off.");
    const u8* p = d.data() + at;
    const u64 length = le64(p);
    if (length < 8) return end = true, nullptr;
    if (length < 102 || length > d.size() - at) fail("The image is damaged: a name is cut off.");
    auto n = std::make_unique<Node>();
    n->attributes = le32(p + 8);
    below = le64(p + 16);
    n->written = le64(p + 56);
    std::memcpy(n->hash.b, p + 64, 20);
    const int streams = le16(p + 96), name = le16(p + 100);
    if (102u + name > length) fail("The image is damaged: a name is cut off.");
    n->name = utf8(p + 102, static_cast<size_t>(name) / 2);
    if (n->name.find('/') != std::string::npos || n->name == "." || n->name == ".." ||
        n->name.find('\0') != std::string::npos)
        fail("The image has a file of an impossible name.");
    at += (length + 7) & ~7ull;
    // The other streams of the file. The contents may be the one without a name there.
    for (int i = 0; i < streams; ++i) {
        if (at + 38 > d.size()) fail("The image is damaged: a stream is cut off.");
        const u8* s = d.data() + at;
        const u64 len = le64(s);
        if (len < 38 || len > d.size() - at) fail("The image is damaged: a stream is cut off.");
        if (!le16(s + 36)) std::memcpy(n->hash.b, s + 16, 20);
        at += (len + 7) & ~7ull;
    }
    return n;
}

void Wim::read_children(const std::vector<u8>& d, u64 at, Node& of, int depth) const {
    if (depth > 100) fail("The image is damaged: its directories do not end.");
    std::vector<u64> below;
    for (;;) {
        u64 b = 0;
        bool end;
        auto n = read_node(d, at, b, end);
        if (end) break;
        of.children.push_back(std::move(n));
        below.push_back(b);
    }
    for (size_t i = 0; i < below.size(); ++i) {
        Node& n = *of.children[i];
        // Junctions lead to other directories; what they are is in their contents.
        if (n.directory() && !(n.attributes & 0x400) && below[i]) read_children(d, below[i], n, depth + 1);
    }
}

std::unique_ptr<Node> Wim::tree(int index) const {
    if (index < 1 || index > static_cast<int>(metadata_.size())) fail("The image has no edition %d.", index);
    const std::vector<u8> d = read_all(metadata_[static_cast<size_t>(index) - 1]);
    if (d.size() < 8) fail("The image is damaged.");
    u64 at = (u64(std::max<u32>(le32(d.data()), 8)) + 7) & ~7ull, below = 0;  // after the security descriptors
    bool end;
    auto root = read_node(d, at, below, end);
    if (end) fail("The image is empty.");
    if (below) read_children(d, below, *root, 0);
    return root;
}

// ---- contents -------------------------------------------------------------------------------

u64 Wim::size_of(const Sha1& hash) const {
    static const Sha1 none{};
    if (hash == none) return 0;
    auto it = blobs_.find(hash);
    if (it == blobs_.end()) fail("The image is damaged: the contents of a file are missing.");
    return it->second.r.size;
}

void Wim::extract(std::vector<Wanted> wanted, int threads, const std::function<bool(u64)>& progress) const {
    static const Sha1 none{};
    struct Piece {
        u64 at;  // in the chunk's unpacked bytes
        u64 file_at;
        size_t n;
        const Wanted* w;
    };
    struct Job {
        const Solid* solid = nullptr;
        size_t chunk = 0;
        std::vector<Piece> pieces;
        const Wanted* alone = nullptr;  // a resource of its own
        const Resource* r = nullptr;
    };
    std::vector<Job> jobs;
    std::unordered_map<u64, size_t> chunk_job;  // run, solid resource and chunk
    for (const Wanted& w : wanted) {
        if (w.hash == none) continue;
        auto it = blobs_.find(w.hash);
        if (it == blobs_.end()) fail("The image is damaged: the contents of a file are missing.");
        const Blob& b = it->second;
        if (!b.r.size) continue;
        if (b.run < 0) {
            Job j;
            j.alone = &w;
            j.r = &b.r;
            jobs.push_back(std::move(j));
            continue;
        }
        const auto& run = runs_[static_cast<size_t>(b.run)];
        const u64 from = b.r.at, to = from + b.r.size;
        for (size_t s = 0; s < run.size(); ++s) {
            const Solid& solid = run[s];
            if (to <= solid.at || from >= solid.at + solid.size) continue;
            const u64 a = std::max(from, solid.at) - solid.at, z = std::min(to, solid.at + solid.size) - solid.at;
            for (u64 c = a / solid.chunk; c * solid.chunk < z; ++c) {
                const u64 key = u64(b.run) << 48 | u64(s) << 32 | c;
                auto [at, fresh] = chunk_job.try_emplace(key, jobs.size());
                if (fresh) {
                    Job j;
                    j.solid = &solid;
                    j.chunk = static_cast<size_t>(c);
                    jobs.push_back(std::move(j));
                }
                const u64 x = std::max(a, c * solid.chunk), y = std::min(z, (c + 1) * solid.chunk);
                jobs[at->second].pieces.push_back({x - c * solid.chunk, solid.at + x - from, static_cast<size_t>(y - x), &w});
            }
        }
    }
    // In the order of the file, which its storage likes best.
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) {
        auto at = [](const Job& j) { return j.alone ? j.r->at : j.solid->chunks[j.chunk]; };
        return at(a) < at(b);
    });

    std::atomic<size_t> next{0};
    std::atomic<bool> stop{false};
    std::mutex mu;
    std::string error;
    auto done = [&](u64 n) {
        std::lock_guard lk(mu);
        if (!progress(n) && !stop.exchange(true)) error = "";
    };
    auto work = [&] {
        std::vector<u8> in;
        std::unique_ptr<u8[]> out;
        size_t room = 0;
        try {
            for (size_t i; !stop && (i = next++) < jobs.size();) {
                const Job& j = jobs[i];
                if (j.alone) {
                    read_resource(*j.r, [&](u64 at, const u8* p, size_t n) {
                        j.alone->write(at, p, n);
                        done(n);
                        return !stop;
                    });
                    continue;
                }
                const Solid& s = *j.solid;
                const u64 from = s.chunks[j.chunk];
                const size_t n = static_cast<size_t>(std::min<u64>(s.chunk, s.size - j.chunk * u64(s.chunk)));
                in.resize(static_cast<size_t>(s.chunks[j.chunk + 1] - from));
                if (room < n) out.reset(new u8[room = n]);
                file_->read(from, in.data(), in.size());
                if (!unpack(s.format, in.data(), in.size(), out.get(), n)) fail("The image is damaged.");
                for (const Piece& p : j.pieces) {
                    p.w->write(p.file_at, out.get() + p.at, p.n);
                    done(p.n);
                    if (stop) break;
                }
            }
        } catch (const Error& e) {
            std::lock_guard lk(mu);
            if (!stop.exchange(true)) error = e.text;
        } catch (const std::bad_alloc&) {
            std::lock_guard lk(mu);
            if (!stop.exchange(true)) error = "There is not enough memory.";
        }
    };
    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
    if (stop) throw Error{error};
}

}  // namespace setup
