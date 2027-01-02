proven vendored snapshot: v0.154.1 (2027-01-01, from local proven_c_lib 7dbe4704)

Contents: proven_base of that release (`include/`, `src/proven/`, `platform/`) and the four modules the
book's examples use, with `LICENSE` and `THIRD_PARTY_NOTICES.md`:

- proven_io (`io/`): byte streams, standard streams, console and memory mapping;
- proven_fmt (`fmt/`): formatting, scanning and number conversion;
- proven_float (`float/`): decimal text to and from binary64;
- proven_fs (`fs/`): paths and files, with its own platform layer in `fs/platform/`.

Until v0.136.0 these four were part of proven_base. Upstream ships more libraries in the same tree under
the same version, and this book uses none of them, so they are left out: proven_crypto (`crypto/`),
proven_codec (`codec/`), proven_net (`net/`), proven_math (`math/`), proven_locale (`locale/`),
proven_regex (`regex/`), proven_proc (`proc/`) and proven_db (`db/`). The modules' tests are left out too.

Every file here is byte-for-byte the upstream file. `include/proven.h` includes the umbrella headers
of the other libraries only when they are on the include path (`__has_include`), so it needs no
change. `THIRD_PARTY_NOTICES.md` also describes material that lives only in the left-out libraries
(the RFC 7932 Brotli tables in `codec/`, CORE-MATH in `math/`, CLDR and the Umm al-Qura month lengths
in `locale/`); it is kept whole. The Unicode Character Database notice applies to a file shipped here
(`src/proven/unicode_tables.h`). `include/proven/alias_xcv.h` defines aliases for functions of the
left-out libraries; they are macros only and nothing here uses them.
