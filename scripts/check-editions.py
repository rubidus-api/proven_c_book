#!/usr/bin/env python3
"""판 사이의 누락과 조판→HTML 누락을 잡는다 (2026-08-06 사고 두 건의 재발 방지).

사고 ①: 장 번호를 재배치한 뒤 영어판 `main.typ` 의 `translated` 목록이 옛
        마지막 번호(81)에 멈춰 있어, 원고가 있는 82·83장이 *빌드에서 통째로
        빠졌다*. PDF 에도 HTML 에도 없었고 아무도 경고하지 않았다.
사고 ②: `memrow` 도해가 조판 전용 요소(grid·box)로만 그려져 HTML 에서는
        캡션만 남고 그림이 사라졌다.

그래서 넷을 검사한다.
  1. 두 판의 장 파일 집합이 같은가.
  2. 영어판 `translated` 목록이 존재하는 모든 장을 담고 있는가.
  3. (docs 가 빌드돼 있으면) 원고의 표·도해·그림 개수가 HTML 산출물의
     개수와 같은가 — 조판에만 나오고 HTML 에서 사라지는 장치를 잡는다.
  4. 부의 제목과 서문이 웹판에서 그 부 첫 장의 맨 위에 있는가.

사용법:  python3 scripts/check-editions.py
"""
import glob
import pathlib
import re
import sys
from html import unescape
import page_names
from chapters import is_draft   # chapters/ 안의 작업 폴더는 원고가 아니다

ROOT = pathlib.Path(__file__).resolve().parent.parent

FLOATS = (
    ("dtable", '<figure class="tbl">'),
    ("memrow", 'class="memrow"'),
    ("figure-svg", '<figure class="fig">'),
    # ★ 2026-08-09: Typst 의 HTML 내보내기가 각주 *본문*을 버리는 것을 발견했다
    #   (0.15.1 — 참조 13개에 본문 1개). 그래서 출처 주석은 `#footnote` 가 아니라
    #   lib.typ 의 `note()` 를 쓴다. HTML 에서는 wrap-html.py 가 그것을 장 끝의
    #   「주」로 옮기면서 본문에 위첨자 `fnref` 를 남긴다 — 그 자국을 센다.
    ("note", 'class="fnref"'),
)


def chapter_numbers(edition):
    d = ROOT / edition / "chapters"
    return {int(p.stem[2:]) for p in d.glob("ch*.typ")}


def translated_list():
    txt = (ROOT / "book-en" / "main.typ").read_text(encoding="utf-8")
    m = re.search(r"#let\s+translated\s*=\s*\(([^)]*)\)", txt)
    if not m:
        return None
    return {int(x) for x in re.findall(r"\d+", m.group(1))}


def float_counts(edition, web):
    src = {}
    for name, _ in FLOATS:
        # 장치는 `#name(` 로도 `#name[` 로도 불린다 — 둘 다 센다.
        # 부록 R 의 표는 자료에서 짓는 장치(tasks · symptoms · results)로 불린다.
        names = "dtable|tasks|symptoms|results" if name == "dtable" else re.escape(name)
        pat = r"#(?:" + names + r")[(\[]"
        src[name] = sum(
            len(re.findall(pat, pathlib.Path(f).read_text(encoding="utf-8")))
            for f in glob.glob(str(ROOT / edition / "**" / "*.typ"), recursive=True)
            if not is_draft(f)
            # 조판 견본은 책이 아니다 --- 세지 않는다(RFC-0027)
            if not f.endswith(("style-specimen.typ", "style.typ")))
    out = {}
    pages = glob.glob(str(ROOT / "docs" / web / "*.html"))
    for name, marker in FLOATS:
        out[name] = sum(pathlib.Path(f).read_text(encoding="utf-8").count(marker)
                        for f in pages)
    return src, out, len(pages)


