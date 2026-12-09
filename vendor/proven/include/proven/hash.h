/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_HASH_H
#define PROVEN_HASH_H

/**
 * @file hash.h
 * @brief Hashing, by use case.
 *
 * There is no single "hash" - the right function depends entirely on what you are doing
 * with the result, and picking the wrong one is how you get either a slow program or an
 * insecure one. This module offers exactly one primitive per job, so the choice is made
 * for you once you know the job:
 *
 * | You are... | Use | Why not the others |
 * |---|---|---|
 * | hashing keys into YOUR OWN hash table, trusted input | `proven_hash_bytes` (FNV-1a) | fast; a cryptographic hash would be 50x slower for no benefit |
 * | hashing keys from UNTRUSTED input into a table | `proven_hash_keyed` (SipHash-2-4) | FNV lets an attacker collide every key into one bucket and turn your O(1) table into O(n^2) |
 * | checking data did not get CORRUPTED in transit or on disk | `proven_crc32` | a checksum, not a hash; interoperates with gzip/zlib/PNG, which all use this exact CRC |
 * | the same, for xz's check or a longer CRC | `proven_crc64` | CRC-64/XZ (ECMA-182), as xz and its `.xz` files carry it |
 * | fingerprinting content: dedup, content-addressing, "are these two files the same" | `proven_sha256` - in proven_crypto's `sha2.h` since v0.113.0 | the only one safe against a deliberately-constructed collision |
 *
 * The line that matters most: **CRC-32 and FNV are not security functions.** They detect
 * accident, not attack. Do not use them to decide whether two things are "the same" when
 * someone might benefit from fooling you - that is what `proven_sha256` (`sha2.h`) is for.
 *
 * Every function here is byte-exact and platform-independent: the same input gives the same
 * output on a 32-bit target, a 64-bit target, big-endian or little-endian. A hash you
 * persist or send over a wire has to be, or it is not a fingerprint of the content - it is a
 * fingerprint of the machine.
 *
 * These are all published, royalty-free algorithms (FNV: public domain; SipHash: CC0;
 * CRC-32/IEEE: public domain), implemented here from their
 * specifications and checked against each one's official known-answer vectors.
 */

#include "types.h"
#include "memory.h"

// -----------------------------------------------------------------------------
// Non-cryptographic: for your own hash tables
// -----------------------------------------------------------------------------

/**
 * @brief FNV-1a, 64-bit. Fast, well-distributed, and NOT secure. For hashing keys into
 *        your own table when the input is trusted.
 *
 * This is the same family `map` uses internally. Exposed because a caller building its own
 * open-addressed table, or deduplicating a batch of trusted blobs, should not have to
 * reach for a cryptographic digest (slow) or hand-roll a mixer (a coin-flip on quality).
 *
 * @warning An attacker who chooses the input can make every value collide. If the bytes
 *          come from outside your program - request headers, file names, network data -
 *          use proven_hash_keyed instead. The cost of guessing wrong here is a table that
 *          degrades to a linked list under load, on purpose, at a time of the attacker's
 *          choosing.
 */
[[nodiscard]]
proven_u64 proven_hash_bytes(proven_mem_view_t data);

/**
 * @brief SipHash-2-4, keyed. A fast hash an attacker cannot predict without the key.
 *
 * The same job as proven_hash_bytes - hashing keys into a table - but for input you do not
 * control. With a per-process random `key`, an attacker cannot construct keys that all land
 * in one bucket, because they cannot compute the hash without the key. This is the function
 * Python, Rust, and the Linux kernel reach for to make their hash tables safe by default.
 *
 * @param key A 16-byte secret. Choose it once at startup from a real source of randomness
 *            and keep it for the process's lifetime; a fixed or guessable key defeats the
 *            entire point. The library does not pick it for you, because where your entropy
 *            comes from is your decision to make, not one to have made silently.
 */
[[nodiscard]]
proven_u64 proven_hash_keyed(proven_mem_view_t data, const proven_byte_t key[16]);

// -----------------------------------------------------------------------------
// Checksum: for detecting corruption
// -----------------------------------------------------------------------------

/**
 * @brief CRC-32 (IEEE 802.3, the one gzip/zlib/PNG use). A checksum for accidental damage.
 *
 * Answers "did these bytes get mangled in transit or on disk?" - a flipped bit, a truncated
 * transfer, a bad sector. It is good at that and interoperates with the enormous amount of
 * existing data that carries this exact CRC.
 *
 * @warning It is trivial to construct two different inputs with the same CRC-32. It detects
 *          accidents, never attacks. If the question is "did someone TAMPER with this",
 *          the answer is proven_sha256, not this.
 */
[[nodiscard]]
proven_u32 proven_crc32(proven_mem_view_t data);

/**
 * @brief Streaming CRC-32: fold more bytes into a running value.
 *
 * Start from 0 for the first chunk, feed the result back in for each subsequent chunk, and
 * the final value equals proven_crc32 over the concatenation. For checksumming a stream you
 * cannot hold in memory all at once.
 *
 * @param crc  The running value; 0 to begin.
 * @param data The next chunk.
 */
[[nodiscard]]
proven_u32 proven_crc32_update(proven_u32 crc, proven_mem_view_t data);

/**
 * @brief CRC-64/XZ of a byte range (since v0.120.0).
 *
 * ECMA-182's polynomial, reflected (0xC96C5795D7870F42), with the register started and ended
 * inverted: the check xz writes into `.xz` files. "123456789" gives 0x995DC9BBDF1939FA. Like
 * CRC-32 it detects accidents, never attacks.
 *
 * Where the processor has a carry-less multiply (PCLMULQDQ, PMULL), long inputs are folded with
 * it, as for CRC-32; the result is the same on every target.
 */
[[nodiscard]]
proven_u64 proven_crc64(proven_mem_view_t data);

/**
 * @brief Streaming CRC-64/XZ: start from 0, feed each result back in; the final value equals
 *        proven_crc64 over the concatenation (since v0.120.0).
 */
[[nodiscard]]
proven_u64 proven_crc64_update(proven_u64 crc, proven_mem_view_t data);

#endif /* PROVEN_HASH_H */
