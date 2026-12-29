#!/bin/sh
# stage-pages.sh — 공개할 사이트 한 벌을 build/pages/ 에 모은다.
#
# ★ 왜
#   웹판은 main 에 커밋하지 않고 gh-pages 가지에만 둔다. 그 가지는 릴리스 때마다
#   커밋 하나로 통째 갈아 끼운다(작업공간 문서 기준 DS-G5 · DS-G5a). PDF 는 여기에 두지
#   않는다 --- 언어마다 PDF 와 HTML판 zip 이 릴리스 자산이다(저자 결정 2026-11-27).
#
#     빌드(웹판 + 견본) → sh scripts/stage-pages.sh
#       → 발행 도구가 build/pages/ 를 gh-pages 로 낸다(태그를 줄 때만)
#
#   주소는 언어가 먼저다(doc-standard DS-G12, 2026-12-09):
#     index.html            언어 고르기          (make-home.sh)
#     <lang>/index.html     그 언어의 홈          (make-home.sh)
#     <lang>/book/          웹판                  (build-html.sh)
#     <lang>.html · <lang>/<쪽>.html   옛 주소의 넘김 쪽 --- 낼 때마다 여기서 만든다(DS-G4)
#
#   여기서는 모으고 확인만 한다. 아무것도 올리지 않는다.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
out=build/pages
ver=$(grep -m1 'Current:' VERSION.md | sed 's/.*\*\*\(v[0-9.]*\)\*\*.*/\1/')
[ -n "$ver" ] || { echo "stage-pages: VERSION.md 에서 판 번호를 읽지 못했다" >&2; exit 1; }

# 1. 빌드가 다 있는가
for f in docs/ko/book/index.html docs/en/book/index.html docs/fonts docs/style-specimen.html docs/style-specimen.pdf \
         build/front/index.html build/front/ko/index.html build/front/en/index.html; do
  [ -e "$f" ] || { echo "stage-pages: $f 가 없다 --- 먼저 빌드한다" >&2; exit 1; }
done

# 2. 이 판의 것인가: 웹판 두 판과 첫 쪽에 이 판 번호가 찍혀 있다
for f in docs/ko/book/index.html docs/en/book/index.html build/front/ko/index.html build/front/en/index.html; do
  grep -q "$ver" "$f" || { echo "stage-pages: $f 가 $ver 가 아니다 --- 다시 빌드한다(sync-version.py → build-html.sh)" >&2; exit 1; }
done

# 3. 모은다
rm -rf "$out"
mkdir -p "$out"
cp -R docs/ko docs/en docs/fonts "$out/"
# 서식 견본은 한국어 쪽이라 ko/book/ 에 둔다(DS-G12). 글꼴은 뿌리의 fonts/ 이므로 두 단 위로 찾는다.
# 뿌리의 옛 주소: style-specimen.html 은 넘김 쪽(4.), style-specimen.pdf 는 같은 파일을 남긴다.
sed 's|url("fonts/|url("../../fonts/|g' docs/style-specimen.html > "$out/ko/book/style-specimen.html"
cp docs/style-specimen.pdf "$out/ko/book/"
cp docs/style-specimen.pdf "$out/"
cp -R build/front/. "$out/"
: > "$out/.nojekyll"

# 4. 옛 주소: v0.111.1 까지 웹판 쪽은 <lang>/<쪽>.html 이었다. 그 자리에 새 쪽으로 넘기는 쪽을 둔다.
#    <lang>/index.html 은 이제 그 언어의 홈이므로 건드리지 않는다.
kit=$(. "$root/scripts/ws-tools.sh"; doc_kit)
python3 - "$kit/tools" "$out" <<'PY'
import pathlib, sys
sys.path.insert(0, sys.argv[1])
from build import redirect
from docweb import favicon_link
out = pathlib.Path(sys.argv[2])
icon = "favicon.svg"
if (out / "assets" / icon).read_bytes() != pathlib.Path("docs/assets", icon).read_bytes():
    raise SystemExit("stage-pages: 첫 쪽과 웹판의 파비콘이 다르다")
spec = out / "ko/book/style-specimen.html"
spec.write_text(spec.read_text(encoding="utf-8").replace(
    "</head>", favicon_link(icon, "../../") + "</head>", 1), encoding="utf-8")
n = 0
for lang in ("ko", "en"):
    for page in sorted((out / lang / "book").glob("*.html")):
        if page.name == "index.html":
            continue
        old = out / lang / page.name
        if old.exists():
            raise SystemExit(f"stage-pages: {old} 가 이미 있다 --- 넘김 쪽이 진짜 쪽을 덮을 뻔했다")
        old.write_text(redirect(f"book/{page.name}", favicon_link(icon, "../")), encoding="utf-8")
        n += 1
(out / "style-specimen.html").write_text(
    redirect("ko/book/style-specimen.html", favicon_link(icon)), encoding="utf-8")
print(f"stage-pages: 옛 주소 넘김 쪽 {n + 1}개")
PY

# 4b. 검색 엔진: canonical · hreflang 을 절대 주소로 적고, 번호가 밀려 사라진 부록 쪽(docs/old-pages.tsv)의 넘김 쪽을 만든다
python3 scripts/pages-head.py "$out" || { echo "stage-pages: canonical · 옛 주소 처리 실패" >&2; exit 1; }

# 5. 체계 검사(DS-G12): 언어 고르기 · 언어의 홈 · 웹판 자리 · 옛 주소가 살아 있는가
python3 "$kit/tools/check_layout.py" "$out" --langs ko,en \
  --old index.html --old en.html --old ko/ch16.html --old en/ch16.html --old ko/answers.html --old ko/sec103.html --old en/sec103.html --old style-specimen.html >&2 \
  || { echo "stage-pages: 체계 검사 실패" >&2; exit 1; }
find "$out" -name __pycache__ -prune -exec rm -rf {} +

n=$(find "$out" -type f | wc -l | tr -d ' ')
size=$(du -sh --apparent-size "$out" 2>/dev/null || du -sh "$out"); size=${size%%	*}
echo "stage-pages: $ver --- 파일 $n 개, $size → $out/"
echo "  공개(저자 승인 뒤): pub publish proven_c_book --release --tag $ver --execute"
