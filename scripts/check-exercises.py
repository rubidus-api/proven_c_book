#!/usr/bin/env python3
"""연습문제와 해답을 본다 (RFC-0060, RFC-0065).

문제는 `book/exercises/exNN.typ`(부마다), 해답은 `book/back/answers.typ` 에 있고, 영어판도
같은 자리에 있다. 모든 부에 거는 검사:
  ① 문제마다 같은 id 의 해답이 있고, 해답마다 같은 id 의 문제가 있다.
  ② id 는 그 파일의 번호로 시작한다(ex07.typ 의 문제는 "7-…").
  ③ 두 판의 id 목록이 같다.
  ④ (--check 에서만) 빈자리 표시 `#exercises-pending()` 가 하나도 남지 않았다.

완료 부(`docs/exercises-done.txt` 에 적힌 부 번호)에만 거는 검사 (RFC-0065 §6.1):
  ⑤ 모든 문제에 ch(그 부의 장) · kind · form · level, `#exercise(` 호출은 한 줄
  ⑥ 종류 · 난이도 · 형식의 비율이 띠 안 (정수 경계 floor(n·lo) ≤ k ≤ ceil(n·hi))
  ⑦ 장마다 최소 문제 수 (섞어 풀기는 세지 않는다)
  ⑧ 「섞어 풀기」가 하나, 그 아래 문제가 부의 20 % 이상
  ⑨ 장 묶음은 등록부 순서, 묶음의 첫 문제는 ★
  ⑩ 두 판이 (id, ch, kind, form, level, 섞어 풀기 여부)의 차례까지 같다
  ⑪ 작성 문제(제3부부터)의 해답에 참고 답안(`#demo` 예제 또는 코드 블록)
  ⑫ 해답의 첫 문장이 굵은 요점(`*…*`)
  ⑬ 해답 쪽의 차례가 문제 쪽의 차례와 같다(머리 번호를 문제에서 계산하므로)

모든 부: 문제 · 해답 본문에서 다른 문제를 맨 id(「5-4」)로 적지 않는다 --- `#exref("5-4")` 로 적는다.
화면 번호는 계산되므로(RFC-0065 §3.1) 맨 숫자는 문제를 옮기면 어긋난다.

  check-exercises.py              짝 · 완료 부를 본다(어긋나면 1)
  check-exercises.py --check      빈자리가 남아도 1 --- 릴리스 게이트
  check-exercises.py --strict     완료 부 목록과 상관없이 모든 부에 ⑤–⑫
  check-exercises.py --self-test  고정 입력으로 이 검사 자신을 시험한다 (T005)
"""
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
from chapters import IDS, expand  # noqa: E402
import page_names  # noqa: E402

DONE = ROOT / "docs" / "exercises-done.txt"
PENDING = "#exercises-pending()"
EX_ANY = re.compile(r'#exercise\(\s*"([^"]+)"')
EX_LINE = re.compile(r'^#exercise\("([^"]+)"((?:,[ \t]*[a-z]+:[ \t]*(?:"[^"]*"|\d+))*)\)\[', re.M)
ARG = re.compile(r'([a-z]+):\s*(?:"([^"]*)"|(\d+))')
ANS = re.compile(r'#answer\(\s*"([^"]+)"')
ANS_BLOCK = re.compile(r'^#answer\("([^"]+)"\)\[(.*?)^\]', re.M | re.S)
MIXED = re.compile(r'^#exercises-mixed\(', re.M)

KINDS = ("concept", "applied", "write")
FORMS = ("predict", "explain", "judge", "trace", "fix", "diagnose", "tool", "review",
         "choose", "parsons", "complete", "write", "tests", "calc")
# 핵심 장(◆)과 메타 장 --- RFC-0065 §2.1 · §4
CORE = {"addresses", "regions", "integers-repr", "floats-repr", "charsets", "memory-ladder",
        "optimisation", "hello", "compilation", "constants", "output", "functions", "input",
        "integers", "conversions", "loops", "assignment", "pointers", "pointer-rules", "arrays",
        "arrays-vs-pointers", "strings", "lifetime", "dynamic-memory", "structs", "serialization",
        "expressions", "ub", "memory-errors", "linking", "preprocessor", "function-pointers",
        "declarations", "oop-tables", "stdio1", "stdio2", "string-h", "stdlib-h", "errno-assert",
        "threads", "atomics", "sumcsv-parse", "sumcsv-io", "proven-errors", "proven-alloc",
        "proven-strings", "practice", "build-test"}
