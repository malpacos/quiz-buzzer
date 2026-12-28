#!/bin/sh
# Collision-check the design, then export every STL. Needs OpenSCAD 2021.01+.
# Everything runs in parallel; one part takes a few seconds.
cd "$(dirname "$0")" || exit 1
mkdir -p stl
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

check() { # OpenSCAD refuses to export an empty object, which is what we want here.
    if openscad -D 'part="interference"' -D "check=$1" -D '$fn=48' -o "$tmp/$1.stl" buzzer.scad >"$tmp/check$1" 2>&1; then
        echo "FAIL: parts collide in check $1 (view with part=\"interference\", check=$1)"; return 1
    elif ! grep -q "Current top level object is empty" "$tmp/check$1"; then
        cat "$tmp/check$1"; return 1
    fi
    echo "collision check $1: ok"
}
export_part() {
    openscad -D "part=\"$1\"" -o "stl/$1.stl" buzzer.scad >"$tmp/$1" 2>&1 \
        && ! grep -E "WARNING|ERROR" "$tmp/$1" && echo "stl/$1.stl" && return
    cat "$tmp/$1"; return 1
}

pids=""
for c in 1 2 3 4 5 6; do check $c & pids="$pids $!"; done
for p in cap body body_satellite cover cover_satellite clamp; do export_part $p & pids="$pids $!"; done
status=0
for p in $pids; do wait "$p" || status=1; done
exit $status
