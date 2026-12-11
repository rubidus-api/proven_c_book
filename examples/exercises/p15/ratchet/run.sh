#!/bin/sh
# 시연: 같은 래칫을 세 경우에 댄다 --- 그대로, 경고 하나 더, 컴파일 오류.
set -u
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sh ratchet.sh sample.c warnings.baseline; echo "  → exit $?"
{ cat sample.c; echo 'int new_c(int x) { int unused3; return x; }'; } > "$tmp/more.c"
sh ratchet.sh "$tmp/more.c" warnings.baseline; echo "  → exit $?"
{ cat sample.c; echo 'int broken(int x) { return y; }'; } > "$tmp/broken.c"
sh ratchet.sh "$tmp/broken.c" warnings.baseline; echo "  → exit $?"
echo "기준선 파일은 그대로: $(cat warnings.baseline)"
