#!/usr/bin/env bash
# Typst 가 낸 경고를 하나도 남기지 않는다 (2026-08-09).
#
# ★ 왜 생겼나 --- 마크다운 습관으로 `**굵게**` 라고 쓴 자리가 360군데 있었다.
# Typst 에서 `*` 는 강조를 여닫는 기호라, `**굵게**` 는 *빈 강조 + 굵지 않은 글자*
# 가 된다. 곧 **저자가 굵게 하려던 곳이 하나도 굵지 않았다.** 조판은 성공하고
# PDF 도 나오므로 열 개의 게이트가 전부 통과했다 --- 아무도 경고를 보지 않았기
# 때문이다. Typst 는 이것을 정확히 "no text within stars" 로 알려 주고 있었다.
#
# 교훈은 낱말 하나가 아니라 이것이다: **도구가 이미 하고 있는 말을 게이트가
# 듣지 않으면, 성공하는 빌드가 틀린 결과를 감춘다.**
#
# 그래서 경고를 0으로 못박는다. 새 경고가 하나라도 생기면 릴리스가 막힌다.
#
# 사용법: scripts/check-typst-warnings.sh
# 종료 상태: 경고가 하나라도 있으면 1
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TYPST="${TYPST:-typst}"
# ★ 2026-08-31 --- typst 이 PATH 에 없으면 컴파일이 아예 안 돌고, 빈 오류 파일을
#   「경고 0」으로 읽어 이 게이트가 *통과*했다. 실제로는 48건이 남아 있었다.
#   이 파일 머리말이 경고하던 바로 그 실패를 이 파일 자신이 저질렀다.
#   그래서 ① 빌드와 같은 자리에서 도구를 찾고 ② 컴파일이 실패하면 실패로 센다.
. "$ROOT/scripts/ws-tools.sh"
command -v "$TYPST" >/dev/null 2>&1 || TYPST=$(ws_typst)
command -v "$TYPST" >/dev/null 2>&1 || {
  echo "check-typst-warnings: typst 을 찾지 못했다 (TYPST 나 PATH 로 알려 달라)" >&2
  exit 1
}
FONTS="${FONTS:-$(ws_fonts)}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# 두 판은 서로 기대지 않으므로 함께 조판한다. 성공한 판만 .ok 를 남긴다.
for ed in book book-en; do
  [ -f "$ROOT/$ed/main.typ" ] || continue
  ( "$TYPST" compile --root "$ROOT" --font-path "$FONTS" \
      "$ROOT/$ed/main.typ" "$TMP/$ed.pdf" 2>"$TMP/$ed.err" >/dev/null && : >"$TMP/$ed.ok" ) &
done
wait

total=0
for ed in book book-en; do
  [ -f "$ROOT/$ed/main.typ" ] || continue
  [ -f "$TMP/$ed.ok" ] || {
    echo "  ⚠️  [$ed] 조판이 실패했다 --- 경고를 셀 수 없다" >&2
    tail -20 "$TMP/$ed.err" >&2
    exit 1
  }
  n=$(grep -c '^warning:' "$TMP/$ed.err" || true)
  total=$((total + n))
  if [ "$n" -gt 0 ]; then
    echo "  ⚠️  [$ed] Typst 경고 ${n}건"
    grep -A3 '^warning:' "$TMP/$ed.err" | grep '┌─' | sed 's/.*┌─ /      /' | head -12
    grep '^warning:' "$TMP/$ed.err" | sort | uniq -c | sed 's/^/      /'
  fi
done

if [ "$total" -gt 0 ]; then
  echo "     ★ 「no text within stars」 라면 마크다운의 **굵게** 를 쓴 것이다."
  echo "       Typst 는 *굵게* --- 별 하나다. 별 둘은 굵어지지 않는다."
  echo "check-typst-warnings: 경고 ${total}건 — 남기지 않는다"
  exit 1
fi
echo "check-typst-warnings: 조판 경고 없다 (양쪽 판)"
