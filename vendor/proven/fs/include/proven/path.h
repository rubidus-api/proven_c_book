/* SPDX-License-Identifier: MIT */
#ifndef PROVEN_PATH_H
#define PROVEN_PATH_H

/**
 * @file path.h
 * @brief Cross-platform path & namespace algebra (RFC-0078 phase 1).
 *
 * Pure computation, freestanding-available (zero OS calls, zero libc headers).
 * Modeled on POSIX path rules and Microsoft .NET File Path Formats:
 * - Unifies `/` and `\` under Windows or host-on-Windows rules, while keeping `\`
 *   an ordinary filename byte under strict POSIX mode.
 * - Classifies Windows DOS drive (`C:\...`, `C:rel`), current-drive rooted (`\dir`),
 *   UNC (`\\server\share`), device (`\\.\...`), and normalization-skipping extended
 *   paths (`\\?\C:\...`, `\\?\UNC\server\share\...`).
 * - Detects NTFS Alternate Data Streams (`:stream`), reserved DOS device names,
 *   trailing dots/spaces, and builds validated >260-char `\\?\` extended paths.
 *
 * NOTE ON SECURITY: Lexical path normalization NEVER replaces handle-based
 * confinement (`proven_fs_dirh_t` / `proven_fs_scope_t`) on disk, because symlinks,
 * junctions, mount points, 8.3 short names, and hard links create filesystem aliases
 * invisible to string inspection alone.
 */

#include "proven/types.h"
#include "proven/error.h"
#include "proven/allocator.h"
#include "proven/u8str.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Byte length threshold at or above which Windows paths request `\\?\` prefixing. */
#define PROVEN_PATH_WIN_EXTENDED_THRESHOLD ((proven_size_t)248)

/** @brief Maximum UTF-16 code units supported by Windows `\\?\` extended-length paths. */
#define PROVEN_PATH_WIN_MAX_UTF16 ((proven_size_t)32767)

/** @brief Standard single filename component limit in bytes (`PROVEN_PATH_NAME_MAX`). */
#define PROVEN_PATH_NAME_MAX ((proven_size_t)255)

/** @brief Path syntax interpretation rule. */
typedef enum {
    PROVEN_PATH_STYLE_HOST = 0, /**< WINDOWS on Win32 targets, POSIX elsewhere */
    PROVEN_PATH_STYLE_POSIX,    /**< '/' only separator; '\\' and ':' are normal bytes */
    PROVEN_PATH_STYLE_WINDOWS   /**< Both '/' and '\\' separators; Windows/UNC/\\?\\ namespaces */
} proven_path_style_t;

/** @brief Structural namespace kind of a path (Microsoft .NET File Path Formats + POSIX). */
typedef enum {
    PROVEN_PATH_KIND_INVALID = 0,     /**< Empty, embedded NUL, invalid UTF-8, or malformed UNC/device */
    PROVEN_PATH_KIND_RELATIVE,        /**< "a/b.txt", ".\a" */
    PROVEN_PATH_KIND_POSIX_ABS,       /**< "/usr/bin" */
    PROVEN_PATH_KIND_WIN_ROOTED,      /**< "\dir" or "/dir" (Windows current-drive root) */
    PROVEN_PATH_KIND_WIN_DRIVE_ABS,   /**< "C:\dir" or "C:/dir" */
    PROVEN_PATH_KIND_WIN_DRIVE_REL,   /**< "C:dir" (drive-relative: resolved against per-drive cwd) */
    PROVEN_PATH_KIND_WIN_UNC,         /**< "\\server\share\dir" or "//server/share/dir" */
    PROVEN_PATH_KIND_WIN_DEVICE,      /**< "\\.\..." (Win32 device namespace) */
    PROVEN_PATH_KIND_WIN_EXTENDED,    /**< "\\?\C:\..." or "\\?\Volume{...}\" (skips OS normalization) */
    PROVEN_PATH_KIND_WIN_EXTENDED_UNC /**< "\\?\UNC\server\share\..." (skips OS normalization) */
} proven_path_kind_t;

