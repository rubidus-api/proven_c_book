/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_CONFIG_H
#define PROVEN_CONFIG_H

#include "proven/float_config.h"

/*
 * Compile-time feature switches for the proven library.
 *
 * PROVEN_HARDENED extends selected debug-style validation into release builds
 * when explicitly enabled by the caller. The default remains off.
 */
#ifndef PROVEN_HARDENED
#define PROVEN_HARDENED 0
#endif

/*
 * PROVEN_CRC32_SMALL selects the CRC-32 tables. 0 (the default): slicing-by-8, eight 256-entry
 * tables (8 KiB of read-only data), about 5x faster on long inputs. 1: the single 1 KiB table,
 * one byte per step, for a target whose flash budget matters more. The output is identical.
 */
#ifndef PROVEN_CRC32_SMALL
#define PROVEN_CRC32_SMALL 0
#endif

/*
 * PROVEN_CRC64_SMALL does the same for CRC-64: 0 (the default) slicing-by-8 (16 KiB of
 * read-only data), 1 the single 2 KiB table. It follows PROVEN_CRC32_SMALL unless set itself.
 */
#ifndef PROVEN_CRC64_SMALL
#define PROVEN_CRC64_SMALL PROVEN_CRC32_SMALL
#endif

/*
 * PROVEN_HTTP_STREAM_CHECKS finds handlers' mistakes in the event-driven HTTP server, for a debug
 * build (RFC-0060). 1: a proven_http_stream_t used after its on_done, and a body given to
 * proven_http_stream_respond_borrowed that changed before on_done, are proven_panic. The server
 * keeps the last 256 finished streams to know them by, and reads a lent body twice. 0 (the
 * default): none of it is compiled. The library's own setting: define it when compiling the library.
 */
#ifndef PROVEN_HTTP_STREAM_CHECKS
#define PROVEN_HTTP_STREAM_CHECKS 0
#endif

#endif /* PROVEN_CONFIG_H */