META = {"intro", "stdlib-tour", "wrapup"}


# 부의 역할마다 종류의 띠 (RFC-0065 §2, RFC-0068 §6). 여기에 없는 부는 원리 · 참고 · 맺음이다.
BACKGROUND = {"ground", "machine-truth"}
BUILDING = {"first-steps", "building"}           # 새 부 둘(RFC-0069 · 0071)
MIX = {"background": {"concept": (.4, .6), "applied": (.2, .4), "write": (.1, .3)},
       "building": {"concept": (.1, .3), "applied": (.2, .4), "write": (.4, .6)},
       "principle": {"concept": (.2, .4), "applied": (.3, .5), "write": (.2, .4)}}


def role(pid):
    return "background" if pid in BACKGROUND else "building" if pid in BUILDING else "principle"


def parts_of_registry():
    """문제 파일의 번호(exNN 의 NN) → (그 부의 장들, 역할). 번호는 열쇠일 뿐 부의 자리가 아니다(RFC-0067)."""
    return {int(ex[2:]): (chs, role(pid)) for pid, ex, chs in page_names.registry()}


def chapter_minimum(ch):
    if ch in META:
        return 1
    if ch in CORE:
        return 4
    n = IDS.index(ch) + 1
    lines = (ROOT / "book" / "chapters" / f"ch{n:03d}.typ").read_text(encoding="utf-8").count("\n")
    return 2 if lines < 200 else 3


def band(n, lo, hi):
    return math.floor(n * lo + 1e-9), math.ceil(n * hi - 1e-9)


def parse_exercises(text):
    """[(id, args dict, mixed)] in order; problems for calls that are not one-line."""
    problems, out = [], []
    calls = EX_ANY.findall(text)
    lines = {m.group(1): m for m in EX_LINE.finditer(text)}
    mixed_at = MIXED.search(text)
    for i in calls:
        m = lines.get(i)
        if not m:
            problems.append(f"문제 {i}: `#exercise(` 호출이 줄 첫머리의 한 줄 꼴이 아니다")
            continue
        args = {k: (v if v else int(d)) for k, v, d in ARG.findall(m.group(2))}
        out.append((i, args, bool(mixed_at and m.start() > mixed_at.start())))
    return out, problems, len(MIXED.findall(text))


