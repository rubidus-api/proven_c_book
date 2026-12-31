#!/usr/bin/env python3
"""책에 실릴 예제 출력 가운데 "도구가 없어 돌리지 못했다"는 문구가 남은 것을 찾는다.

예제의 run.sh 는 교차 컴파일러나 에뮬레이터가 없으면 건너뛴다고 말하고 0 으로 끝난다. 예제만 받은
독자에게는 그것이 맞지만, 책을 그대로 조판하면 독자는 결과 대신 그 문구를 읽는다. 프로젝트 폴더가
한 단계 깊은 곳으로 옮겨진 뒤 v0.114.3 이 실제로 그렇게 나갔다. 그래서 배포 전에 막는다.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SKIPPED = re.compile(r"^\s*\(no [^)]*\bhere\b.*\)$", re.M)


def main() -> int:
    seen, bad = 0, []
    for tree in ("examples-out", "examples-out-en"):
        for out in sorted((ROOT / "build" / tree).rglob("run.sh.out")):
            seen += 1
            for hit in SKIPPED.findall(out.read_text(encoding="utf-8", errors="replace")):
                bad.append(f"{out.relative_to(ROOT)}: {hit}")
    if not seen:
        print("check-skipped-runs: 예제 출력이 없다 --- 책을 먼저 빌드한다")
        return 1
    for line in bad:
        print(f"  {line}")
    if bad:
        print(f"check-skipped-runs: 돌리지 못한 채 책에 실릴 출력 {len(bad)}곳")
        return 1
    print(f"check-skipped-runs: run.sh 출력 {seen}개가 모두 실제로 돌린 결과다")
    return 0


if __name__ == "__main__":
    sys.exit(main())
