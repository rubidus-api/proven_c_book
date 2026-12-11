#!/bin/sh
# Reference answer: one header read by two languages. Link the same library
# once with extern "C" and once with it removed.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc  -std=c23 -Wall -Wextra -c -o "$tmp/mylib.o" mylib.c
c++ -std=c++20 -Wall -Wextra -c -o "$tmp/main.o" main.cpp
echo "the names the C library exports:"
nm "$tmp/mylib.o" | awk '$2 == "T" { print "  " $3 }'
echo "the names the C++ side looks for (with extern \"C\"):"
nm "$tmp/main.o" | awk '$1 == "U" && $2 ~ /mylib/ { print "  " $2 }'
c++ -o "$tmp/app" "$tmp/main.o" "$tmp/mylib.o"
"$tmp/app"

# rebuild with a header that has extern "C" removed
mkdir "$tmp/bare"
grep -v -e 'extern "C"' -e '__cplusplus' -e '^#endif$' -e '^}$' mylib.h > "$tmp/bare/mylib.h"
echo '#endif' >> "$tmp/bare/mylib.h"
cp main.cpp "$tmp/bare/"          # a quoted #include looks beside the source first
c++ -std=c++20 -Wall -Wextra -c -o "$tmp/main2.o" "$tmp/bare/main.cpp"
echo "the names the C++ side looks for (without extern \"C\"):"
nm "$tmp/main2.o" | awk '$1 == "U" && $2 ~ /mylib/ { print "  " $2 }'
if c++ -o "$tmp/app2" "$tmp/main2.o" "$tmp/mylib.o" 2> "$tmp/err"; then
    echo "linked, unexpectedly"; exit 1
fi
echo "link failed: $(grep -o "undefined reference to \`[^']*'" "$tmp/err" | head -1)"
