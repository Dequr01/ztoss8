// Tokens, security descriptors and access checks.
#include "security.hpp"
#include "token.hpp"
#include "protection.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#include "../boot.hpp"
#include "../debug.hpp"
#include "../log.hpp"
#include "../owner.hpp"
#include "../syscall.hpp"
#include "../ke.hpp"
#include "../vm.hpp"
#include "../win32k/session.hpp"

namespace pn {

namespace {

constexpr u32 kFirstPrivilege = 2, kLastPrivilege = 36;  // SeCreateTokenPrivilege .. SeDelegateSession...
constexpr u64 kAllPrivileges = (2ull << kLastPrivilege) - (1ull << kFirstPrivilege);
// Enabled from the start: SeChangeNotify, SeImpersonate, SeCreateGlobal.
constexpr u64 kDefaultEnabled = 1ull << 23 | 1ull << 29 | 1ull << 30;

constexpr u32 kIdentityShift = 48;  // in token_state()

std::atomic<u64> g_luid{0x10000};
u64 next_luid() { return (static_cast<u64>(getpid()) << 24) + g_luid++; }

std::mutex g_mu;
std::shared_ptr<Token> g_token;

u64 users_logon();

u64 logon_id(Account a) {
    switch (a) {
        case Account::System: return 0x3E7;
        case Account::LocalService: return 0x3E5;
        case Account::NetworkService: return 0x3E4;
        default: return users_logon();
    }
}

std::shared_ptr<Token> token_of(Call& c, u64 h, NTSTATUS& s) {
    s = st::SUCCESS;
    switch (static_cast<int64_t>(h)) {
        case -4: return process_token();  // NtCurrentProcessToken
        case -5:                          // NtCurrentThreadToken
            if (!c.th || !c.th->token) s = st::NO_TOKEN;
            return c.th ? std::static_pointer_cast<Token>(c.th->token) : nullptr;
        case -6: return effective_token();  // NtCurrentThreadEffectiveToken
    }
    return ref_as<Token>(h, ObjType::Token, s);
}

// The user's logon session, once lsass has made one.
std::atomic<u64>& users_session() { return win32k::shared_state<std::atomic<u64>>(win32k::SLOT_USERS_SESSION); }
u64 users_logon() {
    u64 id = win32k::session_has(win32k::SLOT_USERS_SESSION) ? users_session().load() : 0;
    return id ? id : 0x2D3A1;
}

// An account as it is without lsass. Its groups, most of all Administrators; the logon session's own comes last.
// Appends an entry to an access list that allows `sid` something.
void allow(std::string& acl, u32 mask, const Sid& sid) {
    if (acl.empty()) acl.assign("\2\0\10\0\0\0\0\0", 8);  // ACL_REVISION, the size
    u8 b[80] = {};
    const u16 size = static_cast<u16>(8 + sid.write(reinterpret_cast<u64>(b + 8)));
    std::memcpy(b + 2, &size, 2);
    std::memcpy(b + 4, &mask, 4);
    acl.append(reinterpret_cast<char*>(b), size);
    u16 all = static_cast<u16>(acl.size()), count;
    std::memcpy(&count, &acl[4], 2);
    ++count;
    std::memcpy(&acl[2], &all, 2);
    std::memcpy(&acl[4], &count, 2);
}

std::shared_ptr<const Identity> usual_identity(Account a) {
    constexpr u32 on = kGroupMandatory | kGroupByDefault | kGroupEnabled;
    auto i = std::make_shared<Identity>();
    i->session = logon_id(a);
    i->user = account_sid(a);
    i->privileges = kAllPrivileges;
    std::memcpy(i->source, a == Account::User ? "User32  " : "Advapi  ", 8);
    Groups& g = i->groups;
    g = {{Sid(1, {0}), on}, {Sid(5, {11}), on}, {Sid(5, {32, 545}), on}};
    if (a == Account::User || a == Account::System) g.push_back({Sid(5, {32, 544}), on | kGroupOwner});
    if (a == Account::User) g.push_back({Sid(5, {4}), on});
    g.push_back({Sid(2, {0}), on});  // LOCAL
    i->set_integrity(a == Account::User ? 0x3000 : 0x4000);  // high, system
    g.push_back({Sid(5, {5, 0, static_cast<u32>(i->session)}), on | kGroupLogonId});
    if (a == Account::System) allow(i->default_dacl, 0x10000000, i->user), allow(i->default_dacl, 0xA0020000, Sid(5, {32, 544}));
    else allow(i->default_dacl, 0x10000000, i->user), allow(i->default_dacl, 0x10000000, Sid(5, {18}));
    return i;
}

// Gives a token another identity, which `change` makes of its present one.
template <typename F>
NTSTATUS change_identity(Token& t, F change) {
    Identity i = *identity_of(t);
    if (NTSTATUS s = change(i); !nt_success(s)) return s;
    u32 record = record_of(i);
    if (!record) return st::INSUFFICIENT_RESOURCES;
    t.identity = record;
    t.enabled &= i.privileges;
    return st::SUCCESS;
}

// Whether an app container of this identity counts as one of all the application packages.
bool is_any_package(const Identity& i) { return i.package && !i.attribute(u"WIN://NOALLAPPPKG"); }

}  // namespace

std::shared_ptr<Token> make_token(u64 state) {
    auto t = std::make_shared<Token>();
    t->account = static_cast<Account>(state & 0xF);
    t->impersonation = state >> 4 & 1;
    t->level = state >> 5 & 3;
    t->enabled = state >> 8 & (kAllPrivileges);
    t->identity = static_cast<u32>(state >> kIdentityShift);
    t->id = next_luid();
    return t;
}

u64 token_state(Object* o) {
    auto* t = static_cast<Token*>(o);
    return static_cast<u64>(t->account) | u64(t->impersonation) << 4 | u64(t->level & 3) << 5 | t->enabled << 8 |
           u64(t->identity) << kIdentityShift;
}

u64 system_token_state() { return 1 | 2 << 5 | 0x1FFFFFFFFCull << 8; }
u64 user_token_state() { return kDefaultEnabled << 8 | 2 << 5; }

std::shared_ptr<Token> process_token() {
    std::lock_guard lk(g_mu);
    if (!g_token) g_token = make_token(user_token_state());
    if (!g_token->process) g_token->process = process_ref();
    return g_token;
}

void set_process_token(u64 state) {
    std::lock_guard lk(g_mu);
    g_token = make_token(state & ~0x10ull);
}

std::shared_ptr<Token> effective_token() {
    if (t_self && t_self->token) return std::static_pointer_cast<Token>(t_self->token);
    return process_token();
}

// The level is that of the client's SECURITY_QUALITY_OF_SERVICE, but no more than the thread itself may.
u64 sender_now(u8 level) {
    auto t = effective_token();
    return with_level(token_state(t.get()), t->impersonation ? std::min(level, t->level) : level);
}

bool only_identifies() {
    auto t = t_self ? static_cast<const Token*>(t_self->token.get()) : nullptr;
    return t && t->level < 2;
}

std::shared_ptr<const Identity> identity_of(const Token& t) {
    auto i = identity(t.identity);
    return i ? i : usual_identity(t.account);
}

std::vector<std::shared_ptr<const Identity>> apps_asking() {
    std::vector<std::shared_ptr<const Identity>> all;
    for (const auto& t : {process_token(), effective_token()})
        if (auto who = t ? identity_of(*t) : nullptr; who && who->package && (all.empty() || all[0]->package != who->package)) all.push_back(std::move(who));
    return all;
}

Sid account_sid(Account a) {
    const Owner& o = owner();
    switch (a) {
        case Account::System: return {5, {18}};
        case Account::LocalService: return {5, {19}};
        case Account::NetworkService: return {5, {20}};
        default: return {5, {21, o.machine[0], o.machine[1], o.machine[2], o.rid}};
    }
}

// ---- opening ------------------------------------------------------------------------------

static NTSTATUS open_process_token(u64 h, u32 access, u64 out) {
    std::shared_ptr<Token> t;
    if (NTSTATUS s = handle_rights(h, PROCESS_QUERY_LIMITED_INFORMATION); !nt_success(s)) return s;
    if (auto p = remote_process(h)) {
        t = make_token(p->cell ? p->cell->token : token_state(process_token().get()));
        t->process = p;
        if (NTSTATUS s = may_open(*t, access); !nt_success(s)) return s;
    } else {
        t = process_token();
    }
    *gp<u64>(out) = handles().insert(t, access);
    return st::SUCCESS;
}

NTSYS(NtOpenProcessToken) { return open_process_token(c.arg(0), c.arg32(1), c.arg(2)); }
NTSYS(NtOpenProcessTokenEx) { return open_process_token(c.arg(0), c.arg32(1), c.arg(3)); }

// Whether a process may act as a client (ntoskrnl 140427558): with the privilege for it, or as its own user, who is not more
// trusted than itself. Which logon a token comes from is not known here, and nobody has two tokens as with UAC.
static bool may_act_as(const Token& server, const Token& client) {
    constexpr u64 kImpersonate = 1ull << 29;  // SeImpersonatePrivilege
    if (server.enabled & kImpersonate) return true;
    const auto s = identity_of(server), c = identity_of(client);
    if (c->session == 0x3E6 /*anonymous*/) return true;
    if (!(s->user == c->user) || s->integrity() < c->integrity()) return false;
    if (s->package && !(s->package == c->package)) return false;
    return s->restricted.empty() || !c->restricted.empty();
}

// NT tells user mode through the TEB whether the thread impersonates; programs read that instead of asking.
// IsImpersonating turns from 1 to 2 in user mode when the user's locale has been read, so each change sets it anew.
void set_thread_token(Thread& th, std::shared_ptr<Object> t) {
    if (auto client = static_cast<Token*>(t.get()); client && client->level >= 2 && !th.remote && !may_act_as(*process_token(), *client)) {
        auto copy = make_token(token_state(client));
        copy->level = 1;  // SecurityIdentification
        PN_TRACE("[token] %s may not act as %s, only ask about it", identity_of(*process_token())->user.text().c_str(), identity_of(*client)->user.text().c_str());
        t = copy;
    }
    th.token = std::move(t);
    // A thread of another process is not changed here (NtSetInformationThread refuses it), and one that has ended has no TEB.
    if (th.remote || !AddressSpace::get().writable(th.teb, 0x1800)) return;
    *gp<u32>(th.teb + 0x179C) = th.token ? 1 : 0;  // IsImpersonating
    *gp<u32>(th.teb + 0x17E8) = 0;                 // MuiImpersonation
}

static std::shared_ptr<Thread> thread_of(Call& c, u64 handle) {
    if (handle == kCurrentThread) return find_thread(c.th->tid);
    auto o = handles().get(handle);
    return o && o->type == ObjType::Thread ? std::static_pointer_cast<Thread>(o) : nullptr;
}

static NTSTATUS open_thread_token(Call& c, u64 out) {
    auto th = thread_of(c, c.arg(0));
    if (!th) return st::INVALID_HANDLE;
    if (!th->token) return st::NO_TOKEN;
    *gp<u64>(out) = handles().insert(th->token, c.arg32(1));
    return st::SUCCESS;
}

NTSYS(NtOpenThreadToken) { return open_thread_token(c, c.arg(3)); }
NTSYS(NtOpenThreadTokenEx) { return open_thread_token(c, c.arg(4)); }

// NtImpersonateAnonymousToken(thread): it acts as nobody in particular. The token has no groups, not even Everyone.
// rpcrt4 keeps one in every process.
NTSYS(NtImpersonateAnonymousToken) {
    auto th = thread_of(c, c.arg(0));
    if (!th) return st::INVALID_HANDLE;
    if (th->remote) return st::NOT_SUPPORTED;
    if (!identity_of(*process_token())->restricted.empty()) return st::ACCESS_DENIED;  // it might get more than it has
    Identity nobody;
    nobody.session = 0x3E6;  // ANONYMOUS_LOGON_LUID
    nobody.user = {5, {7}};
    nobody.set_integrity(0);
    std::memcpy(nobody.source, "SYSTEM  ", 8);
    auto t = make_token(1 << 4 | 2 << 5);  // for impersonation, at that level
    if (!(t->identity = record_of(nobody))) return st::INSUFFICIENT_RESOURCES;
    set_thread_token(*th, t);
    return st::SUCCESS;
}

// NtImpersonateThread(thread, whom it shall act as, SECURITY_QUALITY_OF_SERVICE {size, level, ...})
NTSYS(NtImpersonateThread) {
    auto th = thread_of(c, c.arg(0)), whom = thread_of(c, c.arg(1));
    if (!th || !whom) return st::INVALID_HANDLE;
    if (NTSTATUS s = handle_rights(c.arg(1), THREAD_DIRECT_IMPERSONATION); !nt_success(s)) return s;
    if (!c.arg(2)) return st::INVALID_PARAMETER;
    const u32 level = *gp<u32>(c.arg(2) + 4);
    if (level > 3) return st::BAD_IMPERSONATION_LEVEL;
    if (th->remote || (whom->remote && !whom->remote->cell)) return st::NOT_SUPPORTED;
    // Whether a thread of another process acts as somebody else is not known here: it is its process then.
    auto t = make_token(whom->remote ? whom->remote->cell->token : token_state(whom->token ? whom->token.get() : process_token().get()));
    if (t->impersonation && t->level < level) return st::BAD_IMPERSONATION_LEVEL;
    t->impersonation = true;
    t->level = static_cast<u8>(level);
    set_thread_token(*th, t);
    return st::SUCCESS;
}

// ---- questions ----------------------------------------------------------------------------

static u32 privilege_attributes(const Token& t, u32 luid) {
    return (t.enabled >> luid & 1 ? 2u : 0u) | (kDefaultEnabled >> luid & 1 ? 1u : 0u);
}

// Adds LUID_AND_ATTRIBUTES for each privilege that the token has.
static u32 add_privileges(Answer& a, const Token& t, const Identity& who) {
    u32 n = 0;
    for (u32 luid = kFirstPrivilege; luid <= kLastPrivilege; ++luid) {
        if (!(who.privileges >> luid & 1)) continue;
        u64 at = a.add(12, 4);
        a.put<u32>(at, luid);
        a.put<u32>(at + 8, privilege_attributes(t, luid));
        ++n;
    }
    return n;
}

// SID_AND_ATTRIBUTES_HASH {count, list*, u64[32]}: which SIDs may be equal to another one, by the low and by the
// high half of the lowest byte of its last part.
static u64 add_hashed(Answer& a, const Groups& g) {
    u64 head = a.add(0x110);
    if (g.empty()) return head;
    u64 list = a.add(16 * g.size()), bits[32] = {};
    for (size_t i = 0; i < std::min<size_t>(g.size(), 64); ++i) {
        u8 last = static_cast<u8>(g[i].sid.parts[g[i].sid.count ? g[i].sid.count - 1 : 0]);
        bits[last & 15] |= 1ull << i;
        bits[16 + (last >> 4)] |= 1ull << i;
    }
    a.put<u32>(head, static_cast<u32>(g.size()));
    a.put<u64>(head + 8, list);
    a.raw(head + 0x10, bits, sizeof bits);
    a.groups(list, g);
    return head;
}

NTSYS(NtQueryInformationToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u32 cls = c.arg32(1), len = c.arg32(3);
    u64 buf = c.arg(2);
    u32* ret = out_ptr<u32>(c.arg(4));
    auto who = identity_of(*t);
    Answer a(buf);
    auto done = [&] { return a.finish(len, ret, st::BUFFER_TOO_SMALL); };
    auto put32 = [&](u32 v) {
        a.put(a.add(4), v);
        return done();
    };
    auto groups = [&](const Groups& g) {  // TOKEN_GROUPS
        u64 at = a.add(8 + 16 * g.size());
        a.put<u32>(at, static_cast<u32>(g.size()));
        a.groups(at + 8, g);
        return done();
    };
    auto sid = [&](const Sid& x) {  // a pointer to one
        u64 at = a.add(8);
        if (x) a.put<u64>(at, a.add(x));
        return done();
    };
    switch (cls) {
        case 1: {  // TokenUser
            u64 at = a.add(16);
            a.put<u64>(at, a.add(who->user));
            return done();
        }
        case 2: return groups(who->groups);
        case 3: {  // TokenPrivileges
            u64 at = a.add(4);
            a.put(at, add_privileges(a, *t, *who));
            return done();
        }
        case 4: return sid(who->owner ? who->owner : who->user);
        case 5: return sid(who->primary_group ? who->primary_group : who->user);
        case 6: {  // TokenDefaultDacl
            u64 at = a.add(8);
            if (!who->default_dacl.empty()) {
                u64 acl = a.add(who->default_dacl.size());
                a.raw(acl, who->default_dacl.data(), who->default_dacl.size());
                a.put(at, acl);
                return done();
            }
            // One entry, Everyone, everything.
            u64 acl = a.add(16);
            a.put(at, acl);
            a.put<u8>(acl, 2);
            a.put<u16>(acl + 2, 28);
            a.put<u16>(acl + 4, 1);
            a.put<u16>(acl + 10, 20);
            a.put<u32>(acl + 12, 0x10000000);
            a.add(Sid(1, {0}));
            return done();
        }
        case 7: {  // TokenSource
            u64 at = a.add(16);
            a.raw(at, who->source, 8);
            a.put<u64>(at + 8, 0x3E7);
            return done();
        }
        case 8: return put32(t->impersonation ? 2 : 1);  // TokenType
        case 9:                                          // TokenImpersonationLevel
            if (!t->impersonation) return st::INVALID_INFO_CLASS;
            return put32(t->level);
        case 10: {  // TokenStatistics
            u64 at = a.add(0x38);
            a.put<u64>(at, t->id);
            // If the user could not be logged on, lsass knows of no session of theirs: for it and the other
            // services the user's credentials are then those of the system's session.
            static const bool service = fcntl(win32k::kLivenessFd, F_GETFD) < 0;
            bool none = service && !t->identity && t->account == Account::User && !users_session();
            a.put<u64>(at + 8, none ? 0x3E7 : who->session);
            a.put<u64>(at + 0x10, 0x7FFFFFFFFFFFFFFFull);  // ExpirationTime
            a.put<u32>(at + 0x18, t->impersonation ? 2 : 1);
            a.put<u32>(at + 0x1C, t->impersonation ? t->level : 0);
            a.put<u32>(at + 0x28, static_cast<u32>(who->groups.size()));
            a.put<u32>(at + 0x2C, static_cast<u32>(__builtin_popcountll(who->privileges)));
            a.put<u64>(at + 0x30, t->id);  // ModifiedId
            return done();
        }
        case 11: return groups(who->restricted);
        case 12: return put32(owner().session);  // TokenSessionId
        case 13: {  // TokenGroupsAndPrivileges
            u64 at = a.add(0x38);
            auto part = [&](u64 head, const Groups& g) {  // {count, bytes, list*}
                if (g.empty()) return;
                u64 list = a.add(16 * g.size());
                a.groups(list, g);
                a.put<u32>(head, static_cast<u32>(g.size()));
                a.put<u32>(head + 4, static_cast<u32>(buf + a.size() - list));
                a.put<u64>(head + 8, list);
            };
            part(at, who->groups);
            part(at + 0x10, who->restricted);
            u64 list = a.add(0, 4);
            u32 n = add_privileges(a, *t, *who);
            a.put<u32>(at + 0x20, n);
            a.put<u32>(at + 0x24, 12 * n);
            a.put<u64>(at + 0x28, list);
            a.put<u64>(at + 0x30, who->session);
            return done();
        }
        case 15: return put32(who->flags & Identity::kInert ? 1 : 0);  // TokenSandBoxInert
        case 17:  // TokenOrigin
            a.put<u64>(a.add(8), 0x3E7);
            return done();
        case 18: return put32(1);  // TokenElevationType: default
        case 19: return 0xC000005F;  // TokenLinkedToken: STATUS_NO_SUCH_LOGON_SESSION, there is no other half
        case 20: return put32(1);  // TokenElevation
        case 21: case 40: return put32(!who->restricted.empty());  // TokenHasRestrictions, TokenIsRestricted
        case 22: {  // TokenAccessInformation, for access checks in the program itself
            u64 at = a.add(0x58);
            Groups all = {{who->user, 0}};
            all.insert(all.end(), who->groups.begin(), who->groups.end());
            a.put<u64>(at, add_hashed(a, all));
            a.put<u64>(at + 0x08, add_hashed(a, who->restricted));
            u64 list = a.add(4);
            a.put(list, add_privileges(a, *t, *who));
            a.put<u64>(at + 0x10, list);
            a.put<u64>(at + 0x18, who->session);
            a.put<u32>(at + 0x20, t->impersonation ? 2 : 1);
            a.put<u32>(at + 0x24, t->impersonation ? t->level : 0);
            a.put<u32>(at + 0x28, 1);  // the mandatory policy
            a.put<u32>(at + 0x30, who->container);
            if (who->package) a.put<u64>(at + 0x38, a.add(who->package));
            a.put<u64>(at + 0x40, add_hashed(a, who->capabilities));
            return done();
        }
        case 23: case 24: return put32(0);  // TokenVirtualizationAllowed, TokenVirtualizationEnabled
        case 25: {  // TokenIntegrityLevel
            u64 at = a.add(16);
            a.put<u64>(at, a.add(Sid(16, {who->integrity()})));
            a.put<u32>(at + 8, kGroupIntegrity | kGroupIntegrityEnabled);
            return done();
        }
        case 26: return put32(who->flags & Identity::kUiAccess ? 1 : 0);
        case 27: return put32((who->flags & Identity::kWritesUp ? 0 : 1) | (who->flags & Identity::kNewProcessMin ? 2 : 0));  // TokenMandatoryPolicy
        case 28:                   // TokenLogonSid
            for (auto& g : who->groups)
                if ((g.attributes & kGroupLogonId) == kGroupLogonId) return groups({g});
            return st::NOT_FOUND;
        case 29: return put32(who->package ? 1 : 0);  // TokenIsAppContainer
        case 30: return groups(who->capabilities);
        case 31: return sid(who->package);  // TokenAppContainerSid
        case 32: return put32(who->container);
        case 33: case 34: return write_attributes({}, {}, buf, len, ret);  // claims of the user and the device: none
        case 37: return groups({});                                        // TokenDeviceGroups
        case 39: return write_attributes(who->attributes, {}, buf, len, ret);
        case 41: return sid({});  // TokenProcessTrustLevel: none
        case 42: return put32(who->flags & Identity::kPrivateNameSpace ? 1 : 0);
        case 44:  // TokenBnoIsolation {IsolationPrefix, IsolationEnabled}: not isolated
            a.add(16);
            return done();
    }
    PN_REFUSED("[token] NtQueryInformationToken class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

u32 generic_rights(u32 m, const u32* gm) {
    u32 r = m & 0x0FFFFFFF;
    if (m & 0x80000000) r |= gm[0];
    if (m & 0x40000000) r |= gm[1];
    if (m & 0x20000000) r |= gm[2];
    if (m & 0x10000000) r |= gm[3];
    return r;
}

// ACCESS_ALLOWED_CALLBACK_ACE: allowed if something is so. The image has one such condition, on files and on keys:
// (!(WIN://ISMULTISESSIONSKU)), and a phone is no such thing.
static bool condition_holds(u64 at, u64 end) {
    constexpr char16_t name[] = u"WIN://ISMULTISESSIONSKU";
    constexpr u32 bytes = sizeof name - 2;
    // A local attribute, its name, "not"; zeros up to 4 bytes.
    return end >= at + 10 + bytes && !std::memcmp(gp<char>(at), "artx\xF8", 5) && *gp<u32>(at + 5) == bytes && !std::memcmp(gp<char>(at + 9), name, bytes) &&
           *gp<u8>(at + 9 + bytes) == 0xA2 && (end == at + 10 + bytes || !*gp<u8>(at + 10 + bytes));
}

// The rights of those SIDs that `held` accepts for an entry that allows or denies.
template <typename F>
static u32 rights_of(u64 dacl, const u32* gm, const Sid* self, F held) {
    u32 allowed = 0, denied = 0;
    u64 ace = dacl + 8;
    for (u32 n = *gp<u16>(dacl + 4); n--; ace += *gp<u16>(ace + 2)) {
        u8 type = *gp<u8>(ace);
        if ((*gp<u8>(ace + 1) & 8) || (type > 1 && type != 9)) continue;  // INHERIT_ONLY_ACE; others than allow and deny
        Sid sid;
        if (!Sid::read(ace + 8, sid)) continue;
        if (type == 9 && !condition_holds(ace + 8 + sid.size(), ace + *gp<u16>(ace + 2))) continue;
        if (type == 9) type = 0;
        if (self && sid == Sid(5, {10})) sid = *self;
        if (!held(sid, type == 1)) continue;
        u32 mask = generic_rights(*gp<u32>(ace + 4), gm);
        if (type == 0) allowed |= mask & ~denied;
        else denied |= mask & ~allowed;
    }
    return allowed;
}

constexpr u32 kMedium = 0x2000;  // integrity levels

// What is left of the rights when a program of this integrity level comes to an object with this SACL: nobody writes to
// what is above them (ntoskrnl 1400a9158). An object that has no label is a medium one.
static u32 rights_at_level(u64 sacl, u32 level, const u32* gm, u32& object) {
    object = kMedium;
    u32 mask = 1;  // no write up; 2: no read up, 4: no execute up
    u64 ace = sacl + 8;
    for (u32 n = sacl ? *gp<u16>(sacl + 4) : 0; n--; ace += *gp<u16>(ace + 2)) {
        if (*gp<u8>(ace) != 0x11) continue;  // SYSTEM_MANDATORY_LABEL_ACE_TYPE
        Sid label;
        if (!(*gp<u8>(ace + 1) & 8) && Sid::read(ace + 8, label) && label) object = label.parts[label.count - 1], mask = *gp<u32>(ace + 4);
        break;
    }
    if (level >= object) return ~0u;
    const u32 read = gm[0], execute = gm[2] & ~read;
    u32 left = read | execute | 0x120000;  // READ_CONTROL | SYNCHRONIZE
    if (mask & 2) left &= ~((read | 0x20000) & ~(execute | 0x100000));
    if (mask & 4) left &= ~execute;
    return left;
}

// ~0 is anything.
u32 allowed_access(u64 sd, const Token& t, const u32* gm, const Sid* self) {
    auto who = identity_of(t);
    auto in = [](const Groups& list, const Sid& sid, u32 any) {
        return std::any_of(list.begin(), list.end(), [&](const SidAndAttributes& g) { return g.attributes & any && g.sid == sid; });
    };
    // The owner may always look at the list and change it, unless the list itself says what OWNER RIGHTS (S-1-3-4) are.
    const Sid owner_rights(3, {4});
    bool owns = false, owner_named = false;
    auto held = [&](const Sid& sid, bool deny) {
        if (sid == owner_rights) {
            owner_named = true;
            return owns;
        }
        return sid == who->user || in(who->groups, sid, deny ? kGroupEnabled | kGroupDenyOnly : kGroupEnabled);
    };
    u16 control = *gp<u16>(sd + 2);
    bool relative = control & 0x8000;
    u64 owner = relative ? (*gp<u32>(sd + 4) ? sd + *gp<u32>(sd + 4) : 0) : *gp<u64>(sd + 8);
    u64 dacl = relative ? (*gp<u32>(sd + 16) ? sd + *gp<u32>(sd + 16) : 0) : *gp<u64>(sd + 0x20);
    u64 sacl = !(control & 0x10) ? 0 : relative ? (*gp<u32>(sd + 12) ? sd + *gp<u32>(sd + 12) : 0) : *gp<u64>(sd + 0x18);
    u32 object_level;
    u32 at_level = rights_at_level(sacl, who->integrity(), gm, object_level);
    if (who->flags & Identity::kWritesUp) at_level = ~0u;  // levels do not count at all then (ntoskrnl 1400a9158)
    if (!(control & 4) || !dacl) return at_level;  // no DACL: anyone, anything
    if (g_verbose >= 3) {
        u64 ace = dacl + 8;
        for (u32 n = *gp<u16>(dacl + 4); n--; ace += *gp<u16>(ace + 2)) {
            Sid sid;
            if (*gp<u8>(ace) < 2) Sid::read(ace + 8, sid);
            logf("    ace type %u mask %x %s%s", *gp<u8>(ace), *gp<u32>(ace + 4), sid.text().c_str(), held(sid, false) ? " (held)" : "");
        }
    }
    if (Sid o; Sid::read(owner, o)) owns = held(o, false);
    u32 allowed = rights_of(dacl, gm, self, held);
    if (owns && !owner_named) allowed |= 0x60000;  // READ_CONTROL | WRITE_DAC
    // What restricts the token has to be allowed the same.
    if (!who->restricted.empty()) {
        u32 r = rights_of(dacl, gm, self, [&](const Sid& sid, bool) { return in(who->restricted, sid, ~0u); });
        if (who->flags & Identity::kWriteRestricted) r |= ~(gm[1] & ~(gm[0] | gm[2]));
        allowed &= r;
    }
    // An app container has the lowest level. That does not count where the list names it, up to medium objects.
    bool named = false;
    if (who->package)
        allowed &= rights_of(dacl, gm, self, [&](const Sid& sid, bool deny) {
            if (deny && held(sid, true)) return true;
            const bool it = sid == who->package || in(who->capabilities, sid, kGroupEnabled) || sid == Sid(15, {2, 2}) ||
                            (is_any_package(*who) && sid == Sid(15, {2, 1}));
            named |= it && !deny;
            return it;
        });
    return named && object_level <= kMedium ? allowed : allowed & at_level;
}

// NtAccessCheck(SecurityDescriptor, Token, DesiredAccess, GenericMapping, PrivilegeSet,
//               PrivilegeSetLength, GrantedAccess, AccessStatus)
// Programs use it to ask what a token may do, and whether it is in a group (CheckTokenMembership).
static NTSTATUS access_check(Call& c, u64 sd, u64 token, u32 desired, u64 map, u64 granted, u64 status, u64 self = 0) {
    if (!sd || !map || !granted || !status) return st::ACCESS_VIOLATION;
    std::shared_ptr<Token> who;
    if (token) {
        NTSTATUS s;
        who = token_of(c, token, s);
        if (!who) return s;
    } else {
        who = effective_token();
    }
    if (!who) return st::NO_TOKEN;
    const u32* gm = gp<u32>(map);  // GenericRead, Write, Execute, All
    Sid own;
    if (self && !Sid::read(self, own)) return st::INVALID_SID;
    u32 asked = generic_rights(desired, gm), allowed = allowed_access(sd, *who, gm, self ? &own : nullptr);
    bool maximum = asked & 0x02000000;
    asked &= ~0x02000000u;
    u32 got = maximum ? (allowed == ~0u ? gm[3] | asked : allowed) : asked;
    bool ok = (asked & ~allowed) == 0 && got != 0;
    *gp<u32>(granted) = ok ? got : 0;
    *gp<u32>(status) = ok ? 0 : 0xC0000022;
    if (!ok) PN_INFO("[token] access check: asked %x, allowed %x, as account %d", asked, allowed, static_cast<int>(who->account));
    return st::SUCCESS;
}

static bool no_privileges(u64 set, u64 len) {
    if (!set || !len) return true;
    if (set < 0x10000 || len < 0x10000) return false;
    if (*gp<u32>(len) >= 8) std::memset(gp<void>(set), 0, 8);
    return true;
}

// NtAccessCheck(SecurityDescriptor, ClientToken, DesiredAccess, GenericMapping, PrivilegeSet, Length,
//               GrantedAccess, AccessStatus)
NTSYS(NtAccessCheck) {
    if (!no_privileges(c.arg(4), c.arg(5))) return st::ACCESS_VIOLATION;
    return access_check(c, c.arg(0), c.arg(1), c.arg32(2), c.arg(3), c.arg(6), c.arg(7));
}

// NtAccessCheckByType(SecurityDescriptor, PrincipalSelfSid, ClientToken, DesiredAccess, ObjectTypeList,
//                     ListLength, GenericMapping, PrivilegeSet, Length, GrantedAccess, AccessStatus)
NTSYS(NtAccessCheckByType) {
    if (!no_privileges(c.arg(7), c.arg(8))) return st::ACCESS_VIOLATION;
    return access_check(c, c.arg(0), c.arg(2), c.arg32(3), c.arg(6), c.arg(9), c.arg(10), c.arg(1));
}

// The versions that also write to the security log, of which there is none.
// NtAccessCheckAndAuditAlarm(Subsystem, HandleId, ObjectTypeName, ObjectName, SecurityDescriptor, DesiredAccess,
//                            GenericMapping, ObjectCreation, GrantedAccess, AccessStatus, GenerateOnClose)
NTSYS(NtAccessCheckAndAuditAlarm) {
    if (c.arg(10)) *gp<u8>(c.arg(10)) = 0;
    return access_check(c, c.arg(4), 0, c.arg32(5), c.arg(6), c.arg(8), c.arg(9));
}

// NtAccessCheckByTypeAndAuditAlarm(Subsystem, HandleId, ObjectTypeName, ObjectName, SecurityDescriptor,
//                                  PrincipalSelfSid, DesiredAccess, AuditType, Flags, ObjectTypeList, ListLength,
//                                  GenericMapping, ObjectCreation, GrantedAccess, AccessStatus, GenerateOnClose)
NTSYS(NtAccessCheckByTypeAndAuditAlarm) {
    if (c.arg(15)) *gp<u8>(c.arg(15)) = 0;
    return access_check(c, c.arg(4), 0, c.arg32(6), c.arg(11), c.arg(13), c.arg(14), c.arg(5));
}
NTSYS(NtOpenObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtCloseObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtDeleteObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtPrivilegeObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtPrivilegedServiceAuditAlarm) { return st::SUCCESS; }

// lsass makes the tokens of those who log on, the security manager's and AppInfo's helpers change them.
// NtCreateToken(TokenHandle, DesiredAccess, ObjectAttributes, TokenType, AuthenticationId, ExpirationTime, User,
//               Groups, Privileges, Owner, PrimaryGroup, DefaultDacl, Source); `rest` is where Owner is.
static NTSTATUS create_token(Call& c, int rest) {
    u64 user = c.arg(6), groups = c.arg(7), privileges = c.arg(8);
    auto t = make_token(0);
    Identity i;
    if (!user || !Sid::read(*gp<u64>(user), i.user)) return st::INVALID_PARAMETER;
    i.session = c.arg(4) ? *gp<u64>(c.arg(4)) : 0;
    t->account = Account::User;
    for (Account a : {Account::System, Account::LocalService, Account::NetworkService})
        if (i.user == account_sid(a)) t->account = a;
    if (u64 none = 0; i.user == account_sid(Account::User)) users_session().compare_exchange_strong(none, i.session);
    if (groups && !read_groups(groups + 8, *gp<u32>(groups), i.groups)) return st::INVALID_PARAMETER;
    if (privileges)
        for (u32 k = 0; k < *gp<u32>(privileges); ++k) {
            u32 luid = *gp<u32>(privileges + 4 + 12 * k);
            if (luid >= 64) continue;
            i.privileges |= 1ull << luid & kAllPrivileges;
            if (*gp<u32>(privileges + 12 + 12 * k) & 2) t->enabled |= 1ull << luid & kAllPrivileges;
        }
    if (u64 p = c.arg(rest)) Sid::read(*gp<u64>(p), i.owner);
    if (u64 p = c.arg(rest + 1)) Sid::read(*gp<u64>(p), i.primary_group);
    if (u64 p = c.arg(rest + 2); p && *gp<u64>(p)) i.default_dacl.assign(gp<char>(*gp<u64>(p)), *gp<u16>(*gp<u64>(p) + 2));
    if (u64 p = c.arg(rest + 3)) std::memcpy(i.source, gp<void>(p), 8);
    if (!(t->identity = record_of(i))) return st::INSUFFICIENT_RESOURCES;
    t->impersonation = c.arg32(3) == 2;
    t->level = 2;
    u32 access = c.arg32(1);
    *gp<u64>(c.arg(0)) = handles().insert(t, access & 0x02000000 ? 0xF01FF : access);
    return st::SUCCESS;
}
NTSYS(NtCreateToken) { return create_token(c, 9); }
// (..., Privileges, UserAttributes, DeviceAttributes, DeviceGroups, MandatoryPolicy, Owner, ...)
NTSYS(NtCreateTokenEx) { return create_token(c, 13); }

// NtCreateLowBoxToken(TokenHandle, ExistingToken, DesiredAccess, ObjectAttributes, PackageSid, CapabilityCount,
//                     Capabilities, HandleCount, Handles)
// The token of an app container: the same user, of low integrity, with a package and its capabilities. The handles
// are to the directories of its named objects, which stay as long as this process.
NTSYS(NtCreateLowBoxToken) {
    constexpr u64 kEnabledAtMost = 1ull << 23 | 1ull << 33;  // SeChangeNotify, SeIncreaseWorkingSet
    u32 capabilities = c.arg32(5), kept = c.arg32(7);
    if (!c.arg(4)) return st::INVALID_PARAMETER;
    if (kept && !c.arg(8)) return 0xC0000030;  // STATUS_INVALID_PARAMETER_MIX
    NTSTATUS s;
    auto from = token_of(c, c.arg(1), s);
    if (!from) return s;
    if (from->impersonation && from->level < 2) return 0xC00000A5;  // STATUS_BAD_IMPERSONATION_LEVEL
    Sid package;
    Groups caps;
    if (!Sid::read(c.arg(4), package) || package.authority != 15 || package.parts[0] != 2) return st::INVALID_PARAMETER;
    if (package.count != 8 && package.count != 12) return 0xC000A202;  // STATUS_INVALID_PACKAGE_SID_LENGTH
    if (capabilities && (!c.arg(6) || !read_groups(c.arg(6), capabilities, caps))) return st::INVALID_PARAMETER;
    for (auto& x : caps) {
        if (x.sid.authority != 15 || x.sid.parts[0] != 3) return st::INVALID_PARAMETER;
        if (std::count_if(caps.begin(), caps.end(), [&](const SidAndAttributes& y) { return y.sid == x.sid; }) != 1)
            return st::INVALID_PARAMETER;
    }
    auto t = make_token(token_state(from.get()) & ~0x10ull);
    s = change_identity(*t, [&](Identity& i) {
        i.package = package;
        i.container = container_number(package);
        i.capabilities = caps;
        i.set_integrity(0x1000);  // low
        if (!i.default_dacl.empty()) allow(i.default_dacl, 0x10000000, package);  // ntoskrnl 1400c7550
        return st::SUCCESS;
    });
    if (!nt_success(s)) return s;
    t->enabled &= kEnabledAtMost;
    static std::mutex mu;
    static std::vector<std::shared_ptr<Object>> objects;
    for (u32 i = 0; i < kept; ++i) {
        auto o = handles().get(*gp<u64>(c.arg(8) + 8 * i));
        if (!o) return st::INVALID_HANDLE;
        std::lock_guard lk(mu);
        if (std::find(objects.begin(), objects.end(), o) == objects.end()) objects.push_back(o);
    }
    PN_INFO("[token] app container %u, %s with %u capabilities", identity(t->identity)->container, package.text().c_str(), capabilities);
    *gp<u64>(c.arg(0)) = handles().insert(t, c.arg32(2) ? c.arg32(2) : 0xF01FF, handle_attributes(c.arg(3)));
    return st::SUCCESS;
}

// NtPrivilegeCheck(Token, PRIVILEGE_SET {Count, Control, [LUID, Attributes]}, Result)
NTSYS(NtPrivilegeCheck) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u64 set = c.arg(1);
    u32 n = *gp<u32>(set), have = 0;
    for (u32 i = 0; i < n; ++i)
        if (u32 luid = *gp<u32>(set + 8 + 12 * i); luid < 64 && (t->enabled >> luid & 1)) {
            *gp<u32>(set + 16 + 12 * i) |= 0x80000000;  // SE_PRIVILEGE_USED_FOR_ACCESS
            ++have;
        }
    *gp<u8>(c.arg(2)) = *gp<u32>(set + 4) & 1 ? have == n : have != 0;
    return st::SUCCESS;
}

// ---- changes ------------------------------------------------------------------------------

// Those that only a token of high integrity can turn on: an administrator's.
constexpr u64 kHighOnly = 1ull << 2 | 1ull << 7 | 1ull << 9 | 1ull << 10 | 1ull << 17 | 1ull << 18 | 1ull << 20 | 1ull << 29 |
                          1ull << 32 | 1ull << 36;

// Which privileges a token may turn on, of those that it has (ntoskrnl 1403a77a8). An app container's token has all those of the
// token that it was made from, only turned off: without this an app could take the right to debug, and with that any process.
static u64 may_turn_on(const Identity& who) {
    constexpr u32 kMedium = 0x2000, kHigh = 0x3000;
    constexpr u64 kApp = 1ull << 23 | 1ull << 33, kLow = kApp | 1ull << 25;  // SeChangeNotify, SeIncreaseWorkingSet; SeUndock
    const u32 level = who.integrity();
    if (level >= kHigh) return who.privileges;
    if (level >= kMedium) return who.privileges & ~kHighOnly;
    if (!who.package) return who.privileges & kLow;
    // Some of the phone's own programs have a list. As long as an app can write to the registry, it gets nothing of an
    // administrator's by that; no list of Microsoft's has any of these.
    const std::string sid = who.package.text();
    const u64 list = chamber_privileges({sid.begin(), sid.end()});
    return who.privileges & (list ? list & ~kHighOnly : kApp);
}

// NtAdjustPrivilegesToken(Token, DisableAll, NewState, BufferLength, PreviousState, ReturnLength)
NTSYS(NtAdjustPrivilegesToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u64 in = c.arg(2), prev = c.arg(4);
    std::vector<std::pair<u32, u32>> was;
    u64 now = t->enabled;
    const auto who = identity_of(*t);
    const u64 allowed = may_turn_on(*who);
    bool all = true;
    if (c.flag(1)) {
        now = 0;
    } else if (in) {
        for (u32 i = 0; i < *gp<u32>(in); ++i) {
            u32 luid = *gp<u32>(in + 4 + 12 * i), attr = *gp<u32>(in + 12 + 12 * i);
            const u64 bit = luid < 64 ? 1ull << luid : 0;
            bool on = attr & 2;
            if (!(who->privileges & bit) || (on && !((now | allowed) & bit))) {
                if (on) PN_INFO("[token] %s%s %s the privilege %u", who->user.text().c_str(), who->package ? " in an app container" : "",
                                who->privileges & bit ? "may not turn on" : "does not have", luid);
                all = false;
                continue;
            }
            if (((now & bit) != 0) != on) was.emplace_back(luid, now & bit ? 2 : 0);
            now = on ? now | bit : now & ~bit;
        }
    }
    u32 need = 4 + 12 * std::max<u32>(1, static_cast<u32>(was.size()));
    if (c.arg(5)) *gp<u32>(c.arg(5)) = need;
    if (prev) {
        if (c.arg32(3) < need) return st::BUFFER_TOO_SMALL;
        *gp<u32>(prev) = static_cast<u32>(was.size());
        for (size_t i = 0; i < was.size(); ++i) {
            *gp<u32>(prev + 4 + 12 * i) = was[i].first;
            *gp<u32>(prev + 8 + 12 * i) = 0;
            *gp<u32>(prev + 12 + 12 * i) = was[i].second;
        }
    }
    t->enabled = now;
    return all ? st::SUCCESS : st::NOT_ALL_ASSIGNED;
}

// NtAdjustGroupsToken(Token, ResetToDefault, NewState, BufferLength, PreviousState, ReturnLength)
NTSYS(NtAdjustGroupsToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    if (c.arg(4)) PN_INFO("[token] NtAdjustGroupsToken does not tell the previous state");
    Groups wanted;
    if (!c.flag(1) && c.arg(2) && !read_groups(c.arg(2) + 8, *gp<u32>(c.arg(2)), wanted)) return st::INVALID_PARAMETER;
    return change_identity(*t, [&](Identity& i) {
        for (auto& g : i.groups) {
            u32 on = g.attributes & kGroupEnabled;
            if (c.flag(1)) on = g.attributes & kGroupByDefault ? kGroupEnabled : 0;
            for (auto& w : wanted)
                if (w.sid == g.sid) on = w.attributes & kGroupEnabled;
            if (!on && g.attributes & kGroupMandatory) return NTSTATUS(0xC0000079);  // STATUS_CANT_DISABLE_MANDATORY
            g.attributes = (g.attributes & ~kGroupEnabled) | on;
        }
        return st::SUCCESS;
    });
}

// NtQuerySecurityAttributesToken(TokenHandle, Attributes, NumberOfAttributes, Buffer, Length, ReturnLength)
NTSYS(NtQuerySecurityAttributesToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    std::vector<std::u16string> names;
    for (u32 i = 0; i < c.arg32(2); ++i) {
        u64 us = c.arg(1) + 16 * i;
        names.emplace_back(gp<char16_t>(*gp<u64>(us + 8)), *gp<u16>(us) / 2);
    }
    s = write_attributes(identity_of(*t)->attributes, names, c.arg(3), c.arg32(4), out_ptr<u32>(c.arg(5)));
    for (auto& n : names) PN_TRACE("    %s: %x", narrow(n).c_str(), s);
    return s;
}

// Another integrity level. Only the system may raise it, and not that of a token that a process runs with. Below high
// no administrator's privileges remain. An app container is always of low integrity: from medium on the token is
// one of its user's, without package and capabilities. A service that acts for an app relies on that: vaultsvc raises
// the level of a copy of the app's token and then finds the user's directories, not those of the app.
static NTSTATUS change_integrity(const Token& t, Identity& i, u64 sid) {
    constexpr u32 kMedium = 0x2000, kHigh = 0x3000, kSystem = 0x4000;
    constexpr u64 kTcb = 1ull << 7;
    Sid label;
    if (!Sid::read(sid, label) || label.authority != 16 || label.count != 1 || label.parts[0] > kSystem)
        return 0xC0000446;  // STATUS_INVALID_LABEL
    u32 level = label.parts[0];
    if (level > i.integrity()) {
        if (!(effective_token()->enabled & kTcb)) return st::PRIVILEGE_NOT_HELD;
        if (&t == process_token().get()) return 0xC000012B;  // STATUS_TOKEN_ALREADY_IN_USE
    }
    i.set_integrity(level);
    if (level < kHigh) i.privileges &= ~kHighOnly;
    if (level >= kMedium && i.package) {
        i.package = {};
        i.container = 0;
        i.capabilities.clear();
    }
    return st::SUCCESS;
}

// NtSetInformationToken(TokenHandle, Class, Information, Length)
NTSYS(NtSetInformationToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u32 cls = c.arg32(1), len = c.arg32(3);
    u64 in = c.arg(2);
    auto change = [&](u32 size, auto f) -> NTSTATUS {
        if (len < size) return st::INFO_LENGTH_MISMATCH;
        return change_identity(*t, f);
    };
    auto flag = [&](u32 bit) {
        return change(4, [&](Identity& i) {
            i.flags = *gp<u32>(in) ? i.flags | bit : i.flags & ~bit;
            return st::SUCCESS;
        });
    };
    switch (cls) {
        case 4: return change(8, [&](Identity& i) { return Sid::read(*gp<u64>(in), i.owner) ? st::SUCCESS : st::INVALID_PARAMETER; });
        case 5: return change(8, [&](Identity& i) { return Sid::read(*gp<u64>(in), i.primary_group) ? st::SUCCESS : st::INVALID_PARAMETER; });
        case 6:  // TokenDefaultDacl
            return change(8, [&](Identity& i) {
                u64 acl = *gp<u64>(in);
                i.default_dacl.clear();
                if (acl) i.default_dacl.assign(gp<char>(acl), *gp<u16>(acl + 2));
                return st::SUCCESS;
            });
        case 12:  // TokenSessionId: there is one
            if (len < 4) return st::INFO_LENGTH_MISMATCH;
            if (*gp<u32>(in) != owner().session) PN_INFO("[token] session %u asked for", *gp<u32>(in));
            return st::SUCCESS;
        case 25:  // TokenIntegrityLevel
            return change(16, [&](Identity& i) { return change_integrity(*t, i, *gp<u64>(in)); });
        case 14:  // TokenSessionReference: lsass takes the token out of the count of those that keep its logon session.
                  // There is no count: such a session lasts as long as lsass
        case 16:  // TokenAuditPolicy: what of its doings goes to the security log. Nothing does
            return st::SUCCESS;
        case 17:  // TokenOrigin: the session of who made it, for whom there is only the system's
            if (len < 8) return st::INFO_LENGTH_MISMATCH;
            if (*gp<u64>(in) != 0x3E7) break;
            return st::SUCCESS;
        case 26: return flag(Identity::kUiAccess);
        case 27: {  // TokenMandatoryPolicy: 1 no write up, 2 for the programs it starts. In this order in ntoskrnl (140411f14).
                    // The Microsoft account service sets 0 for the token of an app, to write in its name
            if (len != 4) return st::INFO_LENGTH_MISMATCH;
            const u32 policy = *gp<u32>(in);
            const NTSTATUS no = !(effective_token()->enabled & 1ull << 7)   ? st::PRIVILEGE_NOT_HELD  // SeTcbPrivilege
                                : t.get() == process_token().get() ? 0xC000012B  // STATUS_TOKEN_ALREADY_IN_USE
                                                                   : st::SUCCESS;
            if (no) {
                PN_INFO("[token] the policy %x is refused with %08x, called from%s", policy, no, callers_of(*c.uc).c_str());
                return no;
            }
            if (policy & ~3u) return st::INVALID_PARAMETER;
            return change(4, [&](Identity& i) {
                i.flags &= ~(Identity::kNewProcessMin | Identity::kWritesUp);
                i.flags |= (policy & 2 ? Identity::kNewProcessMin : 0) | (policy & 1 ? 0 : Identity::kWritesUp);
                return st::SUCCESS;
            });
        }
        case 39: return change(16, [&](Identity& i) { return change_attributes(in, i.attributes); });
        case 42: return flag(Identity::kPrivateNameSpace);
    }
    return refuse_class("NtSetInformationToken", cls, len);
}

// NtDuplicateToken(Token, Access, ObjectAttributes, EffectiveOnly, TokenType, NewToken)
NTSYS(NtDuplicateToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    auto n = make_token(token_state(t.get()));
    n->impersonation = c.arg32(4) == 2;
    // The level comes with OBJECT_ATTRIBUTES.SecurityQualityOfService.
    if (u64 qos = c.arg(2) ? *gp<u64>(c.arg(2) + 0x28) : 0) n->level = *gp<u32>(qos + 4) & 3;
    // A copy does not let anybody do more than the client did (ntoskrnl 14041c8c8).
    if (t->impersonation && (n->impersonation ? n->level > t->level : t->level < 2)) return st::BAD_IMPERSONATION_LEVEL;
    if (c.flag(3)) {  // only what is enabled
        s = change_identity(*n, [&](Identity& i) {
            i.privileges &= n->enabled;
            std::erase_if(i.groups, [](const SidAndAttributes& g) {
                return !(g.attributes & (kGroupEnabled | kGroupDenyOnly | kGroupIntegrity));
            });
            return st::SUCCESS;
        });
        if (!nt_success(s)) return s;
    }
    if (c.arg(2) && !nt_success(s = may_own(gp<ObjectAttributes>(c.arg(2))->SecurityDescriptor))) return s;
    if (c.arg(2)) secure(*n, gp<ObjectAttributes>(c.arg(2))->SecurityDescriptor, false);
    *gp<u64>(c.arg(5)) = handles().insert(n, c.arg32(1), handle_attributes(c.arg(2)));
    return st::SUCCESS;
}

// NtFilterToken(Existing, Flags, SidsToDisable, PrivilegesToDelete, RestrictedSids, NewToken)
NTSYS(NtFilterToken) {
    constexpr u32 kNoPrivileges = 1, kSandboxInert = 2, kLimitedUser = 4, kOnlyWrites = 8;
    constexpr u64 kNotify = 1ull << 23, kLimited = kNotify | 1ull << 19 | 1ull << 25 | 1ull << 33 | 1ull << 34;
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u32 flags = c.arg32(1);
    Groups disabled, restricted;
    if (c.arg(2) && !read_groups(c.arg(2) + 8, *gp<u32>(c.arg(2)), disabled)) return st::INVALID_PARAMETER;
    if (c.arg(4) && !read_groups(c.arg(4) + 8, *gp<u32>(c.arg(4)), restricted)) return st::INVALID_PARAMETER;
    if (flags & kLimitedUser) disabled.push_back({Sid(5, {32, 544}), 0});
    auto n = make_token(token_state(t.get()));
    s = change_identity(*n, [&](Identity& i) {
        auto in = [](const Groups& list, const Sid& sid) {
            return std::any_of(list.begin(), list.end(), [&](const SidAndAttributes& g) { return g.sid == sid; });
        };
        for (auto& g : i.groups)
            if (in(disabled, g.sid)) g.attributes = (g.attributes & ~(kGroupMandatory | kGroupByDefault | kGroupEnabled | kGroupOwner)) | kGroupDenyOnly;
        if (flags & kNoPrivileges) i.privileges &= kNotify;
        if (flags & kLimitedUser) i.privileges &= kLimited;
        if (u64 p = c.arg(3))
            for (u32 k = 0; k < *gp<u32>(p); ++k)
                if (u32 luid = *gp<u32>(p + 4 + 12 * k); luid < 64) i.privileges &= ~(1ull << luid);
        if (flags & kSandboxInert) i.flags |= Identity::kInert;
        if (!restricted.empty()) {
            // Restricted once more, it is what both allow.
            if (!i.restricted.empty()) std::erase_if(restricted, [&](const SidAndAttributes& g) { return !in(i.restricted, g.sid); });
            for (auto& g : restricted) g.attributes = kGroupMandatory | kGroupByDefault | kGroupEnabled;
            i.restricted = restricted;
            if (flags & kOnlyWrites) i.flags |= Identity::kWriteRestricted;
        }
        return st::SUCCESS;
    });
    if (!nt_success(s)) return s;
    *gp<u64>(c.arg(5)) = handles().insert(n, 0xF01FF);
    return st::SUCCESS;
}

// The one with claims is not implemented in Windows either.
NTSYS(NtFilterTokenEx) { return st::NOT_IMPLEMENTED; }

// Of a thread that works for a container (a silo), which none does.
NTSYS(NtRevertContainerImpersonation) { return st::UNSUCCESSFUL; }

NTSYS(NtCompareTokens) {
    NTSTATUS s;
    auto a = token_of(c, c.arg(0), s);
    if (!a) return s;
    auto b = token_of(c, c.arg(1), s);
    if (!b) return s;
    *gp<u8>(c.arg(2)) = a->account == b->account && a->identity == b->identity;
    return st::SUCCESS;
}

NTSYS(NtAllocateLocallyUniqueId) {
    *gp<u64>(c.arg(0)) = next_luid();
    return st::SUCCESS;
}

}  // namespace pn
