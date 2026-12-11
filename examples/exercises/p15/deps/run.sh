#!/bin/sh
# 시연: 헤더의 수를 바꾸면 그 헤더를 포함한 목적 파일이 *모두* 다시 지어지고, test 가
# 바뀐 결과를 정답과 견주어 잡는다. 원본을 건드리지 않도록 임시 사본에서 돈다.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp Makefile greet.h greet.c main.c expected.txt "$tmp/"
cd "$tmp"
make -s test && echo "첫 빌드: 시험 통과"
sleep 1
sed -i 's/GREET_MAX 16/GREET_MAX 32/' greet.h
echo "헤더만 바꾼 뒤 다시 짓는 것:"
make -n app | grep -o -- '-o [a-z]*\.o' | sed 's/^-o /  /'
if make -s test > /dev/null 2>&1; then
    echo "예상과 달리 통과"; exit 1
fi
echo "test 가 바뀐 출력(31)을 정답(15)과 다르다고 잡았다"
