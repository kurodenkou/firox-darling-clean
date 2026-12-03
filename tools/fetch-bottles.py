#!/usr/bin/env python3
"""Fetch arm64 macOS Homebrew bottles and lay them out as a Homebrew prefix.

    tools/fetch-bottles.py ~/arm64-brew bash
    build/boxarm ~/arm64-brew/bin/bash

Formula metadata comes from https://formulae.brew.sh/api/formula/<name>.json,
bottles from ghcr.io. Every download is checked against the SHA-256 in that
metadata. Runtime dependencies are fetched too (--no-deps to skip).

Layout, as Homebrew's: <prefix>/Cellar/<name>/<version>/..., with
<prefix>/opt/<name>, <prefix>/bin/* and <prefix>/lib/* symlinks. boxarm
finds the prefix from a .../Cellar/... program path and substitutes it for
the @@HOMEBREW_PREFIX@@ placeholder in the bottles' install names.
"""
import argparse
import hashlib
import json
import os
import sys
import tarfile
import urllib.request

API = "https://formulae.brew.sh/api/formula/{}.json"
TAGS = ["arm64_sequoia", "arm64_sonoma", "arm64_ventura", "arm64_monterey", "arm64_big_sur", "all"]


def get(url, headers=None):
    req = urllib.request.Request(url, headers=headers or {})
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


def formula(name):
    return json.loads(get(API.format(name)))


def pick_bottle(info, tag):
    files = info.get("bottle", {}).get("stable", {}).get("files", {})
    for t in ([tag] if tag else []) + TAGS:
        if t in files:
            return t, files[t]
    raise SystemExit("%s: no arm64 bottle (have: %s)" % (info["name"], ", ".join(files) or "none"))


def safe_extract(tar, dest):
    root = os.path.realpath(dest)
    for m in tar.getmembers():
        target = os.path.realpath(os.path.join(dest, m.name))
        if not (target == root or target.startswith(root + os.sep)):
            raise SystemExit("refusing to extract %s outside %s" % (m.name, dest))
        if m.islnk() or m.issym():
            link = os.path.realpath(os.path.join(os.path.dirname(target), m.linkname))
            if m.islnk():
                link = os.path.realpath(os.path.join(dest, m.linkname))
            if not (link == root or link.startswith(root + os.sep)):
                raise SystemExit("refusing link %s -> %s" % (m.name, m.linkname))
        if m.isdev():
            raise SystemExit("refusing device file %s" % m.name)
    if sys.version_info >= (3, 12):
        tar.extractall(dest, filter="tar")
    else:
        tar.extractall(dest)


def link_into(prefix, sub, keg):
    src_dir = os.path.join(keg, sub)
    if not os.path.isdir(src_dir):
        return
    dst_dir = os.path.join(prefix, sub)
    os.makedirs(dst_dir, exist_ok=True)
    for f in os.listdir(src_dir):
        dst = os.path.join(dst_dir, f)
        if os.path.lexists(dst):
            os.unlink(dst)
        os.symlink(os.path.relpath(os.path.join(src_dir, f), dst_dir), dst)


def install(prefix, name, tag, done, deps):
    if name in done:
        return
    done.add(name)
    info = formula(name)
    if deps:
        for d in info.get("dependencies", []):
            install(prefix, d, tag, done, deps)
    used_tag, b = pick_bottle(info, tag)
    cache = os.path.join(prefix, "cache")
    os.makedirs(cache, exist_ok=True)
    path = os.path.join(cache, "%s--%s.%s.bottle.tar.gz" % (name, info["versions"]["stable"], used_tag))
    if not os.path.exists(path):
        print("fetching %s (%s)" % (name, used_tag), file=sys.stderr)
        data = get(b["url"], {"Authorization": "Bearer QQ=="})  # ghcr.io anonymous token
        if hashlib.sha256(data).hexdigest() != b["sha256"]:
            raise SystemExit("%s: SHA-256 mismatch" % name)
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.rename(path + ".part", path)
    else:
        with open(path, "rb") as f:
            if hashlib.sha256(f.read()).hexdigest() != b["sha256"]:
                raise SystemExit("%s: cached bottle fails SHA-256; delete %s" % (name, path))
    cellar = os.path.join(prefix, "Cellar")
    os.makedirs(cellar, exist_ok=True)
    with tarfile.open(path, "r:gz") as t:
        top = {m.name.split("/")[0] for m in t.getmembers()}
        versions = {m.name.split("/")[1] for m in t.getmembers() if m.name.count("/") >= 1}
        if top != {name} or len(versions) != 1:
            raise SystemExit("%s: unexpected bottle layout" % name)
        safe_extract(t, cellar)
    keg = os.path.join(cellar, name, versions.pop())
    opt = os.path.join(prefix, "opt")
    os.makedirs(opt, exist_ok=True)
    o = os.path.join(opt, name)
    if os.path.lexists(o):
        os.unlink(o)
    os.symlink(os.path.relpath(keg, opt), o)
    if not info.get("keg_only"):
        for sub in ("bin", "lib"):
            link_into(prefix, sub, keg)
    print("%s -> %s" % (name, keg), file=sys.stderr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("prefix")
    ap.add_argument("formulae", nargs="+")
    ap.add_argument("--tag", help="bottle tag (default: newest arm64)")
    ap.add_argument("--no-deps", action="store_true")
    a = ap.parse_args()
    prefix = os.path.abspath(a.prefix)
    done = set()
    for f in a.formulae:
        install(prefix, f, a.tag, done, not a.no_deps)


if __name__ == "__main__":
    main()