def check_part(part, chapters, text, answers, mix="principle"):
    """RFC-0065 §6.1 ⑤–⑫ for one part. Returns (problems, signature)."""
    P = []
    exs, pr, n_mixed = parse_exercises(text)
    P += pr
    n = len(exs)
    if n == 0:
        return [f"제{part}부: 문제가 없다"], []
    sig = []
    for i, a, mixed in exs:
        for key in ("ch", "kind", "form", "level"):
            if key not in a:
                P.append(f"문제 {i}: {key} 가 없다")
        if a.get("ch") and a["ch"] not in chapters:
            P.append(f"문제 {i}: ch {a['ch']} 는 제{part}부의 장이 아니다")
        if a.get("kind") and a["kind"] not in KINDS:
            P.append(f"문제 {i}: kind {a['kind']}")
        if a.get("form") and a["form"] not in FORMS:
            P.append(f"문제 {i}: form {a['form']}")
        if a.get("level") not in (None, 1, 2, 3):
            P.append(f"문제 {i}: level {a['level']}")
        sig.append((i, a.get("ch"), a.get("kind"), a.get("form"), a.get("level"), mixed))
    if P:
        return P, sig
    # ⑥ 비율
    want = MIX[mix]
    for k, (lo, hi) in want.items():
        c = sum(1 for s in sig if s[2] == k)
        a, b = band(n, lo, hi)
        if not a <= c <= b:
            P.append(f"제{part}부: {k} {c}/{n} --- 띠 {a}–{b} 밖")
    for lv, (lo, hi) in {1: (.3, .4), 2: (.4, .5), 3: (.15, .25)}.items():
        c = sum(1 for s in sig if s[4] == lv)
        a, b = band(n, lo, hi)
        if not a <= c <= b:
            P.append(f"제{part}부: ★×{lv} {c}/{n} --- 띠 {a}–{b} 밖")
    applied = [s for s in sig if s[2] == "applied"]
    if applied:
        fix = sum(1 for s in applied if s[3] == "fix")
        dx = sum(1 for s in applied if s[3] in ("diagnose", "tool", "review"))
        if fix > math.ceil(len(applied) * .5):
            P.append(f"제{part}부: 실전 가운데 fix {fix}/{len(applied)} --- 절반을 넘는다")
        if dx < math.floor(len(applied) * .3):
            P.append(f"제{part}부: 실전 가운데 diagnose·tool·review {dx}/{len(applied)} --- 30 % 미만")
    # ⑦ 장마다 최소
    for ch in chapters:
        c = sum(1 for s in sig if s[1] == ch and not s[5])
        if c < chapter_minimum(ch):
            P.append(f"제{part}부: {ch} 묶음 {c}문제 --- 최소 {chapter_minimum(ch)}")
    # ⑧ 섞어 풀기
    if n_mixed != 1:
        P.append(f"제{part}부: 「섞어 풀기」가 {n_mixed}개 --- 하나여야 한다")
    else:
        c = sum(1 for s in sig if s[5])
        if c < math.floor(n * .2):
            P.append(f"제{part}부: 섞어 풀기 {c}/{n} --- 20 % 미만")
    # ⑨ 순서와 첫 문제 ★
    order = [s for s in sig if not s[5]]
    pos = [chapters.index(s[1]) for s in order]
    if pos != sorted(pos):
        P.append(f"제{part}부: 장 묶음이 등록부 순서가 아니다")
    seen = set()
    for s in order:
        if s[1] not in seen:
            seen.add(s[1])
            if s[4] != 1:
                P.append(f"문제 {s[0]}: {s[1]} 묶음의 첫 문제가 ★ 가 아니다")
    # ⑪ ⑫ 해답
    for s in sig:
        body = answers.get(s[0], "")
        if s[2] == "write" and mix != "background" and not re.search(r'#demo\("|^```(c|sh|make)\b', body, re.M):
            P.append(f"해답 {s[0]}: 작성 문제의 참고 답안(#demo 또는 코드 블록)이 없다")
        if not body.lstrip().startswith("*"):
            P.append(f"해답 {s[0]}: 첫 문장이 굵은 요점(*…*)이 아니다")
        else:
            # 요점 안에 * 를 겹치면 Typst 가 짝을 잘못 맞춘다: 여는 * 다음의 첫 * 는 닫는 자리여야 한다
            flat = re.sub(r"`[^`]*`", "", body.lstrip())
            nxt = re.search(r"\*(.?)", flat[1:], re.S)
            if nxt and nxt.group(1) and not re.match(r"[\s.,;:)\]]", nxt.group(1)):
                P.append(f"해답 {s[0]}: 굵은 요점 안에 * 가 겹쳤다")
        prose = re.sub(r"```.*?```|^// snippet-context:[^\n]*|\\\*", "", body, flags=re.S | re.M)
        if re.sub(r"`[^`\n]*`", "", prose).count("*") % 2:
            P.append(f"해답 {s[0]}: 강조 * 의 짝이 맞지 않는다")
    return P, sig


