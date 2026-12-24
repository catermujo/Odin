"""Race local and imported lazy aliases through the parallel checker."""

import subprocess
import sys
import tempfile
from pathlib import Path

repo = Path(__file__).resolve().parents[2]
compiler = repo / ("odin.exe" if sys.platform == "win32" else "odin")
if len(sys.argv) > 1:
    compiler = Path(sys.argv[1]).resolve()

count = 64
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "dep").mkdir()
    # Builtins change the entity kind in place. Procedures replace the scope entry.
    for package, folder in [("main", root), ("dep", root / "dep")]:
        aliases = [
            f"#+lazy\npackage {package}",
            "length :: proc(s: string) -> int { return len(s) }",
        ]
        for i in range(count):
            aliases.append(f"count_{i} :: len")
            aliases.append(f"size_{i} :: length")
        (folder / "aliases.odin").write_text("\n".join(aliases) + "\n")

    body = "".join(
        f"    n += count_{i}(s) + dep.count_{i}(s) + size_{i}(s) + dep.size_{i}(s)\n"
        for i in range(count)
    )
    source = ['package main\nimport "dep"']
    for i in range(count):
        source.append(
            f"call_{i} :: proc(s: string) -> int {{\n    n := 0\n{body}    return n\n}}"
        )
    source.append("main :: proc() {")
    for i in range(count):
        source.append(f'    assert(call_{i}("abc") == {12 * count})')
    source.append("}")
    (root / "main.odin").write_text("\n".join(source) + "\n")

    for _ in range(4):
        subprocess.run(
            [compiler, "check", root, "-thread-count:8"], check=True, timeout=60
        )
    subprocess.run(
        [compiler, "run", root, "-thread-count:8"], cwd=root, check=True, timeout=60
    )
