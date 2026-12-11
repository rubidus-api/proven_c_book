#!/bin/sh
# Reference answer: a warning ratchet. Count the warnings now and compare
# with the baseline --- more fails, fewer says "tighten the baseline" but
# *never rewrites it itself*. If the compiler is missing or the build stops
# with an error, it fails loudly instead of counting 0.
set -u
src=$1 baseline=$2
command -v "${CC:-cc}" > /dev/null || { echo "ratchet: no compiler"; exit 2; }
log=$(mktemp)
trap 'rm -f "$log"' EXIT
if ! "${CC:-cc}" -std=c23 -Wall -Wextra -fsyntax-only "$src" 2> "$log"; then
    echo "ratchet: the build stopped with an error --- not counting"; exit 2
fi
now=$(grep -c 'warning:' "$log")
was=$(cat "$baseline")
if [ "$now" -gt "$was" ]; then
    echo "ratchet: warnings $was → $now, increased"; exit 1
elif [ "$now" -lt "$was" ]; then
    echo "ratchet: warnings $was → $now --- tighten the baseline to $now"
else
    echo "ratchet: warnings $now, at the baseline"
fi
