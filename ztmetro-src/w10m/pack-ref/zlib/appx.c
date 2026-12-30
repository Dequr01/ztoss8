/* Compresses as the tools did that made the appx packages. The one for the files is zlib before 1.2.6 with a full
 * flush every 64 KB; the one that adds the signature is plain zlib. */
#include <string.h>
#include "zlib.h"

typedef int (*appx_write)(void *to, const unsigned char *data, size_t n);

/* Returns 0, or what `write` returned to stop, or -1 when zlib fails. */
int appx_deflate(const unsigned char *data, size_t n, int level, int flush, appx_write write, void *to) {
    unsigned char out[32768];
    z_stream s;
    memset(&s, 0, sizeof s);
    if (deflateInit2(&s, level, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return -1;
    int result = 0;
    size_t at = 0;
    for (int last = 0; !last && !result;) {
        size_t part = n - at < 65536 ? n - at : 65536;
        last = part == 0;
        s.next_in = (z_const Bytef *)(data + at);
        s.avail_in = (uInt)part;
        at += part;
        do {
            s.next_out = out;
            s.avail_out = sizeof out;
            int e = deflate(&s, last ? Z_FINISH : flush ? Z_FULL_FLUSH : Z_NO_FLUSH);
            if (e == Z_STREAM_ERROR) result = -1;
            size_t have = sizeof out - s.avail_out;
            if (!result && have) result = write(to, out, have);
        } while (s.avail_out == 0 && !result);
    }
    deflateEnd(&s);
    return result;
}
