#!/bin/sh
# 사례마다 크기와 시간을 잰다. 시간은 배수만 적는다 --- 기계와 회차마다 다르다.
# 개발 파일의 자리는 pkg-config 가 알려 준다. 따로 두었다면 PY_CFLAGS · PY_LIBS 처럼
# <이름>_CFLAGS · <이름>_LIBS 환경 변수가 먼저다. 없는 사례는 건너뛴다고 *소리 내어* 알린다.
set -eu
cd "$(dirname "$0")"
cc=${CC:-gcc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM

# measure <원본> <환경 변수 머리> <pkg-config 이름> <이름표>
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

# Objective-C: 컴파일러와 런타임이 따로 필요하다. 있는지 먼저 묻고, 있으면 실패는 실패다
objcc=${OBJC:-clang}
# objc/runtime.h 는 GCC 의 폴더에 있어 Clang 이 모른다. 맨 뒤에 찾게 해 Clang 자신의 헤더를 가리지 않는다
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

# COM: 윈도용 교차 컴파일러로 어셈블리만 내어 상수를 읽는다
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
