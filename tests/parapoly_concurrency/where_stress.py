"""Exercise concurrent checks of the same polymorphic procedure constraints."""

import subprocess
import sys
import tempfile
from pathlib import Path

repo = Path(__file__).resolve().parents[2]
compiler = repo / ("odin.exe" if sys.platform == "win32" else "odin")
if len(sys.argv) > 1:
    compiler = Path(sys.argv[1]).resolve()

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    program = root / "main.odin"
    count = 48
    callers = 64
    source = ["package main"]
    # Casts force the checker to record types on previously untyped subexpressions.
    for i in range(count):
        source.append(f"""
small_{i} :: proc(x: $T) -> int where size_of(T) < int(4) {{ return 0 }}
large_{i} :: proc(x: $T) -> int where size_of(T) >= int(4), size_of(T) <= int(max(u16)) {{ return 1 }}
choose_{i} :: proc{{small_{i}, large_{i}}}
direct_{i} :: proc(x: $T) -> int where size_of(T) <= int(max(u16)) {{ return 2 }}""")
    body = "".join(f"    n += choose_{i}(x) + direct_{i}(x)\n" for i in range(count))
    for i in range(callers):
        source.append(
            f"call_{i} :: proc(x: i64) -> int {{\n    n := 0\n{body}    return n\n}}"
        )
    source.append("main :: proc() {")
    for i in range(callers):
        source.append(f"    assert(call_{i}(123) == {3 * count})")
    source.append("}")
    program.write_text("\n".join(source) + "\n")

    for command in ("check", "check", "run"):
        subprocess.run(
            [compiler, command, root, "-thread-count:8"],
            cwd=root,
            check=True,
            timeout=60,
        )

    # A failed overload trial stays silent. An explicit call must report its location once.
    program.write_text("""package main
small :: proc(x: $T) -> int where size_of(T) < int(4) { return 0 }
main :: proc() { _ = small(i64(123)) }
""")
    for threads in (1, 8, 8, 8):
        result = subprocess.run(
            [compiler, "check", root, f"-thread-count:{threads}"],
            cwd=root,
            check=False,
            capture_output=True,
            text=True,
            timeout=60,
        )
        assert result.returncode == 1, result
        for message in (
            "'where' clause evaluated to false",
            "T :: i64",
            "at caller location",
        ):
            assert result.stderr.count(message) == 1, result.stderr
