#!/usr/bin/env python3
"""pages-head.py — 모아 둔 사이트(build/pages)를 검색 엔진이 읽는 대로 맞춘다. stage-pages.sh 가 부른다.

    python3 scripts/pages-head.py build/pages            고치고 검사한다
    python3 scripts/pages-head.py build/pages --check    검사만 한다

왜 (2026-12-28, 구글 서치 콘솔 신고)
  - 옛 주소: v0.114.3 까지 쪽 이름은 번호였고(ch33 · sec131), 장이 늘 때마다 밀렸다. 이제 이름이고(RFC-0067),
    옛 번호는 표 docs/old-pages.tsv 대로 넘긴다. 한 번 공개한 이름은 docs/page-names.txt 가 지킨다.
  - canonical: 본문 쪽에 없어서 「사용자가 선택한 표준이 없는 중복 페이지」로 빠졌다. 쪽마다 절대 주소로 적는다.
  - hreflang: 상대 주소였고 부록 쪽은 모두 책 첫 쪽을 가리켰다. 짝이 되는 쪽을 절대 주소로 서로 가리키게 한다.

웹판 묶음(zip)은 docs/ 에서 만들므로 여기서 고친 것이 들어가지 않는다.
"""
import html
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(p.parent / "tools") for p in ROOT.glob("ops/vendor/*/SYNC.txt")]     # 공용 문서 도구의 사본(비공개)
from build import redirect  # noqa: E402
from docweb import favicon_link  # noqa: E402

BASE = "https://rubidus-api.github.io/proven_c_book/"
LANGS = ("ko", "en")
TABLE = pathlib.Path(__file__).resolve().parent.parent / "docs/old-pages.tsv"
CANON = re.compile(r'<link rel="canonical" href="([^"]*)">')
ALT = re.compile(r'<link rel="alternate" hreflang="[^"]*" href="[^"]*">')
REFRESH = re.compile(r'<meta http-equiv="refresh" content="0; url=([^"]*)">')
TITLE = re.compile(r"<title>(.*?)</title>", re.S)
NAMES = TABLE.with_name("page-names.txt")
# 옛 절 주소(#s33-2)는 장 번호를 품었다. meta 넘김은 # 뒤를 버리므로, 스크립트가 도는 곳에서는 새 꼴(#s-2)로 이어 준다.
HASH = ('<script>if(location.hash)location.replace(document.querySelector("a").getAttribute("href")'
        '+location.hash.replace(/^#s\\d+-(?=\\d)/,"#s-").replace(/^#(ch|sec)\\d+-fn/,"#fn"))</script></body>')


def die(msg):
    raise SystemExit(f"pages-head: {msg}")


def head_of(text):
    return text[:text.find("</head>")]


def url_of(site, f):
    rel = f.relative_to(site).as_posix()
    return BASE + (rel[:-len("index.html")] if rel == "index.html" or rel.endswith("/index.html") else rel)


def load(site):
    """진짜 쪽(넘김 쪽이 아닌 것)과, 짝 이름 → {언어: 쪽}."""
    texts, pairs = {}, {}
    for f in sorted(site.rglob("*.html")):
        text = f.read_text(encoding="utf-8")
        if REFRESH.search(head_of(text)):
            continue
        texts[f] = text
        parts = f.relative_to(site).parts
        if parts[0] in LANGS:
            pairs.setdefault((parts[1:-1], f.stem), {})[parts[0]] = f      # 두 판의 같은 쪽은 이름이 같다
    return texts, pairs


def expected(site, f, pairs):
    """이 쪽의 head 에 있어야 할 canonical 과 alternate."""
    canon = f'<link rel="canonical" href="{url_of(site, f)}">'
    if f == site / "index.html":
        group = {x: site / x / "index.html" for x in LANGS}
        default = f
    else:
        group = next((g for g in pairs.values() if f in g.values()), {})
        default = None
    alts = []
    if len(group) == len(LANGS):
        alts = [f'<link rel="alternate" hreflang="{x}" href="{url_of(site, group[x])}">' for x in LANGS]
        if default:
            alts.append(f'<link rel="alternate" hreflang="x-default" href="{url_of(site, default)}">')
    return [canon] + alts


