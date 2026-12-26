#!/bin/sh
# Build bench.c with GLib's GObject and run it. pkg-config tells where the development files are.
# If they are elsewhere, the GLIB_CFLAGS and GLIB_LIBS environment variables come first.
# If there are none, say *out loud* that the example is skipped.
set -eu
cd "$(dirname "$0")"
cc=${CC:-gcc}
cflags=${GLIB_CFLAGS:-$(pkg-config --cflags gobject-2.0 2>/dev/null || true)}
libs=${GLIB_LIBS:-$(pkg-config --libs gobject-2.0 2>/dev/null || true)}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT INT TERM
if [ -z "$libs" ] || ! printf '#include <glib-object.h>\nint main(void){return 0;}\n' |
        $cc -x c -std=c23 $cflags -c - -o "$tmp/probe.o" 2>/dev/null; then
    echo "(no GLib development files here; skipping this example)"
    exit 0
fi
# Line count: without blank lines and // comment lines
lines() { grep -v -e '^[[:space:]]*$' -e '^[[:space:]]*//' "$1" | wc -l | tr -d ' '; }
echo "lines that define one kind"
echo "  table    : $(lines table_type.h)"
echo "  GObject  : $(lines gobject_type.h)"
# shellcheck disable=SC2086
$cc -std=c23 -O2 -Wall -Wextra -Werror $cflags bench.c -o "$tmp/bench" $libs
"$tmp/bench"
