#!/bin/sh
# Measures sizes and times case by case. Times are ratios only --- they differ by machine and run.
# pkg-config tells where the development files are. If you keep them elsewhere, the variables
# <NAME>_CFLAGS and <NAME>_LIBS (such as PY_CFLAGS, PY_LIBS) win. A missing case is skipped *out loud*.
set -eu
cd "$(dirname "$0")"
cc=${CC:-gcc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM

# measure <source> <variable prefix> <pkg-config name> <label>
measure() {
    eval "cf=\${$2_CFLAGS:-}; lb=\${$2_LIBS:-}"
    [ -n "$cf" ] || cf=$(pkg-config --cflags "$3" 2>/dev/null || true)
    [ -n "$lb" ] || lb=$(pkg-config --libs "$3" 2>/dev/null || true)
    # shellcheck disable=SC2086
    if [ -z "$lb" ] || ! $cc -std=gnu23 -E $cf "$1" >/dev/null 2>&1; then
        echo "($4: skipped, no development files)"
        return 0
    fi
    # shellcheck disable=SC2086
    $cc -std=gnu23 -O2 -Wall -Wextra -Werror $cf "$1" -o "$tmp/a.out" $lb
    "$tmp/a.out"
}

measure cpython.c PY python3-embed CPython
measure sqlite.c SQLITE sqlite3 SQLite
measure openssl.c OPENSSL libcrypto OpenSSL
measure xt.c XT xt Xt

# Objective-C: needs its own compiler and runtime. Ask first whether they exist; if they do, a failure is a failure
objcc=${OBJC:-clang}
# objc/runtime.h sits in GCC's own folder, unknown to Clang. Searched last, so it hides none of Clang's headers
objcf="-fobjc-runtime=gcc ${OBJC_CFLAGS:--idirafter $(gcc -print-file-name=include 2>/dev/null)}"
objlb=${OBJC_LIBS:--lobjc}
printf '#include <objc/runtime.h>\nint main(void){return objc_getClass("X") != 0;}\n' >"$tmp/probe.m"
# shellcheck disable=SC2086
if $objcc $objcf "$tmp/probe.m" -o "$tmp/probe" $objlb 2>/dev/null; then
    # shellcheck disable=SC2086
    $objcc $objcf -O2 -Wall -Wextra -Werror objc.m -o "$tmp/objc" $objlb
    "$tmp/objc"
else
    echo "(Objective-C: skipped, no compiler or runtime)"
fi

# COM: emit assembly only with a Windows cross compiler and read the constants
wcc=${MINGW_CC:-x86_64-w64-mingw32-gcc}
if command -v "$wcc" >/dev/null 2>&1; then
    "$wcc" -std=gnu23 -S com.c -o "$tmp/com.s"
    size() { sed -n "/^$1:/,/\.long/s/.*\.long[[:space:]]*//p" "$tmp/com.s"; }
    echo "COM (x64 Windows headers, compile only)"
    echo "  object head lpVtbl          : $(size com_head) bytes"
    echo "  tables IUnknown / IStream   : $(size com_iunknown_table) / $(size com_istream_table) bytes"
else
    echo "(COM: skipped, no Windows cross compiler)"
fi
