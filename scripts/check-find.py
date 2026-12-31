#!/usr/bin/env python3
"""부록 R 「하고 싶은 일과 증상으로 찾기」의 두 표를 검사한다 (RFC-0073 §2).

    python3 scripts/check-find.py           장 id 와 낱말만 (빠르다)
    python3 scripts/check-find.py --build   증상마다 재현 코드를 gcc 와 clang 으로 짓고 돌려,
                                            표에 적은 문구가 정말 나오는지 본다

할 일 표: 줄마다 「그 장에 있어야 하는 낱말」이 두 판의 그 장에 실제로 있는가.
증상 표: 장 id 가 있는가, 재현 코드가 있는가, 문구가 나오는가.
"""
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

import chapters

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA = ROOT / "book" / "data"
REPRO = DATA / "symptoms.txt"
GROUPS_TASK = ["io", "num", "str", "many", "mem", "parts", "bugs", "out"]
GROUPS_SYM = ["build", "link", "run", "result"]


def rows(name, width):
    out = []
    for no, line in enumerate((DATA / name).read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.startswith("# "):
            continue
        cells = line.split("\t")
        if len(cells) != width or not all(c.strip() for c in cells):
            raise SystemExit(f"{name}:{no}: 칸이 {width}개가 아니거나 비었다 ({len(cells)}개)")
        out.append((no, cells))
    return out


def text(cid, lang):
    book = "book" if lang == "ko" else "book-en"
    raw = (ROOT / book / "chapters" / f"ch{chapters.NO[cid]:03d}.typ").read_text(encoding="utf-8")
    return re.sub(r"\s+", " ", raw)


def tasks():
    bad, seen = [], set()
    data = rows("tasks.tsv", 7)
    for no, (group, ko, en, _, _, cid, word) in data:
        where = f"tasks.tsv:{no}"
        if group not in GROUPS_TASK:
            bad.append(f"{where}: 갈래 {group}")
        for t in (ko, en):
            if t in seen:
                bad.append(f"{where}: 같은 일이 두 번 — {t}")
            seen.add(t)
        if cid not in chapters.NO:
            bad.append(f"{where}: 없는 장 {cid}")
            continue
        words = word.split("|")
        for lang, w in (("ko", words[0]), ("en", words[-1])):
            if w.lower() not in text(cid, lang).lower():
                bad.append(f"{where}: {cid}({lang})에 「{w}」가 없다 — {ko}")
    return data, bad


def programs():
    """재현 코드 모음을 이름 → (표준 입력, 코드) 로 읽는다."""
    out = {}
    for part in re.split(r"(?m)^=== ", REPRO.read_text(encoding="utf-8"))[1:]:
        name, _, code = part.partition("\n")
        stdin = ""
        if code.startswith("<<< "):
            first, _, code = code.partition("\n")
            stdin = first[4:].replace("\\n", "\n")
        out[name.strip()] = (stdin, code)
    return out


def run(cmd, cwd, stdin="", limit=60):
    env = {"PATH": os.environ["PATH"], "LC_ALL": "C.UTF-8", "GCC_COLORS": ""}
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                           timeout=limit, cwd=cwd, env=env, input=stdin)
    except subprocess.TimeoutExpired:
        return "TIMEOUT"
    return r.stdout + r.stderr


def bare(s):
    """따옴표는 로캘과 컴파일러에 따라 모양이 달라 견줄 때 뺀다."""
    return re.sub(r"[‘’'`\"“”]", "", s)


def reproduce(cc, group, want, opt, stdin, code):
    """문구가 나오면 None, 아니면 실제로 나온 줄들."""
    with tempfile.TemporaryDirectory() as tmp:
        flags = [] if opt in ("-", "twice") else opt.split()
        pathlib.Path(tmp, "s.c").write_text(code, encoding="utf-8")
        srcs = ["s.c"]
        if opt == "twice":
            pathlib.Path(tmp, "s2.c").write_text("#define SECOND\n" + code, encoding="utf-8")
            srcs.append("s2.c")
        out = run([cc, "-std=c23", "-Wall", "-Wextra", "-g", *flags, *srcs, "-o", "a.out"], tmp)
        if group in ("run", "result"):
            if not pathlib.Path(tmp, "a.out").exists():
                return ["지어지지 않았다"] + out.splitlines()[:3]
            # bash 를 거치는 까닭: 「Segmentation fault」는 셸이 찍는 글이다
            limit = 3 if want == "TIMEOUT" else 60
            cmd = ["timeout", "2", "./a.out"] if want == "TIMEOUT" else ["bash", "-c", "./a.out; true"]
            if want == "TIMEOUT":
                r = subprocess.run(cmd, cwd=tmp, timeout=limit + 5)
                return None if r.returncode == 124 else [f"끝났다(종료 {r.returncode})"]
            out = run(cmd, tmp, stdin, limit)
        if want.startswith("!"):
            return None if bare(want[1:]) not in bare(out) else out.splitlines()[:3]
        if bare(want) in bare(out):
            return None
        return [x for x in out.splitlines() if re.search(r"warning|error|ERROR", x)][:3] or out.splitlines()[:3]


def symptoms(build):
    """칸: 갈래 | gcc 문구 | clang 문구(= 같다, - 말이 없다) | 재현 이름 | 옵션(없으면 -) | 까닭(ko) | 까닭(en) | 장 id"""
    bad = []
    data = rows("symptoms.tsv", 8)
    codes = programs()
    if build and not (shutil.which("gcc") and shutil.which("clang")):
        print("check-find: gcc 와 clang 이 다 있어야 증상을 재현한다 — 건너뛴다")
        build = False
    for no, (group, gcc, clang, name, opt, ko, en, cid) in data:
        where = f"symptoms.tsv:{no}"
        if group not in GROUPS_SYM:
            bad.append(f"{where}: 갈래 {group}")
        if cid not in chapters.NO:
            bad.append(f"{where}: 없는 장 {cid}")
        if name not in codes:
            bad.append(f"{where}: 재현 코드가 없다 — {name}")
            continue
        if group == "result":
            if "//" not in gcc:
                bad.append(f"{where}: 보이는 것을 두 언어로(//) 적지 않았다")
            wants = (clang, clang)
        else:
            if re.search(r"[‘’“”\"`]", gcc + clang):
                bad.append(f"{where}: 문구에 따옴표를 적지 않는다 — {gcc} / {clang}")
            wants = (gcc, gcc if clang == "=" else clang)
        if not build:
            continue
        for cc, want in zip(("gcc", "clang"), wants):
            if want == "-":
                continue
            got = reproduce(cc, group, want, opt, *codes[name])
            if got is not None:
                bad.append(f"{where}: [{cc}] 「{want}」가 나오지 않는다\n      실제: {got}")
    for name in codes.keys() - {c[3] for _, c in data}:
        bad.append(f"symptoms.txt: 표에 없는 재현 코드 {name}")
    return data, bad


def main():
    build = "--build" in sys.argv[1:]
    t, bad = tasks()
    s, more = symptoms(build)
    bad += more
    for b in bad:
        print("  " + b, file=sys.stderr)
    how = "문구까지 재현해" if build else "장과 낱말만"
    print(f"check-find: 할 일 {len(t)}줄 · 증상 {len(s)}줄 --- {how} 보았다, 어긋남 {len(bad)}건")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
