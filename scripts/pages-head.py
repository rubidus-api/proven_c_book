#!/usr/bin/env python3
"""pages-head.py — 모아 둔 사이트(build/pages)를 검색 엔진이 읽는 대로 맞춘다. stage-pages.sh 가 부른다.

    python3 scripts/pages-head.py build/pages            고치고 검사한다
    python3 scripts/pages-head.py build/pages --check    검사만 한다

왜 (2026-12-28, 구글 서치 콘솔 신고)
  - 옛 주소: 부록 쪽의 번호는 장 수를 따라 밀린다. 넘김 쪽을 지금 있는 쪽 이름으로만 만들었더니
    `ko/sec103.html` 처럼 비어 버린 번호가 404 였다. 표 docs/old-pages.tsv 로 넘김 쪽을 만든다.
  - canonical: 본문 쪽에 없어서 「사용자가 선택한 표준이 없는 중복 페이지」로 빠졌다. 쪽마다 절대 주소로 적는다.
  - hreflang: 상대 주소였고 부록 쪽은 모두 책 첫 쪽을 가리켰다. 짝이 되는 쪽을 절대 주소로 서로 가리키게 한다.

웹판 묶음(zip)은 docs/ 에서 만들므로 여기서 고친 것이 들어가지 않는다.
"""
import html
import pathlib
import re
import sys

BASE = "https://rubidus-api.github.io/proven_c_book/"
LANGS = ("ko", "en")
TABLE = pathlib.Path(__file__).resolve().parent.parent / "docs/old-pages.tsv"
CANON = re.compile(r'<link rel="canonical" href="([^"]*)">')
ALT = re.compile(r'<link rel="alternate" hreflang="[^"]*" href="[^"]*">')
REFRESH = re.compile(r'<meta http-equiv="refresh" content="0; url=([^"]*)">')
TITLE = re.compile(r"<title>(.*?)</title>", re.S)
NAMED = {"참고 문헌과 출처": "bib", "Bibliography and sources": "bib", "찾아보기": "idx", "Index": "idx",
         "머리말": "preface", "Preface": "preface",
         "이 책을 읽는 법": "howto", "How to read this book": "howto"}


def die(msg):
    raise SystemExit(f"pages-head: {msg}")


def head_of(text):
    return text[:text.find("</head>")]


def url_of(site, f):
    rel = f.relative_to(site).as_posix()
    return BASE + (rel[:-len("index.html")] if rel == "index.html" or rel.endswith("/index.html") else rel)


def page_key(f, text):
    """두 언어판의 같은 쪽을 잇는 이름. secN 은 언어마다 번호가 달라 제목으로 정한다. 짝을 알 수 없으면 None."""
    if not re.fullmatch(r"sec\d+", f.stem):
        return f.stem
    title = html.unescape(TITLE.search(text)[1]).strip()
    m = re.match(r"(?:부록|Appendix) ([A-Z]) — ", title)
    return m[1] if m else NAMED.get(title.split(" — ")[0])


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
            key = page_key(f, text)
            if key:
                slot = pairs.setdefault((parts[1:-1], key), {})
                if parts[0] in slot:
                    die(f"{f} 와 {slot[parts[0]]} 의 짝 이름이 같다({key})")
                slot[parts[0]] = f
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


def old_targets(pairs):
    """표의 줄마다 (언어, 번호, 지금 쪽)."""
    for n, line in enumerate(TABLE.read_text(encoding="utf-8").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        lang, num, key, _ = line.split("\t")
        target = pairs.get((("book",), key), {}).get(lang)
        if target is None:
            die(f"{TABLE.name}:{n}: {lang} 판에 '{key}' 쪽이 없다 --- 표를 고친다")
        yield lang, int(num), target


def fix(site):
    texts, pairs = load(site)
    for f, text in texts.items():
        end = text.find("</head>")
        head = ALT.sub("", CANON.sub("", text[:end]))
        f.write_text(head + "".join(expected(site, f, pairs)) + text[end:], encoding="utf-8")
    made = 0
    for lang, num, target in old_targets(pairs):
        old = site / lang / f"sec{num:02d}.html"
        if old.exists():
            continue                                # 지금 판이 쓰는 번호다
        # 같은 언어의 다른 넘김 쪽과 꼴이 같다(파비콘까지)
        like = (site / lang / target.name).read_text(encoding="utf-8")
        old.write_text(like, encoding="utf-8")
        made += 1
    for f in sorted(site.rglob("*.html")):          # 넘김 쪽의 canonical 도 절대 주소로
        text = f.read_text(encoding="utf-8")
        m = REFRESH.search(head_of(text))
        if m:
            dest = (f.parent / html.unescape(m[1])).resolve()
            dest = dest / "index.html" if dest.is_dir() else dest
            f.write_text(CANON.sub(f'<link rel="canonical" href="{url_of(site, dest)}">', text, count=1), encoding="utf-8")
    print(f"pages-head: 쪽 {len(texts)}개에 canonical · hreflang, 사라진 번호의 넘김 쪽 {made}개")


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
    for lang, num, target in old_targets(pairs):
        if not (site / lang / f"sec{num:02d}.html").exists():
            bad.append(f"{lang}/sec{num:02d}.html: 옛 주소에 넘김 쪽이 없다")
    for lang in LANGS:                              # 번호가 밀려 새로 빈 자리
        nums = {int(re.search(r"\d+", f.stem)[0]) for f in (site / lang).glob("sec*.html")}
        nums = {n for n in nums if n > 9}
        for n in sorted(set(range(min(nums), max(nums) + 1)) - nums):
            bad.append(f"{lang}/sec{n:02d}.html 이 비었다 --- {TABLE.name} 에 줄을 더한다")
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
