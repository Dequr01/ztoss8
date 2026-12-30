// pntsetup makes a PocketNT root filesystem from a Windows 11 ARM64 image: an ISO, .esd or .wim file. The app runs
// it on the phone; it works on a computer just as well.
//
//   pntsetup list IMAGE                                  the editions, one a line, separated by tabs
//   pntsetup install IMAGE EDITION OUT [--edge]          makes the root in the directory OUT
//   pntsetup verify IMAGE EDITION DIR                    compares files below DIR with those of the image
//
// IMAGE may be "-": the file that is open as the standard input. While it works, install writes lines
// "total N" and "done N" with numbers of bytes. What went wrong is the last line, after "error ".
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#include "image.hpp"

namespace setup {
namespace {

// What a root is made of; scripts/make_rootfs.py has the same lists. Files of System32 by type...
const char* const kTypes[] = {"dll", "exe", "com", "drv", "nls", "ocx", "cpl",  "tlb", "acm", "ax",  "msc",
                              "tsp", "scr", "rs",  "uce", "mof", "json", "xsl", "xslt", "vbs", "js",  "cmd",
                              "bat", "dat", "gif", "png", "ico", "rll", "ime", "tbl", "wsf", "ini", "rsp",
                              "inf", "xml", "bin", "iec"};
// ... and whole files and directories. {lang} is the language of the edition.
const char* const kParts[] = {
    "Windows/Cursors", "Windows/Fonts", "Windows/Globalization", "Windows/Registration", "Windows/Branding",
    "Windows/ShellComponents", "Windows/ShellExperiences", "Windows/SystemResources", "Windows/Web",
    "Windows/resources", "Windows/en-US", "Windows/{lang}", "Windows/explorer.exe", "Windows/notepad.exe",
    "Windows/regedit.exe", "Windows/WindowsShell.Manifest", "Windows/System32/en-US", "Windows/System32/{lang}",
    "Windows/System32/drivers/etc", "Windows/System32/WinMetadata",
    // .NET Framework as ARM64 code, its assemblies, PowerShell, the management classes and the sounds.
    "Windows/Microsoft.NET/FrameworkArm64", "Windows/Microsoft.NET/assembly/GAC_MSIL",
    "Windows/Microsoft.NET/assembly/GAC_Arm64", "Windows/assembly/GAC_MSIL", "Windows/assembly/GAC_Arm64",
    "Windows/assembly/GAC_64", "Windows/System32/WindowsPowerShell", "Windows/System32/wbem", "Windows/Media",
    // The registry and the Start menu.
    "Windows/System32/config/SYSTEM", "Windows/System32/config/SOFTWARE", "Windows/System32/config/DEFAULT",
    "Windows/System32/config/SAM", "Windows/System32/config/SECURITY",
    "ProgramData/Microsoft/Windows/Start Menu"};
const char* const kEmpty[] = {
    "Users/user/AppData/Local/Temp", "Users/user/AppData/Roaming", "Users/user/Desktop", "Users/user/Documents",
    "Users/user/Downloads", "Users/Public/Desktop", "ProgramData/Microsoft/Windows/AppRepository",
    "ProgramData/Microsoft/Windows/Start Menu/Programs", "Program Files", "Windows/Temp", "Windows/INF",
    "Windows/Installer", "Windows/SystemTemp", "Windows/System32/LogFiles", "Windows/System32/winevt/Logs"};

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

const Node* at(const Node& from, const std::string& path) {
    const Node* n = &from;
    for (size_t a = 0; n && a <= path.size();) {
        size_t b = path.find('/', a);
        if (b == std::string::npos) b = path.size();
        n = n->child(path.substr(a, b - a));
        a = b + 1;
    }
    return n;
}

// The root to be: names are the same whatever their case, as they will be for Windows.
struct Entry {
    std::string name;
    const Node* file = nullptr;  // null: a directory
    std::map<std::string, Entry> below;

