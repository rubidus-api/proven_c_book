#!/bin/sh
# 참고 답안: 목적 파일이 밖에 내놓는 이름을 nm 으로 센다. 접두어가 붙은 공개 함수
# 셋만 보여야 하고, static 도우미 at_limit 와 상태 live 는 보이지 않아야 한다.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c23 -Wall -Wextra -c -o "$tmp/counter.o" counter.c
echo "밖에 내놓는 이름:"
nm -g --defined-only "$tmp/counter.o" | awk '{ print "  " $3 }'
if nm -g --defined-only "$tmp/counter.o" | grep -v ' counter_' > /dev/null; then
    echo "접두어 없는 이름이 샌다"; exit 1
fi
echo "안에 갇힌 이름(소문자 t · b 는 파일 안에서만 보인다):"
nm "$tmp/counter.o" | awk '$2 ~ /^[tbd]$/ { print "  " $2 " " $3 }'
