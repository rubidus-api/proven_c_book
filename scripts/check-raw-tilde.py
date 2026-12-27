#!/usr/bin/env python3
"""원고 글 속의 날것 `~` 를 막는다 (2026-12-27).

Typst 는 `~` 를 줄바꿈 없는 빈칸으로 읽는다. 「1~3박자」가 「1 3박자」로, 정수 범위 표의
「−128 ~ +127」이 물결 없이 찍혀 나갔다. 물결을 찍으려면 `\\~` 로 적는다. 정말 줄바꿈
없는 빈칸이 필요하면 `#sym.space.nobreak` 를 쓴다.

코드(``` 묶음, ` ` 속), 주석, 따옴표로 준 주소(#link("…"))는 보지 않는다.
사용법:  python3 scripts/check-raw-tilde.py          검사
         python3 scripts/check-raw-tilde.py --fix    `\\~` 로 고친다
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DIRS = ("chapters", "front", "parts", "appendix", "exercises", "back")
# 앞의 것은 그대로 두는 조각, 마지막이 잡을 것
TOKEN = re.compile(r'`[^`]*`|#link\("[^"]*"\)|\\.|(?<!:)//.*|(~)')


def main():
    fix, hits, files = "--fix" in sys.argv[1:], [], 0
    for edition in ("book", "book-en"):
        for d in DIRS:
            for p in sorted((ROOT / edition / d).glob("*.typ")):
                files += 1
                text = p.read_text(encoding="utf-8")
                if "~" not in text:
                    continue
                out, fence = [], False
                for i, line in enumerate(text.split("\n"), 1):
                    if line.lstrip().startswith("```"):
                        fence = not fence
                    elif not fence and "~" in line:
                        new = TOKEN.sub(lambda m: "\\~" if m.group(1) else m.group(), line)
                        if new != line:
                            hits.append(f"{p.relative_to(ROOT)}:{i}: {line.strip()[:90]}")
                            line = new
                    out.append(line)
                if fix and "\n".join(out) != text:
                    p.write_text("\n".join(out), encoding="utf-8")
    if hits and not fix:
        print("\n".join(hits))
        print(f"check-raw-tilde: 날것의 `~` 가 있는 줄 {len(hits)}개 --- 빈칸으로 찍힌다. `\\~` 로 적는다")
        return 1
    print(f"check-raw-tilde: {f'{len(hits)}줄을 고쳤다' if hits else f'파일 {files}개에 날것의 `~` 가 없다'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