    Entry& child(const std::string& n) {
        auto [i, fresh] = below.try_emplace(lower(n));
        if (fresh) i->second.name = n;
        return i->second;
    }
    Entry& path(const std::string& p) {
        Entry* e = this;
        for (size_t a = 0; a <= p.size();) {
            size_t b = p.find('/', a);
            if (b == std::string::npos) b = p.size();
            e = &e->child(p.substr(a, b - a));
            a = b + 1;
        }
        return *e;
    }
    void put(const Node& n) {  // this is to be n, with what is there already
        if (n.attributes & 0x400) return;  // links to elsewhere
        if (!n.directory()) {
            file = &n;
            return;
        }
        for (auto& c : n.children)
            if (!(c->attributes & 0x400)) child(c->name).put(*c);
    }
};

Entry choose(const Node& image, const std::string& lang, bool edge) {
    Entry root;
    const Node* system = at(image, "Windows/System32");
    if (!system) fail("This edition is not a complete Windows.");
    Entry& sys32 = root.path("Windows/System32");
    for (auto& f : system->children) {
        if (f->directory()) continue;
        const size_t dot = f->name.rfind('.');
        if (dot == std::string::npos) continue;
        const std::string type = lower(f->name.substr(dot + 1));
        if (std::any_of(std::begin(kTypes), std::end(kTypes), [&](const char* t) { return type == t; }))
            sys32.child(f->name).put(*f);
    }
    for (std::string part : kParts) {
        if (const size_t i = part.find("{lang}"); i != std::string::npos) part.replace(i, 6, lang);
        if (const Node* n = at(image, part)) root.path(part).put(*n);
    }
    const char* const kEdge = "Program Files (x86)/Microsoft/Edge";
    if (const Node* n = edge ? at(image, kEdge) : nullptr) root.path(kEdge).put(*n);
    for (const char* user : {"Users/Default/", "Users/user/"})
        for (const char* what : {"NTUSER.DAT", "AppData/Roaming/Microsoft"})
            if (const Node* n = at(image, std::string("Users/Default/") + what)) root.path(std::string(user) + what).put(*n);

    // Every program gets version 6 of the common controls, which also does what version 5 did. Their strings
    // belong to the version. The newest is the last by name.
    if (const Node* sxs = at(image, "Windows/WinSxS")) {
        auto newest = [&](const std::string& start, const std::string& middle, const char* file) {
            const Node* best = nullptr;
            const std::string* name = nullptr;
            for (auto& d : sxs->children) {
                const std::string n = lower(d->name);
                if (n.compare(0, start.size(), start) != 0 || n.find(middle, start.size()) == std::string::npos) continue;
                const Node* f = d->child(file);
                if (f && (!name || d->name > *name)) best = f, name = &d->name;
            }
            return best;
        };
        if (const Node* f = newest("arm64_microsoft.windows.common-controls_6595b64144ccf1df_6.0.", "", "comctl32.dll"))
            sys32.child("comctl32.dll").put(*f);
        for (const std::string& l : {lang, std::string("en-US")})
            if (const Node* f = newest("arm64_microsoft.windows.c..-controls.resources_6595b64144ccf1df_6.0.",
                                       "_" + lower(l) + "_", "comctl32.dll.mui"))
                sys32.child(l).child("comctl32.dll.mui").put(*f);
    }
    // WPF looks for the lists of fonts that make up its own here on every 64-bit Windows.
    if (const Node* wpf = at(image, "Windows/Microsoft.NET/FrameworkArm64/v4.0.30319/WPF"))
        for (auto& f : wpf->children)
            if (const std::string n = lower(f->name); n.size() > 14 && n.compare(n.size() - 14, 14, ".compositefont") == 0)
                root.path("Windows/Microsoft.NET/Framework64/v4.0.30319/WPF").child(f->name).put(*f);
    for (const char* d : kEmpty) root.path(d);
    return root;
}

// A file on its way: opened with its first bytes, checked and closed after the last.
struct Output {
    std::string path;
    const Node* node;
    u64 size;
    std::mutex mu;
    int fd = -1;
    u64 left = 0;

