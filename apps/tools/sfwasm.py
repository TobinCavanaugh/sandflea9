"""Minimal WebAssembly binary reader for sandflea-apps tooling (stdlib only).

Reads the type, import and export sections, which is all the manifest and
ABI checker need. Signatures are rendered in wasm3 notation (ret(args),
i=i32 I=i64 f=f32 F=f64 v=void) so they compare directly with
sdk/abi/imports.txt. Pointers ('*' in imports.txt) are i32 on wasm32.
"""
import os

_VT = {0x7F: "i", 0x7E: "I", 0x7D: "f", 0x7C: "F"}
_KIND = {0: "func", 1: "table", 2: "memory", 3: "global"}


class WasmError(Exception):
    pass


class _R:
    def __init__(self, b, p=0, end=None):
        self.b, self.p, self.end = b, p, len(b) if end is None else end

    def byte(self):
        if self.p >= self.end:
            raise WasmError("unexpected end of section")
        v = self.b[self.p]
        self.p += 1
        return v

    def uleb(self):
        r = s = 0
        while True:
            x = self.byte()
            r |= (x & 0x7F) << s
            s += 7
            if not x & 0x80:
                return r

    def name(self):
        n = self.uleb()
        v = self.b[self.p:self.p + n].decode("utf-8")
        self.p += n
        return v

    def limits(self):
        flag = self.byte()
        self.uleb()
        if flag & 1:
            self.uleb()


def _sig(params, results):
    if len(results) > 1:
        raise WasmError("multi-value results are not MVP")
    ret = _VT.get(results[0], "?") if results else "v"
    return ret + "(" + "".join(_VT.get(p, "?") for p in params) + ")"


def parse(path):
    """Return {'types': [...], 'imports': [...], 'exports': [...]}."""
    b = open(path, "rb").read()
    if b[:4] != b"\0asm" or b[4:8] != b"\1\0\0\0":
        raise WasmError(f"{path}: not a wasm v1 module")
    r = _R(b, 8)
    types, imports, exports = [], [], []
    while r.p < len(b):
        sid = r.byte()
        size = r.uleb()
        end = r.p + size
        s = _R(b, r.p, end)
        if sid == 1:
            for _ in range(s.uleb()):
                if s.byte() != 0x60:
                    raise WasmError("bad functype")
                params = [s.byte() for _ in range(s.uleb())]
                results = [s.byte() for _ in range(s.uleb())]
                types.append(_sig(params, results))
        elif sid == 2:
            for _ in range(s.uleb()):
                mod, name, kind = s.name(), s.name(), s.byte()
                ent = {"module": mod, "name": name, "kind": _KIND.get(kind, str(kind))}
                if kind == 0:
                    ent["sig"] = types[s.uleb()]
                elif kind == 1:
                    s.byte(); s.limits()
                elif kind == 2:
                    s.limits()
                elif kind == 3:
                    s.byte(); s.byte()
                imports.append(ent)
        elif sid == 7:
            for _ in range(s.uleb()):
                exports.append({"name": s.name(), "kind": _KIND.get(s.byte(), "?"), "index": s.uleb()})
        r.p = end
    return {"types": types, "imports": imports, "exports": exports}


def export_sig(path, name):
    """Signature of an exported function, resolving imported-function index offsets."""
    b = open(path, "rb").read()
    info = parse(path)
    n_imp_funcs = sum(1 for i in info["imports"] if i["kind"] == "func")
    func_types = []
    r = _R(b, 8)
    while r.p < len(b):
        sid = r.byte(); size = r.uleb(); end = r.p + size
        if sid == 3:
            s = _R(b, r.p, end)
            func_types = [s.uleb() for _ in range(s.uleb())]
        r.p = end
    for e in info["exports"]:
        if e["name"] == name and e["kind"] == "func":
            idx = e["index"]
            if idx < n_imp_funcs:
                return [i for i in info["imports"] if i["kind"] == "func"][idx]["sig"]
            return info["types"][func_types[idx - n_imp_funcs]]
    return None


def load_abi(path):
    """Parse sdk/abi/imports.txt -> (abi_version, {(module, name): (sig, class)})."""
    version, table = None, {}
    for ln, line in enumerate(open(path), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        f = line.split()
        if f[0] == "abi":
            version = int(f[1])
            continue
        if len(f) != 4:
            raise WasmError(f"{path}:{ln}: expected 'module name sig class'")
        mod, name, sig, cls = f
        table[(mod, name)] = (sig.replace("*", "i"), cls)
    if version is None:
        raise WasmError(f"{path}: missing 'abi <n>' line")
    return version, table


def repo_root():
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
