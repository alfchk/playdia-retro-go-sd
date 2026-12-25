#ifndef __CHDCONFIG_H__
#define __CHDCONFIG_H__

/* Playdia: raw 2352-byte sectors rebuilt whole. Left undefined on purpose, as the
 * code tests them with #ifdef: WANT_SUBCODE (the disc never uses it, and it costs
 * a zlib window per codec), NEED_CACHE_HUNK, VERIFY_BLOCK_CRC, HAVE_ZSTD. */
#define WANT_RAW_DATA_SECTOR    1

#endif
