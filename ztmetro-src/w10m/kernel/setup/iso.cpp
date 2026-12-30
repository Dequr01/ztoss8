// Finds the Windows image in an ISO file. Microsoft's have the UDF file system (ECMA-167, OSTA UDF 1.02), since
// their image is larger than ISO 9660 allows.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "image.hpp"

namespace setup {

Source::Source(int fd) : fd_(fd) {
    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) fail("The file cannot be read from where it is. Copy it to the phone first.");
    size_ = static_cast<u64>(st.st_size);
    parts_.push_back({0, size_});
}

Source::Source(int fd, std::vector<Extent> parts) : fd_(fd), parts_(std::move(parts)) {
    for (auto& p : parts_) size_ += p.size;
}

void Source::read(u64 at, void* to, size_t n) const {
    if (at > size_ || n > size_ - at) fail("The image is not complete.");
    auto* out = static_cast<u8*>(to);
    for (const Extent& p : parts_) {
        if (at >= p.size) {
            at -= p.size;
            continue;
        }
        while (n && at < p.size) {
            const ssize_t got = pread(fd_, out, static_cast<size_t>(std::min<u64>(n, p.size - at)), static_cast<off_t>(p.at + at));
            if (got < 0 && errno == EINTR) continue;
            if (got < 0) fail("The image cannot be read: %s.", std::strerror(errno));
            if (!got) fail("The image is not complete.");
            out += got, at += static_cast<u64>(got), n -= static_cast<size_t>(got);
        }
        at = 0;
        if (!n) return;
    }
}

namespace {

constexpr u32 kSector = 2048;

struct Udf {
    const Source& disk;
    u64 partition = 0;  // where it begins, in bytes

    std::vector<u8> sector(u64 at) const {
        std::vector<u8> b(kSector);
        disk.read(at, b.data(), b.size());
        return b;
    }

    struct File {
        u64 size = 0;
        std::vector<Source::Extent> parts;
        std::vector<u8> small;  // contents that are kept with the entry
        bool inside = false;
    };

    File entry(u32 block) const {
        const std::vector<u8> e = sector(partition + u64(block) * kSector);
        const int tag = le16(e.data());
        if (tag != 261 && tag != 266) fail("The ISO file is damaged.");
        const size_t head = tag == 261 ? 176 : 216;
        const u32 extra = le32(e.data() + head - 8), list = le32(e.data() + head - 4);
        if (extra > kSector - head || list > kSector - head - extra) fail("The ISO file is damaged.");
        const int kind = le16(e.data() + 34) & 7;
        File f;
        f.size = le64(e.data() + 56);
        const u8* p = e.data() + head + extra;
        if (kind == 3) {
            f.inside = true;
            f.small.assign(p, p + list);
            return f;
        }
        if (kind > 1) fail("The ISO file is of a kind that is not known here.");
        const size_t step = kind == 0 ? 8 : 16;
        std::vector<u8> more(p, p + list);
        u64 left = f.size;
        for (size_t i = 0; i + step <= more.size() && left; i += step) {
            const u32 len = le32(more.data() + i), size = len & 0x3FFFFFFF, at = le32(more.data() + i + 4);
            if (len >> 30 == 3) {  // the list goes on elsewhere
                std::vector<u8> next = sector(partition + u64(at) * kSector);
                const u32 n = le32(next.data() + 20);
                if (le16(next.data()) != 258 || n > kSector - 24 || f.parts.size() > 100000) fail("The ISO file is damaged.");
                more.assign(next.begin() + 24, next.begin() + 24 + n);
                i = static_cast<size_t>(0) - step;
                continue;
            }
            if (!size) break;
            const u64 n = std::min<u64>(size, left);
            f.parts.push_back({partition + u64(at) * kSector, n});
            left -= n;
        }
        if (left) fail("The ISO file is damaged.");
        return f;
    }

    // The block of an entry in a directory; 0 if there is none.
    u32 find(int fd, const File& dir, const std::string& name) const {
        std::vector<u8> d = dir.small;
        if (!dir.inside) {
            if (dir.size > (1 << 24)) fail("The ISO file is damaged.");
            d.resize(static_cast<size_t>(dir.size));
            Source(fd, dir.parts).read(0, d.data(), d.size());
        }
        for (size_t i = 0; i + 38 <= d.size();) {
            const u8* p = d.data() + i;
            if (le16(p) != 257) break;
            const size_t length = p[19], use = le16(p + 36), from = 38 + use;
            if (i + from + length > d.size()) break;
            std::string n;
            if (length > 1 && p[from] == 8) n.assign(reinterpret_cast<const char*>(p + from + 1), length - 1);
            if (length > 1 && p[from] == 16)
                for (size_t k = 1; k + 1 < length; k += 2) n += p[from + k] ? '?' : static_cast<char>(p[from + k + 1]);
            if (!(p[18] & 0x0C) && same_name(n, name)) return le32(p + 24);
            i += (from + length + 3) & ~size_t(3);
        }
        return 0;
    }
};

}  // namespace

bool open_iso(int fd, std::unique_ptr<Source>& found) {
    const Source disk(fd);
    if (disk.size() < 257 * u64(kSector)) return false;
    Udf u{disk};
    std::vector<u8> a = u.sector(256 * u64(kSector));
    if (le16(a.data()) != 2) {
        // Without UDF there may still be a disk, with nothing on it that is of use.
        a = u.sector(16 * u64(kSector));
        if (std::memcmp(a.data() + 1, "CD001", 5) == 0) fail("There is no Windows on this ISO file.");
        return false;
    }
    u32 volume = 0;
    bool have = false;
    const u32 from = le32(a.data() + 20), count = le32(a.data() + 16) / kSector;
    for (u32 i = 0; i < std::min(count, 64u); ++i) {
        const std::vector<u8> d = u.sector((u64(from) + i) * kSector);
        const int tag = le16(d.data());
        if (tag == 8) break;
        if (tag == 5) u.partition = u64(le32(d.data() + 188)) * kSector;
        if (tag == 6) {
            if (d[440] != 1) fail("The ISO file is of a kind that is not known here.");
            volume = le32(d.data() + 248 + 4);
            have = true;
        }
    }
    if (!have || !u.partition) fail("The ISO file is damaged.");
    const std::vector<u8> set = u.sector(u.partition + u64(volume) * kSector);
    if (le16(set.data()) != 256) fail("The ISO file is damaged.");
    const Udf::File root = u.entry(le32(set.data() + 400 + 4));
    const u32 sources = u.find(fd, root, "sources");
    if (!sources) fail("There is no Windows on this ISO file.");
    const Udf::File dir = u.entry(sources);
    for (const char* name : {"install.wim", "install.esd"})
        if (u32 block = u.find(fd, dir, name)) {
            Udf::File f = u.entry(block);
            found = std::make_unique<Source>(fd, std::move(f.parts));
            return true;
        }
    if (u.find(fd, dir, "install.swm")) fail("Windows is split into several files on this ISO file. Use one from Microsoft.");
    fail("There is no Windows on this ISO file.");
}

}  // namespace setup
