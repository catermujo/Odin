"""Check which diagnostics Odin prints for successful and failed compiles."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(__file__).resolve().parents[1]
compiler = root / ("odin.exe" if sys.platform == "win32" else "odin")
warning = "old_api is deprecated"
error = "Undeclared name: missing_name"
program = """package main

@(deprecated = "use the new API")
old_api :: proc() {}

main :: proc() {
    old_api()
%s}
"""

with tempfile.TemporaryDirectory(prefix="odin-diagnostics-") as directory:
    source = Path(directory) / "main.odin"

    def compile_program(statement, *flags, command="build"):
        source.write_text(program % statement, encoding="utf-8")
        args = [str(compiler), command, str(source), "-file", *flags]
        if command == "build":
            args.extend(["-build-mode:obj", f"-out:{Path(directory) / 'main.o'}"])
        return subprocess.run(args, capture_output=True, text=True, timeout=60)

    for command in ("build", "check"):
        failed = compile_program("    missing_name()\n", command=command)
        assert failed.returncode != 0 and error in failed.stderr, failed
        assert warning not in failed.stderr, failed.stderr

        failed = compile_program("    missing_name()\n", "-json-errors", command=command)
        assert failed.returncode != 0, failed
        diagnostics = json.loads(failed.stderr)
        assert diagnostics["error_count"] == len(diagnostics["errors"]) == 1, diagnostics
        assert diagnostics["errors"][0]["type"] == "error" and error in failed.stderr, diagnostics

    succeeded = compile_program("")
    assert succeeded.returncode == 0 and warning in succeeded.stderr, succeeded

    promoted = compile_program("", "-warnings-as-errors", "-json-errors")
    assert promoted.returncode != 0 and warning in promoted.stderr, promoted
    assert json.loads(promoted.stderr)["errors"][0]["type"] == "error", promoted.stderr

    no_tests = compile_program("", "-define:DIAGNOSTIC_PROBE=true", command="test")
    assert no_tests.returncode != 0 and "no procedures with @(test)" in no_tests.stderr, no_tests
    assert "Warning:" not in no_tests.stderr, no_tests.stderr

print("Diagnostic severity checks passed")
