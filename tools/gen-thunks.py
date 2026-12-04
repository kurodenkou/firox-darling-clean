#!/usr/bin/env python3
"""Generate boxARM's generic thunk table from C headers.

    tools/gen-thunks.py [--check] [--clang CLANG] MANIFEST SDK_INCLUDE OUTPUT.c

MANIFEST lists the libSystem functions that the generic marshaller can call
straight through to a host function (see src/thunks/libsystem.thunks):

    @include <string.h>          host header to read (and to #include)
    strlen                       guest name = host function, signature derived
    __bzero = bzero              guest name bound to another host function
    strtold = strtod : d:pp      explicit signature (variadic, va_list,
                                 long double, structs returned in registers...)

Signatures come from the prototypes clang sees, read from its JSON AST:

  * Host side: the glibc headers named by @include. They decide what the
    native function is and whether it can be called generically at all
    (no callbacks, no structs by value, no long double).
  * Guest side: the Darwin-ABI headers in SDK_INCLUDE, built for
    arm64-apple-macos. Where they declare a function, its integer widths
    win: arguments are extended as the guest's caller laid them out
    (Darwin's setbuffer takes an int where glibc's takes a size_t). Any
    other disagreement between the two prototypes is an error.

Signature letters (see thunks.h): v void, i int (sign-extended 32-bit),
u unsigned (zero-extended), l long, L unsigned long, p pointer, F FILE*,
f float, d double; V/W printf/scanf varargs, A/B their va_list forms.

With --check, OUTPUT is compared instead of written (for the test suite).
"""

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

SCALARS = {
    "void": "v",
    "_Bool": "i", "bool": "i", "char": "i", "signed char": "i", "short": "i", "int": "i",
    "unsigned char": "u", "unsigned short": "u", "unsigned int": "u",
    "long": "l", "long long": "l",
    "unsigned long": "L", "unsigned long long": "L",
    "float": "f", "double": "d",
}
INTEGER = set("iulL")


class Unsupported(Exception):
    pass


def strip_quals(t):
    t = re.sub(r"\b(const|volatile|restrict|__restrict|_Nonnull|_Nullable|__unsafe_unretained)\b", " ", t)
    return re.sub(r"\s+", " ", t).strip()


def classify(qual, desugared, typedefs, what):
    """One C type -> signature letter. Raises Unsupported."""
    for t in (qual, desugared):
        if t and re.fullmatch(r"(FILE|struct _IO_FILE|struct __sFILE) \*", strip_quals(t)):
            return "F"
    t = strip_quals(desugared or qual)
    for _ in range(16):  # resolve typedef chains (return types come sugared)
        if t in typedefs:
            t = strip_quals(typedefs[t])
        else:
            break
    if "__va_list_tag" in t or "va_list" in t:
        raise Unsupported(f"{what} is a va_list")
    if "(*)" in t or "(^)" in t:
        raise Unsupported(f"{what} is a function pointer (callback)")
    if t.endswith("*"):
        return "p"
    if t.startswith("enum "):
        return "i"
    if t == "long double":
        raise Unsupported(f"{what} is long double (double on Apple arm64, not on x86_64)")
    if t in SCALARS:
        return SCALARS[t]
    raise Unsupported(f"{what} has type '{t}'")


def split_return(fn_type):
    """'size_t (const char *, int)' -> 'size_t'."""
    fn_type = re.sub(r"\s*__attribute__\(\(.*\)\)\s*$", "", fn_type)  # noreturn & co.
    depth = 0
    for i in range(len(fn_type) - 1, -1, -1):
        c = fn_type[i]
        if c == ")":
            depth += 1
        elif c == "(":
            depth -= 1
            if depth == 0:
                return fn_type[:i].strip()
    raise Unsupported(f"cannot parse function type '{fn_type}'")