def scan(tree):
    exs, problems, pending, texts = {}, [], 0, {}
    for f in sorted((ROOT / tree / "exercises").glob("ex*.typ")):
        part = int(f.stem[2:])
        text = f.read_text(encoding="utf-8")
        texts[part] = text
        pending += text.count(PENDING)
        for i in EX_ANY.findall(text):
            if not i.startswith(f"{part}-"):
                problems.append(f"{f.relative_to(ROOT)}: 문제 {i} 는 제{part}부 id 가 아니다")
            if i in exs:
                problems.append(f"{f.relative_to(ROOT)}: 문제 {i} 가 두 번 나온다")
            exs[i] = f
    ans_file = ROOT / tree / "back" / "answers.typ"
    text = ans_file.read_text(encoding="utf-8") if ans_file.exists() else ""
    pending += text.count(PENDING)
    answers = ANS.findall(text)
    bodies = {m.group(1): m.group(2) for m in ANS_BLOCK.finditer(text)}
    for i in sorted(set(exs) - set(answers)):
        problems.append(f"{tree}: 문제 {i} 에 해답이 없다")
    for i in sorted(set(answers) - set(exs)):
        problems.append(f"{tree}: 해답 {i} 에 문제가 없다")
    return set(exs), problems, pending, texts, bodies


BARE = re.compile(r'(?<![\w"/.\-#−–])(\d{1,2}-\d{1,2})(?![\w"/\-]|\.\w|\()')


def bare_ids(text, ids):
    """Lines that name another exercise by a bare id outside code."""
    out, block = [], False
    for n, line in enumerate(text.split("\n"), 1):
        if line.startswith("```"):
            block = not block
            continue
        if block or line.startswith("//") or re.match(r'\s*#(exercise|answer|demo|table)\(', line):
            continue
        for k, part in enumerate(re.split(r'(`[^`]*`|"[^"]*")', line)):
            if k % 2 == 0:
                for m in BARE.finditer(part):
                    if m.group(1) in ids:
                        out.append((n, m.group(1)))
    return out


def answer_order(tree, part):
    text = (ROOT / tree / "back" / "answers.typ").read_text(encoding="utf-8")
    head = re.search(rf'^== .*<answers-ex{part:02d}>\n', text, re.M)
    if not head:
        return []
    rest = text[head.end():]
    nxt = re.search(r'^== ', rest, re.M)
    return ANS.findall(rest[:nxt.start()] if nxt else rest)


def done_parts():
    if not DONE.exists():
        return set()
    return {int(x) for x in re.findall(r'^\s*(\d+)\s*(?:#.*)?$', DONE.read_text(encoding="utf-8"), re.M)}


def self_test():
    reg = {1: ["a1", "a2"]}
    ok_text = ('#exercise("3-1", ch: "a1", kind: "concept", form: "explain", level: 1)[x\n]\n'
               '#exercise("3-2", ch: "a1", kind: "applied", form: "diagnose", level: 2)[x\n]\n'
               '#exercise("3-3", ch: "a2", kind: "write", form: "write", level: 1)[x\n]\n'
               '#exercises-mixed(3)\n'
               '#exercise("3-4", ch: "a1", kind: "applied", form: "fix", level: 3)[x\n]\n')
    ans = {"3-1": "*요점.*", "3-2": "*요점.*", "3-3": "*요점.*\n#demo(\"examples/x.c\")", "3-4": "*요점.*"}
    global chapter_minimum
    real_min = chapter_minimum
    chapter_minimum = lambda ch: 1  # noqa: E731
    try:
        cases = [
            ("good", ok_text, ans, 0),
            ("missing kind", ok_text.replace('kind: "concept", ', ''), ans, 1),
            ("chapter of another part", ok_text.replace('ch: "a2"', 'ch: "zz"'), ans, 1),
            ("order", ok_text.replace('"3-1", ch: "a1"', '"3-1", ch: "a2"'), ans, 1),
            ("first not ★", ok_text.replace('form: "explain", level: 1', 'form: "explain", level: 2'), ans, 1),
            ("no mixed", ok_text.replace('#exercises-mixed(3)\n', ''), ans, 1),
            ("write without code", ok_text, dict(ans, **{"3-3": "*요점.*"}), 1),
            ("answer without gist", ok_text, dict(ans, **{"3-1": "요점."}), 1),
            ("nested star in gist", ok_text, dict(ans, **{"3-1": "*요점 *안*의 별.*"}), 1),
            ("unbalanced star", ok_text, dict(ans, **{"3-1": "*요점.* 본문 *강조."}), 1),
            ("multi-line call", ok_text.replace('#exercise("3-1", ', '#exercise("3-1",\n  '), ans, 1),
        ]
        bad = 0
        for name, text, a, want in cases:
            P, _ = check_part(3, reg[1], text, a)
            got = 1 if P else 0
            mark = "ok" if got == want else "FAIL"
            if got != want:
                bad += 1
            print(f"  {mark}  {name}: {len(P)} problem(s){' --- ' + P[0] if P and got != want else ''}")
    finally:
        chapter_minimum = real_min
    print(f"check-exercises self-test: {len(cases) - bad}/{len(cases)} ok")
    return 1 if bad else 0


