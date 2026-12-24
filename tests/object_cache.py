"""A callee edit can change whether a caller needs to copy a value argument."""

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
compiler = root / ("odin.exe" if sys.platform == "win32" else "odin")

with tempfile.TemporaryDirectory(prefix="odin-object-cache-") as temporary:
    directory = Path(temporary)
    executable = directory / ("example.exe" if sys.platform == "win32" else "example")
    for package in ("entry", "caller", "middle", "effect"):
        (directory / package).mkdir()

    (directory / "entry/main.odin").write_text("""package main
import "../caller"
import "core:fmt"

main :: proc() {
    x: [64]int
    x[0] = 7
    v := caller.read(x, &x)
    fmt.println(v, x[0])
}
""")
    (directory / "caller/caller.odin").write_text("""package caller
import "../middle"

read :: proc(v: [64]int, other: ^[64]int) -> int {
    middle.change(other)
    return v[0]
}
""")
    (directory / "middle/middle.odin").write_text("""package middle
import "../effect"

change :: proc(x: ^[64]int) {
    effect.change(x)
}
""")

    def build_and_run(body, expected):
        (directory / "effect/effect.odin").write_text(
            f"package effect\nchange :: proc(x: ^[64]int) {{ {body} }}\n"
        )
        result = subprocess.run(
            [
                str(compiler),
                "build",
                "entry",
                "-o:minimal",
                "-use-separate-modules",
                f"-out:{executable}",
            ],
            cwd=directory,
            env={**os.environ, "ODIN_OBJECT_CACHE": "1"},
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            check=False,
            timeout=120,
        )
        assert result.returncode == 0, result.stdout
        actual = subprocess.check_output(
            [str(executable)], text=True, timeout=10
        ).strip()
        assert actual == expected, (body, expected, actual, result.stdout)
        return result.stdout

    # The pointer aliases the original array. The value argument must retain its old contents.
    build_and_run("_ = x", "7 7")
    report = build_and_run("x[0] = 99", "7 99")
    assert re.search(r"object cache: [1-9]\d* reused", report), report

    # Exercise the full-hit build path after invalidating a caller.
    report = build_and_run("x[0] = 99", "7 99")
    assert re.search(r"object cache: [1-9]\d* reused, 0 generated", report), report

    # A parallel build can split library packages into more objects. The four
    # single-file packages here must still reach the linker in module order.
    uncached = os.environ.copy()
    uncached.pop("ODIN_OBJECT_CACHE", None)
    for threads in (1, 8):
        flags = subprocess.check_output(
            [
                str(compiler),
                "build",
                "entry",
                "-o:minimal",
                "-use-separate-modules",
                f"-thread-count:{threads}",
                "-print-linker-flags",
                f"-out:{executable}",
            ],
            cwd=directory,
            env=uncached,
            text=True,
            timeout=120,
        )
        modules = re.findall(r"example-(caller|effect|main|middle)\.(?:o|obj)\b", flags)
        assert modules == ["caller", "effect", "main", "middle"], (threads, modules, flags)