def ast_functions(clang, source, args):
    """name -> (return type, [(qual, desugared)], variadic), typedefs."""
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as f:
        f.write(source)
        path = f.name
    try:
        out = subprocess.run([clang, "-fsyntax-only", "-Xclang", "-ast-dump=json", *args, path],
                             check=True, capture_output=True).stdout
    except subprocess.CalledProcessError as e:
        sys.exit(f"gen-thunks: clang failed:\n{e.stderr.decode(errors='replace')}")
    finally:
        os.unlink(path)
    root = json.loads(out)
    funcs, typedefs = {}, {}
    for n in root.get("inner", []):
        kind = n.get("kind")
        if kind == "TypedefDecl":
            ty = n.get("type", {})
            typedefs[n["name"]] = ty.get("desugaredQualType") or ty.get("qualType", "")
        elif kind == "FunctionDecl" and "name" in n:
            params = [(p["type"].get("qualType"), p["type"].get("desugaredQualType"))
                      for p in n.get("inner", []) if p.get("kind") == "ParmVarDecl"]
            ret_sugared = split_return(n["type"]["qualType"])
            ret_desugared = None
            if "desugaredQualType" in n["type"]:
                ret_desugared = split_return(n["type"]["desugaredQualType"])
            # Keep the first declaration that has a prototype with parameters.
            if n["name"] not in funcs or (params and not funcs[n["name"]][1]):
                funcs[n["name"]] = ((ret_sugared, ret_desugared), params, bool(n.get("variadic")))
    return funcs, typedefs


def signature(fn, funcs, typedefs):
    if fn not in funcs:
        raise Unsupported("not declared")
    (ret_q, ret_d), params, variadic = funcs[fn]
    if variadic:
        raise Unsupported("variadic")
    sig = classify(ret_q, ret_d, typedefs, "the return value") + ":"
    for i, (q, d) in enumerate(params):
        letter = classify(q, d, typedefs, f"argument {i + 1}")
        if letter == "v":
            continue  # f(void)
        sig += letter
    if len(sig) - 2 > 8:
        raise Unsupported("more than 8 arguments")
    return sig


def merge_guest(host_sig, guest_sig, name):
    """Guest integer widths win; anything else must agree."""
    hr, ha = host_sig.split(":")
    gr, ga = guest_sig.split(":")
    if len(ha) != len(ga):
        raise SystemExit(f"gen-thunks: {name}: host takes {len(ha)} arguments, Darwin {len(ga)} "
                         f"(host {host_sig}, Darwin {guest_sig}); give an explicit signature")
    out = []
    for h, g, what in [(hr, gr, "return")] + [(h, g, f"argument {i + 1}") for i, (h, g) in enumerate(zip(ha, ga))]:
        if h == g:
            out.append(h)
        elif h in INTEGER and g in INTEGER:
            out.append(g)
        elif {h, g} == {"p", "F"}:
            out.append("F")
        else:
            raise SystemExit(f"gen-thunks: {name}: {what} is '{h}' on the host but '{g}' on Darwin "
                             f"(host {host_sig}, Darwin {guest_sig}); give an explicit signature")
    return out[0] + ":" + "".join(out[1:])


LINE = re.compile(r"^(?P<name>[A-Za-z_$][\w$]*)\s*(?:=\s*(?P<native>[A-Za-z_]\w*))?\s*(?::\s*(?P<sig>\S+))?$")


