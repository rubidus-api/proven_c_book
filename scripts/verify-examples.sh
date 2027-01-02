#!/bin/sh
# 수록 예제 전수 검증 (R15, T001).
# 예제 트리 아래 모든 .c 를 C23으로 빌드·실행하고, 표준 출력을
# build/<캡처디렉터리>/<장>/<이름>.c.out 으로 캡처한다 (책의 #demo 가 읽는다).
# 하나라도 실패하면 비영 종료한다.
#
# 트리는 판마다 하나다 — 한국어판은 examples/, 영어판은 examples-en/.
# 예제의 주석과 출력 문자열이 판마다 다르므로 캡처도 따로 남긴다.
#   verify-examples.sh            → examples/    → build/examples-out/
#   verify-examples.sh examples-en → examples-en/ → build/examples-out-en/
set -u

root=$(cd "$(dirname "$0")/.." && pwd)
cc=${CC:-gcc}
cflags="-std=c23 -Wall -Wextra -Werror"

# 로케일 예제(63~67장)는 ko_KR·de_DE 같은 로케일이 있으면 그 값을, 없으면
# "없음"을 인쇄한다 — 어느 쪽이든 통과한다. 저장소 밖에 로케일을 만들어 두었다면
# 여기서 잡아 준다. 직접 만들려면:
#     localedef -i ko_KR -f UTF-8 <경로>/ko_KR.UTF-8
. "$root/scripts/ws-tools.sh"
if [ -z "${LOCPATH:-}" ] && _loc=$(ws_find usr/locale) && [ -d "$_loc" ]; then
    LOCPATH=$(cd "$_loc" && pwd) && export LOCPATH
fi
tree=${1:-examples}
case "$tree" in
  examples)    outdir="$root/build/examples-out";    bindir="$root/build/examples-bin" ;;
  examples-en) outdir="$root/build/examples-out-en"; bindir="$root/build/examples-bin-en" ;;
  *) echo "verify-examples: 알 수 없는 예제 트리 '$tree'" >&2; exit 2 ;;
esac
fail=0
total=0
skipped=0

# ── 교차 검증에서만 사는 건너뜀 ────────────────────────────────
# ★ 이 책의 약속은 「기준 컴파일러로 전수 통과」다. 기준 판에서는 아래 목록을
#   아예 읽지 않는다 --- 하나도 건너뛰지 않는다. 다른 컴파일러로 교차 검증할
#   때만 목록이 산다(까닭은 docs/example-cross-skip.tsv 에 하나씩 적혀 있다).
#   건너뛴 것은 *반드시 소리 내어* 알린다. 조용한 건너뜀은 없는 검사와 같다.
refcc=${REF_CC:-gcc}
cross=0
[ "$(basename "$cc")" != "$(basename "$refcc")" ] && cross=1
# ★ 교차 검증은 자기 캡처를 *따로* 둔다. 책(PDF · 웹판)은 기준 컴파일러의 캡처만
#   읽는다. 같은 자리에 쓰던 때는 release.sh 가 GCC 로 책을 찍은 뒤 clang 교차
#   검증이 캡처를 덮어써, 그 뒤 예제를 다시 돌리지 않은 빌드(웹판만 다시 만들기)가
#   clang 의 출력(`-nan` 대신 `nan`, 다른 측정값)을 실었다(2026-11-26 에 드러났다).
if [ "$cross" -eq 1 ]; then
    outdir="$outdir-cross"
    bindir="$bindir-cross"
fi
skiplist="$root/docs/example-cross-skip.tsv"
ccname=$(basename "$cc")
ccmajor=$($cc --version 2>/dev/null | sed -n 's/.*version \([0-9][0-9]*\).*/\1/p' | head -1)

