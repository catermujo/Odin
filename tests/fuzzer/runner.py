from __future__ import annotations

import hashlib
import json
import os
import signal
import subprocess
import sys
import tempfile
from collections.abc import Callable
from dataclasses import dataclass, field
from enum import Enum
from pathlib import Path

from .model import Expected, Program, feature_names

CRASH_MARKERS: tuple[str, ...] = (
    "): Assertion Failure:",
    "): Panic:",
    "This is a compiler error. Please report this.",
    "AddressSanitizer",
    "UndefinedBehaviorSanitizer",
    "ThreadSanitizer",
    "MemorySanitizer",
    "runtime error:",
)

RUNTIME_TIMEOUT = 5.0
SAMPLE_BIN = Path("/usr/bin/sample")


class Outcome(Enum):
    PASS = "pass"
    COMPILER_CRASH = "compiler_crash"
    COMPILER_TIMEOUT = "compiler_timeout"
    MISCOMPILE = "miscompile"
    FALSE_REJECT = "false_reject"
    MISSED_DIAGNOSTIC = "missed_diagnostic"


@dataclass
class ProcResult:
    argv: list[str]
    returncode: int
    stdout: str
    stderr: str
    timed_out: bool = False
    hang_sample: str = ""


@dataclass
class RunResult:
    outcome: Outcome
    detail: str = ""
    commands: list[list[str]] = field(default_factory=list)
    stdout: str = ""
    stderr: str = ""
    hang_sample: str = ""


def _capture_hang_sample(pid: int) -> str:
    if sys.platform != "darwin" or not SAMPLE_BIN.is_file():
        return ""
    try:
        proc = subprocess.run(
            [str(SAMPLE_BIN), str(pid), "1", "10", "-mayDie"],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=5.0,
        )
        return proc.stdout or proc.stderr
    except (OSError, subprocess.SubprocessError) as exc:
        return f"<sample failed: {exc}>"


def _run_proc(
    argv: list[str],
    *,
    cwd: Path,
    timeout: float,
    env: dict[str, str] | None = None,
    capture_hang: bool = False,
) -> ProcResult:
    use_session = sys.platform != "win32"
    try:
        proc = subprocess.Popen(
            argv,
            cwd=cwd,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            errors="replace",
            start_new_session=use_session,
        )
    except OSError as exc:
        return ProcResult(argv=argv, returncode=127, stdout="", stderr=str(exc))

    try:
        stdout, stderr = proc.communicate(timeout=timeout)
        return ProcResult(argv=argv, returncode=proc.returncode, stdout=stdout, stderr=stderr)
    except subprocess.TimeoutExpired:
        hang_sample = _capture_hang_sample(proc.pid) if capture_hang else ""
        try:
            if use_session:
                os.killpg(proc.pid, signal.SIGKILL)
            else:
                proc.kill()
        except OSError:
            pass
        try:
            stdout, stderr = proc.communicate(timeout=5.0)
        except subprocess.TimeoutExpired:
            stdout, stderr = "", ""
        return ProcResult(
            argv=argv,
            returncode=-9,
            stdout=stdout,
            stderr=stderr,
            timed_out=True,
            hang_sample=hang_sample,
        )


def _is_compiler_crash(res: ProcResult) -> bool:
    if res.timed_out:
        return False
    if res.returncode < 0:
        return True
    if sys.platform != "win32" and res.returncode > 128 and res.returncode != 255:
        return True
    combined = f"{res.stdout}\n{res.stderr}"
    return any(marker in combined for marker in CRASH_MARKERS)


def _crash_or_timeout(res: ProcResult, commands: list[list[str]]) -> RunResult | None:
    if res.timed_out:
        return RunResult(
            outcome=Outcome.COMPILER_TIMEOUT,
            detail=f"compiler timed out: {' '.join(res.argv)}",
            commands=commands,
            stdout=res.stdout,
            stderr=res.stderr,
            hang_sample=res.hang_sample,
        )
    if _is_compiler_crash(res):
        return RunResult(
            outcome=Outcome.COMPILER_CRASH,
            detail=f"compiler crash (rc={res.returncode}): {' '.join(res.argv)}",
            commands=commands,
            stdout=res.stdout,
            stderr=res.stderr,
        )
    return None