def main():
    if "--self-test" in sys.argv:
        return self_test()
    check = "--check" in sys.argv
    strict = "--strict" in sys.argv
    ko, p_ko, n_ko, t_ko, a_ko = scan("book")
    en, p_en, n_en, t_en, a_en = scan("book-en")
    problems = p_ko + p_en
    if ko != en:
        problems.append(f"두 판의 문제 id 가 다르다: 한국어판에만 {sorted(ko - en)}, 영어판에만 {sorted(en - ko)}")
    for tree in ("book", "book-en"):
        files = sorted((ROOT / tree / "exercises").glob("ex*.typ")) + [ROOT / tree / "back" / "answers.typ"]
        for f in files:
            for n, i in bare_ids(f.read_text(encoding="utf-8"), ko | en):
                problems.append(f"{f.relative_to(ROOT)}:{n}: 문제 {i} 를 맨 id 로 적었다 --- #exref(\"{i}\")")
    for f in (ROOT / "book-en").rglob("*.typ"):
        for n, line in enumerate(f.read_text(encoding="utf-8").split("\n"), 1):
            if '#demo("examples/' in line:
                problems.append(f"{f.relative_to(ROOT)}:{n}: 영어판이 한국어 예제 트리를 싣는다 --- examples-en/")
    # 제목은 `#partref("id")` 로 적는다(RFC-0074). 펴서 *맞는 부*를 가리키는지 본다
    roman = "I II III IV V VI VII VIII IX X XI XII XIII XIV XV XVI XVII XVIII XIX XX".split()
    for k, (_, ex, _) in enumerate(page_names.registry()):
        for tree, want in (("book", f"제{k + 1}부"), ("book-en", f"Part {roman[k]} ")):
            for path, mark in ((f"exercises/{ex}.typ", f"<exercises-{ex}>"), ("back/answers.typ", f"<answers-{ex}>")):
                head = [l for l in expand((ROOT / tree / path).read_text(encoding="utf-8"), "ko" if tree == "book" else "en").split("\n") if l.startswith("=") and l.endswith(mark)]
                if len(head) != 1 or want not in head[0] + " ":
                    problems.append(f"{tree}/{path}: {mark} 의 제목이 「{want.strip()}」이 아니다: {head}")
    reg = parts_of_registry()
    targets = set(t_ko) if strict else done_parts()
    for part in sorted(targets):
        pk, sk = check_part(part, reg[part][0], t_ko.get(part, ""), a_ko, reg[part][1])
        pe, se = check_part(part, reg[part][0], t_en.get(part, ""), a_en, reg[part][1])
        problems += [f"(한) {p}" for p in pk] + [f"(영) {p}" for p in pe]
        for tree, sig in (("book", sk), ("book-en", se)):
            if answer_order(tree, part) != [x[0] for x in sig]:
                problems.append(f"{tree}: 제{part}부 해답의 차례가 문제의 차례와 다르다")
        if sk != se:
            problems.append(f"제{part}부: 두 판의 (id, ch, kind, form, level, 섞어 풀기) 차례가 다르다")
    for p in problems:
        print("  ✗ " + p)
    scope = "모든 부" if strict else (f"완료 부 {sorted(targets)}" if targets else "완료 부 없음")
    print(f"check-exercises: 문제 {len(ko)}개(한) · {len(en)}개(영) · 빈자리 {n_ko}곳(한) · {n_en}곳(영) · "
          f"{scope} · 어긋남 {len(problems)}건")
    if problems:
        return 1
    if check and (n_ko or n_en):
        print("check-exercises: 아직 채우지 않은 빈자리가 있다 --- 배포하지 않는다")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