# 이 예제가 교차 검증에서 건너뛸 자리인가. 까닭을 표준출력으로 돌려준다.
cross_reason() {
    [ "$cross" -eq 1 ] || return 1
    [ -f "$skiplist" ] || return 1
    # 넷째 칸(있으면) `이름<판` --- 그 컴파일러의 그 판 *미만*에서만 건너뛴다.
    # 그 판부터는 통과해야 하고, 다른 컴파일러에는 이 줄이 없는 것과 같다.
    awk -F'\t' -v want="$1" -v ccn="$ccname" -v ccm="${ccmajor:-0}" '
        /^#/ || NF < 3 { next }
        $1 == want {
            if (NF >= 4 && $4 != "") {
                split($4, lim, "<")
                if (ccn != lim[1] || ccm + 0 >= lim[2] + 0) next
            }
            print $2 " --- " $3; found = 1; exit }
        END { exit !found }' "$skiplist"
}

# vendor: proven 라이브러리 (예제가 <proven/...>을 include하면 자동 연동)
# 싣는 것은 기본 라이브러리와 예제가 쓰는 네 모듈(io · fmt · float · fs)이다(VENDOR.md).
vdir="$root/vendor/proven"
vinc="-I$vdir/include -I$vdir/io/include -I$vdir/fmt/include -I$vdir/float/include -I$vdir/fs/include"
# 목적 파일은 컴파일러마다 따로 둔다. 한자리에 두면 clang 교차 검증이 GCC 로 지은 라이브러리를 잇는다.
vobj="$root/build/vendor-obj"
[ "$cross" -eq 1 ] && vobj="$vobj-cross"
vendor_built=0
build_vendor() {
    [ "$vendor_built" -eq 1 ] && return 0
    mkdir -p "$vobj"
    # 소스나 컴파일러가 바뀌면 통째로 다시 짓는다. 시각만 보면 바뀐 헤더와 사라진 소스의
    # 낡은 목적 파일을 놓친다(재반입 때 옛 .o 가 함께 이어진다).
    vkey=$( { $cc --version | head -1; find "$vdir" -name '*.[ch]' | sort | xargs cat; } | sha256sum | cut -d' ' -f1)
    if [ "$(cat "$vobj/key" 2>/dev/null)" != "$vkey" ]; then
        rm -f "$vobj"/*.o "$vobj/key"
        for c in "$vdir"/src/proven/*.c "$vdir"/platform/*.c "$vdir"/*/src/*.c "$vdir"/fs/platform/*.c; do
            $cc -std=c23 -O1 $vinc -c "$c" -o "$vobj/$(basename "${c%.c}").o" || return 1
        done
        echo "$vkey" > "$vobj/key"
    fi
    vendor_built=1
}

for src in $(find "$root/$tree" -name '*.c' | sort); do
    total=$((total + 1))
    rel=${src#"$root/$tree/"}
    out="$outdir/$rel.out"
    bin="$bindir/${rel%.c}"
    mkdir -p "$(dirname "$out")" "$(dirname "$bin")"

    # 여러 파일 예제 규약: 같은 디렉터리에 main.c가 있으면 그 디렉터리를
    # 통째로 한 프로그램으로 빌드한다(main.c가 대표, 나머지는 건너뛴다).
    srcdir=$(dirname "$src")
    if [ -f "$srcdir/main.c" ] && [ "$(basename "$src")" != "main.c" ]; then
        continue
    fi
    # ★ `run.sh` 가 있는 디렉터리는 그 스크립트가 빌드까지 책임진다. 낱낱의
    #   `.c` 를 홀로 빌드하려 들면 안 된다 --- 103장의 증인 시연은 *결함이 있는
    #   판*과 *고친 판*을 나란히 두므로 함께 이으면 중복 정의가 난다.
    if [ -f "$srcdir/run.sh" ]; then
        continue
    fi
    srcs="$src"
    if [ "$(basename "$src")" = "main.c" ]; then
        srcs=$(find "$srcdir" -maxdepth 1 -name '*.c' | sort | tr '\n' ' ')
    fi

    extra=""
    if grep -q '#include <math.h>' "$src"; then
        extra="-lm"
    fi
    # ★ `atomic_is_lock_free` 같은 것은 libatomic 에 있다. 헤더만 넣고 잇지
    #   않으면 링크에서만 터진다 --- 컴파일은 통과하므로 눈에 늦게 띈다.
    if grep -q '#include <stdatomic.h>' "$src"; then
        extra="$extra -latomic"
    fi
    # ★ `backtrace_symbols` 는 *동적* 심볼 표에서 이름을 찾는다. `-rdynamic` 없이
    #   이으면 `main` 도 그 표에 오르지 않아, 부록의 「`main` 은 이름으로 나온다」가 틀린다.
    if grep -q '#include <execinfo.h>' "$src"; then
        extra="$extra -rdynamic"
    fi
    if grep -q '#include <proven' "$src"; then
        if ! build_vendor; then
            echo "FAIL vendor build (needed by $rel)"
            fail=1
            continue
        fi
        extra="$vinc $vobj/*.o"
    fi

    if ! $cc $cflags -o "$bin" $srcs $extra 2>"$out.ccerr"; then
        if reason=$(cross_reason "$rel"); then
            echo "skip: $rel — $reason"
            skipped=$((skipped + 1))
            rm -f "$out.ccerr"
            continue
        fi
        echo "FAIL build: $rel"
        sed 's/^/    /' "$out.ccerr"
        fail=1
        continue
    fi
    rm -f "$out.ccerr"
    # 목록에 올라 있는데 통과했다면 까닭이 사라진 것이다 --- 줄을 지워야 한다.
    if reason=$(cross_reason "$rel"); then
        echo "FAIL stale-skip: $rel — 이제 통과한다. docs/example-cross-skip.tsv 에서 지울 것"
        fail=1
        continue
    fi

    stdin_file="${src%.c}.in"
    if [ -f "$stdin_file" ]; then
        run_ok=0; "$bin" <"$stdin_file" >"$out" 2>&1 || run_ok=$?
    else
        run_ok=0; "$bin" >"$out" 2>&1 || run_ok=$?
    fi
    if [ "$run_ok" -ne 0 ]; then
        echo "FAIL run:   $rel (exit $run_ok)"
        fail=1
        continue
    fi
    # ★ 기계가 읽을 줄과 사람이 읽을 줄을 가른다 (부록 O 편입, 2026-09-01).
    #   측정 예제는 `#DATA ...` 줄로 잰 값을 함께 낸다. 그것은 도해 생성기가
    #   읽을 것이지 지면에 실릴 것이 아니다 --- 그래서 따로 빼내고 출력에서 지운다.
    #   덕분에 그림이 *이 빌드에서 잰 값*을 그린다.
    if grep -q '^#DATA ' "$out" 2>/dev/null; then
        grep '^#DATA ' "$out" > "${out%.out}.data"
        sed -i '/^#DATA/d' "$out"
    fi
    # 캡처한 출력에 이 기계의 절대 경로가 섞이면 책에 그대로 인쇄된다
    # (53장 예제가 argv[0] 을 찍는다). 저장소 밖의 자리는 책에 실을 것이 아니다.
    if grep -q "$root" "$out" 2>/dev/null; then
        sed -i "s#$root/build/examples-bin-en#.#g; s#$root/build/examples-bin#.#g; s#$root#.#g" "$out"
    fi
    echo "ok: $rel"
done

# ── 스크립트 예제 ────────────────────────────────────────────────
# ★ 102장(빌드와 시험)의 시연은 C 파일 하나가 아니라 *스크립트*다 --- 낡은
#   산출물 사고를 일으키려면 make 를 두 번 돌려야 하고, 골든 시험은 그 자체가
#   러너이기 때문이다. 그래서 `run.sh` 를 만나면 그것을 돌려 출력을 갈무리한다.
#   규약: 예제 디렉터리의 `run.sh` 는 *스스로 치우고* 0 으로 끝나야 한다.
for runner in $(find "$root/$tree" -name 'run.sh' | sort); do
    total=$((total + 1))
    rel=${runner#"$root/$tree/"}
    out="$outdir/$rel.out"
    mkdir -p "$(dirname "$out")"
    run_rc=0
    sh "$runner" </dev/null >"$out" 2>&1 || run_rc=$?
    if [ "$run_rc" -ne 0 ]; then
        if reason=$(cross_reason "$rel"); then
            echo "skip: $rel — $reason"
            skipped=$((skipped + 1))
            continue
        fi
        echo "FAIL run:   $rel (exit $run_rc)"
        sed 's/^/    /' "$out"
        fail=1
        continue
    fi
    if reason=$(cross_reason "$rel"); then
        echo "FAIL stale-skip: $rel — 이제 통과한다. docs/example-cross-skip.tsv 에서 지울 것"
        fail=1
        continue
    fi
    # ★ 스크립트 예제도 `#DATA` 를 낸다. 위쪽 .c 경로에만 갈라내기를 두었더니
    #   측정 예제를 run.sh 로 옮긴 순간 도해가 *옛 자료*를 계속 읽었다
    #   --- 갈라내는 규칙은 출력이 생기는 *모든* 자리에 있어야 한다.
    if grep -q '^#DATA ' "$out" 2>/dev/null; then
        grep '^#DATA ' "$out" > "${out%.out}.data"
        sed -i '/^#DATA/d' "$out"
    fi
    if grep -q "$root" "$out" 2>/dev/null; then
        sed -i "s#$root#.#g" "$out"
    fi
    echo "ok: $rel"
done

if [ "$fail" -ne 0 ]; then
    echo "verify-examples: FAILED"
    exit 1
fi
# ★ 종료 코드만 보면 「0 MB 를 재고 0 으로 끝난」 예제가 통과한다(2026-09-15).
#   재는 예제의 핵심 값을 어느 컴파일러에서든 같은 표에 댄다. 교차 검증에서
#   건너뛴 예제는 값도 없으므로 건너뛴다고 알린다.
skipnames=""
if [ "$cross" -eq 1 ] && [ -f "$skiplist" ]; then
    skipnames=$(awk -F'\t' '!/^#/ && NF >= 3 { print $1 }' "$skiplist" | tr '\n' ' ')
fi
if ! python3 "$root/scripts/check-measured-values.py" "$outdir" $skipnames; then
    echo "verify-examples: FAILED (재는 예제의 값이 어긋났다)"
    exit 1
fi
# ★ 마지막 줄은 *무엇으로 쟀는지*와 *몇을 건너뛰었는지*를 말해야 한다.
#   「all green」 만 적으면 건너뛴 것이 통과한 것처럼 읽힌다.
if [ "$cross" -eq 1 ]; then
    # 무엇을 돌렸는지 남긴다 --- 릴리스 게이트가 「이 기록이 지금의 원본 것인가」를 묻는다.
    # 추적 파일의 내용으로 적는다(시각은 예제가 실행 중에 자기 파일을 고쳐 써서 못 믿는다).
    case "$tree" in examples) stamp="$root/build/cross-ko.sha" ;; *) stamp="$root/build/cross-en.sha" ;; esac
    (cd "$root" && git ls-files -z -- "$tree/*.c" "$tree/*.h" "$tree/*.sh" "$tree/*Makefile*" \
               "vendor/*.c" "vendor/*.h" scripts/verify-examples.sh \
         docs/example-cross-skip.tsv docs/measured-values.tsv | xargs -0 sha256sum | sha256sum | cut -d' ' -f1) \
        > "$stamp" 2>/dev/null || rm -f "$stamp"
    "$cc" --version 2>/dev/null | head -1 > "$root/build/cross-cc.txt"
    if [ "$skipped" -gt 0 ]; then
        echo "verify-examples: $tree — $(basename "$cc") 교차 검증 통과 · 건너뜀 ${skipped}건 (까닭은 docs/example-cross-skip.tsv)"
    else
        echo "verify-examples: $tree — $(basename "$cc") 교차 검증 전수 통과 · 건너뜀 없음"
    fi
else
    echo "verify-examples: $tree — all examples green ($(basename "$cc"))"
fi
