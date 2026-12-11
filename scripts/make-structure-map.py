#!/usr/bin/env python3
"""책의 구조도를 만든다 --- 부 · 장 · 절이 어떻게 이어지는가 (저자 지시 2026-12-11).

자료의 출처는 원고다. 부의 구성은 `book/registry.typ`, 장의 제목과 선행 의존은
각 장 서두의 `#prereq`(make-depgraph.py 와 같은 파서), 절의 수는 장 파일의 `==` 제목이다.
손으로 베끼지 않는다.

그림 하나에 셋을 싣는다.
  · 부마다 한 줄 --- 그 부의 장을 칸으로 늘어놓는다. 칸에는 장 번호, 짧은 제목, 절의 수.
  · 기둥 --- 다른 장이 `#prereq` 로 가장 많이 기대는 장 열두 개를 짙게 칠한다.
  · 부 사이의 의존 --- 왼쪽 여백의 호. 뒤 부의 장이 앞 부의 장에 기대는 선언의 수를
    부 쌍마다 모아, 굵기로 그린다(3건 이상만).

만드는 것: docs/structure-map.svg, docs/structure-map-en.svg
사용법: python3 scripts/make-structure-map.py
"""
import importlib.util
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
_spec = importlib.util.spec_from_file_location("depgraph", ROOT / "scripts" / "make-depgraph.py")
dg = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(dg)

FONT = dg.FONT
W = 1240
GUTTER = 190          # 왼쪽 호가 지나는 자리
LABEL_W = 170         # 부 이름 칸
CHIP_H = 34
ROW_GAP = 12
TOP = 100

L = {
    "ko": dict(title="책의 구조 --- 15부 121장, 그리고 그 사이의 의존",
               sub="칸 하나가 장 하나(번호 · 제목 · 절의 수). 짙은 칸은 다른 장이 가장 많이 기대는 기둥 12장. "
                   "왼쪽 호는 뒤 부의 장이 앞 부의 장에 기대는 선언의 수(3건 이상, 굵을수록 많고 6건 이상은 수를 적었다).",
               sec="절", part_short=lambda t: t.split(" — ")[0] + "  " + (t.split(" — ")[1] if " — " in t else ""),
               lang="ko"),
    "en": dict(title="The structure of the book --- 15 parts, 121 chapters, and the dependencies between them",
               sub="Each box is a chapter (number, title, sections). Dark boxes are the 12 pillars most other chapters lean on. "
                   "Left arcs count the declarations by which a later part's chapters lean on an earlier part's (3 or more; thicker is more, and 6 or more are numbered).",
               sec="§", part_short=lambda t: t.split(" — ")[0] + "  " + (t.split(" — ")[1] if " — " in t else ""),
               lang="en"),
}


def text_w(s, size):
    """대략의 글자 폭(픽셀). 한글 · 한자는 글꼴 크기 그대로, 나머지는 0.56 배."""
    return sum(size if ord(c) > 0x2E80 else size * 0.56 for c in s)


def fit(s, size, width):
    if text_w(s, size) <= width:
        return s
    while s and text_w(s + "…", size) > width:
        s = s[:-1]
    return s.rstrip() + "…"


def sections(lang):
    base = ROOT / ("book" if lang == "ko" else "book-en") / "chapters"
    out = {}
    for f in base.glob("ch*.typ"):
        m = re.match(r"ch(\d+)\.typ$", f.name)
        if m:
            out[int(m.group(1))] = len(re.findall(r"^==\s", f.read_text(encoding="utf-8"), re.M))
    return out