def evaluate_program(
    compiler: Path,
    prog: Program,
    work_dir: Path,
    *,
    timeout: float = 15.0,
    backend: str = "llvm",
    diff_backend: bool = False,
    diff_opt: bool = True,
    diff_cache: bool = False,
    diff_matrix: bool = False,
    diff_cache_inval: bool = False,
) -> RunResult:
    source = prog.render()
    return evaluate_source(
        compiler,
        source,
        expected=prog.expected,
        expected_substr=prog.expected_substr,
        extra_flags=prog.extra_flags,
        extra_files=prog.extra_files,
        work_dir=work_dir,
        timeout=timeout,
        backend=backend,
        diff_backend=diff_backend,
        diff_opt=diff_opt,
        diff_cache=diff_cache,
        diff_matrix=diff_matrix,
        diff_cache_inval=diff_cache_inval,
    )


def evaluate_source(
    compiler: Path,
    source: str,
    *,
    expected: Expected,
    expected_substr: str = "",
    extra_flags: list[str] | None = None,
    extra_files: dict[str, str] | None = None,
    work_dir: Path,
    timeout: float = 15.0,
    backend: str = "llvm",
    diff_backend: bool = False,
    diff_opt: bool = True,
    diff_cache: bool = False,
    diff_matrix: bool = False,
    diff_cache_inval: bool = False,
) -> RunResult:
    flags = list(extra_flags or [])
    backend_flags = [f"-backend:{backend}"] if backend != "llvm" else []
    work_dir.mkdir(parents=True, exist_ok=True)
    src_path = work_dir / "main.odin"
    src_path.write_text(source, encoding="utf-8")
    if extra_files:
        for rel_path, content in extra_files.items():
            dest = work_dir / rel_path
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text(content, encoding="utf-8")
        target_args = [str(work_dir)]
    else:
        target_args = [str(src_path), "-file"]
    commands: list[list[str]] = []

    if expected == Expected.ANY:
        check_cmd = [str(compiler), "check", *target_args, *flags]
        commands.append(check_cmd)
        check_res = _run_proc(check_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
        bad = _crash_or_timeout(check_res, commands)
        if bad is not None:
            return bad
        if check_res.returncode == 0:
            obj_path = work_dir / "main.o"
            build_cmd = [
                str(compiler),
                "build",
                *target_args,
                "-build-mode:obj",
                f"-out:{obj_path}",
                *backend_flags,
                *flags,
            ]
            commands.append(build_cmd)
            build_res = _run_proc(build_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
            bad = _crash_or_timeout(build_res, commands)
            if bad is not None:
                return bad
        return RunResult(outcome=Outcome.PASS, commands=commands)

    if expected == Expected.ERROR:
        cmd = [str(compiler), "check", *target_args, *flags]
        commands.append(cmd)
        res = _run_proc(cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
        bad = _crash_or_timeout(res, commands)
        if bad is not None:
            return bad
        if res.returncode == 0:
            return RunResult(
                outcome=Outcome.MISSED_DIAGNOSTIC,
                detail=f"expected error containing {expected_substr!r}, got exit 0",
                commands=commands,
                stdout=res.stdout,
                stderr=res.stderr,
            )
        if expected_substr and expected_substr not in res.stderr:
            return RunResult(
                outcome=Outcome.MISSED_DIAGNOSTIC,
                detail=f"expected error containing {expected_substr!r}, got different stderr",
                commands=commands,
                stdout=res.stdout,
                stderr=res.stderr,
            )
        return RunResult(outcome=Outcome.PASS, commands=commands, stderr=res.stderr)

    if expected == Expected.WARNING:
        cmd = [str(compiler), "check", *target_args, *flags]
        commands.append(cmd)
        res = _run_proc(cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
        bad = _crash_or_timeout(res, commands)
        if bad is not None:
            return bad
        if res.returncode != 0:
            return RunResult(
                outcome=Outcome.FALSE_REJECT,
                detail=f"expected warning (exit 0), got exit {res.returncode}",
                commands=commands,
                stdout=res.stdout,
                stderr=res.stderr,
            )
        if expected_substr and expected_substr not in res.stderr:
            return RunResult(
                outcome=Outcome.MISSED_DIAGNOSTIC,
                detail=f"expected warning containing {expected_substr!r}",
                commands=commands,
                stdout=res.stdout,
                stderr=res.stderr,
            )
        return RunResult(outcome=Outcome.PASS, commands=commands, stderr=res.stderr)

    if expected == Expected.RUNTIME_TRAP:
        exe_suffix = ".exe" if sys.platform == "win32" else ""
        bin_trap = work_dir / f"out_trap{exe_suffix}"
        build_cmd = [
            str(compiler),
            "build",
            *target_args,
            "-o:none",
            f"-out:{bin_trap}",
            *backend_flags,
            *flags,
        ]
        commands.append(build_cmd)
        build_res = _run_proc(build_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
        bad = _crash_or_timeout(build_res, commands)
        if bad is not None:
            return bad
        if build_res.returncode != 0:
            return RunResult(
                outcome=Outcome.FALSE_REJECT,
                detail=f"runtime trap case failed to compile (rc={build_res.returncode})",
                commands=commands,
                stdout=build_res.stdout,
                stderr=build_res.stderr,
            )
        run_res = _run_proc([str(bin_trap)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
        commands.append([str(bin_trap)])
        if run_res.timed_out:
            return RunResult(
                outcome=Outcome.MISCOMPILE,
                detail="runtime trap case hung instead of trapping",
                commands=commands,
                stdout=run_res.stdout,
                stderr=run_res.stderr,
            )
        if run_res.returncode == 0:
            return RunResult(
                outcome=Outcome.MISSED_DIAGNOSTIC,
                detail=f"expected runtime trap containing {expected_substr!r}, got exit 0",
                commands=commands,
                stdout=run_res.stdout,
                stderr=run_res.stderr,
            )
        combined = f"{run_res.stderr}\n{run_res.stdout}"
        if expected_substr and expected_substr not in combined:
            return RunResult(
                outcome=Outcome.MISSED_DIAGNOSTIC,
                detail=f"expected runtime trap containing {expected_substr!r}",
                commands=commands,
                stdout=run_res.stdout,
                stderr=run_res.stderr,
            )
        return RunResult(
            outcome=Outcome.PASS,
            commands=commands,
            stdout=run_res.stdout,
            stderr=run_res.stderr,
        )

    # Expected.VALID
    exe_suffix = ".exe" if sys.platform == "win32" else ""
    bin_none = work_dir / f"out_none{exe_suffix}"
    build_none_cmd = [
        str(compiler),
        "build",
        *target_args,
        "-o:none",
        f"-out:{bin_none}",
        *backend_flags,
        *flags,
    ]
    commands.append(build_none_cmd)
    build_none = _run_proc(build_none_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
    bad = _crash_or_timeout(build_none, commands)
    if bad is not None:
        return bad
    if build_none.returncode != 0 or "Warning:" in build_none.stderr:
        reason = (
            f"unexpected error (rc={build_none.returncode})"
            if build_none.returncode != 0
            else "unexpected warning"
        )
        return RunResult(
            outcome=Outcome.FALSE_REJECT,
            detail=reason,
            commands=commands,
            stdout=build_none.stdout,
            stderr=build_none.stderr,
        )

    run_none = _run_proc([str(bin_none)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
    commands.append([str(bin_none)])
    if run_none.timed_out or run_none.returncode != 0:
        return RunResult(
            outcome=Outcome.MISCOMPILE,
            detail=f"-o:none binary failed (rc={run_none.returncode}, timeout={run_none.timed_out})",
            commands=commands,
            stdout=run_none.stdout,
            stderr=run_none.stderr,
        )

    if diff_backend:
        other_backend = "llvm" if backend == "cranelift" else "cranelift"
        other_flags = [f"-backend:{other_backend}"] if other_backend != "llvm" else []
        bin_other = work_dir / f"out_other_{other_backend}{exe_suffix}"
        build_other_cmd = [
            str(compiler),
            "build",
            *target_args,
            "-o:none",
            f"-out:{bin_other}",
            *other_flags,
            *flags,
        ]
        commands.append(build_other_cmd)
        build_other = _run_proc(build_other_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
        bad = _crash_or_timeout(build_other, commands)
        if bad is not None:
            return bad
        if build_other.returncode != 0:
            return RunResult(
                outcome=Outcome.FALSE_REJECT,
                detail=f"diff backend ({other_backend}) build failed (rc={build_other.returncode})",
                commands=commands,
                stdout=build_other.stdout,
                stderr=build_other.stderr,
            )
        run_other = _run_proc([str(bin_other)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
        commands.append([str(bin_other)])
        if run_other.timed_out or run_other.returncode != run_none.returncode or run_other.stdout != run_none.stdout:
            return RunResult(
                outcome=Outcome.MISCOMPILE,
                detail=(
                    f"diff backend ({backend} vs {other_backend}) mismatch: "
                    f"{backend}=(rc={run_none.returncode}, out={run_none.stdout.strip()!r}) "
                    f"{other_backend}=(rc={run_other.returncode}, out={run_other.stdout.strip()!r}, timeout={run_other.timed_out})"
                ),
                commands=commands,
                stdout=run_other.stdout,
                stderr=run_other.stderr,
            )

    if diff_opt:
        bin_agg = work_dir / f"out_agg{exe_suffix}"
        build_agg_cmd = [
            str(compiler),
            "build",
            *target_args,
            "-o:aggressive",
            f"-out:{bin_agg}",
            *backend_flags,
            *flags,
        ]
        commands.append(build_agg_cmd)
        build_agg = _run_proc(build_agg_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
        bad = _crash_or_timeout(build_agg, commands)
        if bad is not None:
            return bad
        if build_agg.returncode != 0:
            return RunResult(
                outcome=Outcome.FALSE_REJECT,
                detail=f"-o:aggressive build failed (rc={build_agg.returncode})",
                commands=commands,
                stdout=build_agg.stdout,
                stderr=build_agg.stderr,
            )
        run_agg = _run_proc([str(bin_agg)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
        commands.append([str(bin_agg)])
        if run_agg.timed_out or run_agg.returncode != run_none.returncode or run_agg.stdout != run_none.stdout:
            return RunResult(
                outcome=Outcome.MISCOMPILE,
                detail=(
                    f"diff -o:none vs -o:aggressive mismatch: "
                    f"none=(rc={run_none.returncode}, out={run_none.stdout.strip()!r}) "
                    f"agg=(rc={run_agg.returncode}, out={run_agg.stdout.strip()!r}, timeout={run_agg.timed_out})"
                ),
                commands=commands,
                stdout=run_agg.stdout,
                stderr=run_agg.stderr,
            )

    if diff_matrix:
        matrix_list: list[tuple[str, list[str], dict[str, str] | None]] = [
            ("no_threaded", ["-no-threaded-checker"], None),
            ("sep_debug", ["-use-separate-modules", "-debug"], None),
        ]
        if backend != "cranelift":
            matrix_list.append(
                (
                    "target_asan",
                    ["-o:none", "-sanitize:address"],
                    {
                        **os.environ,
                        "ASAN_OPTIONS": "detect_leaks=0:halt_on_error=1:abort_on_error=1",
                    },
                )
            )
        matrix_cases = tuple(matrix_list)
        for label, mflags, run_env in matrix_cases:
            bin_m = work_dir / f"out_{label}{exe_suffix}"
            build_m_cmd = [
                str(compiler),
                "build",
                *target_args,
                *mflags,
                f"-out:{bin_m}",
                *backend_flags,
                *flags,
            ]
            commands.append(build_m_cmd)
            bm = _run_proc(build_m_cmd, cwd=work_dir, timeout=timeout, capture_hang=True)
            bad = _crash_or_timeout(bm, commands)
            if bad is not None:
                return bad
            if bm.returncode != 0:
                return RunResult(
                    outcome=Outcome.FALSE_REJECT,
                    detail=f"matrix ({label}) build failed (rc={bm.returncode})",
                    commands=commands,
                    stdout=bm.stdout,
                    stderr=bm.stderr,
                )
            rm = _run_proc([str(bin_m)], cwd=work_dir, timeout=RUNTIME_TIMEOUT, env=run_env)
            commands.append([str(bin_m)])
            if rm.timed_out or rm.returncode != run_none.returncode or rm.stdout != run_none.stdout:
                return RunResult(
                    outcome=Outcome.MISCOMPILE,
                    detail=(
                        f"diff -o:none vs matrix ({label}) mismatch: "
                        f"none=(rc={run_none.returncode}, out={run_none.stdout.strip()!r}) "
                        f"{label}=(rc={rm.returncode}, out={rm.stdout.strip()!r}, timeout={rm.timed_out})"
                    ),
                    commands=commands,
                    stdout=rm.stdout,
                    stderr=rm.stderr,
                )

    cache_warmed = False
    if diff_cache:
        cache_dir = work_dir / "obj_cache"
        cache_env = dict(os.environ)
        cache_env["ODIN_OBJECT_CACHE"] = "1"
        cache_env["ODIN_OBJECT_CACHE_DIR"] = str(cache_dir)
        for label in ("cold", "warm"):
            bin_cache = work_dir / f"out_cache_{label}{exe_suffix}"
            build_cache_cmd = [
                str(compiler),
                "build",
                *target_args,
                "-use-separate-modules",
                f"-out:{bin_cache}",
                *backend_flags,
                *flags,
            ]
            commands.append(build_cache_cmd)
            bc = _run_proc(
                build_cache_cmd,
                cwd=work_dir,
                timeout=timeout,
                env=cache_env,
                capture_hang=True,
            )
            bad = _crash_or_timeout(bc, commands)
            if bad is not None:
                return bad
            if bc.returncode != 0:
                return RunResult(
                    outcome=Outcome.FALSE_REJECT,
                    detail=f"cache ({label}) build failed (rc={bc.returncode})",
                    commands=commands,
                    stdout=bc.stdout,
                    stderr=bc.stderr,
                )
            if label == "warm":
                rw = _run_proc([str(bin_cache)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
                commands.append([str(bin_cache)])
                if rw.timed_out or rw.returncode != run_none.returncode or rw.stdout != run_none.stdout:
                    return RunResult(
                        outcome=Outcome.MISCOMPILE,
                        detail=(
                            f"diff -o:none vs cached mismatch: "
                            f"none=(rc={run_none.returncode}, out={run_none.stdout.strip()!r}) "
                            f"warm=(rc={rw.returncode}, out={rw.stdout.strip()!r}, timeout={rw.timed_out})"
                        ),
                        commands=commands,
                        stdout=rw.stdout,
                        stderr=rw.stderr,
                    )
        cache_warmed = True

    if diff_cache_inval:
        mut_path: Path | None = None
        orig_text = ""
        mut_text = ""
        if (
            extra_files
            and "cfg/cfg.odin" in extra_files
            and "FACTOR   :: 3" in extra_files["cfg/cfg.odin"]
            and "_when_gated_fn(" in source
        ):
            mut_path = work_dir / "cfg" / "cfg.odin"
            orig_text = extra_files["cfg/cfg.odin"]
            mut_text = orig_text.replace("FACTOR   :: 3", "FACTOR   :: 4", 1)
        elif "_fuzz_hash: u64 = 0xcbf29ce484222325" in source:
            mut_path = src_path
            orig_text = source
            mut_text = source.replace("0xcbf29ce484222325", "0xcbf29ce484222326", 1)

        if mut_path is not None and mut_text != orig_text:
            cache_dir = work_dir / "obj_cache"
            cache_env = dict(os.environ)
            cache_env["ODIN_OBJECT_CACHE"] = "1"
            cache_env["ODIN_OBJECT_CACHE_DIR"] = str(cache_dir)
            nocache_env = dict(os.environ)
            nocache_env["ODIN_OBJECT_CACHE"] = "0"

            if not cache_warmed:
                bin_pre = work_dir / f"out_cache_pre{exe_suffix}"
                pre_cmd = [
                    str(compiler),
                    "build",
                    *target_args,
                    "-use-separate-modules",
                    f"-out:{bin_pre}",
                    *backend_flags,
                    *flags,
                ]
                commands.append(pre_cmd)
                bp = _run_proc(pre_cmd, cwd=work_dir, timeout=timeout, env=cache_env, capture_hang=True)
                bad = _crash_or_timeout(bp, commands)
                if bad is not None:
                    return bad
                if bp.returncode != 0:
                    return RunResult(
                        outcome=Outcome.FALSE_REJECT,
                        detail=f"cache-inval (pre) build failed (rc={bp.returncode})",
                        commands=commands,
                        stdout=bp.stdout,
                        stderr=bp.stderr,
                    )

            try:
                mut_path.write_text(mut_text, encoding="utf-8")
                bin_warm_mut = work_dir / f"out_cache_inval_warm{exe_suffix}"
                warm_cmd = [
                    str(compiler),
                    "build",
                    *target_args,
                    "-use-separate-modules",
                    f"-out:{bin_warm_mut}",
                    *backend_flags,
                    *flags,
                ]
                commands.append(warm_cmd)
                bw = _run_proc(warm_cmd, cwd=work_dir, timeout=timeout, env=cache_env, capture_hang=True)
                bad = _crash_or_timeout(bw, commands)
                if bad is not None:
                    return bad
                if bw.returncode != 0:
                    return RunResult(
                        outcome=Outcome.FALSE_REJECT,
                        detail=f"cache-inval (warm) build failed (rc={bw.returncode})",
                        commands=commands,
                        stdout=bw.stdout,
                        stderr=bw.stderr,
                    )
                rw_mut = _run_proc([str(bin_warm_mut)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
                commands.append([str(bin_warm_mut)])

                bin_clean_mut = work_dir / f"out_cache_inval_clean{exe_suffix}"
                clean_cmd = [
                    str(compiler),
                    "build",
                    *target_args,
                    "-o:none",
                    f"-out:{bin_clean_mut}",
                    *backend_flags,
                    *flags,
                ]
                commands.append(clean_cmd)
                bcl = _run_proc(clean_cmd, cwd=work_dir, timeout=timeout, env=nocache_env, capture_hang=True)
                bad = _crash_or_timeout(bcl, commands)
                if bad is not None:
                    return bad
                if bcl.returncode != 0:
                    return RunResult(
                        outcome=Outcome.FALSE_REJECT,
                        detail=f"cache-inval (clean) build failed (rc={bcl.returncode})",
                        commands=commands,
                        stdout=bcl.stdout,
                        stderr=bcl.stderr,
                    )
                rc_mut = _run_proc([str(bin_clean_mut)], cwd=work_dir, timeout=RUNTIME_TIMEOUT)
                commands.append([str(bin_clean_mut)])

                if (
                    rw_mut.timed_out
                    or rc_mut.timed_out
                    or rw_mut.returncode != 0
                    or rc_mut.returncode != 0
                    or rw_mut.stdout != rc_mut.stdout
                ):
                    return RunResult(
                        outcome=Outcome.MISCOMPILE,
                        detail=(
                            f"diff cache invalidation mismatch ({mut_path.name}): "
                            f"warm=(rc={rw_mut.returncode}, out={rw_mut.stdout.strip()!r}, timeout={rw_mut.timed_out}) "
                            f"clean=(rc={rc_mut.returncode}, out={rc_mut.stdout.strip()!r}, timeout={rc_mut.timed_out})"
                        ),
                        commands=commands,
                        stdout=rw_mut.stdout,
                        stderr=rw_mut.stderr,
                    )
            finally:
                mut_path.write_text(orig_text, encoding="utf-8")

    return RunResult(outcome=Outcome.PASS, commands=commands, stdout=run_none.stdout)


def shrink_source(
    source: str,
    repro_fn: Callable[[str], bool],
    *,
    max_calls: int = 80,
) -> str:
    """Line-based delta debugging (ddmin) preserving repro_fn(candidate) == True."""
    lines = source.splitlines(keepends=True)
    if len(lines) <= 2 or max_calls <= 0:
        return source
    best = list(lines)
    calls = 0
    n = 2

    while len(best) > 1 and n <= len(best) and calls < max_calls:
        chunk_size = max(1, len(best) // n)
        reduced = False
        offset = 0
        while offset < len(best) and calls < max_calls:
            candidate_lines = best[:offset] + best[offset + chunk_size :]
            if not candidate_lines:
                offset += chunk_size
                continue
            calls += 1
            if repro_fn("".join(candidate_lines)):
                best = candidate_lines
                n = max(2, n - 1)
                reduced = True
                break
            offset += chunk_size
        if not reduced:
            if n == len(best):
                break
            n = min(len(best), n * 2)

    return "".join(best)


def shrink_failing_program(
    compiler: Path,
    prog: Program,
    initial: RunResult,
    *,
    timeout: float = 15.0,
    backend: str = "llvm",
    diff_backend: bool = False,
    diff_opt: bool = True,
    diff_cache: bool = False,
    diff_matrix: bool = False,
    diff_cache_inval: bool = False,
    max_calls: int = 80,
) -> str:
    target = initial.outcome
    target_detail_head = initial.detail.split(":", 1)[0]
    original = prog.render()

    def keeps_failure(candidate: str) -> bool:
        with tempfile.TemporaryDirectory(prefix="odin-fuzz-shrink-") as tmp:
            res = evaluate_source(
                compiler,
                candidate,
                expected=prog.expected,
                expected_substr=prog.expected_substr,
                extra_flags=prog.extra_flags,
                extra_files=prog.extra_files,
                work_dir=Path(tmp),
                timeout=timeout,
                backend=backend,
                diff_backend=diff_backend,
                diff_opt=diff_opt,
                diff_cache=diff_cache,
                diff_matrix=diff_matrix,
                diff_cache_inval=diff_cache_inval,
            )
            return res.outcome == target and res.detail.split(":", 1)[0] == target_detail_head

    return shrink_source(original, keeps_failure, max_calls=max_calls)


def save_repro(
    out_dir: Path,
    seed: int,
    prog: Program,
    result: RunResult,
    shrunk_source: str,
) -> Path:
    original = prog.render()
    digest = hashlib.sha256(original.encode("utf-8", errors="replace")).hexdigest()[:8]
    repro_dir = out_dir / f"{result.outcome.value}_seed{seed}_{digest}"
    repro_dir.mkdir(parents=True, exist_ok=True)
    (repro_dir / "original.odin").write_text(original, encoding="utf-8")
    (repro_dir / "repro.odin").write_text(shrunk_source, encoding="utf-8")
    if prog.extra_files:
        files_root = repro_dir / "files"
        for rel_path, content in prog.extra_files.items():
            dest = files_root / rel_path
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text(content, encoding="utf-8")
    meta = {
        "seed": seed,
        "outcome": result.outcome.value,
        "detail": result.detail,
        "expected": prog.expected.value,
        "expected_substr": prog.expected_substr,
        "features": feature_names(prog.features),
        "sabotage_kind": prog.sabotage_kind,
        "extra_flags": prog.extra_flags,
        "extra_files": sorted(prog.extra_files),
        "commands": result.commands,
        "stdout": result.stdout,
        "stderr": result.stderr,
    }
    (repro_dir / "meta.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    if result.hang_sample:
        (repro_dir / "sample.txt").write_text(result.hang_sample, encoding="utf-8")
    return repro_dir
