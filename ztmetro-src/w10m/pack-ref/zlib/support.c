/* What deflate.c needs from the rest of zlib. The sums are for wrappers that are not used here. */
#include <stdlib.h>
#include "zutil.h"
z_const char *const z_errmsg[10] = {"", "", "", "", "", "", "", "", "", ""};
voidpf ZLIB_INTERNAL zcalloc(voidpf opaque, unsigned items, unsigned size) { (void)opaque; return calloc(items, size); }
void ZLIB_INTERNAL zcfree(voidpf opaque, voidpf p) { (void)opaque; free(p); }
uLong ZEXPORT adler32(uLong a, const Bytef *b, uInt n) { (void)b; (void)n; return a; }
uLong ZEXPORT crc32(uLong a, const Bytef *b, uInt n) { (void)b; (void)n; return a; }
uLong ZEXPORT crc32_z(uLong a, const Bytef *b, z_size_t n) { (void)b; (void)n; return a; }
