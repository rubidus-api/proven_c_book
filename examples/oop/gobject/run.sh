#!/bin/sh
# bench.c 를 GLib 의 GObject 와 함께 빌드해 돌린다. 개발 파일의 자리는 pkg-config 가 알려 준다.
# 따로 두었다면 GLIB_CFLAGS · GLIB_LIBS 환경 변수가 먼저다. 없으면 건너뛴다고 *소리 내어* 알린다.
set -eu
cd "$(dirname "$0")"
cc=${CC:-gcc}
cflags=${GLIB_CFLAGS:-$(pkg-config --cflags gobject-2.0 2>/dev/null || true)}
libs=${GLIB_LIBS:-$(pkg-config --libs gobject-2.0 2>/dev/null || true)}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM
if [ -z "$libs" ] || ! printf '#include <glib-object.h>\nint main(void){return 0;}\n' |
        $cc -x c -std=c23 $cflags -c - -o "$tmp/probe.o" 2>/dev/null; then
    echo "(skipping this example: no GLib development files)"
    exit 0
fi
# 줄 수: 빈 줄과 // 주석 줄을 뺀 줄
lines() { grep -v -e '^[[:space:]]*$' -e '^[[:space:]]*//' "$1" | wc -l | tr -d ' '; }
echo "lines that define one kind"
echo "  table    : $(lines table_type.h)"
echo "  GObject  : $(lines gobject_type.h)"
# shellcheck disable=SC2086
$cc -std=c23 -O2 -Wall -Wextra -Werror $cflags bench.c -o "$tmp/bench" $libs
"$tmp/bench"
