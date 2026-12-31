#!/usr/bin/env python3
"""check-small-c.py — 「첫걸음」의 예제가 작은 C(RFC-0068 §4.3) 안에 있는가.

    python3 scripts/check-small-c.py 파일.c ...      어긴 자리를 찍고 1
    python3 scripts/check-small-c.py --self-test
"""
import pathlib
import re
import sys

WORDS = {"int", "bool", "char", "void", "if", "else", "while", "for", "break", "return", "true", "false", "sizeof"}
KEYWORDS = set("""alignas alignof auto bool break case char const constexpr continue default do double else enum extern
false float for goto if inline int long nullptr register restrict return short signed sizeof static static_assert struct
switch thread_local true typedef typeof typeof_unqual union unsigned void volatile while NULL""".split())
CALLS = {"printf", "fgets", "sscanf"}
TOKEN = re.compile(r'[A-Za-z_]\w*|\d\w*|->|<<|>>|\+\+|--|&&|\|\||[-+*/%&|^=!<>]=|\S')


def problems(src):
    out = []
    src = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), src, flags=re.S)
    src = re.sub(r"(?m)^\s*// \[/?excerpt.*$", "", src)      # 발췌 표시
    defined = set(re.findall(r"^(?:int|bool|void) (\w+)\(", src, re.M))
    depth = 0
    for n, line in enumerate(src.split("\n"), 1):
        if line.startswith("#"):
            if line.strip() != "#include <stdio.h>":
                out.append((n, f"전처리 줄: {line.strip()}"))
            continue
        for s in re.findall(r'"((?:[^"\\]|\\.)*)"', line):
            for spec in re.findall(r"%[^a-zA-Z%]*[a-zA-Z%]", s):
                if not re.fullmatch(r"%-?\d*[dsc]|%%", spec):
                    out.append((n, f"서식 {spec}"))
        code = re.sub(r"'(?:[^'\\]|\\.)'", "0", re.sub(r'"(?:[^"\\]|\\.)*"', "0", line))
        t = TOKEN.findall(code)
        for i, x in enumerate(t):
            prev, nxt = t[i - 1] if i else "", t[i + 1] if i + 1 < len(t) else ""
            if x in KEYWORDS and x not in WORDS:
                out.append((n, f"낱말 {x}"))
            elif re.match(r"[A-Za-z_]", x) and nxt == "(" and x not in KEYWORDS | CALLS | defined:
                out.append((n, f"함수 {x}"))
            elif x in ("->", "<<", ">>", "|", "^", "~", "?", ".", "&=", "|=", "^="):
                out.append((n, f"연산자 {x}"))
            elif x == "&" and "sscanf" not in t[:i]:
                out.append((n, "연산자 &"))
            elif x == "*" and (prev in ("int", "char", "bool", "void", "(", ",", "=", ";", "{", "}", "return", "")):
                out.append((n, "포인터 *"))
            elif x == "(" and nxt in ("int", "char", "bool") and t[i + 2:i + 3] == [")"]:
                out.append((n, "형변환"))
            elif x == "char" and not re.search(r"\bchar line\[\d+\]", code):
                out.append((n, "char 는 줄을 담는 그릇(char line[N])으로만 쓴다"))
            elif depth == 0 and x == ";":
                out.append((n, "함수 밖의 선언"))
            depth += (x == "{") - (x == "}")
    return out


def self_test():
    ok = '#include <stdio.h>\nint f(int a[], int n)\n{\n    return a[0] * n;\n}\n'
    body = "int main(void)\n{\n    %s\n}\n"
    bad = ["int *p;", "x = y ? 1 : 2;", "int n = (int)x;", "switch (x) {}", "x = strlen(s);", 'printf("%f", x);',
           "p->x = 1;", "x = a & b;", "continue;", "char c = 0;", "double d;", "x = 1 << 2;"]
    good = ['char line[100] = "";', 'sscanf(line, "%d", &n);', "x = a * b;", "bool ok = !done && a % 2 == 0;", 'printf("%3d%%\\n", x);']
    wrong = [b for b in bad if not problems(body % b)] + [g for g in good if problems(body % g)]
    wrong += [ok] if problems(ok) else []
    wrong += [] if problems("int total;\n") and problems("#define N 3\n") else ["file scope"]
    print(f"small-c self-test: {len(bad) + len(good) + 3 - len(wrong)}/{len(bad) + len(good) + 3} ok", *wrong)
    return bool(wrong)


if __name__ == "__main__":
    if "--self-test" in sys.argv:
        sys.exit(self_test())
    bad = [(f, n, p) for f in sys.argv[1:] for n, p in problems(pathlib.Path(f).read_text(encoding="utf-8"))]
    for f, n, p in bad:
        print(f"{f}:{n}: {p}")
    print(f"small-c: 파일 {len(sys.argv) - 1}개, 어긋남 {len(bad)}건")
    sys.exit(bool(bad))
