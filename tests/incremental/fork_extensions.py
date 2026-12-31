"""Incremental compilation coverage for fork extensions and -debug-line-tables."""

import platform
import subprocess
import sys

from object_build import (
    build,
    changed_objects,
    check_reuse,
    compiler_output,
    source_files,
    temporary_root,
)


def check_debug_line_tables(odin):
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        lib.write_text("package lib\nvalue :: proc() -> i32 { return 1 }\n")
        main.write_text('package main\nimport "lib"\nmain :: proc() { _ = lib.value() }\n')

        first, _ = build(odin, root, "cache", "-o:minimal", "-debug-line-tables")
        assert not any("$debug_types$" in name for name in first), sorted(first)

        # Zero-edit rebuild skips every module.
        second, log = build(odin, root, "cache", "-o:minimal", "-debug-line-tables")
        check_reuse(log)
        assert second == first

        # Verify against fresh emission.
        build(odin, root, "verify", "-o:minimal", "-debug-line-tables")

        # Switching to full -debug must invalidate the cache and emit debug_types modules.
        full, log = build(odin, root, "cache", "-o:minimal", "-debug")
        assert "LLVM modules: 0 skipped," in log, log
        assert any("$debug_types$" in name for name in full), sorted(full)

        # Editing only lib rebuilds lib under -debug-line-tables.
        build(odin, root, "cache", "-o:minimal", "-debug-line-tables")
        lib.write_text("package lib\nvalue :: proc() -> i32 { return 2 }\n")
        edited, log = build(odin, root, "cache", "-o:minimal", "-debug-line-tables")
        assert "lib.obj" in changed_objects(first, edited), sorted(changed_objects(first, edited))
        assert "main.obj" not in changed_objects(first, edited), sorted(changed_objects(first, edited))
        build(odin, root, "verify", "-o:minimal", "-debug-line-tables")


def check_with_statement(odin):
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        header = """package lib
Handle :: struct { v: i32 }
closed: i32
close :: proc(h: Handle) { closed += h.v }
@(deferred_out=close)
open :: proc(x: i32) -> Handle { return Handle{x} }
"""
        lib.write_text(header)
        main.write_text("""package main
import "lib"
sink: i32
main :: proc() {
    with h := lib.open(7) {
        sink = h.v
    }
}
""")
        first, _ = build(odin, root, "cache", "-o:minimal")
        _, log = build(odin, root, "cache", "-o:minimal")
        check_reuse(log)

        # Changing only the body of close() must not invalidate main.
        lib.write_text(header.replace("closed += h.v", "closed += h.v + 1"))
        body_edit, _ = build(odin, root, "cache", "-o:minimal")
        assert "lib.obj" in changed_objects(first, body_edit)
        assert "main.obj" not in changed_objects(first, body_edit)
        build(odin, root, "verify", "-o:minimal")

        # Changing deferred target invalidates main.
        lib.write_text(
            "package lib\n"
            "Handle :: struct { v: i32 }\n"
            "closed: i32\n"
            "close :: proc(h: Handle) { closed += h.v + 1 }\n"
            "close2 :: proc(h: Handle) { closed += h.v + 2 }\n"
            "@(deferred_out=close2)\n"
            "open :: proc(x: i32) -> Handle { return Handle{x} }\n"
        )
        sig_edit, _ = build(odin, root, "cache", "-o:minimal")
        assert "main.obj" in changed_objects(body_edit, sig_edit)
        build(odin, root, "verify", "-o:minimal")


def check_lambda_captures(odin):
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        lib.write_text("package lib\nseed: i32 = 3\n")
        main.write_text("""package main
import "lib"
sink: i64
main :: proc() {
    x := lib.seed
    fn := lambda[&x]() { x += 4 }
    fn()
    sink = i64(x)
}
""")
        first, _ = build(odin, root, "cache", "-o:minimal")
        _, log = build(odin, root, "cache", "-o:minimal")
        check_reuse(log)

        lib.write_text("package lib\nseed: i64 = 3\n")
        edited, _ = build(odin, root, "cache", "-o:minimal")
        assert "main.obj" in changed_objects(first, edited)
        build(odin, root, "verify", "-o:minimal")


def check_asm_macro_dependency(odin):
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")

        def write_macro(val):
            lib.write_text(f"""package lib
set_val :: asm() -> (r: i64) {{
    mov r, {val}
}}
""")

        main.write_text("""package main
import "core:os"
import "lib"
compute :: asm() -> (r: i64) {
    r = lib.set_val()
}
main :: proc() {
    os.exit(int(compute()))
}
""")
        write_macro(11)
        compiler_output([odin, "build", root / "src", "-o:minimal", f"-incremental:{cache}", f"-out:{exe}"])
        rc = subprocess.run([exe]).returncode
        assert rc == 11, f"expected 11, got {rc}"

        # Editing the cross-package asm macro body must invalidate main.
        write_macro(29)
        compiler_output([odin, "build", root / "src", "-o:minimal", f"-incremental:{cache}", f"-out:{exe}"])
        rc = subprocess.run([exe]).returncode
        assert rc == 29, f"expected 29, got {rc}"


def check_fast_math_tag(odin):
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        lib.write_text("package lib\nadd :: proc(a, b: f32) -> f32 { return a + b }\n")
        main.write_text('package main\nimport "lib"\nsink: f32\nmain :: proc() { sink = lib.add(1, 2) }\n')

        first, _ = build(odin, root, "cache", "-o:speed")
        _, log = build(odin, root, "cache", "-o:speed")
        check_reuse(log)

        lib.write_text("#+fast-math\npackage lib\nadd :: proc(a, b: f32) -> f32 { return a + b }\n")
        edited, _ = build(odin, root, "cache", "-o:speed")
        assert "lib.obj" in changed_objects(first, edited)
        build(odin, root, "verify", "-o:speed")


def check_cranelift_rejected(odin):
    if sys.platform != "darwin" or platform.machine().lower() not in ("arm64", "aarch64"):
        return
    with temporary_root() as root:
        main, _ = source_files(root)
        main.parent.mkdir(parents=True)
        main.write_text("package main\nmain :: proc() {}\n")
        cache = root / "cache"
        out = root / "prog"
        p = subprocess.run(
            [odin, "build", root / "src", "-backend:cranelift", f"-incremental:{cache}", f"-out:{out}"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        if "Unknown backend" not in p.stdout:
            assert p.returncode != 0 and "not yet supported with -backend:cranelift" in p.stdout, p.stdout


def main():
    odin = sys.argv[1]
    check_debug_line_tables(odin)
    check_with_statement(odin)
    check_lambda_captures(odin)
    check_asm_macro_dependency(odin)
    check_fast_math_tag(odin)
    check_cranelift_rejected(odin)
    print("fork_extensions.py: PASS")


if __name__ == "__main__":
    main()
