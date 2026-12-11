#!/bin/sh
# Demo: changing the number in the header rebuilds *every* object file that
# includes it, and test catches the changed output against the answer. It runs
# in a temporary copy so the originals stay untouched.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp Makefile greet.h greet.c main.c expected.txt "$tmp/"
cd "$tmp"
make -s test && echo "first build: test passes"
sleep 1
sed -i 's/GREET_MAX 16/GREET_MAX 32/' greet.h
echo "what is rebuilt after changing only the header:"
make -n app | grep -o -- '-o [a-z]*\.o' | sed 's/^-o /  /'
if make -s test > /dev/null 2>&1; then
    echo "passed, unexpectedly"; exit 1
fi
echo "test caught the changed output (31) against the answer (15)"