/** @brief Zero-allocation structural decomposition of a path view. */
typedef struct {
    proven_path_kind_t  kind;
    proven_u8str_view_t root;       /**< Root prefix ("/", "C:\\", "\\\\server\\share", "\\\\?\\C:\\", etc.) */
    proven_u8str_view_t server;     /**< UNC server name (UNC / EXTENDED_UNC only) */
    proven_u8str_view_t share;      /**< UNC share name (when present) */
    proven_u8str_view_t rest;       /**< Components after root (without leading root separators) */
    bool                has_stream; /**< True if an NTFS Alternate Data Stream `:` suffix exists in `rest` */
    proven_u8str_view_t stream;     /**< Slice from first `:` inside `rest` when `has_stream` is true */
} proven_path_parts_t;

/** @brief Behavior flags for `proven_path_normalize`. */
typedef enum {
    PROVEN_PATH_NORM_DEFAULT           = 0u,
    PROVEN_PATH_NORM_BACKSLASH         = 1u << 0, /**< Emit `\\` separators instead of `/` */
    PROVEN_PATH_NORM_REJECT_ESCAPE     = 1u << 1, /**< Return PROVEN_ERR_OUT_OF_BOUNDS if `..` climbs past root or start */
    PROVEN_PATH_NORM_KEEP_TRAILING_SEP = 1u << 2  /**< Preserve a non-root trailing separator */
} proven_path_norm_flags_t;

/** @brief True if byte `c` is a path separator under `style`. */
[[nodiscard]]
bool proven_path_is_sep(proven_byte_t c, proven_path_style_t style);

/** @brief Classify `path` into its namespace kind, root, UNC parts, rest, and NTFS ADS slice. */
[[nodiscard]]
proven_path_parts_t proven_path_classify(proven_u8str_view_t path, proven_path_style_t style);

/** @brief True if `path` is fully anchored (POSIX_ABS, WIN_DRIVE_ABS, WIN_UNC, WIN_DEVICE, WIN_EXTENDED*). */
[[nodiscard]]
bool proven_path_is_absolute(proven_u8str_view_t path, proven_path_style_t style);

/** @brief Parent directory view (preserves root, drops trailing non-root separators). */
[[nodiscard]]
proven_u8str_view_t proven_path_dirname(proven_u8str_view_t path, proven_path_style_t style);

/** @brief Final component after the last separator (empty for root-only paths such as "/" or "C:\\"). */
[[nodiscard]]
proven_u8str_view_t proven_path_basename(proven_u8str_view_t path, proven_path_style_t style);

/** @brief Extension including leading `.` of basename (empty for ".hidden" or trailing "."). */
[[nodiscard]]
proven_u8str_view_t proven_path_ext(proven_u8str_view_t path, proven_path_style_t style);

/** @brief Basename with `proven_path_ext` stripped. */
[[nodiscard]]
proven_u8str_view_t proven_path_stem(proven_u8str_view_t path, proven_path_style_t style);

/**
 * @brief Lexical path comparison (never checks on-disk aliases).
 *
 * Under WINDOWS style, compares ASCII letters case-insensitively and treats `/` and `\\`
 * as identical. Ignores doubled separators and trailing non-root separators.
 */
[[nodiscard]]
bool proven_path_same_lexical(proven_u8str_view_t a, proven_u8str_view_t b, proven_path_style_t style);

/**
 * @brief Lexically normalize `path` into `*out` (`*out` untouched on error).
 *
 * Already-verbatim `\\?\` / `\\?\UNC\` paths are copied verbatim because Windows object
 * lookup skips normalization on them; use `proven_path_win_to_extended` when upgrading a
 * standard DOS/UNC path into a normalized `\\?\` path.
 *
 * Under WINDOWS style a relative path stays relative: where dropping `.` or `x/..` would leave a name
 * that reads as a drive in front (`./C:/y`), `./` is kept.
 */
[[nodiscard]]
proven_err_t proven_path_normalize(
    proven_allocator_t alloc,
    proven_u8str_view_t path,
    proven_path_style_t style,
    unsigned flags,
    proven_u8str_t *out);