def old_pages(site):
    """표의 줄마다 (넘김 쪽을 둘 자리, 진짜 쪽)."""
    for n, line in enumerate(TABLE.read_text(encoding="utf-8").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        lang, old, new, _ = line.split("\t")
        for x in LANGS if lang == "*" else (lang,):
            target = site / x / "book" / f"{new}.html"
            if not target.exists():
                die(f"{TABLE.name}:{n}: {x} 판에 {new}.html 이 없다 --- 표를 고친다")
            for at in (site / x / f"{old}.html", site / x / "book" / f"{old}.html"):
                if at != target:
                    yield at, target


def fix(site):
    texts, pairs = load(site)
    for f, text in texts.items():
        end = text.find("</head>")
        head = ALT.sub("", CANON.sub("", text[:end]))
        f.write_text(head + "".join(expected(site, f, pairs)) + text[end:], encoding="utf-8")
    made = 0
    for old, target in old_pages(site):
        if old.exists():
            die(f"{old} 가 이미 있다 --- 넘김 쪽이 진짜 쪽을 덮을 뻔했다")
        rel = target.name if old.parent == target.parent else f"book/{target.name}"
        page = redirect(rel, favicon_link("favicon.svg", "../" * (len(old.relative_to(site).parts) - 1)))
        old.write_text(page.replace("</body>", HASH), encoding="utf-8")
        made += 1
    for f in sorted(site.rglob("*.html")):          # 넘김 쪽의 canonical 도 절대 주소로
        text = f.read_text(encoding="utf-8")
        m = REFRESH.search(head_of(text))
        if m:
            dest = (f.parent / html.unescape(m[1])).resolve()
            dest = dest / "index.html" if dest.is_dir() else dest
            f.write_text(CANON.sub(f'<link rel="canonical" href="{url_of(site, dest)}">', text, count=1), encoding="utf-8")
    print(f"pages-head: 쪽 {len(texts)}개에 canonical · hreflang, 옛 주소의 넘김 쪽 {made}개")


def check(site):
    bad = []
    texts, pairs = load(site)
    for f, text in texts.items():
        head = head_of(text)
        want = expected(site, f, pairs)
        got = [m[0] for m in CANON.finditer(head)] + ALT.findall(head)
        if got != want:
            bad.append(f"{f}: canonical · hreflang 이 다르다: {got}")
    for f in site.rglob("*.html"):
        if f in texts:
            continue
        head = head_of(f.read_text(encoding="utf-8"))
        dest = (f.parent / html.unescape(REFRESH.search(head)[1])).resolve()
        dest = dest / "index.html" if dest.is_dir() else dest
        if dest not in texts:
            bad.append(f"{f}: 진짜 쪽이 아닌 곳으로 넘긴다({dest})")
        elif CANON.findall(head) != [url_of(site, dest)]:
            bad.append(f"{f}: 넘김 쪽의 canonical 이 목적지와 다르다")
    for old, target in old_pages(site):
        if not old.exists() or (old.parent / html.unescape(REFRESH.search(head_of(old.read_text(encoding="utf-8")))[1])).resolve() != target:
            bad.append(f"{old}: 옛 주소가 {target.name} 으로 넘어가지 않는다")
    names = {l for l in NAMES.read_text(encoding="utf-8").split("\n") if l and not l.startswith("#")}
    live = {f.stem for x in LANGS for f in (site / x / "book").glob("*.html") if f in texts} - {"index", "style-specimen"}
    for n in sorted(live - names):
        bad.append(f"새 쪽 {n} --- {NAMES.name} 에 줄을 더한다")
    for n in sorted(names - live):
        if not any((site / x / "book" / f"{n}.html").exists() for x in LANGS):
            bad.append(f"공개했던 쪽 {n} 이 사라졌다 --- {TABLE.name} 에 넘길 곳을 적는다")
    if bad:
        die(f"문제 {len(bad)}건\n  " + "\n  ".join(bad[:20]))
    print(f"pages-head: 검사 통과(쪽 {len(texts)}개)")


def main():
    args = [a for a in sys.argv[1:] if a != "--check"]
    if len(args) != 1:
        die("쓰는 법: pages-head.py <사이트 폴더> [--check]")
    site = pathlib.Path(args[0]).resolve()
    if "--check" not in sys.argv:
        fix(site)
    check(site)


if __name__ == "__main__":
    main()
