#!/bin/bash
# build/build_filesystem.sh -- build the ext2 filesystem images from drives/
#
# Scans all directories under drives/*/ and uses their .driveinfo configuration:
#   label: Volume label (defaults to drive name, e.g. A, data)
#   size: Image size (defaults to 64M)
#   mode: volatile | persistent (defaults to volatile for A, persistent for others)
#   output: Output image path (defaults to iso_root/disk.img for A, data.img for B)
#
# Volatile drives are formatted fresh on every build.
# Persistent drives are created once and preserved across builds.
# Uses `mke2fs -F -F -d` for single-pass filesystem generation (<0.3s).
#
# Apps: every apps/<dir>/app.toml marks an app. They are built with
# `make -C apps` (wasi-sdk + the /opt/wabt release tools, never build_wabt.sh
# outputs, so this stays independent of build_wabt.sh) and each
# apps/build/<name>.wasm, plus any `extra` files, is staged onto the drive and
# directory named by its app.toml (`drive`, `dest`). Skipped with a warning
# if wasi-sdk is missing. Apps for a persistent drive only land when that
# image is freshly created.
#
# Safe to run in parallel with build_wabt.sh (no shared resources).
set -e
. "$(dirname "$0")/lib.sh"

PROJECT_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$PROJECT_ROOT"

if [ ! -d "drives" ]; then
    warn "No drives/ directory found; skipping filesystem creation."
    exit 0
fi

# Build and stage apps into $APP_STAGE/<drive>/<dest>/ (merged per drive below)
APP_STAGE="$OBJ_DIR/apps_stage"
rm -rf "$APP_STAGE"
if ls apps/*/app.toml >/dev/null 2>&1; then
    if [ ! -x "${WASI_SDK:-/opt/wasi-sdk}/bin/clang" ]; then
        warn "wasi-sdk not found (set WASI_SDK); skipping apps/"
    elif ! make -C apps >/dev/null; then
        warn "make -C apps failed; skipping apps/"
    else
        python3 - "$APP_STAGE" apps/*/app.toml <<'PY'
import os, re, shutil, sys
def load(path):  # tomllib when available, else a tiny `key = "v"` / `key = ["a"]` reader
    try:
        import tomllib
        with open(path, "rb") as f: return tomllib.load(f).get("app", {})
    except ImportError:
        app = {}
        for line in open(path):
            m = re.match(r'\s*(\w+)\s*=\s*(\[.*?\]|"[^"]*")', line)
            if m: app[m[1]] = re.findall(r'"([^"]*)"', m[2]) if m[2][0] == "[" else m[2][1:-1]
        return app
stage = sys.argv[1]
for toml in sys.argv[2:]:
    d = os.path.dirname(toml); app = load(toml)
    name, drive, dest = app.get("name", os.path.basename(d)), app.get("drive", "A"), app.get("dest", "bin").strip("/")
    out = os.path.join(stage, drive, dest)
    os.makedirs(out, exist_ok=True)
    shutil.copy(os.path.join("apps/build", os.path.basename(d) + ".wasm"), os.path.join(out, name + ".wasm"))
    for extra in app.get("extra", []):
        shutil.copy(os.path.join(d, extra), out)
    print(f"  app {name} -> {drive}:/{dest}/{name}.wasm")
PY
    fi
fi

for drive_dir in drives/*/; do
    [ -d "$drive_dir" ] || continue
    drive_name="$(basename "$drive_dir")"

    # Default settings based on drive name
    label="$drive_name"
    size="64M"
    if [ "$drive_name" = "A" ]; then
        mode="volatile"
        output="$ISO_DIR/disk.img"
    elif [ "$drive_name" = "B" ]; then
        label="data"
        mode="persistent"
        output="data.img"
    else
        mode="persistent"
        output="${drive_name}.img"
    fi

    # Parse .driveinfo if present
    driveinfo_file="$drive_dir/.driveinfo"
    if [ -f "$driveinfo_file" ]; then
        while IFS='=' read -r key val || [ -n "$key" ]; do
            # Trim whitespace and carriage returns
            key="$(echo "$key" | tr -d '\r ')"
            val="$(echo "$val" | tr -d '\r')"
            # Strip leading/trailing whitespace from value
            val="${val#"${val%%[! ]*}"}"
            val="${val%"${val##*[! ]}"}"
            case "$key" in
                label)  label="$val" ;;
                size)   size="$val" ;;
                mode)   mode="$val" ;;
                output) output="$val" ;;
            esac
        done < "$driveinfo_file"
    fi

    # If persistent and image already exists, skip to preserve data
    if [ "$mode" = "persistent" ] && [ -f "$output" ]; then
        log "Drive $drive_name ($output) already exists; preserved"
        continue
    fi

    log "Building Drive $drive_name ($output, $size, ext2, label='$label', mode=$mode)"

    STAGE_DIR="/tmp/sandflea_stage_${drive_name}_$$"
    rm -rf "$STAGE_DIR"
    mkdir -p "$STAGE_DIR"

    # Copy drive contents to staging area and remove metadata
    cp -r "$drive_dir". "$STAGE_DIR/"
    rm -f "$STAGE_DIR/.driveinfo"
    [ -d "$APP_STAGE/$drive_name" ] && cp -r "$APP_STAGE/$drive_name/." "$STAGE_DIR/"

    # For boot drive A, auto-inject wat scripts and compiled user wasm binaries
    if [ "$drive_name" = "A" ]; then
        if [ -d "src/wasm/wat" ]; then
            for wat_file in src/wasm/wat/*.wat; do
                [ -f "$wat_file" ] || continue
                cp "$wat_file" "$STAGE_DIR/"
            done
        fi

        if [ -d "$WASM_DIR" ]; then
            for wasm_path in "$WASM_DIR"/*.wasm; do
                [ -f "$wasm_path" ] || continue
                [ "$(basename "$wasm_path")" = "wat2wasm.wasm" ] && continue
                cp "$wasm_path" "$STAGE_DIR/"
            done
            if [ -f "$WASM_DIR/file_test.wasm" ]; then
                cp "$WASM_DIR/file_test.wasm" "$STAGE_DIR/w"
            fi
        fi
    fi

    mkdir -p "$(dirname "$output")"
    truncate -s "$size" "$output"
    mkfs.ext2 -F -F -L "$label" -d "$STAGE_DIR" "$output"

    rm -rf "$STAGE_DIR"
    ok "Drive $drive_name -> $output ($(stat -c%s "$output" 2>/dev/null || stat -f%z "$output" 2>/dev/null) bytes)"
done