def parse_manifest(path):
    includes, entries = [], []
    with open(path) as f:
        for lineno, raw in enumerate(f, 1):
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            if line.startswith("@include "):
                includes.append(line.split(None, 1)[1])
                continue
            m = LINE.match(line)
            if not m:
                sys.exit(f"{path}:{lineno}: cannot parse '{line}'")
            name = m["name"]
            entries.append({"name": name, "native": m["native"] or name, "sig": m["sig"], "line": lineno})
    names = [e["name"] for e in entries]
    dups = {n for n in names if names.count(n) > 1}
    if dups:
        sys.exit(f"{path}: listed more than once: {', '.join(sorted(dups))}")
    return includes, entries


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("manifest")
    ap.add_argument("sdk_include")
    ap.add_argument("output")
    ap.add_argument("--clang", default=os.environ.get("CLANG", "clang"))
    ap.add_argument("--check", action="store_true", help="fail if OUTPUT is not what would be generated")
    a = ap.parse_args()

    includes, entries = parse_manifest(a.manifest)
    host_src = "#define _GNU_SOURCE\n" + "".join(f"#include {h}\n" for h in includes)
    host, host_td = ast_functions(a.clang, host_src, [])

    # Every Darwin-ABI header of the mini SDK.
    sdk_headers = []
    for dirpath, _, files in os.walk(a.sdk_include):
        for fn in sorted(files):
            if fn.endswith(".h") and not fn.startswith("_"):
                path = os.path.join(dirpath, fn)
                with open(path) as f:
                    if re.search(r"^\s*@(interface|protocol)\b", f.read(), re.M):
                        continue  # Objective-C only
                sdk_headers.append(os.path.relpath(path, a.sdk_include))
    resource = subprocess.run([a.clang, "-print-resource-dir"], check=True, capture_output=True,
                              text=True).stdout.strip()
    guest_src = "".join(f"#include <{h}>\n" for h in sorted(sdk_headers))
    guest, guest_td = ast_functions(a.clang, guest_src, [
        "-target", "arm64-apple-macos11", "-nostdinc", "-isystem", os.path.join(resource, "include"),
        "-isystem", a.sdk_include, "-fblocks"])

    errors, rows, checked = [], [], 0
    for e in entries:
        name, native = e["name"], e["native"]
        if native not in host:
            errors.append(f"line {e['line']}: {native}: not declared by the @include'd host headers")
            continue
        if e["sig"]:
            sig = e["sig"]
        else:
            try:
                sig = signature(native, host, host_td)
            except Unsupported as why:
                errors.append(f"line {e['line']}: {name}: {why}; give an explicit signature")
                continue
            if name in guest:
                try:
                    gsig = signature(name, guest, guest_td)
                except Unsupported:
                    gsig = None
                if gsig:
                    sig = merge_guest(sig, gsig, name)
                    checked += 1
        rows.append((name, sig, native))
    if errors:
        sys.exit("gen-thunks: " + a.manifest + ":\n  " + "\n  ".join(errors))

    out = [
        "/* Generated by tools/gen-thunks.py from src/thunks/libsystem.thunks: do not edit.",
        " *",
        " * libSystem functions whose host glibc twin has the same ABI-level meaning,",
        " * called through the generic signature-driven marshaller. Signatures were",
        " * derived from the host prototypes, with integer widths taken from the",
        f" * Darwin-ABI prototypes where the mini SDK declares them ({checked} of {len(rows)}).",
        " */",
        "#define _GNU_SOURCE",
        *[f"#include {h}" for h in includes],
        "",
        '#include "thunks/libsystem_generic.h"',
        "",
        "const struct boxarm_generic_thunk boxarm_generic_thunks[] = {",
        *[f'    {{"{n}", "{s}", (void*)({nat})}},' for n, s, nat in rows],
        "};",
        "",
        "const unsigned long boxarm_generic_thunks_count = sizeof(boxarm_generic_thunks) / sizeof(boxarm_generic_thunks[0]);",
        "",
    ]
    text = "\n".join(out)
    if a.check:
        try:
            with open(a.output) as f:
                current = f.read()
        except FileNotFoundError:
            current = ""
        if current != text:
            sys.exit(f"gen-thunks: {a.output} is out of date; run tools/gen-thunks.py "
                     f"{a.manifest} {a.sdk_include} {a.output}")
        print(f"{a.output}: up to date ({len(rows)} thunks)")
        return
    with open(a.output, "w") as f:
        f.write(text)
    print(f"{a.output}: {len(rows)} thunks ({checked} cross-checked against the Darwin headers)")


if __name__ == "__main__":
    main()
