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
# CSS 의 주석에는 공개하지 않는 프로젝트의 이름이 있어 뺀다(웹판의 쪽도 주석 없이 싣는다).
# 좁은 화면에서 긴 코드 한 줄이 단을 밀어내지 않게 한다.
python3 - "$out/assets" <<'PY'
import pathlib
import re
import sys
for p in sorted(pathlib.Path(sys.argv[1]).glob("*.css")):
    css = re.sub(r"/\*.*?\*/\s*", "", p.read_text(encoding="utf-8"), flags=re.S)
    if p.name == "home.css":
        css += ".feature { min-width: 0; }\n"
    p.write_text(css, encoding="utf-8")
PY
