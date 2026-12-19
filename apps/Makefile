# apps/Makefile - build every sandfleaOS app.
#
#   make -C apps              build all apps into apps/build/<name>.wasm
#   make -C apps check        ABI check: every import must exist in sdk/abi/imports.txt
#   make -C apps test         host tests vs GNU coreutils (needs wasmtime, see tests/run.sh)
#   make -C apps manifests    apps/build/<name>.json (name, version, sha256, imports)
#   make -C apps clean
#
# An app is any directory containing app.toml. Every *.c in that directory
# plus lib/*.c is compiled into apps/build/<name>.wasm, where <name> is the
# directory name. Nothing here is listed by hand: add a directory, get an app.
#
# Toolchain: wasi-sdk (WASI_SDK, default /opt/wasi-sdk) and wabt
# (WABT, default /opt/wabt, falls back to PATH). See README.md.

SFCC    := sdk/bin/sfcc   # run via bash/python so no exec bits are needed
PY      ?= python3
CFLAGS  ?= -Os -g0 -Wall -Wextra -Wno-unused-parameter
BUILD   := build
ABI     := sdk/abi/imports.txt

APPS    := $(notdir $(patsubst %/app.toml,%,$(wildcard */app.toml)))
WASMS   := $(APPS:%=$(BUILD)/%.wasm)
LIB_SRC := $(wildcard lib/*.c)
DEPS    := $(SFCC) $(wildcard sdk/include/*.h sdk/stubs/*.c lib/*.h) $(LIB_SRC)

.PHONY: all check check-names test manifests clean list
all: $(WASMS)

list:
	@echo $(APPS)

.SECONDEXPANSION:
$(BUILD)/%.wasm: $$(wildcard %/*.c %/*.h) %/app.toml $(DEPS)
	@mkdir -p $(BUILD)
	bash $(SFCC) $(CFLAGS) -Ilib -o $@ $(wildcard $*/*.c) $(LIB_SRC)

$(BUILD)/test-sf_sigs.wasm: tests/sf_sigs.c $(DEPS)
	@mkdir -p $(BUILD)
	bash $(SFCC) $(CFLAGS) -o $@ $<

# OS test apps (dest = "ostest") may import 'missing' functions on purpose to
# probe for them; everything else must stick to what the kernel provides.
OSTESTS := $(notdir $(patsubst %/app.toml,%,$(shell grep -l '^dest *= *"ostest"' */app.toml)))
TOOLS   := $(filter-out $(OSTESTS),$(APPS))

check: check-names $(WASMS) $(BUILD)/test-sf_sigs.wasm
	$(PY) tools/sf-check-imports $(TOOLS:%=$(BUILD)/%.wasm)
	$(if $(OSTESTS),$(PY) tools/sf-check-imports --allow missing $(OSTESTS:%=$(BUILD)/%.wasm))
	$(PY) tools/sf-check-imports $(BUILD)/test-sf_sigs.wasm

# ext2 lookup prefix-matches names, so no installed file name may be a
# prefix of another one in the same directory (e.g. tr.wasm vs true.wasm is fine).
check-names:
	@$(PY) -c 'import sys; n=[a+".wasm" for a in sys.argv[1:]]; bad=[(a,b) for a in n for b in n if a!=b and b.startswith(a)]; [print("prefix clash:",a,b) for a,b in bad]; sys.exit(1 if bad else 0)' $(APPS)

test: $(WASMS)
	bash tests/run.sh

manifests: $(APPS:%=$(BUILD)/%.json)
$(BUILD)/%.json: $(BUILD)/%.wasm %/app.toml $(ABI)
	$(PY) tools/sf-manifest $*/app.toml $< -o $@

clean:
	rm -rf $(BUILD)
