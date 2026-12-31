"""장 등록부를 읽는 공용 모듈 (RFC-0028).

원고가 장을 이름으로 가리키게 된 뒤(`#chref("loops")`), 원고를 *분석하는*
스크립트들은 그 이름을 다시 번호로 펴야 한다. 그 일을 한 곳에 모아 둔다.

    from chapters import NO, expand
    text = expand(path.read_text(encoding="utf-8"), lang="ko")
    # 이제 본문에 "32장" 이 들어 있는 것처럼 보인다 --- 옛 정규식이 그대로 통한다
"""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parent.parent
REGISTRY = ROOT / "book" / "registry.typ"

_text = REGISTRY.read_text(encoding="utf-8")
_ids = []
for _m in re.finditer(r"chapters:\s*\(([^)]*)\)", _text):
    _ids += re.findall(r'"([^"]+)"', _m.group(1))

# 장 이름도 영문 소문자·숫자·하이픈만 쓴다 (저자 지시 2026-08-16).
# 두 판이 같은 이름 하나를 가리켜야 하므로, 이름은 어느 판의 언어도 아니어야 한다.
_bad = [c for c in _ids if not re.fullmatch(r"[a-z0-9][a-z0-9-]*", c)]
if _bad:
    raise SystemExit("registry.typ: 장 이름은 영문 소문자·숫자·하이픈만 — "
                     + ", ".join(_bad))

#: 장 id → 장 번호
NO = {cid: i + 1 for i, cid in enumerate(_ids)}
#: 읽기 순서대로의 장 id
IDS = list(_ids)

#: 부 id 를 읽는 차례로 (부 번호 = 자리 + 1). 부 제목과 짝이 맞게 `id:` 줄에서 읽는다.
PART_IDS = re.findall(r'^\s*id:\s*"([a-z0-9-]+)"', _text, re.M)
_PREF = re.compile(r'#(partref|partrefs|partrange)\(([^()]*)\)(?:/\*\*/)?')


def roman(n):
    out = ""
    for v, r in ((10, "X"), (9, "IX"), (5, "V"), (4, "IV"), (1, "I")):
        while n >= v:
            out, n = out + r, n - v
    return out


def _part(m, lang):
    kind, args = m.group(1), m.group(2)
    ns = [PART_IDS.index(i) + 1 for i in re.findall(r'"([a-z0-9-]+)"', re.sub(r'\w+:\s*"[^"]*"', "", args)) if i in PART_IDS]
    if not ns:
        return m.group(0)
    if lang == "en":
        rs = [roman(n) for n in ns]
        if kind == "partref":
            return "Part " + rs[0]
        if kind == "partrange":
            return "Parts " + (" to " if "words: true" in args else "–").join(rs)
        return "Parts " + ", ".join(rs[:-1]) + " and " + rs[-1]
    head = "" if "bare: true" in args else "제"
    return head + ("–" if kind == "partrange" else "·").join(map(str, ns)) + "부"


def expand_parts(text, lang="ko"):
    """부 참조만 편다 --- 장 참조를 따로 세는 도구가 쓴다."""
    return _PREF.sub(lambda m: _part(m, lang), text)


_REF = re.compile(r'#(chref|chrefs|chrange)\(([^()]*)\)(?:/\*\*/)?')


def _nums(args):
    return [NO[i] for i in re.findall(r'"([^"]+)"', args) if i in NO]


def expand(text, lang="ko"):
    """`#chref("loops")` 를 `32장` / `chapter 32` 로 편다 (분석용). 부 참조 `#partref` 도 편다."""
    def one(m):
        kind, args = m.group(1), m.group(2)
        ns = _nums(args)
        if not ns:
            return m.group(0)
        if lang == "en":
            head = "Chapter" if "cap: true" in args else "chapter"
            if kind == "chref":
                return f"{head} {ns[0]}"
            if kind == "chrange":
                return f"{head}s {ns[0]}–{ns[-1]}"
            return f"{head}s " + (", ".join(str(n) for n in ns[:-1]) + " and " + str(ns[-1])
                                  if len(ns) > 1 else str(ns[0]))
        if kind == "chref":
            return f"{ns[0]}장"
        if kind == "chrange":
            return f"{ns[0]}–{ns[-1]}장"
        return "·".join(str(n) for n in ns) + "장"
    text = expand_parts(text, lang)
    return _REF.sub(one, text)


def lang_of(path):
    return "en" if "book-en" in str(path) else "ko"


def is_draft(path) -> bool:
    """`chapters/` 안의 *하위 폴더*에 든 파일인가 (저자 지시 2026-10-04).

    저자는 다시 쓰는 장을 `book/chapters/<작업 폴더>/ch001.typ` 처럼 장 폴더 안에
    둔다. 원고는 `chapters/` 바로 아래 파일뿐이다 --- 그 아래 폴더의 사본까지 세면
    표·각주 수가 부풀고(check-editions) 같은 문장이 두 번 잡힌다. 원고를 하위
    폴더까지 훑는 검사는 이 함수로 그런 파일을 건너뛴다.
    """
    parts = pathlib.Path(path).parts
    if "chapters" not in parts:
        return False
    return len(parts) - parts.index("chapters") > 2