def parts(lang):
    """등록부의 부 구성. 부의 장 목록은 한 번 읽고, 제목만 언어에 따라 고른다."""
    reg = (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")
    out = []
    for m in re.finditer(r'\(ko: "([^"]+)",\s*en: "([^"]+)",[\s\S]*?chapters: \(([^)]*)\)\)', reg):
        chs = [dg.chreg.NO[i] for i in re.findall(r'"([^"]+)"', m.group(3)) if i in dg.chreg.NO]
        out.append((m.group(1) if lang == "ko" else m.group(2), chs))
    return out


def build(lang):
    C = L[lang]
    chs = dg.chapters(lang)
    prts = parts(lang)
    secs = sections(lang)
    part_of = {n: i for i, (_, ns) in enumerate(prts) for n in ns}
    indeg = {n: 0 for n in chs}
    pairs = {}
    for n, (_, deps) in chs.items():
        for d in deps:
            if d in indeg:
                indeg[d] += 1
            a, b = part_of.get(d), part_of.get(n)
            if a is not None and b is not None and a < b:
                pairs[(a, b)] = pairs.get((a, b), 0) + 1
    pillars = set(sorted(indeg, key=lambda n: (-indeg[n], n))[:12])

    x0 = GUTTER + LABEL_W
    avail = W - x0 - 16
    rows, y = [], TOP
    for i, (ptitle, ns) in enumerate(prts):
        # 칸 폭: 제목 길이에 맞추되 한 줄을 넘으면 줄을 바꾼다
        chips, line, cx = [], 0, x0
        for n in ns:
            title = dg.short(re.split(r"\s+---\s+", chs[n][0])[0], 40)
            w = min(max(text_w(f"{n} {title}", 12) + 40, 92), 230)
            if cx + w > x0 + avail:
                line += 1
                cx = x0
            chips.append((n, title, cx, y + line * (CHIP_H + 6), w))
            cx += w + 6
        h = (line + 1) * (CHIP_H + 6) - 6
        rows.append((i, ptitle, y, h, chips))
        y += h + ROW_GAP
    H = y + 70

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
         f'font-family="{FONT}">',
         f'<rect width="{W}" height="{H}" fill="#ffffff"/>',
         f'<text x="20" y="34" font-size="20" font-weight="bold" fill="#111">{dg.esc(C["title"])}</text>',
         ]
    words, line, yy = C["sub"].split(" "), "", 58
    for w_ in words:
        if text_w(line + " " + w_, 12) > W - 40:
            o.append(f'<text x="20" y="{yy}" font-size="12" fill="#555">{dg.esc(line.strip())}</text>')
            line, yy = "", yy + 17
        line += " " + w_
    o.append(f'<text x="20" y="{yy}" font-size="12" fill="#555">{dg.esc(line.strip())}</text>')
    mid = {i: yy + hh / 2 for i, _, yy, hh, _ in rows}
    mx = max(pairs.values()) if pairs else 1
    for (a, b), k in sorted(pairs.items(), key=lambda t: t[1]):
        if k < 3:
            continue
        ya, yb = mid[a], mid[b]
        bend = GUTTER - 8 - (GUTTER - 30) * min(1.0, (b - a) / 9)
        sw = 1 + 7 * k / mx
        o.append(f'<path d="M {GUTTER - 2} {ya:.1f} C {bend:.1f} {ya:.1f}, {bend:.1f} {yb:.1f}, {GUTTER - 2} {yb:.1f}" '
                 f'fill="none" stroke="#3b6ea8" stroke-opacity="0.5" stroke-width="{sw:.1f}"><title>{k}</title></path>')
        if k >= 6:
            o.append(f'<text x="{(bend * 3 + GUTTER) / 4 - 4:.1f}" y="{(ya + yb) / 2 + 4:.1f}" font-size="10" '
                     f'fill="#2f5d8a" text-anchor="end">{k}</text>')
    for i, ptitle, yy, hh, chips in rows:
        o.append(f'<rect x="{GUTTER}" y="{yy}" width="{W - GUTTER - 10}" height="{hh}" rx="6" '
                 f'fill="{"#f4f6f9" if i % 2 == 0 else "#eef1f5"}"/>')
        head, _, rest = ptitle.partition(" — ")
        o.append(f'<text x="{GUTTER + 10}" y="{yy + 15}" font-size="12" font-weight="bold" fill="#222">{dg.esc(head)}</text>')
        o.append(f'<text x="{GUTTER + 10}" y="{yy + 30}" font-size="11" fill="#444">{dg.esc(fit(rest, 11, LABEL_W - 16))}</text>')
        for n, title, cx, cy, w in chips:
            dark = n in pillars
            o.append(f'<rect x="{cx:.1f}" y="{cy}" width="{w:.1f}" height="{CHIP_H}" rx="4" '
                     f'fill="{"#2f5d8a" if dark else "#ffffff"}" stroke="#9aa8b8"/>')
            col = "#ffffff" if dark else "#222"
            o.append(f'<text x="{cx + 6:.1f}" y="{cy + 15}" font-size="12" fill="{col}">'
                     f'<tspan font-weight="bold">{n}</tspan> {dg.esc(fit(title, 12, w - 30))}</text>')
            o.append(f'<text x="{cx + 6:.1f}" y="{cy + 29}" font-size="10" fill="{"#d8e4f0" if dark else "#777"}">'
                     f'{secs.get(n, 0)} {C["sec"]}</text>')
    o.append(f'<text x="20" y="{H - 24}" font-size="11" fill="#777">'
             f'{dg.esc("generated by scripts/make-structure-map.py from book/registry.typ and #prereq")}</text>')
    o.append("</svg>")
    return "\n".join(o) + "\n"


def main():
    for lang, name in (("ko", "structure-map.svg"), ("en", "structure-map-en.svg")):
        (ROOT / "docs" / name).write_text(build(lang), encoding="utf-8")
        print(f"make-structure-map: docs/{name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
