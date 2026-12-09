proven vendored snapshot: v0.130.0 (2026-12-06, from local proven_c_lib b6738dd5)

Contents: proven_base of that release (`include/`, `src/proven/`, `platform/`) with `LICENSE` and
`THIRD_PARTY_NOTICES.md`. Upstream ships five more libraries in the same tree under the same version,
and this book uses none of them, so they are left out:

- proven_crypto (`crypto/`): SHA-2, HMAC, AES, AEAD, key exchange, signing, DER, X.509;
- proven_codec (`codec/`): DEFLATE with zlib and gzip framing, Zstandard, Brotli;
- proven_net (`net/`): the network layer;
- proven_math (`math/`): binary64 and binary32 arithmetic and math.h's functions, the same bits on
  every target;
- proven_locale (`locale/`): calendars, locales, plural forms, messages and collation.

Every file here is byte-for-byte the upstream file. `include/proven.h` includes the umbrella headers
of the left-out libraries only when they are on the include path (`__has_include`), so it needs no
change. `THIRD_PARTY_NOTICES.md` also describes material that lives only in the left-out libraries
(the RFC 7932 Brotli tables in `codec/`, CORE-MATH in `math/`, CLDR and the Umm al-Qura month lengths
in `locale/`); it is kept whole. The Unicode Character Database notice applies to a file shipped here
(`src/proven/unicode_tables.h`). `include/proven/alias_xcv.h` defines aliases for functions of the
left-out libraries; they are macros only and nothing here uses them.
