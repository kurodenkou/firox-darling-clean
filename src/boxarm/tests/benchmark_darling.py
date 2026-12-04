#!/usr/bin/env python3
"""Measure the installed Darling JIT with callbacks and identity fastmem."""

import argparse
import os
from pathlib import Path
import statistics
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    args = parser.parse_args()
    tests = args.build_dir.resolve() / "tests"
    command = [tests / "run_darling_guest.sh", tests / "guest" / "arm64_memory_bench"]

    for mode in ("0", "1"):
        durations = []
        environment = dict(os.environ)
        if mode == "0":
            environment["BOXARM_NO_FASTMEM"] = "1"
        else:
            environment.pop("BOXARM_NO_FASTMEM", None)
        for trial in range(6):
            start = time.monotonic()
            result = subprocess.run(command, env=environment, capture_output=True,
                                    text=True, timeout=60)
            duration = time.monotonic() - start
            if result.returncode or result.stdout.strip() != "b62e0000":
                raise SystemExit(
                    f"fastmem={mode}, trial={trial}, exit={result.returncode}\n"
                    f"{result.stdout}\n{result.stderr}"
                )
            if trial:
                durations.append(duration)
        print(f"fastmem={mode}: median {statistics.median(durations):.4f}s "
              f"({', '.join(f'{sample:.4f}' for sample in durations)})", flush=True)


if __name__ == "__main__":
    main()