    void write(u64 at, const u8* data, size_t n) {
        {
            std::lock_guard lk(mu);
            if (fd < 0) open_it();
        }
        for (size_t k = 0; k < n;) {
            const ssize_t w = pwrite(fd, data + k, n - k, static_cast<off_t>(at + k));
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) fail(errno == ENOSPC ? "There is not enough space." : "%s cannot be written: %s.", path.c_str(), std::strerror(errno));
            k += static_cast<size_t>(w);
        }
        std::lock_guard lk(mu);
        left -= n;
        if (left) return;
        Sha1Sum sum;
        if (n == size) sum.add(data, n);
        else {
            std::vector<u8> b(1 << 20);
            for (u64 k = 0; k < size;) {
                const ssize_t r = pread(fd, b.data(), b.size(), static_cast<off_t>(k));
                if (r < 0 && errno == EINTR) continue;
                if (r <= 0) fail("%s cannot be read again.", path.c_str());
                sum.add(b.data(), static_cast<size_t>(r));
                k += static_cast<u64>(r);
            }
        }
        if (!(sum.done() == node->hash)) fail("The image is damaged: %s is not what it should be.", node->name.c_str());
        close_it();
    }
    void open_it() {
        fd = open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0) fail("%s cannot be written: %s.", path.c_str(), std::strerror(errno));
    }
    void close_it() {
        const i64 t = static_cast<i64>(node->written) - 116444736000000000;
        if (t > 0) {
            const timespec one{static_cast<time_t>(t / 10000000), static_cast<long>(t % 10000000 * 100)}, both[2] = {one, one};
            futimens(fd, both);
        }
        close(fd);
        fd = -1;
    }
    using i64 = int64_t;
};

void lay_out(const Entry& e, const std::string& path, const Wim& wim, std::vector<std::unique_ptr<Output>>& files) {
    if (e.file) {
        auto o = std::make_unique<Output>();
        o->path = path;
        o->node = e.file;
        o->left = o->size = wim.size_of(e.file->hash);
        files.push_back(std::move(o));
        return;
    }
    if (mkdir(path.c_str(), 0755) != 0 && errno != EEXIST) fail("%s cannot be made: %s.", path.c_str(), std::strerror(errno));
    for (auto& [_, c] : e.below) lay_out(c, path + "/" + c.name, wim, files);
}

// How many chunks may be unpacked at once: each takes its unpacked size, 64 MB in .esd files, and about half of it.
int thread_count() {
    int n = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    if (FILE* f = std::fopen("/proc/meminfo", "r")) {
        char line[200];
        unsigned long long kb = 0;
        while (std::fgets(line, sizeof line, f))
            if (std::sscanf(line, "MemAvailable: %llu", &kb) == 1) n = std::min(n, static_cast<int>(kb / 2 / (100 * 1024)));
        std::fclose(f);
    }
    return std::clamp(n, 1, 16);
}

const Wim::Edition& edition(const Wim& wim, const char* index) {
    for (auto& e : wim.editions())
        if (e.index == std::atoi(index)) {
            if (e.architecture != 12) fail("This edition is not for ARM64. PocketNT needs Windows 11 for Arm.");
            return e;
        }
    fail("The image has no edition %s.", index);
}

void install(const Wim& wim, const char* index, const std::string& out, bool edge) {
    const Wim::Edition& e = edition(wim, index);
    const std::unique_ptr<Node> image = wim.tree(e.index);
    const Entry root = choose(*image, e.language.empty() ? "en-US" : e.language, edge);
    std::vector<std::unique_ptr<Output>> files;
    lay_out(root, out, wim, files);
    u64 total = 0;
    for (auto& f : files) total += f->size;
    struct statvfs fs{};
    if (statvfs(out.c_str(), &fs) == 0) {
        const u64 room = u64(fs.f_bavail) * fs.f_frsize, need = total + files.size() * 2048 + (300u << 20);
        if (room < need) fail("There is not enough space: %llu MB are needed, %llu MB are free.",
                              static_cast<unsigned long long>(need >> 20), static_cast<unsigned long long>(room >> 20));
    }
    std::printf("total %llu\n", static_cast<unsigned long long>(total));
    std::fflush(stdout);
    std::vector<Wim::Wanted> wanted;
    for (auto& f : files) {
        if (!f->size) {
            f->open_it();
            f->close_it();
            continue;
        }
        wanted.push_back({f->node->hash, [o = f.get()](u64 at, const u8* p, size_t n) { o->write(at, p, n); }});
    }
    u64 done = 0;
    auto last = std::chrono::steady_clock::now();
    wim.extract(std::move(wanted), thread_count(), [&](u64 n) {
        done += n;
        const auto now = std::chrono::steady_clock::now();
        if (done == total || now - last > std::chrono::milliseconds(200)) {
            last = now;
            std::printf("done %llu\n", static_cast<unsigned long long>(done));
            std::fflush(stdout);
        }
        return true;
    });
    for (auto& f : files)
        if (f->left) fail("The image is damaged: %s is not whole.", f->node->name.c_str());
}

