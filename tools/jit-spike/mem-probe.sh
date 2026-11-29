#!/usr/bin/env bash
# mem-probe.sh -- SPIKE (turmeric docs/archive/jit-godot-embedding-spike.md).
#
# What does a project of N scripts cost to START, by route? Builds a scratch
# Godot project holding 20 copies of paddle-pong's ball.tur, then loads all 20
# and reloads one of them 10 times under each route, printing wall time and
# the process RSS along the way:
#
#   interpreter         the default
#   AOT, cold cache     stage + `tur build --shared` + dlopen, per script
#   AOT, warm cache     the fast path: dlopen + a metadata sidecar
#   JIT                 in process, nothing cached (needs `scons jit=yes`)
#
#   GODOT=/path/to/godot TUR_BIN=/path/to/tur TURMERIC_ROOT=/path/to/turmeric \
#     tools/jit-spike/mem-probe.sh
#
# Linux only (reads /proc). Needs the extension built into
# examples/paddle-pong-tur/bin first.
set -eu

GODOT="${GODOT:-godot}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TURMERIC_ROOT="${TURMERIC_ROOT:-$ROOT/../turmeric}"
TUR_BIN="${TUR_BIN:-$TURMERIC_ROOT/build-rel/tur}"
PROJ="$(mktemp -d)"
trap 'rm -rf "$PROJ"' EXIT

mkdir -p "$PROJ/scripts"
cp "$ROOT/examples/paddle-pong-tur/turmeric-godot.gdextension" "$PROJ/"
cp -r "$ROOT/examples/paddle-pong-tur/bin" "$PROJ/"
cp "$ROOT/tools/jit-spike/mem-probe.gd" "$PROJ/main.gd"
printf 'config_version=5\n\n[application]\n\nconfig/name="jit mem probe"\nconfig/features=PackedStringArray("4.3")\n' \
    > "$PROJ/project.godot"
for i in $(seq -w 0 19); do
    cp "$ROOT/examples/paddle-pong-tur/scripts/ball.tur" "$PROJ/scripts/s$i.tur"
done
"$GODOT" --headless --path "$PROJ" --import >/dev/null 2>&1 || true

run() {
    local label="$1"; shift
    local t0 t1
    t0=$(date +%s.%N)
    env "$@" "$GODOT" --headless --path "$PROJ" --script res://main.gd 2>&1 \
        | grep -a '^\[mem\]' | sed -n '1p;2p;21p;31p;33p' | sed 's/^/    /'
    t1=$(date +%s.%N)
    echo "  $label: $(echo "$t1 - $t0" | bc) s wall"
}

run "interpreter"     TURMERIC_GODOT_AOT=0
run "AOT, cold cache" TURMERIC_GODOT_AOT=1 TUR_BIN="$TUR_BIN"
run "AOT, warm cache" TURMERIC_GODOT_AOT=1 TUR_BIN="$TUR_BIN"
run "JIT"             TURMERIC_GODOT_AOT=1 TURMERIC_GODOT_JIT=1 \
                      TURMERIC_GODOT_JIT_SDK="$TURMERIC_ROOT"