/**
 * @brief Join relative subpath `rel` onto `base` into `*out` (`*out` untouched on error).
 *
 * Unlike `os.path.join` / `Path.Combine`, a non-relative `rel` (leading `/`, `\\`, or `X:`)
 * is rejected with `PROVEN_ERR_INVALID_ARG` rather than silently discarding `base`; so is a
 * join that would be no path (`\\?\UNC\` and `server`: a server without its share).
 */
[[nodiscard]]
proven_err_t proven_path_join(
    proven_allocator_t alloc,
    proven_u8str_view_t base,
    proven_u8str_view_t rel,
    proven_path_style_t style,
    proven_u8str_t *out);

/**
 * @brief Compute a normalized relative path from `base` directory to `target`.
 *
 * Both paths must share the same lexical root (or both be relative). Fails with
 * `PROVEN_ERR_INVALID_ARG` across distinct drives or UNC shares.
 */
[[nodiscard]]
proven_err_t proven_path_relative(
    proven_allocator_t alloc,
    proven_u8str_view_t base,
    proven_u8str_view_t target,
    proven_path_style_t style,
    proven_u8str_t *out);

/**
 * @brief Validate a single filename component against `style` rules.
 *
 * POSIX rejects empty, `.`, `..`, `/`, embedded NUL, invalid UTF-8, and >255 bytes.
 * WINDOWS additionally rejects `\\`, `:`, `*`, `?`, `"`, `<`, `>`, `|`, control bytes
 * (< 0x20), trailing `.` or space, and reserved DOS device names (`CON`..`LPT9`, even
 * with extensions or spaces before the dot such as `"CON .txt"`).
 */
[[nodiscard]]
bool proven_path_name_ok(proven_u8str_view_t name, proven_path_style_t style);

/**
 * @brief Sanitize a filename (or path basename) into a portable safe filename in `out`.
 *
 * Replaces disallowed characters, strips leading spaces and trailing dots/spaces, avoids
 * DOS device names (`CONIN$`, `CONOUT$` and `COM`/`LPT` with a superscript digit among them),
 * and truncates safely on UTF-8 boundaries while preserving an extension up to 16 bytes. Never NUL-terminates (per RFC-0077); writes byte length to `*out_len`.
 */
[[nodiscard]]
proven_err_t proven_path_safe_name(
    proven_u8str_view_t name,
    proven_byte_t *out,
    proven_size_t cap,
    proven_size_t *out_len);

/**
 * @brief True if an absolute Windows DOS/UNC `path` should use `\\?\` extended form.
 *
 * Returns true for paths `>= PROVEN_PATH_WIN_EXTENDED_THRESHOLD` (248 bytes) or paths
 * containing components with trailing `.` / space or reserved DOS device names. Returns
 * false for already-prefixed `\\?\` / `\\.\` paths or non-absolute paths.
 */
[[nodiscard]]
bool proven_path_win_wants_extended(proven_u8str_view_t path);

/**
 * @brief Convert an absolute Windows DOS (`C:\...`) or UNC (`\\server\share\...`) path to
 *        normalized `\\?\` / `\\?\UNC\` backslash form.
 *
 * Normalizes `.` / `..` segments BEFORE adding `\\?\` (because kernel `\\?\` skips OS
 * normalization). When `!allow_odd_components`, rejects ADS `:`, trailing `.`/space,
 * reserved DOS device names, and `\\.\` device paths with `PROVEN_ERR_INVALID_ARG`. Enforces
 * `PROVEN_PATH_WIN_MAX_UTF16` (32,767 code units -> `PROVEN_ERR_OUT_OF_BOUNDS`).
 */
[[nodiscard]]
proven_err_t proven_path_win_to_extended(
    proven_allocator_t alloc,
    proven_u8str_view_t path,
    bool allow_odd_components,
    proven_u8str_t *out);

#ifdef __cplusplus
}
#endif

#endif /* PROVEN_PATH_H */