// Compares by SHA-1 every file below `dir` that the image has too.
void verify(const Wim& wim, const char* index, const std::string& dir) {
    const std::unique_ptr<Node> image = wim.tree(edition(wim, index).index);
    u64 same = 0, other = 0, absent = 0;
    std::function<void(const Node&, const std::string&)> walk = [&](const Node& n, const std::string& path) {
        for (auto& c : n.children) {
            const std::string p = path + "/" + c->name;
            struct stat st{};
            if (c->attributes & 0x400) continue;
            if (lstat(p.c_str(), &st) != 0) {
                ++absent;
                continue;
            }
            if (c->directory()) {
                walk(*c, p);
                continue;
            }
            const int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
            if (fd < 0) continue;
            Sha1Sum sum;
            std::vector<u8> b(1 << 20);
            for (ssize_t r; (r = read(fd, b.data(), b.size())) > 0;) sum.add(b.data(), static_cast<size_t>(r));
            close(fd);
            static const Sha1 none{};
            if (c->hash == none ? st.st_size == 0 : sum.done() == c->hash) ++same;
            else ++other, std::printf("differs %s\n", p.c_str());
        }
    };
    walk(*image, dir);
    std::printf("same %llu, different %llu, not there %llu\n", static_cast<unsigned long long>(same),
                static_cast<unsigned long long>(other), static_cast<unsigned long long>(absent));
}

int run(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "";
    if (!((what == "list" && argc == 3) || ((what == "install" || what == "verify") && argc >= 5))) {
        std::fprintf(stderr, "usage: pntsetup list IMAGE\n       pntsetup install IMAGE EDITION OUT [--edge]\n"
                             "       pntsetup verify IMAGE EDITION DIR\n");
        return 2;
    }
    rlimit files{};
    if (getrlimit(RLIMIT_NOFILE, &files) == 0) {
        files.rlim_cur = std::min<rlim_t>(files.rlim_max, 10000);
        setrlimit(RLIMIT_NOFILE, &files);
    }
    const int fd = std::strcmp(argv[2], "-") == 0 ? 0 : open(argv[2], O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail("%s cannot be opened: %s.", argv[2], std::strerror(errno));
    std::unique_ptr<Source> source;
    if (!open_iso(fd, source)) source = std::make_unique<Source>(fd);
    const Wim wim(std::move(source));
    if (what == "list") {
        for (auto& e : wim.editions())
            std::printf("%d\t%s\t%s\t%s\t%d\t%d\t%s\n", e.index, e.id.c_str(), e.name.c_str(), e.language.c_str(),
                        e.architecture, e.build, e.kind.c_str());
    } else if (what == "install") {
        install(wim, argv[3], argv[4], argc > 5 && std::strcmp(argv[5], "--edge") == 0);
        std::printf("ok\n");
    } else {
        verify(wim, argv[3], argv[4]);
    }
    return 0;
}

}  // namespace
}  // namespace setup

int main(int argc, char** argv) {
    try {
        return setup::run(argc, argv);
    } catch (const setup::Error& e) {
        std::printf("error %s\n", e.text.c_str());
    } catch (const std::exception& e) {
        std::printf("error %s\n", e.what());
    }
    return 1;
}
