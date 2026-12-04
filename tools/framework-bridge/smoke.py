#!/usr/bin/env python3
# GPL-3.0-or-later
"""Run an ARM64 guest and x86_64 native helper over a private socketpair."""
import os
import socket
import subprocess
import sys

def check(native, guest, value):
    darling = os.environ.get("DARLING_EXECUTABLE", "darling")
    left, right = socket.socketpair()
    processes = []
    try:
        helper = subprocess.Popen([darling, "exec", native], stdin=left, stdout=left)
        processes.append(helper)
        client = subprocess.Popen([darling, "exec", guest, value],
                                  stdin=right, stdout=right, stderr=subprocess.PIPE)
        processes.append(client)
        left.close()
        right.close()
        _, err = client.communicate(timeout=30)
        expected = len(value.encode("utf-16-le")) // 2
        if client.returncode or helper.wait(timeout=30) or (
            f"framework bridge UTF-16 length: {expected}\n".encode() not in err
        ):
            raise RuntimeError(f"bridge failed: {err!r}")
    finally:
        left.close()
        right.close()
        for p in processes:
            if p.poll() is None:
                p.kill()
            p.wait()

if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: smoke.py NATIVE_MACHO ARM64_MACHO")
    for value in ("", "Darling", "café", "😀"):
        check(*map(os.path.abspath, sys.argv[1:]), value)
    print("framework bridge smoke passed")
