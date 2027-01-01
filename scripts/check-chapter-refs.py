#!/usr/bin/env python3
"""장 참조가 *이름*으로 되어 있는지, 두 판이 같은 장을 가리키는지 본다 (RFC-0028 §3.4).

옛 `check-xrefs.py` 는 두 판의 *장 번호* 집합을 맞대어 봤다. 번호가 원고에서
사라진 지금은 물을 것이 둘로 바뀐다.

  ① 원고에 *맨 숫자 장 참조*가 남아 있지 않은가
     (`32장`, `chapter 32` --- 이제는 `#chref("loops")` 로 적는다)
  ② 같은 장의 두 판이 *같은 장들*을 가리키는가
     번호가 아니라 id 를 맞대므로, 한쪽만 고친 참조가 바로 드러난다.

②는 옛 검사보다 세다. 예전에는 두 판이 *나란히 틀리면* 통과했지만(실제로
영어판 94장이 「82 (memory layout)」이라고 한 장 어긋나 있었다), id 는 뜻이
있어서 그런 어긋남이 눈에 띈다.

여기에 참조를 *글로 읽었을 때* 틀리는 것 둘을 더 본다 (RFC-0093 §4).

  ③ 참조 뒤의 조사가 받침에 맞고 붙어 있는가 (「41장가」, 「44장 에서」)
  ④ 연습문제 머리글의 장 범위가 실제 문제의 장과 같은가

사용법: python3 scripts/check-chapter-refs.py
종료 상태: 어긋난 곳이 있으면 1
"""
import pathlib
import re
import sys
from chapters import PART_IDS, is_draft, roman   # chapters/ 안의 작업 폴더는 원고가 아니다

ROOT = pathlib.Path(__file__).resolve().parent.parent
KO, EN = ROOT / "book", ROOT / "book-en"
SKIP = {"lib.typ", "registry.typ", "style.typ", "main.typ", "style-specimen.typ"}

FENCE = re.compile(r"```[\s\S]*?```")
INLINE = re.compile(r"`[^`\n]*`")
# ★ 예전에는 따옴표 안을 통째로 지웠다(`"[^"\n]*"`). 그런데 한국어 본문은
#   인용에 그 따옴표를 쓴다 --- 「그때의 "선언"과, 23장에서 배운 "변수」의 가운데가
#   문자열로 오인되어 맨 숫자 참조 넷이 여러 판 동안 숨어 있었다. 지금은
#   *함수 호출의 인자*만 지운다. 경로 인자(`#demo("examples/ch57/…")`)가 표적이다.
CALL = re.compile(r'#[A-Za-z][\w-]*\([^()]*\)')
# ★ 예전에는 뒤에 한글이 오면 그냥 넘겼다(`(?![가-힣])`). 그런데 한국어는 조사가
#   바로 붙는다 --- 「51장에서 배운」이 그래서 여러 판 동안 숨었다. 지금은 조사를
#   허용하고, 「장」으로 시작하는 *다른 낱말*(장면·장치…)만 뺀다.
BARE_KO = re.compile(r"(?<![\d.])\d{1,3}\s*장(?![면치벽독][가-힣]|가|기)")
BARE_EN = re.compile(r"\b(?:[Cc]hapters?\s+\d{1,3}|ch\.\s*\d{1,3})\b")
REF = re.compile(r'#(?:chref|chrefs|chrange)\(([^()]*)\)')


def prose(path):
    t = path.read_text(encoding="utf-8")
    return CALL.sub(" ", INLINE.sub(" ", FENCE.sub(" ", t)))


def ids_in(path):
    return set(re.findall(r'"([^"]+)"', " ".join(REF.findall(path.read_text(encoding="utf-8")))))


