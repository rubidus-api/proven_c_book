#!/bin/sh
# Reference answer: count the names the object file exports with nm. Only the
# three prefixed public functions may show; the static helper at_limit and the
# state live must not.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c23 -Wall -Wextra -c -o "$tmp/counter.o" counter.c
echo "exported names:"
nm -g --defined-only "$tmp/counter.o" | awk '{ print "  " $3 }'
if nm -g --defined-only "$tmp/counter.o" | grep -v ' counter_' > /dev/null; then
    echo "an unprefixed name leaks"; exit 1
fi
echo "names kept inside (lower-case t and b are file-local):"
nm "$tmp/counter.o" | awk '$2 ~ /^[tbd]$/ { print "  " $2 " " $3 }'
