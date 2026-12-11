#!/bin/sh
# 참고 답안: 헤더 하나를 두 언어가 읽게 한다. extern "C" 가 있는 판과 지운 판을
# 같은 라이브러리에 대고 링크해 본다.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc  -std=c23 -Wall -Wextra -c -o "$tmp/mylib.o" mylib.c
c++ -std=c++20 -Wall -Wextra -c -o "$tmp/main.o" main.cpp
echo "C 라이브러리가 내놓는 이름:"
nm "$tmp/mylib.o" | awk '$2 == "T" { print "  " $3 }'
echo "C++ 쪽이 찾는 이름(extern \"C\" 있음):"
nm "$tmp/main.o" | awk '$1 == "U" && $2 ~ /mylib/ { print "  " $2 }'
c++ -o "$tmp/app" "$tmp/main.o" "$tmp/mylib.o"
"$tmp/app"

# extern "C" 를 지운 헤더로 다시 짓는다
mkdir "$tmp/bare"
grep -v -e 'extern "C"' -e '__cplusplus' -e '^#endif$' -e '^}$' mylib.h > "$tmp/bare/mylib.h"
echo '#endif' >> "$tmp/bare/mylib.h"
cp main.cpp "$tmp/bare/"          # 따옴표 #include 는 소스 옆을 먼저 찾는다
c++ -std=c++20 -Wall -Wextra -c -o "$tmp/main2.o" "$tmp/bare/main.cpp"
echo "C++ 쪽이 찾는 이름(extern \"C\" 없음):"
nm "$tmp/main2.o" | awk '$1 == "U" && $2 ~ /mylib/ { print "  " $2 }'
if c++ -o "$tmp/app2" "$tmp/main2.o" "$tmp/mylib.o" 2> "$tmp/err"; then
    echo "예상과 달리 링크되었다"; exit 1
fi
echo "링크 실패: $(grep -o "undefined reference to \`[^']*'" "$tmp/err" | head -1)"
