#!/usr/bin/env python3
"""page_names.py — 웹판 쪽의 이름을 번호에서 *이름*으로 바꾼다 (RFC-0067).

공용 도구(wrap.py)는 쪽을 번호로 이름 짓는다(ch33.html · sec131.html · ex06.html). 장을 하나 끼우면
뒤의 번호가 모두 밀려서, 밖에서 걸어 둔 링크가 404 도 아니고 *다른 장*을 연다. 그래서 만든 뒤에 바꾼다.

    ch33.html   → loops.html              장의 id (book/registry.typ)
    ex06.html   → exercises-control.html  부의 id (book/registry.typ)
    sec131.html → apx-baremetal.html      부록 파일의 이름 (book/main.typ 의 차례)
    #s33-2-1    → #s-2-1                  절의 주소에서 장 번호를 뺀다(각주 #ch33-fn-1 → #fn-1 도)

이름은 두 판이 같다. 그래서 언어 바꾸기도 모든 쪽에서 짝이 되는 쪽으로 간다.
wrap-html.py 가 부른다. 이름을 바꾸거나 없애면 옛 주소를 docs/old-pages.tsv 에 적는다.
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parent.parent
MAIN = {"ko": "book/main.typ", "en": "book-en/main.typ"}
OTHER = {"ko": "en", "en": "ko"}
# 파일 이름이 뜻을 다 말하지 못하거나 겹치는 부록
APPENDIX = {"a2-formats": "apx-printf-scanf", "a13-formats": "apx-executables", "a8-floats": "apx-tables-figures"}
BACK = {"bibliography": "bibliography", "index": "book-index"}
FIXED = ("index", "toc", "answers")          # 공용 도구가 이미 이름으로 짓는 쪽
SECTION = re.compile(r"^s\d+-(?=\d)")
NOTE = re.compile(r"^(?:ch|sec)\d+-(?=fn)")


def registry():
    """[(부 id, 연습문제 파일, [장 id])]"""
    text = (ROOT / "book/registry.typ").read_text(encoding="utf-8")
    found = re.findall(r'exercises: "([^"]+)",\s*id: "([a-z0-9-]+)",\s*chapters: \(([^)]*)\)', text)
    if len(found) != len(re.findall(r"^\s*\(ko:", text, re.M)):
        raise SystemExit("page_names: book/registry.typ 의 부마다 exercises · id · chapters 가 이 차례로 있어야 한다")
    return [(pid, ex, re.findall(r'"([^"]+)"', chs)) for ex, pid, chs in found]


def unnumbered(lang):
    """번호 없는 쪽(머리말 · 부록 · 참고 문헌 · 찾아보기)의 이름을 책에 실린 차례대로."""
    names = []
    for line in (ROOT / MAIN[lang]).read_text(encoding="utf-8").splitlines():
        if line.startswith("= "):                       # 영어판의 「A note on this translation」
            names.append("translation-note")
        m = re.match(r'#include "(front|appendix|back)/([a-z0-9-]+)\.typ"', line)
        if not m or m[2] in FIXED[1:]:
            continue
        kind, stem = m[1], m[2]
        names.append(stem if kind == "front" else BACK[stem] if kind == "back"
                     else APPENDIX.get(stem, "apx-" + re.sub(r"^a\d+-", "", stem)))
    return names


def all_names(lang):
    parts = registry()
    names = [c for _, _, chs in parts for c in chs] + ["exercises-" + pid for pid, _, _ in parts]
    names += unnumbered(lang) + list(FIXED)
    dup = {n for n in names if names.count(n) > 1}
    if dup:
        raise SystemExit(f"page_names: 쪽 이름이 겹친다({lang}): {sorted(dup)}")
    return names


def mapping(out, lang):
    """이 폴더에 있는 번호 이름 → 새 이름(확장자 없이)."""
    have = {f.stem for f in out.glob("*.html")}
    parts = registry()
    want = {f"ch{n:02d}": c for n, c in enumerate((c for _, _, chs in parts for c in chs), 1)}
    want |= {f"ex{n:02d}": "exercises-" + pid for n, (pid, _, _) in enumerate(parts, 1)}
    secs = sorted((s for s in have if re.fullmatch(r"sec\d+", s)), key=lambda s: int(s[3:]))
    names = unnumbered(lang)
    if len(secs) != len(names):
        raise SystemExit(f"page_names: 번호 없는 쪽이 {len(secs)}개인데 이름은 {len(names)}개다({lang})")
    want |= dict(zip(secs, names))
    if have != set(want) | set(FIXED):
        raise SystemExit(f"page_names: 쪽과 이름이 맞지 않는다({lang}): {sorted(have ^ (set(want) | set(FIXED)))[:9]}")
    # 부록은 글자 차례와 이름 차례가 같아야 한다 --- 하나라도 밀리면 모든 부록이 남의 이름을 받는다
    letters = [m[1] for s in secs if (m := re.search(
        r"<title>(?:부록|Appendix) ([A-Z]) ", (out / f"{s}.html").read_text(encoding="utf-8")))]
    if letters != [chr(65 + k) for k in range(sum(n.startswith("apx-") for n in names))]:
        raise SystemExit(f"page_names: 부록의 차례가 A 부터 이어지지 않는다({lang}): {letters}")
    return want


def section(anchor):
    return NOTE.sub("", SECTION.sub("s-", anchor))


def rename(out, lang):
    want = mapping(out, lang)
    all_names(lang)
    other, twins = OTHER[lang], set(all_names(OTHER[lang]))
    up = f"../../{other}/book/"

    def address(old, frag):
        return want.get(old, old) + ".html" + ("#" + section(frag) if frag else "")

    for f in sorted(out.glob("*.html")):
        new = want.get(f.stem, f.stem)
        text = f.read_text(encoding="utf-8")
        text = re.sub(r'href="([a-z0-9-]+)\.html(?:#([^"]*))?"', lambda m: f'href="{address(m[1], m[2])}"', text)
        text = re.sub(r'(href="#|id=")([^"]+)"', lambda m: f'{m[1]}{section(m[2])}"', text)
        if new != "index":
            to = up + (new + ".html" if new in twins else "")
            text = re.sub(r'"' + re.escape(up) + r'(?:[a-z0-9-]+\.html)?"', f'"{to}"', text)
        f.unlink()
        (out / f"{new}.html").write_text(text, encoding="utf-8")
    search = out / "search-index.json"
    text = re.sub(r'"([a-z0-9-]+)\.html(?:#([^"]*))?"', lambda m: f'"{address(m[1], m[2])}"',
                  search.read_text(encoding="utf-8"))
    search.write_text(text, encoding="utf-8")

    # 옛 이름이 남지 않았고, 모든 안쪽 링크가 있는 쪽의 있는 자리를 가리킨다
    ids = {f.name: set(re.findall(r'id="([^"]+)"', f.read_text(encoding="utf-8"))) for f in out.glob("*.html")}
    bad = []
    for name in list(ids) + [search.name]:
        text = (out / name).read_text(encoding="utf-8")
        links = re.findall(r'href="([a-z0-9-]+\.html)?(?:#([^"]*))?"' if name != search.name
                           else r'"([a-z0-9-]+\.html)(?:#([^"]*))?"', text)
        for page, frag in links:
            page = page or name
            if page not in ids or frag and frag not in ids[page]:
                bad.append(f"{name} → {page}#{frag}")
    if bad:
        raise SystemExit(f"page_names: 끊긴 링크 {len(bad)}개({lang}): {bad[:6]}")
    print(f"page_names: {lang} 쪽 {len(want)}개를 이름으로 바꿨다")