def main():
    bad = 0

    # ① 맨 숫자 참조가 남았는가
    for base, pat in ((KO, BARE_KO), (EN, BARE_EN)):
        for path in [p for p in sorted(base.rglob("*.typ")) if not is_draft(p)]:
            if path.name in SKIP:
                continue
            for m in pat.finditer(prose(path)):
                bad += 1
                print(f"  ⚠️  맨 숫자 참조  {path.relative_to(ROOT)}: {m.group(0).strip()}")

    # ★ 두 자리가 더 있었다(2026-12-30). 「네 장(6\\~9)」처럼 「장」이 *괄호 앞*에 오면
    #   위의 꼴에 안 걸리고, 코드 블록 안의 주석(「(3장)」)은 통째로 지워져 안 보인다.
    #   코드 안에서는 `#chref` 를 쓸 수 없으므로 번호 대신 주제의 이름을 적는다.
    RANGE = {KO: re.compile(r"장\s*\(\d{1,3}\s*\\?[~–-]\s*\d{1,3}\)"),
             EN: re.compile(r"chapters\s*\(\d{1,3}\s*(?:to|\\?[~–-])\s*\d{1,3}\)")}
    for base, pat in ((KO, BARE_KO), (EN, BARE_EN)):
        for path in [p for p in sorted(base.rglob("*.typ")) if not is_draft(p)]:
            if path.name in SKIP:
                continue
            text = path.read_text(encoding="utf-8")
            hits = list(RANGE[base].finditer(text))
            for block in FENCE.finditer(text):
                hits += pat.finditer(block.group(0))
            for m in hits:
                bad += 1
                print(f"  ⚠️  맨 숫자 참조(괄호·코드)  {path.relative_to(ROOT)}: {m.group(0).strip()}")

    # ★ *표·그림* 참조 뒤에는 「이/가」·「은/는」·「을/를」을 붙이지 않는다.
    #   그 참조는 숫자로 끝나서(「표 40.7」) 번호가 바뀌면 받침이 바뀌고, 조사가
    #   틀리게 된다 --- 실제로 「표 40.7가」가 인쇄됐다. 「에」·「에서」처럼 변하지
    #   않는 조사를 쓰거나 문장을 바꾼다.
    #   장 참조는 해당 없다. 언제나 「…장」으로 끝나므로 조사가 변하지 않는다.
    VAR_JOSA = re.compile(r'#(?:tblref|figref)\([^()]*\)(?:/\*\*/)?(이|가|은|는|을|를)(?![가-힣])')
    for path in [p for p in sorted(KO.rglob("*.typ")) if not is_draft(p)]:
        if path.name in SKIP:
            continue
        for m in VAR_JOSA.finditer(path.read_text(encoding="utf-8")):
            bad += 1
            print(f"  ⚠️  참조 뒤 변이 조사 「{m.group(1)}」  {path.relative_to(ROOT)}: "
                  f"{m.group(0)[-24:]}")

    # ★ 장·부의 *구간*은 en dash 로 적는다 --- `#chrange` 가 「16–26장」으로 펴고,
    #   본문의 「제3–5부」도 같은 기호다. 물결표(`~`)는 *값*의 범위에만 쓴다
    #   (`0x20~0x7E`, `A`~`Z`, 1~4바이트). 두 기호가 섞이면 읽는 사람이 무엇이
    #   장이고 무엇이 값인지 기호로 가를 수 없다. (2026-08-31 저자 지시)
    STRUCT_TILDE = re.compile(r"제\s*\d+\s*\\?~\s*\d+\s*[부장]|[Pp]arts?\s+[IVX]+\s*\\?~")
    for base in (KO, EN):
        for path in [p for p in sorted(base.rglob("*.typ")) if not is_draft(p)]:
            if path.name in SKIP:
                continue
            for m in STRUCT_TILDE.finditer(path.read_text(encoding="utf-8")):
                bad += 1
                print(f"  \u26a0\ufe0f  구간에 물결표  {path.relative_to(ROOT)}: "
                      f"{m.group(0).strip()} --- en dash 로 적는다")

    # ★ 부 번호도 글자로 적지 않는다 --- `#partref("storage")` 로 적는다(RFC-0074 §2).
    #   부를 끼우면 글자로 적은 번호는 *조용히 다른 부*를 가리킨다.
    #   「0부터」 · 「15부로 이루어진」처럼 부를 가리키지 않는 말은 걸지 않는다.
    BARE_PART = {KO: re.compile(r"제\s*\d+(?:\s*[–~·]\s*\d+)?\s*부|(?<![\d.+])\d{1,2}부(?=[를가는은의에와 ])(?!로)"),
                 EN: re.compile(r"\bParts?\s+[IVX]+\b")}
    PART_ARG = re.compile(r"#(?:partref|partrefs|partrange)\(([^()]*)\)")
    for base, pat in BARE_PART.items():
        for path in [p for p in sorted(base.rglob("*.typ")) if not is_draft(p)]:
            if path.name in SKIP:
                continue
            for m in pat.finditer(prose(path)):
                bad += 1
                print(f"  ⚠️  글자로 적은 부 번호  {path.relative_to(ROOT)}: {m.group(0).strip()}")
            for m in PART_ARG.finditer(path.read_text(encoding="utf-8")):
                for pid in re.findall(r'"([^"]+)"', m.group(1)):
                    if pid not in PART_IDS:
                        bad += 1
                        print(f"  ⚠️  없는 부 id  {path.relative_to(ROOT)}: {pid}")
    # 등록부의 부 *제목*은 번호를 글자로 갖는다(제목을 읽는 도구가 여럿이다). 자리와 맞는지만 본다.
    reg_text = (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")
    for i, (k, e) in enumerate(zip(re.findall(r'ko: "제(\d+)부', reg_text), re.findall(r'en: "Part ([IVX]+)', reg_text)), 1):
        if int(k) != i or e != roman(i):
            bad += 1
            print(f"  ⚠️  부 제목의 번호가 자리와 다르다  registry.typ: {i}번째가 제{k}부 / Part {e}")

    # ★ 목록(`#chrefs`)의 장 번호가 오름차순인가.
    #   내림차순이면 두 가지가 걸린다 --- 읽는 사람이 순서를 근거로 짚지 못하고,
    #   무엇보다 「51·48장」처럼 *범위로 오해*되기 쉽다. 범위를 뜻했다면 도구가
    #   따로 있다: `#chrange(a, b)` 가 「48–51장」으로 편다.
    #   (2026-08-31 저자 지적: 「1·15장」이 1장과 15장으로 읽힌다.)
    import chapters as _chreg
    order = {cid: i for i, cid in enumerate(_chreg.ids(), 1)} if hasattr(_chreg, "ids") else None
    if order is None:
        reg = (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")
        cids = []
        for m in re.finditer(r"chapters:\s*\(([^)]*)\)", reg):
            cids += re.findall(r'"([^"]+)"', m.group(1))
        order = {cid: i for i, cid in enumerate(cids, 1)}
    for base in (KO, EN):
        for path in [p for p in sorted(base.rglob("*.typ")) if not is_draft(p)]:
            if path.name in SKIP:
                continue
            for m in re.finditer(r"#chrefs\(([^()]*)\)", path.read_text(encoding="utf-8")):
                args = re.findall(r'"([^"]+)"', m.group(1))
                ns = [order.get(a) for a in args]
                if len(ns) < 2 or any(n is None for n in ns):
                    continue
                if ns != sorted(ns):
                    bad += 1
                    print(f"  \u26a0\ufe0f  장 목록이 내림차순  {path.relative_to(ROOT)}: "
                          f"{', '.join(args)} = {ns}")
                # ★ 이어진 두 장은 목록이 아니라 *구간*이다. 「47·48장」은 틀리지
                #   않지만, 점을 「떨어진 장들」에만 남겨 두면 기호 자체가 뜻을
                #   나른다 --- 점이면 흩어져 있고 대시면 이어져 있다.
                #   (2026-08-31 저자 지적: 부록 H 에 점이 여전히 남아 있다.)
                elif len(ns) == 2 and ns[1] - ns[0] == 1:
                    bad += 1
                    print(f"  \u26a0\ufe0f  이어진 두 장은 구간이다  "
                          f"{path.relative_to(ROOT)}: {', '.join(args)} = "
                          f"{ns[0]}·{ns[1]} --- #chrange 를 쓴다")

    # ★ 장 참조는 언제나 「…장」, 부 참조는 「…부」로 끝나므로 조사가 정해진다. 「41장가」·
    #   「44장 에서」가 여러 판 동안 인쇄됐다(RFC-0093 §4). 조사는 받침에 맞춰 *붙여* 쓴다.
    WRONG = re.compile(r"#(?:chref|chrefs|chrange)\([^()]*\)(?:/\*\*/)? ?(?:가|는|를|와|로|로는|로서|와는|와의)(?![가-힣])"
                       r"|#(?:partref|partrefs|partrange)\([^()]*\)(?:/\*\*/)? ?(?:은|을|과|으로|과의)(?![가-힣])")
    APART = re.compile(r"#(?:chref|chrefs|chrange|partref|partrefs|partrange)\([^()]*\) +"
                       r"(?:에서|에서는|에서도|에는|에도|에|의|은|을|과|으로|까지|부터|처럼|이다|이라)(?![가-힣])")
    # 연습문제 머리글의 장 범위(`#chrange(…)` 의 「…에서 낸 문제」)와 실제 문제의 장
    _ids = [i for g in re.findall(r"chapters:\s*\(([^)]*)\)", (ROOT / "book" / "registry.typ").read_text(encoding="utf-8")) for i in re.findall(r'"([^"]+)"', g)]
    _pos = {c: i for i, c in enumerate(_ids)}
    for path in [p for p in sorted(KO.rglob("*.typ")) if not is_draft(p)]:
        if path.name in SKIP:
            continue
        text = FENCE.sub(" ", path.read_text(encoding="utf-8"))
        for name, pat in (("받침에 안 맞는 조사", WRONG), ("참조와 떨어진 조사", APART)):
            for m in pat.finditer(text):
                bad += 1
                print(f"  ⚠️  {name}  {path.relative_to(ROOT)}: {m.group(0)}")
    for base in (KO, EN):
        for path in sorted((base / "exercises").glob("ex*.typ")):
            text = path.read_text(encoding="utf-8")
            head = re.search(r'#chrange\("([^"]+)", *"([^"]+)"\)', text[:1500])
            used = [_pos[c] for c in re.findall(r'\bch: *"([^"]+)"', text) if c in _pos]
            if head and used and (_pos.get(head.group(1)) != min(used) or _pos.get(head.group(2)) != max(used)):
                bad += 1
                print(f"  ⚠️  머리글의 장 범위  {path.relative_to(ROOT)}: {head.group(0)} --- 문제는 {_ids[min(used)]} ~ {_ids[max(used)]}")

    # ② 두 판이 같은 장을 가리키는가
    pairs = 0
    for ko in sorted((KO / "chapters").glob("ch*.typ")):
        en = EN / "chapters" / ko.name
        if not en.exists():
            continue
        pairs += 1
        a, b = ids_in(ko), ids_in(en)
        if a != b:
            bad += 1
            only_ko = ", ".join(sorted(a - b)) or "—"
            only_en = ", ".join(sorted(b - a)) or "—"
            print(f"  ⚠️  {ko.name}: 한국어판에만 [{only_ko}] · 영어판에만 [{only_en}]")

    if bad:
        print(f"check-chapter-refs: 어긋난 곳 {bad}건", file=sys.stderr)
        return 1
    print(f"check-chapter-refs: 장 참조가 모두 이름이고, 두 판 {pairs}장이 같은 장을 가리킨다")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
