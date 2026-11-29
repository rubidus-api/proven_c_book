#!/bin/sh
# make-home.sh — 사이트 첫 쪽(index.html · en.html)을 build/front/ 에 만든다.
#
# 공용 문서 도구의 home.py 가 ops/doc-src/doc.toml 의 [home] 을 읽어 쓴다(작업공간 문서 기준
# DS-G11). 판 번호는 VERSION.md 에서 온다. 글꼴을 추리기 전에 돌린다 --- 첫 쪽의 글자도
# 웹 글꼴에 들어가야 한다(doc.toml [web.fonts] extra).
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/scripts/ws-tools.sh"
kit=$(doc_kit) || { echo "make-home: no copy of the shared document kit (ops/vendor/)" >&2; exit 1; }
out=$root/build/front
rm -rf "$out"
python3 "$kit/tools/home.py" --config "$root/ops/doc-src/doc.toml" --out build/front
