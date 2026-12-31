#!/usr/bin/env python3
"""예제 코드가 책의 장을 *번호로* 가리키지 않는지 본다.

원고의 장 번호는 식별자에서 계산되지만, 예제의 주석과 출력은 평범한 글자라
장이 옮겨 가면 조용히 낡는다. 2026-12-30 에 그런 자리 쉰 곳 남짓이 엉뚱한 장을 가리키고
있는 것을 찾아 모두 주제 이름으로 바꾸었다. 그 상태를 지킨다.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PATTERN = re.compile(r"(?<![\w.§-])\d+(?:\s*[·,]\s*\d+)*\s?장(?=[^가-힣]|에|의|은|을|이|과|와|$)"
                     r"|\b(?:chapters?|ch\.)\s?\d+", re.IGNORECASE)
SUFFIXES = {".c", ".h", ".txt", ".out", ".in", ".md"}

bad = []
for tree in ("examples", "examples-en"):
    for path in sorted((ROOT / tree).rglob("*")):
        if path.suffix not in SUFFIXES or not path.is_file():
            continue
        for no, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if PATTERN.search(line):
                bad.append(f"{path.relative_to(ROOT)}:{no}: {line.strip()[:100]}")
for item in bad:
    print(item)
print(f"check-example-refs: {'장 번호로 가리키는 자리 ' + str(len(bad)) + '곳' if bad else 'ok'}")
sys.exit(1 if bad else 0)
