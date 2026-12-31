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


def _parse_cranelift_module_stats(log):
    import re
    m = re.search(r"Cranelift modules: (\d+) skipped, (\d+) generated", log)
    assert m, log
    return int(m.group(1)), int(m.group(2))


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


def check_cranelift_multi_module(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        src = root / "src"
        pkg_a = src / "pkg_a"
        pkg_b = src / "pkg_b"
        pkg_a.mkdir(parents=True)
        pkg_b.mkdir(parents=True)
        main_file = src / "main.odin"
        a_file = pkg_a / "a.odin"
        b_file = pkg_b / "b.odin"
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")

        def write_a(body_val=10, inline_val=3, blank_lines=0):
            pad = "\n" * blank_lines
            a_file.write_text(f"""package pkg_a

{pad}body_fn :: #force_no_inline proc(x: i32) -> i32 {{
    return x + {body_val}
}}

inline_add :: #force_inline proc(x: i32) -> i32 {{
    return x + {inline_val}
}}

shared_counter :: #force_inline proc() -> i32 {{
    @(static) count: i32 = 0
    count += 1
    return count
}}
""")

        b_file.write_text("""package pkg_b
import "../pkg_a"

bump_from_b :: #force_no_inline proc() -> i32 {
    return pkg_a.shared_counter()
}

untouched_b :: #force_no_inline proc(x: i32) -> i32 {
    return x * 2
}
""")

        main_file.write_text("""package main
import "core:os"
import "pkg_a"
import "pkg_b"

main :: proc() {
    c1 := pkg_b.bump_from_b()
    c2 := pkg_a.shared_counter()
    // Shared @(static) across modules must yield c1 == 1 and c2 == 2 (not duplicated).
    if c1 != 1 || c2 != 2 {
        os.exit(99)
    }
    res := pkg_a.body_fn(5) + pkg_a.inline_add(4) + pkg_b.untouched_b(3)
    os.exit(int(res))
}
""")

        def build_multi(*extra_flags):
            p = subprocess.run(
                [
                    odin, "build", src, "-backend:cranelift",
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

        # 1. Cold build: multi-module active, all modules generated
        write_a(body_val=10, inline_val=3, blank_lines=0)
        log = build_multi()
        if log is None:
            return
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 4, log
        rc = subprocess.run([exe]).returncode
        assert rc == (5 + 10) + (4 + 3) + (3 * 2), rc  # 28

        # 2. Warm 0-edit: every module skipped
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 4 and generated == 0, log
        mod_hit, _, compiled, _ = _parse_cranelift_cache_stats(log)
        assert mod_hit and compiled == 0, log
        assert subprocess.run([exe]).returncode == 28

        # 3. Cross-package non-inline body edit: ONLY pkg_a regenerates (main, pkg_b, runtime, default skipped)
        write_a(body_val=17, inline_val=3, blank_lines=0)
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 3 and generated == 1, log
        rc = subprocess.run([exe]).returncode
        assert rc == (5 + 17) + (4 + 3) + (3 * 2), rc  # 35

        # 4. Cross-package #force_inline body edit: both pkg_a AND main regenerate
        write_a(body_val=17, inline_val=9, blank_lines=0)
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated == 2, log
        rc = subprocess.run([exe]).returncode
        assert rc == (5 + 17) + (4 + 9) + (3 * 2), rc  # 41

        # 5. Blank-line shift in untouched pkg_b without debug lines: 0 modules generated (symbol names unchanged)
        b_file.write_text("""package pkg_b
import "../pkg_a"



bump_from_b :: #force_no_inline proc() -> i32 {
    return pkg_a.shared_counter()
}

untouched_b :: #force_no_inline proc(x: i32) -> i32 {
    return x * 2
}
""")
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 4 and generated == 0, log
        assert subprocess.run([exe]).returncode == 41

        # Blank-line shift in pkg_a (which has @(static) local -> pkg_a fingerprint tracks local static pos):
        # caller main MUST stay skipped and 0 functions recompile!
        write_a(body_val=17, inline_val=9, blank_lines=6)
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 3 and generated <= 1, log
        _, _, compiled, _ = _parse_cranelift_cache_stats(log)
        assert compiled == 0, log
        assert subprocess.run([exe]).returncode == 41

        # 6. Toggle -debug-line-tables: clean invalidation on toggle, 100% reuse on repeat
        log = build_multi("-debug-line-tables")
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 4, log
        assert subprocess.run([exe]).returncode == 41

        log = build_multi("-debug-line-tables")
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 4 and generated == 0, log

        # 7. Blank-line shift in pkg_a UNDER -debug-line-tables: pkg_a updates line info, caller main stays skipped!
        write_a(body_val=17, inline_val=9, blank_lines=12)
        log = build_multi("-debug-line-tables")
        skipped, generated = _parse_cranelift_module_stats(log)
        # Note: main inlined inline_add from pkg_a (with debug locations), so main may update when inline_add shifts;
        # verify untouched pkg_b / runtime / default stay skipped.
        assert skipped >= 2 and generated <= 2, log
        assert subprocess.run([exe]).returncode == 41

        # Shift blank lines ONLY in pkg_b (not inlined by main) -> ONLY pkg_b regenerates, caller main stays skipped!
        b_file.write_text("""package pkg_b
import "../pkg_a"





bump_from_b :: #force_no_inline proc() -> i32 {
    return pkg_a.shared_counter()
}

untouched_b :: #force_no_inline proc(x: i32) -> i32 {
    return x * 2
}
""")
        log = build_multi("-debug-line-tables")
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 3 and generated == 1, log
        assert subprocess.run([exe]).returncode == 41

        # Toggle back off -> clean invalidation & reuse
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 4, log
        log = build_multi()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 4 and generated == 0, log
        assert subprocess.run([exe]).returncode == 41

        # 8. -use-single-module fallback: uses single-module path (no "Cranelift modules:" line), builds & runs cleanly
        import os
        single_cache = root / "single_cache"
        env = os.environ.copy()
        env["ODIN_OBJECT_CACHE"] = "1"
        env["ODIN_OBJECT_CACHE_DIR"] = str(single_cache)
        p = subprocess.run(
            [
                odin, "build", src, "-backend:cranelift", "-use-single-module",
                f"-out:{exe}", "-show-debug-messages",
            ],
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert p.returncode == 0, p.stdout
        assert "Cranelift modules:" not in p.stdout, p.stdout
        mod_hit, _, compiled, _ = _parse_cranelift_cache_stats(p.stdout)
        assert not mod_hit and compiled > 0, p.stdout
        assert subprocess.run([exe]).returncode == 41

        p2 = subprocess.run(
            [
                odin, "build", src, "-backend:cranelift", "-use-single-module",
                f"-out:{exe}", "-show-debug-messages",
            ],
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert p2.returncode == 0, p2.stdout
        assert "Cranelift modules:" not in p2.stdout, p2.stdout
        mod_hit, _, compiled, _ = _parse_cranelift_cache_stats(p2.stdout)
        assert mod_hit and compiled == 0, p2.stdout
        assert subprocess.run([exe]).returncode == 41


def check_cranelift_multi_nonconst_global_init_order(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        src = root / "src"
        pkg_a = src / "pkg_a"
        pkg_b = src / "pkg_b"
        pkg_a.mkdir(parents=True)
        pkg_b.mkdir(parents=True)
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")

        (pkg_a / "a.odin").write_text("""package pkg_a

order_log: [4]i32
order_len: i32

record :: #force_no_inline proc "contextless" (tag: i32) -> i32 {
    idx := order_len
    order_len += 1
    order_log[idx] = tag
    return tag * 10
}

val_a: i32 = record(1)
""")

        (pkg_b / "b.odin").write_text("""package pkg_b
import "../pkg_a"

make_b :: #force_no_inline proc "contextless" (base: i32) -> i32 {
    return base + pkg_a.record(2)
}

val_b: i32 = make_b(pkg_a.val_a)
""")

        main_file = src / "main.odin"
        main_file.write_text("""package main
import "core:os"
import "pkg_a"
import "pkg_b"

make_m :: #force_no_inline proc "contextless" (base: i32) -> i32 {
    return base + pkg_a.record(3)
}

val_m: i32 = make_m(pkg_b.val_b)

main :: proc() {
    if pkg_a.order_len != 3 || pkg_a.order_log[0] != 1 || pkg_a.order_log[1] != 2 || pkg_a.order_log[2] != 3 {
        os.exit(98)
    }
    if pkg_a.val_a != 10 || pkg_b.val_b != 30 || val_m != 60 {
        os.exit(97)
    }
    os.exit(int(val_m))
}
""")

        def build_once():
            p = subprocess.run(
                [
                    odin, "build", src, "-backend:cranelift",
                    f"-incremental:{cache}", f"-out:{exe}", "-show-debug-messages",
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            if "Unknown backend" in p.stdout:
                return None
            assert p.returncode == 0, p.stdout
            return p.stdout

        # Cold build
        log = build_once()
        if log is None:
            return
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 4, log
        assert subprocess.run([exe]).returncode == 60

        # Warm 0-edit build
        log = build_once()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 4 and generated == 0, log
        assert subprocess.run([exe]).returncode == 60

        # Edit nonconst global init expression in pkg_b -> __$default regenerates, packages stay cached!
        (pkg_b / "b.odin").write_text("""package pkg_b
import "../pkg_a"

make_b :: #force_no_inline proc "contextless" (base: i32) -> i32 {
    return base + pkg_a.record(2)
}

val_b: i32 = make_b(pkg_a.val_a) + 5
""")
        main_file.write_text("""package main
import "core:os"
import "pkg_a"
import "pkg_b"

make_m :: #force_no_inline proc "contextless" (base: i32) -> i32 {
    return base + pkg_a.record(3)
}

val_m: i32 = make_m(pkg_b.val_b)

main :: proc() {
    if pkg_a.order_len != 3 || pkg_a.order_log[0] != 1 || pkg_a.order_log[1] != 2 || pkg_a.order_log[2] != 3 {
        os.exit(98)
    }
    if pkg_a.val_a != 10 || pkg_b.val_b != 35 || val_m != 65 {
        os.exit(97)
    }
    os.exit(int(val_m))
}
""")
        log = build_once()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated >= 1, log
        assert subprocess.run([exe]).returncode == 65


def check_cranelift_multi_internal_nonconst_global(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        src = root / "src"
        big = src / "big"
        big.mkdir(parents=True)
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")
        big_file = big / "big.odin"

        def write_big(delta=1):
            big_file.write_text(f"""package big

@(linkage="internal")
internal_helper :: #force_no_inline proc "contextless" (x: i32) -> i32 {{
    return x + {delta}
}}

@(linkage="internal")
internal_nonconst: i32 = internal_helper(41)

@(linkage="internal")
internal_slice: []i32 = {{internal_helper(1), internal_helper(2)}}

public_from_internal: i32 = internal_helper(10)

get_nc :: #force_no_inline proc() -> i32 {{
    if len(internal_slice) != 2 || internal_slice[0] != 1 + {delta} || internal_slice[1] != 2 + {delta} {{
        return 99
    }}
    return internal_nonconst + public_from_internal
}}
""")

        (src / "main.odin").write_text("""package main
import "core:os"
import "big"

main :: proc() {
    os.exit(int(big.get_nc()))
}
""")

        write_big(1)
        # 1. Non-incremental multi-module build must link & run cleanly
        p = subprocess.run(
            [odin, "build", src, "-backend:cranelift", f"-out:{exe}"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        if "Unknown backend" in p.stdout:
            return
        assert p.returncode == 0, p.stdout
        assert subprocess.run([exe]).returncode == 53  # (41+1) + (10+1)

        # 2. Incremental multi-module build: cold, warm 0-edit, then edit internal initializer
        def build_inc():
            pr = subprocess.run(
                [
                    odin, "build", src, "-backend:cranelift",
                    f"-incremental:{cache}", f"-out:{exe}", "-show-debug-messages",
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            assert pr.returncode == 0, pr.stdout
            return pr.stdout

        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 3, log
        assert subprocess.run([exe]).returncode == 53

        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 3 and generated == 0, log
        assert subprocess.run([exe]).returncode == 53

        # Edit internal_helper body -> only big regenerates (__$default & main stay skipped!)
        write_big(5)
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated == 1, log
        assert subprocess.run([exe]).returncode == 61  # (41+5) + (10+5)

        # Edit internal_nonconst init expression directly -> only big regenerates (__$default & main stay skipped!)
        big_file.write_text(big_file.read_text().replace("internal_helper(41)", "internal_helper(45)"))
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated == 1, log
        assert subprocess.run([exe]).returncode == 65  # (45+5) + (10+5)


def check_cranelift_multi_darwin_objc(odin):
    if not (sys.platform == "darwin" and platform.machine().lower() in ("arm64", "aarch64")):
        return
    with temporary_root() as root:
        src = root / "src"
        pkg_objc = src / "pkg_objc"
        pkg_objc.mkdir(parents=True)
        cache = root / "cache"
        exe = root / "prog"
        objc_file = pkg_objc / "helper.odin"

        def write_objc(extra_sel=False):
            extra = """
    s2 := intrinsics.objc_find_selector("hash")
    if s2 == nil { return 0 }
    count += 1
""" if extra_sel else ""
            objc_file.write_text(f"""package pkg_objc
import "base:intrinsics"

foreign import foundation "system:Foundation.framework"
@(default_calling_convention="c")
foreign foundation {{
    @(link_name="NSLog") _nslog_keep :: proc(rawptr) ---
}}

check_objc :: #force_no_inline proc() -> i32 {{
    cls := intrinsics.objc_find_class("NSObject")
    sel := intrinsics.objc_find_selector("description")
    if cls == nil || sel == nil {{
        return 0
    }}
    count: i32 = 1{extra}
    return count
}}
""")

        (src / "main.odin").write_text("""package main
import "base:intrinsics"
import "core:os"
import "pkg_objc"

main :: proc() {
    s := intrinsics.objc_find_selector("class")
    if s == nil {
        os.exit(91)
    }
    n := pkg_objc.check_objc()
    os.exit(int(n + 10))
}
""")

        def build_objc():
            p = subprocess.run(
                [
                    odin, "build", src, "-backend:cranelift",
                    f"-incremental:{cache}", f"-out:{exe}", "-show-debug-messages",
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            if "Unknown backend" in p.stdout:
                return None
            assert p.returncode == 0, p.stdout
            return p.stdout

        # 1. Cold build: cross-package ObjC selectors & classes link and resolve non-nil
        write_objc(extra_sel=False)
        log = build_objc()
        if log is None:
            return
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 4, log
        assert subprocess.run([exe]).returncode == 11

        # 2. Warm 0-edit: 100% module hit (including __$objc_init)
        log = build_objc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 4 and generated == 0, log
        assert subprocess.run([exe]).returncode == 11

        # 3. Add a new selector in pkg_objc: pkg_objc and __$objc_init regenerate; main & runtime stay skipped
        write_objc(extra_sel=True)
        log = build_objc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 3 and generated == 2, log
        assert subprocess.run([exe]).returncode == 12


def check_cranelift_multi_dll(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        src = root / "src"
        pkg_a = src / "pkg_a"
        pkg_a.mkdir(parents=True)
        cache = root / "cache"
        ext = ".dylib" if sys.platform == "darwin" else (".dll" if sys.platform == "win32" else ".so")
        dll = root / f"libtest{ext}"

        a_file = pkg_a / "a.odin"
        a_file.write_text("""package pkg_a
compute :: #force_no_inline proc(x: i32) -> i32 {
    return x + 10
}
""")
        (src / "lib.odin").write_text("""package mylib
import "pkg_a"

@(export)
exported_entry :: proc "c" (x: i32) -> i32 {
    context = {}
    return pkg_a.compute(x)
}
""")

        def build_dll():
            p = subprocess.run(
                [
                    odin, "build", src, "-build-mode:dll", "-backend:cranelift",
                    f"-incremental:{cache}", f"-out:{dll}", "-show-debug-messages",
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            if "Unknown backend" in p.stdout:
                return None
            assert p.returncode == 0 and dll.exists(), p.stdout
            return p.stdout

        log = build_dll()
        if log is None:
            return
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 3, log

        import ctypes
        lib = ctypes.CDLL(str(dll))
        lib.exported_entry.argtypes = [ctypes.c_int32]
        lib.exported_entry.restype = ctypes.c_int32
        assert lib.exported_entry(5) == 15

        # Warm 0-edit -> all modules skipped
        log = build_dll()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 3 and generated == 0, log

        # Edit pkg_a body -> only pkg_a regenerates
        a_file.write_text("""package pkg_a
compute :: #force_no_inline proc(x: i32) -> i32 {
    return x + 25
}
""")
        log = build_dll()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated == 1, log
        out = subprocess.check_output(
            [
                sys.executable, "-c",
                f"import ctypes; l = ctypes.CDLL({str(dll)!r}); l.exported_entry.argtypes=[ctypes.c_int32]; l.exported_entry.restype=ctypes.c_int32; print(l.exported_entry(5))",
            ],
            text=True,
        ).strip()
        assert out == "30", out


def check_cranelift_inline_asm(odin):
    if not _cranelift_supported_host():
        return
    is_arm64 = platform.machine().lower() in ("arm64", "aarch64")
    with temporary_root() as root:
        src = root / "src"
        shared = src / "shared_asm"
        pkg_a = src / "pkg_a"
        pkg_b = src / "pkg_b"
        shared.mkdir(parents=True)
        pkg_a.mkdir(parents=True)
        pkg_b.mkdir(parents=True)
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")

        if is_arm64:
            (shared / "shared.odin").write_text("""package shared_asm

add_u64 :: asm(a, b: u64) -> (r: u64) {
    add r, a, b
}

scale_or_add :: asm(a: u64, $DO_SHIFT: bool, $K: u64) -> (r: u64) {
    when DO_SHIFT {
        lsl r, a, K
    } else {
        add r, a, K
    }
}

add_and_sub :: asm(a, b: u64) -> (s, d: u64) {
    add s, a, b
    sub d, a, b
}

is_zero_flag :: asm(x: u64) -> (z: bool) [
    z = %flags.z,
    #clobber %flags,
] {
    cmp x, 0
}

overload_i32 :: asm(a, b: i32) -> (r: i32) {
    add r, a, b
}

overload_i64 :: asm(a, b: i64) -> (r: i64) {
    add r, a, b
}

overload_add :: asm{overload_i32, overload_i64}

neon_add_16b :: asm(a, b: #simd[16]u8) -> (r: #simd[16]u8) {
    add r, a, b
}

neon_sqadd_4h :: asm(a, b: #simd[4]i16) -> (r: #simd[4]i16) {
    sqadd r, a, b
}

f16_add_bits :: asm(a, b: f16) -> (r: f16) {
    fadd r, a, b
}
""")
            call_proc_asm = """
@(private="file")
add_c :: proc "c" (a, b: u64) -> u64 {
    return a + b
}

@(private="file")
call_odin_proc :: asm(a, b: u64) -> (r: u64) [
    a -> r = %x0,
    b = %x1,
    #align_stack,
] {
    bl add_c
}
"""
            anon_global = """
global_from_anon_asm := asm(x: u64) -> (r: u64) {
    add r, x, 9
}(5)
"""
            anon_local = """
    anon_res := asm(x, y: u64) -> (r: u64) {
        add r, x, y
    }(13, 29)
    if anon_res != 42 { os.exit(70) }
"""
            simd_check = """
    va := #simd[16]u8{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}
    vb := #simd[16]u8{10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10}
    vc := transmute([16]u8)shared_asm.neon_add_16b(va, vb)
    if vc[0] != 11 || vc[15] != 26 { os.exit(80) }

    v4a := #simd[4]i16{30000, -30000, 10, 20}
    v4b := #simd[4]i16{10000, -10000, 3, 4}
    v4c := transmute([4]i16)shared_asm.neon_sqadd_4h(v4a, v4b)
    if v4c[0] != 32767 || v4c[1] != -32768 || v4c[2] != 13 || v4c[3] != 24 { os.exit(81) }

    fh := shared_asm.f16_add_bits(f16(1.5), f16(2.25))
    if f32(fh) != 3.75 { os.exit(82) }
"""
        else:
            (shared / "shared.odin").write_text("""package shared_asm

add_u64 :: asm(a, b: u64) -> (r: u64) [a -> r] {
    add r, b
}

scale_or_add :: asm(a: u64, $DO_SHIFT: bool, $K: u8) -> (r: u64) [a -> r] {
    when DO_SHIFT {
        shl r, K
    } else {
        add r, K
    }
}

add_and_sub :: asm(a, b: u64) -> (s, d: u64) {
    mov s, a
    add s, b
    mov d, a
    sub d, b
}

is_zero_flag :: asm(x: u64) -> (z: bool) [
    z = %flags.zf,
    #clobber %flags,
] {
    test x, x
}

overload_i32 :: asm(a, b: i32) -> (r: i32) [a -> r] {
    add r, b
}

overload_i64 :: asm(a, b: i64) -> (r: i64) [a -> r] {
    add r, b
}

overload_add :: asm{overload_i32, overload_i64}
""")
            if sys.platform == "win32":
                call_proc_asm = """
@(private="file")
add_c :: proc "c" (a, b: u64) -> u64 {
    return a + b
}

@(private="file")
call_odin_proc :: asm(a, b: u64) -> (r: u64) [
    a = %rcx,
    b = %rdx,
    r = %rax,
    #align_stack,
] {
    sub %rsp, 32
    call add_c
    add %rsp, 32
}
"""
            else:
                call_proc_asm = """
@(private="file")
add_c :: proc "c" (a, b: u64) -> u64 {
    return a + b
}

@(private="file")
call_odin_proc :: asm(a, b: u64) -> (r: u64) [
    a = %rdi,
    b = %rsi,
    r = %rax,
    #align_stack,
] {
    call add_c
}
"""
            anon_global = """
global_from_anon_asm := asm(x: u64) -> (r: u64) [x -> r] {
    add r, 9
}(5)
"""
            anon_local = """
    anon_res := asm(x, y: u64) -> (r: u64) [x -> r] {
        add r, y
    }(13, 29)
    if anon_res != 42 { os.exit(70) }
"""
            simd_check = ""

        # Two separate modules calling the exact same asm template (verifies LinkOnceODR dedup).
        (pkg_a / "a.odin").write_text("""package pkg_a
import "../shared_asm"

run_a :: #force_no_inline proc(x: u64) -> u64 {
    return shared_asm.add_u64(x, 10)
}
""")
        (pkg_b / "b.odin").write_text("""package pkg_b
import "../shared_asm"

run_b :: #force_no_inline proc(x: u64) -> u64 {
    return shared_asm.add_u64(x, 20)
}
""")
        (src / "main.odin").write_text(f"""package main
import "core:os"
import "shared_asm"
import "pkg_a"
import "pkg_b"
{call_proc_asm}
{anon_global}
main :: proc() {{
    // Take address of private proc BEFORE calling the asm template that references it
    // (verifies single-module hidden-linkage promotion).
    fp := add_c
    if fp(1, 2) != 3 {{ os.exit(10) }}
    if call_odin_proc(19, 23) != 42 {{ os.exit(11) }}

    // Cross-module LinkOnceODR dedup of identical thunk emitted in both pkg_a and pkg_b
    if pkg_a.run_a(5) != 15 || pkg_b.run_b(5) != 25 {{ os.exit(20) }}

    // Immediate $K + when specialization (two distinct thunks from one template)
    if shared_asm.scale_or_add(3, true, 4) != 48 {{ os.exit(30) }}
    if shared_asm.scale_or_add(3, false, 4) != 7 {{ os.exit(31) }}

    // Multi-return tuple
    s, d := shared_asm.add_and_sub(100, 37)
    if s != 137 || d != 63 {{ os.exit(40) }}

    // Flag/bool return
    if !shared_asm.is_zero_flag(0) || shared_asm.is_zero_flag(9) {{ os.exit(50) }}

    // Overload group + named args
    if shared_asm.overload_add(i32(4), i32(5)) != 9 {{ os.exit(60) }}
    if shared_asm.overload_add(b = i64(10), a = i64(32)) != 42 {{ os.exit(61) }}

    // Anonymous asm literals (global initializer + local expression)
    if global_from_anon_asm != 14 {{ os.exit(69) }}
{anon_local}
{simd_check}
    os.exit(0)
}}
""")

        # 1. Multi-module + incremental cold & warm build
        def run_build(extra_flags):
            p = subprocess.run(
                [odin, "build", src, "-backend:cranelift", f"-out:{exe}", "-show-debug-messages", *extra_flags],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            assert p.returncode == 0, p.stdout
            return p.stdout

        log = run_build([f"-incremental:{cache}"])
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 5, log
        assert subprocess.run([exe]).returncode == 0

        # Verify warm 0-edit skips every module (including modules with cached -asm-.o)
        asm_objs = list(cache.rglob("object-*-asm-*.o")) + list(cache.rglob("object-*-asm-*.obj"))
        assert len(asm_objs) >= 3, f"expected cached asm objects for pkg_a, pkg_b, main, __$default; got {asm_objs}"
        log = run_build([f"-incremental:{cache}"])
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 5 and generated == 0, log
        assert subprocess.run([exe]).returncode == 0

        # 2. Single-module mode (-use-single-module)
        exe_single = root / ("prog_single.exe" if sys.platform == "win32" else "prog_single")
        p = subprocess.run(
            [odin, "build", src, "-backend:cranelift", "-use-single-module", f"-out:{exe_single}"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert p.returncode == 0, p.stdout
        assert subprocess.run([exe_single]).returncode == 0

        # 3. -build-mode:obj with inline asm must fail cleanly
        obj_out = root / ("out.obj" if sys.platform == "win32" else "out.o")
        p = subprocess.run(
            [odin, "build", src, "-backend:cranelift", "-build-mode:obj", f"-out:{obj_out}"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        assert p.returncode != 0 and "not supported with -build-mode:obj" in p.stdout, p.stdout


def check_cranelift_inline_asm_incremental(odin):
    if not _cranelift_supported_host():
        return
    with temporary_root() as root:
        main, lib = source_files(root)
        lib.parent.mkdir(parents=True)
        cache = root / "cache"
        exe = root / ("prog.exe" if sys.platform == "win32" else "prog")

        def write_macro(val, leading_newlines=0):
            pad = "\n" * leading_newlines
            lib.write_text(f"""package lib
{pad}set_val :: asm() -> (r: i64) {{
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

        def build_inc():
            p = subprocess.run(
                [odin, "build", root / "src", "-backend:cranelift", f"-incremental:{cache}", f"-out:{exe}", "-show-debug-messages"],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            assert p.returncode == 0, p.stdout
            return p.stdout

        # 1. Cold build
        write_macro(11)
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped == 0 and generated >= 2, log
        assert subprocess.run([exe]).returncode == 11

        asm_objs_1 = sorted(list(cache.rglob("object-*-asm-*.o")) + list(cache.rglob("object-*-asm-*.obj")))
        assert len(asm_objs_1) == 1, asm_objs_1

        # 2. Warm 0-edit hit (ZERO LLVM work)
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated == 0, log
        assert subprocess.run([exe]).returncode == 11

        # 3. Blank-line shift above named template must keep same key & stay cached
        write_macro(11, leading_newlines=4)
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 2 and generated == 0, log
        assert subprocess.run([exe]).returncode == 11

        # 4. Corrupt cached -asm-.o -> hash check catches it and rebuilds cleanly
        asm_objs_1[0].write_bytes(b"corrupted")
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert generated == 1, log
        assert subprocess.run([exe]).returncode == 11

        # 5. Cross-package asm macro body edit -> invalidates main and sweeps stale -asm-.o
        write_macro(29)
        log = build_inc()
        skipped, generated = _parse_cranelift_module_stats(log)
        assert skipped >= 1 and generated == 1, log
        assert subprocess.run([exe]).returncode == 29

        asm_objs_2 = sorted(list(cache.rglob("object-*-asm-*.o")) + list(cache.rglob("object-*-asm-*.obj")))
        assert len(asm_objs_2) == 1 and asm_objs_2[0].name != asm_objs_1[0].name, (asm_objs_1, asm_objs_2)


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
    check_cranelift_multi_module(odin)
    check_cranelift_multi_nonconst_global_init_order(odin)
    check_cranelift_multi_internal_nonconst_global(odin)
    check_cranelift_multi_darwin_objc(odin)
    check_cranelift_multi_dll(odin)
    check_cranelift_inline_asm(odin)
    check_cranelift_inline_asm_incremental(odin)
    print("fork_extensions.py: PASS")


if __name__ == "__main__":
    main()
