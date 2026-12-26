#!/bin/sh
# 같은 소스를 32비트와 64비트 윈도용으로 컴파일해 기계어를 견준다. 돌리지는 않는다.
# 교차 컴파일러가 없으면 건너뛴다고 *소리 내어* 알린다.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM
for arch in i686 x86_64; do
    cc=$arch-w64-mingw32-gcc
    if ! command -v "$cc" >/dev/null 2>&1; then
        echo "(no $cc here; skipping)"
        continue
    fi
    echo "== $arch"
    "$cc" -std=gnu23 -O1 -Wall -Wextra -fno-asynchronous-unwind-tables -fomit-frame-pointer \
        -c callback.c -o "$tmp/a.o"
    "$arch-w64-mingw32-objdump" -d --no-show-raw-insn "$tmp/a.o" |
        sed -n -e 's/^[0-9a-f]* <\(.*\)>:$/\1:/p' -e '/>:$/d' -e '/nop/d' -e '/:[[:space:]]*$/d' -e 's/^ *[0-9a-f]*:[[:space:]]*/    /p'
    if "$cc" -std=gnu23 -Wall -Wextra -DPASS_BAD -c callback.c -o "$tmp/b.o" 2>"$tmp/err"; then
        [ -s "$tmp/err" ] && echo "passing bad: warning" || echo "passing bad: no diagnostic"
    else
        echo "passing bad: compile error"
    fi
done
