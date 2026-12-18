#!/usr/bin/env bash
# Host test suite: runs each case once with the sandflea .wasm tools (under a
# host WASI runtime) and once with the host's GNU tools, and compares stdout
# and exit status. Cases live in tests/cases.txt, one shell snippet per line.
#
#   WASMTIME=/path/to/wasmtime sh tests/run.sh      (from apps/)
#
# Skips (exit 0 with a warning) if no WASI runtime is found.
set -u
here=$(cd "$(dirname "$0")" && pwd)
apps=$(cd "$here/.." && pwd)
build="$apps/build"
W=${WASMTIME:-$(command -v wasmtime || true)}
if [ -z "$W" ] || [ ! -x "$W" ]; then
    echo "tests: no wasmtime found (set WASMTIME=...); skipping host tests" >&2
    exit 0
fi
export LC_ALL=C
scratch=$(mktemp -d "${TMPDIR:-/tmp}/sfapps-test.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
# fixtures + a generated binary file (0..255 three times), kept out of git
fx="$scratch/fixtures"; cp -R "$here/fixtures" "$fx"
python3 -c 'import sys; sys.stdout.buffer.write(bytes(range(256)) * 3)' > "$fx/bin.dat"

tools=$(cd "$build" && ls *.wasm | sed 's/\.wasm$//')
defs=""
for t in $tools; do
    defs="$defs $t() { \"$W\" run --dir .::/ \"$build/$t.wasm\" \"\$@\"; };"
done

pass=0; fail=0; skip=0; n=0
while IFS= read -r line || [ -n "$line" ]; do
    case "$line" in ''|'#'*) continue ;; esac
    n=$((n + 1))
    case "$line" in
    @need:*) need=${line%% *}; need=${need#@need:}; line=${line#* }
        if ! command -v "$need" >/dev/null 2>&1; then
            skip=$((skip + 1)); continue
        fi ;;
    esac
    for side in wasm gnu; do
        d="$scratch/$side.$n"; mkdir -p "$d"; cp -R "$fx/." "$d/"
        if [ $side = wasm ]; then pre="$defs"; else pre=""; fi
        ( cd "$d" && bash -c "$pre $line" ) > "$scratch/$side.out" 2> "$scratch/$side.err" < /dev/null
        echo "rc=$?" >> "$scratch/$side.out"
    done
    if cmp -s "$scratch/wasm.out" "$scratch/gnu.out"; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL: $line"
        diff "$scratch/gnu.out" "$scratch/wasm.out" | head -n 12 | sed 's/^/    /'
        sed 's/^/    wasm stderr: /' "$scratch/wasm.err" | head -n 3
    fi
done < "$here/cases.txt"
echo "tests: $pass passed, $fail failed, $skip skipped (host tool missing)"
[ "$fail" -eq 0 ]
