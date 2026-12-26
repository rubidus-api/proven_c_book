#!/bin/sh
# Compile the same source for 32-bit and 64-bit Windows and compare the machine code. Never run.
# Without a cross compiler the case is skipped *out loud*.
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