def plain_runs(typ):
    """부 서문 원고의 문단마다, 마크업이 없는 가장 긴 글 토막 하나를 고른다."""
    body = "\n".join(l for l in typ.splitlines()
                     if not l.startswith(("#import", "//")))
    for para in re.split(r"\n\s*\n", body):
        runs = re.split(r"#[a-z-]+\([^)]*\)|---?|[*_`#\[\]\\~'\"$<>@]|\n", para)
        best = max((r.strip() for r in runs), key=len, default="")
        if len(best) >= 8:
            yield best


def part_problems(edition, web, lang):
    """부의 제목과 서문이 그 부 첫 장의 쪽 맨 위에 있는가 (2026-12-27).

    조판의 부 표제지는 `align` 안에 있어 HTML 내보내기가 통째로 버렸고, 여섯 부의
    서문이 웹판에 한 번도 실리지 않았는데 아무도 경고하지 않았다."""
    reg = (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")
    found = re.findall(r'\(ko: "([^"]*)",\s*en: "([^"]*)",\s*intro: (none|"[^"]*"),'
                       r'.*?chapters: \(([^)]*)\)', reg, re.S)
    if len(found) != len(re.findall(r"^\s*\(ko:", reg, re.M)):
        return ["book/registry.typ: 부 목록을 다 읽지 못했다"]
    out = []
    for ko, en, intro, chs in found:
        page = re.findall(r'"([^"]+)"', chs)[0] + ".html"
        html = (ROOT / "docs" / web / page).read_text(encoding="utf-8")
        mo = re.search(r'<div class="wrap">\s*<section class="part-open">(.*?)</section>\s*<h2',
                       html, re.S)
        if not mo:
            out.append(f"{web}/{page}: 장 제목 앞에 부 표제가 없다")
            continue
        text = " ".join(unescape(re.sub(r"<[^>]+>", "", mo.group(1))).split())
        if (ko if lang == "ko" else en) not in text:
            out.append(f"{web}/{page}: 부 제목이 다르다")
        if intro != "none":
            name = intro.strip('"') + ".typ"
            typ = (ROOT / edition / "parts" / name).read_text(encoding="utf-8")
            for run in plain_runs(typ):
                if " ".join(run.split()) not in text:
                    out.append(f"{web}/{page}: 부 서문({name})에서 빠진 글: {run[:40]}")
    return out


def main() -> int:
    problems = []

    ko, en = chapter_numbers("book"), chapter_numbers("book-en")
    for n in sorted(ko - en):
        problems.append(f"영어판에 ch{n:03d}.typ 이 없다(번역 누락)")
    for n in sorted(en - ko):
        problems.append(f"한국어판에 ch{n:03d}.typ 이 없다(원본 누락)")

    tr = translated_list()
    if tr is None:
        problems.append("book-en/main.typ 에서 translated 목록을 찾지 못했다")
    else:
        for n in sorted(en - tr):
            problems.append(f"영어판 ch{n:03d} 원고가 있으나 translated 목록에 "
                            f"없다 — 빌드에서 통째로 빠진다")
        for n in sorted(tr - en):
            problems.append(f"translated 목록의 {n} 장 원고가 없다")

    for edition, web in (("book", "ko/book"), ("book-en", "en/book")):
        if not (ROOT / "docs" / web).exists():
            continue
        src, out, pages = float_counts(edition, web)
        if pages == 0:
            continue
        problems += part_problems(edition, web, web[:2])
        for name, _ in FLOATS:
            if src[name] != out[name]:
                problems.append(
                    f"{web}: {name} 이 원고 {src[name]}개인데 HTML 은 "
                    f"{out[name]}개 — HTML 에서 사라진 것이 있다")

    # ★ HTML 차례가 장을 다 담고 있는가 (2026-08-16 사고).
    #   부 구성을 읽던 정규식이 헛돌자 표지·상세 차례에서 98개 장이 통째로
    #   사라졌는데 --- 장 파일은 멀쩡했으므로 위의 검사들이 전부 통과했다.
    #   그래서 「차례에서 각 장으로 가는 길이 있는가」를 따로 묻는다.
    chapter_pages = {c for _, _, chs in page_names.registry() for c in chs}
    for web, n_ch in (("docs/ko/book", len(ko)), ("docs/en/book", len(en))):
        idx = ROOT / web / "index.html"
        if not idx.exists():
            continue
        html = idx.read_text(encoding="utf-8")
        links = len(set(re.findall(r'href="([a-z0-9-]+)\.html"', html)) & chapter_pages)
        if links < n_ch:
            problems.append(
                f"{web}/index.html: 차례에 장 링크가 {links}개뿐이다 "
                f"(장은 {n_ch}개) --- 차례에서 본문으로 가는 길이 끊겼다")

    # ★ 쪽 안 링크가 남의 쪽으로 새지 않는가 (2026-11-26, 외부 제보).
    #   번호 없는 절의 id(`sx1` …)는 쪽마다 다시 센다. 앵커 지도가 「마지막으로 본 쪽」을
    #   고르자 answers.html 의 `#sx1` 이 sec02.html 로 이어졌다 --- 링크 자체는 살아
    #   있으므로 끊긴 링크 검사로는 안 잡힌다. 그래서 「그 쪽에 같은 id 가 있는데
    #   다른 쪽의 같은 id 로 보내는 링크」를 센다.
    xref_rx = re.compile(r'href="([a-z0-9_-]+\.html)#([^"]+)"')
    for web in ("docs/ko/book", "docs/en/book"):
        d = ROOT / web
        if not d.exists():
            continue
        for hp in sorted(d.glob("*.html")):
            html = hp.read_text(encoding="utf-8")
            local = set(re.findall(r'id="([^"]+)"', html))
            stray = sorted({f"{tgt}#{aid}" for tgt, aid in xref_rx.findall(html)
                            if tgt != hp.name and aid in local})
            if stray:
                problems.append(f"{web}/{hp.name}: 이 쪽에 있는 id 를 다른 쪽으로 잇는 링크 "
                                f"{len(stray)}개 (예: {stray[0]})")

    # 영어판 HTML·원고에 숫자/장참조 뒤 프라임 소유격(′s)이나 직선 아포스트로피('s)가 남지 않게 막는다
    en_html_dir = ROOT / "docs" / "en" / "book"
    if en_html_dir.exists():
        for hp in sorted(en_html_dir.glob("*.html")):
            c = hp.read_text(encoding="utf-8").count("\u2032s")
            if c:
                problems.append(f"docs/en/book/{hp.name}: 프라임 소유격(′s) {c}곳 발견")
    straight_rx = re.compile(r"(?:\d\*?|#ch(?:ref|refs|range)\([^)]*\)|\*[^*\n]*\d\*)'s\b")
    code_split_rx = re.compile(r"(```.*?```|`[^`\n]*`)", re.S)
    for p in sorted((ROOT / "book-en").rglob("*.typ")):
        if is_draft(p):
            continue
        raw = p.read_text(encoding="utf-8")
        parts = code_split_rx.split(raw)
        n_hits = 0
        for idx in range(0, len(parts), 2):
            seg = parts[idx]
            n_hits += len(straight_rx.findall(seg))
            if idx > 0 and re.search(r"\d`$", parts[idx - 1]) and re.match(r"'s\b", seg):
                n_hits += 1
        if n_hits:
            rel = p.relative_to(ROOT)
            problems.append(f"{rel}: 직선 's {n_hits}곳 (’s 로 써서 ′s 렌더를 막을 것)")

    if problems:
        for p in problems:
            print("⚠️ ", p)
        print(f"check-editions: {len(problems)} 건")
        return 1
    print(f"check-editions: 두 판의 장 {len(ko)}개가 모두 빌드에 들어가고, "
          f"표·도해·그림과 부 서문이 HTML 에도 그대로 나온다")
    return 0


if __name__ == "__main__":
    sys.exit(main())
