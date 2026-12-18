# sandfleaOS apps

Linux-style command-line tools for sandfleaOS, written in plain C against
wasi-libc and built with wasi-sdk. Each app is a self-contained `.wasm` that
runs with the kernel's WASI subset. Nothing here touches the kernel.

```
#>wasm bin/grep.wasm -n -i gamesaving doom.txt
4:  function gameSaving.readSaveGame(i32, i32) -> (i32)
...
#>wasm bin/sha256sum.wasm quake_build_notes.txt
c7990569b8184a3d...  quake_build_notes.txt
```

The image build installs them automatically to `bin/` on drive A (see
[Integrating with the image](#integrating-with-the-image)). Run them with
`wasm bin/<tool>.wasm ARGS...`. Every tool has `--help`.

## Tools

| tool | supported options | notes |
|---|---|---|
| `base64` | `-d` `-i` `-w COLS` | GNU output format, 76-column wrap |
| `basename` | `-a` `-s SUF` `-z`, `NAME [SUFFIX]` | |
| `cp` | `-n` `-v` `-f`; `SRC DST`, `SRC... DIR/` | regular files only, see gaps |
| `cut` | `-b` `-c` `-f LIST`, `-d` `-s`, `--complement`, `--output-delimiter` | `-c` = bytes (no multibyte) |
| `dirname` | `-z` | |
| `echo` | `-n` `-e` `-E` | escapes `\a\b\c\e\f\n\r\t\v\\ \0NNN \xHH` |
| `false` / `true` | | |
| `grep` | `-E` `-F` `-G` `-e` `-f` `-i` `-y` `-v` `-w` `-x` `-c` `-l` `-L` `-q` `-s` `-m N` `-n` `-H` `-h` `-o` | POSIX BRE/ERE via wasi-libc regex; no `-r` (no readdir) |
| `head` | `-n [-]N` `-c [-]N` `-N` `-q` `-v` | K/M/G suffixes |
| `hexdump` | `-C` `-n LEN` `-s OFF` `-v` | canonical (`-C`) format only |
| `nl` | `-b a/t/n/pBRE` `-n ln/rn/rz` `-w` `-s` `-v` `-i` | no `\:` section delimiters |
| `rev` | | UTF-8 aware |
| `seq` | `-s SEP` `-w` `-f FMT`, `[FIRST [INCR]] LAST` | decimals and negative steps |
| `sha256sum` | `-c` `--tag` `-b` `-t` `-z` `--quiet` `--status` `-w` | own SHA-256, checks GNU and BSD-tag lines |
| `sort` | `-b` `-f` `-n` `-r` `-u` `-s` `-c` `-k F1[,F2][bfnr]` `-t C` `-o FILE` | byte order (`LC_ALL=C`); no `-k N.C`, `-h`, `-V`, `-M` |
| `tac` | `-b` `-s SEP` | |
| `tail` | `-n [+]N` `-c [+]N` `-N` `-q` `-v` | no `-f` (no poll/sleep) |
| `tee` | `-a` | |
| `touch` | `-c` (`-a` `-m` accepted) | creates files only, no timestamps |
| `tr` | `-c`/`-C` `-d` `-s` `-t`, ranges, `[:class:]`, `[c*n]`, escapes | |
| `uniq` | `-c` `-d` `-u` `-i` `-f N` `-s N` `-w N`, `[INPUT [OUTPUT]]` | |
| `wc` | `-l` `-w` `-c` `-m` `-L` | GNU column widths |

`demo/testcard.wasm` is a display demo using the sandflea `display`
imports. It's not a CLI tool.

Exit status follows GNU: 0 on success, 1 on error (grep and `sort -c`: 1 = no
match/unsorted, 2 = error). Bad options print a short usage line to stderr.

## Using them on sandfleaOS today

* **Invocation:** `wasm bin/NAME.wasm ...`. The shell has no PATH lookup yet;
  see the proposal draft in the notes.
* **Other drives:** `//B/file.txt` is drive B (the persistent data disk). The
  tools pass `//DRIVE/...` paths straight to the kernel (`sfu_open`), because
  wasi-libc would otherwise strip the leading slashes.
* **Mixing drives in one command:** the kernel keeps a single global "active
  drive", and opening a `//B/` path switches it under any file that's already
  open. `cp` and `uniq IN OUT` read their input completely before opening the
  output, so A↔B copies are safe. Avoid `tee` to files on different drives at
  once.
* **Standard input is the keyboard.** There are no pipes or redirection yet. A
  tool given no FILE (or `-`) reads what you type. **Ctrl-D ends input.** The
  kernel never reports EOF on fd 0, so the tools treat byte 0x04 from the
  keyboard as EOF themselves. (The kernel labels stdin as a socket rather than
  a tty, so this is keyed on "character device or socket".) `tr` reads only
  stdin, so on sandfleaOS it's interactive-only for now.
* **"WASM: Call error: proc_exit"** after a failing command is the kernel
  reporting a nonzero exit status. Successful commands return from `main` so
  they avoid this (the kernel prints it even for `exit(0)`).
* **No truncation:** the kernel ignores `O_TRUNC`, so writing over a *longer*
  existing file leaves its old tail. `cp`, `tee` and `sort -o` detect this,
  say how many stale bytes remain, and `cp` exits 1. Write to a new name
  instead.
* **File names:** ext2 lookup currently matches an entry whose name is a
  *prefix* of the requested name (`w` shadows `wc.wasm`). That's why tools
  live in `bin/` and no tool's file name is a prefix of another's
  (`make check-names` verifies this). Keep it that way when adding apps.

## Known gaps (kernel ABI limits, not bugs in the tools)

* No `fd_readdir`: no `ls`-style tools, `grep -r` or `cp -r`. `path_filestat_get`
  reports every path as a regular file, so `cp` can't detect a directory
  destination unless it ends in `/` or there are several sources.
* No `path_unlink_file`, `path_create_directory` or `path_rename`: no `rm`,
  `mkdir` or `mv`.
* No `poll_oneoff` or sleep: no `tail -f`, `sleep`, `yes`-style throttling.
* No `fd_filestat_set_times`: `touch` can't set times.
* No `O_TRUNC`/`O_APPEND` (`tee -a` seeks to the end itself).
* No `fd_tell` (use `fd_seek(fd, 0, CUR)`; `make check` catches it).
* No pipes: every tool takes file operands.

## Building and testing

Needs wasi-sdk (`WASI_SDK`, default `/opt/wasi-sdk`; tested with 35) and
wabt (`WABT`, default `/opt/wabt`, else PATH) for the `sfcc` post-pass.

```
make -C apps            # build every app into apps/build/<name>.wasm
make -C apps check      # every import must be in sdk/abi/imports.txt
make -C apps test       # host tests vs GNU coreutils (needs wasmtime)
make -C apps list       # app names
```

`tests/run.sh` runs each line of `tests/cases.txt` in a fresh copy of
`tests/fixtures/`. It runs once with the wasm tools under `wasmtime` and once
with the host's GNU tools (`LC_ALL=C`), then compares stdout and exit status.
`@need:TOOL` skips a case if the host lacks TOOL.

Layout:

```
apps/
  <app>/app.toml, *.c   one directory per app (the marker makes it an app)
  lib/sfu.[ch]          shared helpers: messages, buffered reader, keyboard EOF
  sdk/bin/sfcc          clang driver: wasm3-safe target + LEB re-encode
  sdk/include/sf.h      sandflea-specific imports (display, ipc, ...)
  sdk/abi/imports.txt   the kernel's import surface, checked by sf-check-imports
  tools/                sf-check-imports, sf-manifest (optional JSON manifests)
  tests/                run.sh, cases.txt, fixtures/
```

## Adding an app

1. `mkdir apps/foo`, write `apps/foo/foo.c` (plain wasi-libc C; include
   `"sfu.h"` for the helpers).
2. Add `apps/foo/app.toml`:
   ```toml
   [app]
   name = "foo"            # installed as <dest>/<name>.wasm
   version = "0.1.0"
   description = "what it does"
   drive = "A"             # drive directory under drives/ to stage into
   dest = "bin"            # directory on that drive
   # extra = ["foo.conf"]  # optional extra files from apps/foo/ to stage alongside
   ```
3. `make -C apps check test`, then add cases to `tests/cases.txt`.

There's no list to edit anywhere. The Makefile and the image build both
discover apps by their `app.toml`.

## Integrating with the image

`build/build_filesystem.sh` does this automatically (separate commit):

1. If any `apps/*/app.toml` exists and wasi-sdk is present, it runs
   `make -C apps`. If the toolchain is missing or the build fails, it prints a
   warning and the rest of the image builds as before.
2. A short inline python reader (`tomllib`, with a fallback for older
   Python) reads each `app.toml` and copies `apps/build/<dir>.wasm` (and any
   `extra` files) to `obj/apps_stage/<drive>/<dest>/<name>.wasm`.
3. While staging each drive from `drives/<drive>/`, it merges in
   `obj/apps_stage/<drive>/` before running `mkfs.ext2 -d`.

Notes:
* `build.sh` runs `build_filesystem.sh` in parallel with `build_wabt.sh`. The
  apps build only uses wasi-sdk and the `/opt/wabt` release tools, never
  `build_wabt.sh` outputs, so there's no ordering dependency.
* Persistent drives (B) are only formatted when their image doesn't exist,
  so apps targeting B only land on a fresh `data.img`.
