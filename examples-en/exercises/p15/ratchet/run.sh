#!/bin/sh
# Demo: the same ratchet in three cases --- unchanged, one more warning, a compile error.
set -u
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sh ratchet.sh sample.c warnings.baseline; echo "  → exit $?"
{ cat sample.c; echo 'int new_c(int x) { int unused3; return x; }'; } > "$tmp/more.c"
sh ratchet.sh "$tmp/more.c" warnings.baseline; echo "  → exit $?"
{ cat sample.c; echo 'int broken(int x) { return y; }'; } > "$tmp/broken.c"
sh ratchet.sh "$tmp/broken.c" warnings.baseline; echo "  → exit $?"
echo "the baseline file is unchanged: $(cat warnings.baseline)"
