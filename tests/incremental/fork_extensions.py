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


def _cranelift_supported_host():
    mach = platform.machine().lower()
    if sys.platform == "darwin" and mach in ("arm64", "aarch64"):
        return True
    if sys.platform in ("linux", "win32") and mach in ("x86_64", "amd64"):
        return True
    return False


def _parse_cranelift_cache_stats(log):
    import re
    if "Cranelift cache: module hit" in log:
        m = re.search(r"Cranelift cache: module hit \((\d+) reused, 0 compiled\)", log)
        assert m, log
        n = int(m.group(1))
        return True, n, 0, n
    m = re.search(r"Cranelift cache: (\d+) reused, (\d+) compiled \(total (\d+)\)", log)
    assert m, log
    return False, int(m.group(1)), int(m.group(2)), int(m.group(3))


def check_cranelift_verify_rejected(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        main, _ = source_files(root)
        main.parent.mkdir(parents=True)
        main.write_text("package main\nmain :: proc() {}\n")
        cache = root / "cache"
        out = root / ("prog.exe" if sys.platform == "win32" else "prog")
        p = subprocess.run(
            [odin, "build", root / "src", "-backend:cranelift", f"-verify-incremental:{cache}", f"-out:{out}"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        if "Unknown backend" not in p.stdout:
            assert p.returncode != 0 and "not yet supported with -backend:cranelift" in p.stdout, p.stdout


def check_cranelift_incremental(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")

        lib.write_text("""package lib

Data :: struct {
    a: i32,
    b: i32,
}

global_offset: i32 = 10

compute :: #force_no_inline proc(v: Data) -> i32 {
    return v.a * 2 + v.b
}

untouched :: #force_no_inline proc(x: i32) -> i32 {
    return x * 3 + 1
}
""")
        main.write_text("""package main
import "core:os"
import "lib"

main :: proc() {
    d := lib.Data{a = 3, b = 4}
    res := lib.compute(d) + lib.untouched(5) + lib.global_offset
    os.exit(int(res))
}
""")

        def build_cl(*extra_flags):
            p = subprocess.run(
                [
                    odin, "build", root / "src", "-backend:cranelift",
                    f"-incremental:{cache}", f"-out:{exe}", "-show-debug-messages",
                    *extra_flags,
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            if "Unknown backend" in p.stdout:
                return None
            assert p.returncode == 0, p.stdout
            return p.stdout

        # 1. Cold build
        log = build_cl()
        if log is None:
            return
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and compiled > 0 and reused + compiled == total, log
        rc = subprocess.run([exe]).returncode
        assert rc == (3 * 2 + 4) + (5 * 3 + 1) + 10, rc  # 36

        # 2. Warm 0-edit build -> whole-module hit
        log = build_cl()
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert mod_hit and compiled == 0 and reused == total, log
        rc = subprocess.run([exe]).returncode
        assert rc == 36, rc

        # 3. Warm 1-edit inside @(no_inline) proc body + new string literal (shifts DataIds)
        lib.write_text("""package lib

Data :: struct {
    a: i32,
    b: i32,
}

global_offset: i32 = 10

compute :: #force_no_inline proc(v: Data) -> i32 {
    tag := "shifted_data_id_literal"
    return v.a * 2 + v.b + i32(len(tag))
}

untouched :: #force_no_inline proc(x: i32) -> i32 {
    return x * 3 + 1
}
""")
        log = build_cl()
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and compiled == 1 and reused > 0 and reused + compiled == total, log
        rc = subprocess.run([exe]).returncode
        assert rc == 36 + len("shifted_data_id_literal"), rc  # 59

        # 4. Warm 1-edit changing struct layout + global + called signature -> callers recompile
        lib.write_text("""package lib

Data :: struct {
    pad: i64,
    a: i32,
    b: i32,
}

global_offset: i32 = 20

compute :: #force_no_inline proc(v: Data, scale: i32) -> i32 {
    return v.a * scale + v.b
}

untouched :: #force_no_inline proc(x: i32) -> i32 {
    return x * 3 + 1
}
""")
        main.write_text("""package main
import "core:os"
import "lib"

main :: proc() {
    d := lib.Data{pad = 99, a = 3, b = 4}
    res := lib.compute(d, 5) + lib.untouched(5) + lib.global_offset
    os.exit(int(res))
}
""")
        log = build_cl()
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and compiled >= 2 and reused > 0 and reused + compiled == total, log
        rc = subprocess.run([exe]).returncode
        assert rc == (3 * 5 + 4) + (5 * 3 + 1) + 20, rc  # 55

        # 5. Toggle -debug, -debug-line-tables, and -o:speed -> clean invalidation & reuse
        for flags in (("-debug",), ("-debug-line-tables",), ("-o:speed",)):
            log = build_cl(*flags)
            mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
            assert not mod_hit and compiled > 0, (flags, log)
            rc = subprocess.run([exe]).returncode
            assert rc == 55, (flags, rc)

            log = build_cl(*flags)
            mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
            assert mod_hit and compiled == 0, (flags, log)
            rc = subprocess.run([exe]).returncode
            assert rc == 55, (flags, rc)

        # 6. Line shift under -debug-line-tables: inserting blank lines before an untouched proc
        #    keeps its relative stencil unchanged so only the edited proc recompiles.
        log = build_cl("-debug-line-tables")
        assert _parse_cranelift_cache_stats(log)[1] > 0, log
        lib.write_text("""package lib

Data :: struct {
    pad: i64,
    a: i32,
    b: i32,
}

global_offset: i32 = 20

compute :: #force_no_inline proc(v: Data, scale: i32) -> i32 {
    return v.a * scale + v.b + 1
}




untouched :: #force_no_inline proc(x: i32) -> i32 {
    return x * 3 + 1
}
""")
        log = build_cl("-debug-line-tables")
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and compiled == 1 and reused > 0, log
        rc = subprocess.run([exe]).returncode
        assert rc == 56, rc

        # 7. Default -incremental (no explicit dir) and -build-mode:obj work cleanly.
        obj_out = root / ("prog.obj" if sys.platform == "win32" else "prog.o")
        p = subprocess.run(
            [odin, "build", root / "src", "-backend:cranelift", "-incremental", "-build-mode:obj", f"-out:{obj_out}", "-show-debug-messages"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert p.returncode == 0 and obj_out.exists(), p.stdout
        p2 = subprocess.run(
            [odin, "build", root / "src", "-backend:cranelift", "-incremental", "-build-mode:obj", f"-out:{obj_out}", "-show-debug-messages"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert p2.returncode == 0, p2.stdout
        assert _parse_cranelift_cache_stats(p2.stdout)[0], p2.stdout


def check_cranelift_incremental_test_mode(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        test_file = root / "inc_test.odin"
        cache = root / "cache"

        def write_test(val_a, val_b):
            test_file.write_text(f"""package inc_test
import "core:testing"

helper_a :: #force_no_inline proc(x: int) -> int {{
    return x + {val_a}
}}

helper_b :: #force_no_inline proc(x: int) -> int {{
    return x + {val_b}
}}

@(test)
test_a :: proc(t: ^testing.T) {{
    testing.expect_value(t, helper_a(10), {10 + val_a})
}}

@(test)
test_b :: proc(t: ^testing.T) {{
    testing.expect_value(t, helper_b(20), {20 + val_b})
}}
""")

        def run_test(*extra, expect_fail=False):
            p = subprocess.run(
                [
                    odin, "test", test_file, "-file", "-backend:cranelift",
                    f"-incremental:{cache}", "-show-debug-messages", *extra,
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            if "Unknown backend" in p.stdout:
                return None
            if expect_fail:
                assert p.returncode != 0, p.stdout
            else:
                assert p.returncode == 0, p.stdout
            return p.stdout

        write_test(1, 2)
        log = run_test()
        if log is None:
            return
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and compiled > 0, log

        # Warm 0-edit -> module hit
        log = run_test()
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert mod_hit and compiled == 0, log

        # Warm 1-edit -> only edited procs recompile
        write_test(7, 2)
        log = run_test()
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and 1 <= compiled <= 2 and reused > 0, log

        # Verify failing edit actually fails (not stale cached code)
        test_file.write_text("""package inc_test
import "core:testing"

helper_a :: #force_no_inline proc(x: int) -> int {
    return x + 99
}

helper_b :: #force_no_inline proc(x: int) -> int {
    return x + 2
}

@(test)
test_a :: proc(t: ^testing.T) {
    testing.expect_value(t, helper_a(10), 17)
}

@(test)
test_b :: proc(t: ^testing.T) {
    testing.expect_value(t, helper_b(20), 22)
}
""")
        log = run_test(expect_fail=True)
        mod_hit, reused, compiled, total = _parse_cranelift_cache_stats(log)
        assert not mod_hit and compiled == 1 and reused > 0, log


def main():
    odin = sys.argv[1]
    check_debug_line_tables(odin)
    check_with_statement(odin)
    check_lambda_captures(odin)
    check_asm_macro_dependency(odin)
    check_fast_math_tag(odin)
    check_cranelift_verify_rejected(odin)
    check_cranelift_incremental(odin)
    check_cranelift_incremental_test_mode(odin)
    print("fork_extensions.py: PASS")


if __name__ == "__main__":
    main()
