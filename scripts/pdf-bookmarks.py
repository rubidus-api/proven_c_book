#!/usr/bin/env python3
"""PDF 책갈피를 「부 → 장 → 절」로 묶는다 (저자 지시 2026-12-27).

Typst 의 책갈피 단계는 제목 단계 그대로이고 장이 이미 1단계라, 부는 장과 나란히 놓일
수밖에 없다. main.typ 의 `part-head` 가 부 제목을 1단계 책갈피로 내보내면, 여기서 그
뒤의 장과 연습문제를 부 아래로 옮긴다. 「부록」은 부록 A 부터의 항목만 품고, 해답 ·
참고 문헌 · 찾아보기는 맨 위에 남는다.

PDF 끝에 바뀐 책갈피 객체만 덧붙인다(증분 갱신) --- 본문은 한 바이트도 고치지 않는다.

사용법:  python3 scripts/pdf-bookmarks.py ko build/book.pdf          묶는다(이미 묶였으면 그대로)
         python3 scripts/pdf-bookmarks.py --check                    두 PDF 를 검사만 한다
"""
import os
import pathlib
import re
import sys

from pypdf import PdfReader, PdfWriter
from pypdf.generic import NameObject, NumberObject

ROOT = pathlib.Path(__file__).resolve().parent.parent
BACK = {"ko": ("부록", "부록 "), "en": ("Appendices", "Appendix ")}
PDFS = {"ko": "build/book.pdf", "en": "build/book-en.pdf"}


def part_titles(lang):
    reg = (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")
    return re.findall((r"^\s*\(ko" if lang == "ko" else r"^\s*en") + r': "([^"]*)"', reg, re.M)


def kids(node):
    ref = node.get_object().raw_get("/First") if "/First" in node.get_object() else None
    while ref is not None:
        yield ref
        item = ref.get_object()
        ref = item.raw_get("/Next") if "/Next" in item else None


def title(ref):
    return str(ref.get_object()["/Title"])


def link(parent_ref, refs):
    """refs 를 parent 의 자식으로 차례대로 잇는다."""
    parent = parent_ref.get_object()
    for i, ref in enumerate(refs):
        item = ref.get_object()
        item[NameObject("/Parent")] = parent_ref
        for key, j in (("/Prev", i - 1), ("/Next", i + 1)):
            if 0 <= j < len(refs):
                item[NameObject(key)] = refs[j]
            elif key in item:
                del item[key]
    parent[NameObject("/First")], parent[NameObject("/Last")] = refs[0], refs[-1]


def nest(lang, path):
    heads, (back, prefix) = part_titles(lang), BACK[lang]
    writer = PdfWriter(str(path), incremental=True)
    root_ref = writer.root_object.raw_get("/Outlines")
    top, groups, cur = [], {}, None
    flat = list(kids(root_ref))
    if any(title(r) in heads and "/First" in r.get_object() for r in flat):
        return                                             # 이미 묶었다
    for ref in flat:
        name = title(ref)
        if name in heads or name == back:
            cur = len(top)
            groups[cur] = []
            top.append(ref)
        elif cur is not None and (title(top[cur]) != back or name.startswith(prefix)):
            groups[cur].append(ref)
        else:
            cur = None
            top.append(ref)
    link(root_ref, top)
    for i, refs in groups.items():
        if refs:
            link(top[i], refs)
            # 음수 = 접어 둔다. 펼치면 보이는 것은 바로 아래 항목뿐이다(장도 접혀 있다).
            shown = sum(1 + max(0, r.get_object().get("/Count", 0)) for r in refs)
            top[i].get_object()[NameObject("/Count")] = NumberObject(-shown)
    root_ref.get_object()[NameObject("/Count")] = NumberObject(
        sum(1 + max(0, r.get_object().get("/Count", 0)) for r in top))
    tmp = path.with_suffix(".tmp")
    with open(tmp, "wb") as f:
        writer.write(f)
    os.replace(tmp, path)


def problems(lang, path):
    """부마다 책갈피가 있고, 그 아래의 장이 registry 와 같은 수 · 같은 차례인가."""
    reg = (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")
    sizes = [len(re.findall(r'"[^"]+"', m)) for m in re.findall(r"chapters: \(([^)]*)\)", reg)]
    want, out, first = part_titles(lang), [], 1
    pdf = PdfReader(str(path))
    root = pdf.trailer["/Root"].raw_get("/Outlines")
    top = list(kids(root))
    found = {title(r): r for r in top}
    if [title(r) for r in top if title(r) in want] != want:
        out.append(f"{path.name}: 부 책갈피가 registry 와 다르다")
    for name, size in zip(want, sizes, strict=True):
        got = [int(m.group(1)) for r in kids(found[name]) if (m := re.match(r"(\d+) ", title(r)))] \
            if name in found else []
        if got != list(range(first, first + size)):
            out.append(f"{path.name}: 「{name}」 아래의 장이 {first}~{first + size - 1} 이 아니다: {got}")
        first += size
    back, prefix = BACK[lang]
    if back not in found or not list(kids(found[back])):
        out.append(f"{path.name}: 「{back}」 아래가 비었다")
    stray = [title(r) for r in top if re.match(r"\d+ ", title(r)) or title(r).startswith(prefix)]
    if stray:
        out.append(f"{path.name}: 묶이지 않은 책갈피 {len(stray)}개 (예: {stray[0]})")
    return out


def main():
    if sys.argv[1:] == ["--check"]:
        jobs = [(lang, ROOT / p) for lang, p in PDFS.items()]
    elif len(sys.argv) == 3 and sys.argv[1] in PDFS:
        jobs = [(sys.argv[1], pathlib.Path(sys.argv[2]).resolve())]
        nest(*jobs[0])
    else:
        sys.exit(__doc__)
    bad = [p for lang, path in jobs for p in problems(lang, path)]
    for p in bad:
        print("⚠️ ", p)
    if bad:
        return 1
    print(f"pdf-bookmarks: {', '.join(p.name for _, p in jobs)} --- 부 {len(part_titles('ko'))}개 아래에 장이 차례대로 묶여 있다")
    return 0


if __name__ == "__main__":
    sys.exit(main())
