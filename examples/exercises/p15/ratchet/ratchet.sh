#!/bin/sh
# 참고 답안: 경고 래칫. 지금 경고 수를 세어 기준선과 견준다 --- 늘면 실패, 줄면 「기준선을
# 조여라」라고 알리되 *스스로 고쳐 적지 않는다*. 컴파일러가 없거나 빌드가 오류로
# 멈추면 0 으로 세지 않고 크게 실패한다.
set -u
src=$1 baseline=$2
command -v "${CC:-cc}" > /dev/null || { echo "ratchet: 컴파일러가 없다"; exit 2; }
log=$(mktemp)
trap 'rm -f "$log"' EXIT
if ! "${CC:-cc}" -std=c23 -Wall -Wextra -fsyntax-only "$src" 2> "$log"; then
    echo "ratchet: 빌드가 오류로 멈췄다 --- 세지 않는다"; exit 2
fi
now=$(grep -c 'warning:' "$log")
was=$(cat "$baseline")
if [ "$now" -gt "$was" ]; then
    echo "ratchet: 경고 $was → $now, 늘었다"; exit 1
elif [ "$now" -lt "$was" ]; then
    echo "ratchet: 경고 $was → $now --- 기준선을 $now 로 조여라"
else
    echo "ratchet: 경고 $now, 기준선 그대로"
fi
