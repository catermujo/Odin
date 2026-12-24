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
    diff_opt: bool = True,
    diff_cache: bool = False,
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
        diff_opt=diff_opt,
        diff_cache=diff_cache,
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
    diff_opt: bool = True,
    diff_cache: bool = False,
) -> RunResult:
    flags = list(extra_flags or [])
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

    if diff_opt:
        bin_agg = work_dir / f"out_agg{exe_suffix}"
        build_agg_cmd = [
            str(compiler),
            "build",
            *target_args,
            "-o:aggressive",
            f"-out:{bin_agg}",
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
    diff_opt: bool = True,
    diff_cache: bool = False,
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
                diff_opt=diff_opt,
                diff_cache=diff_cache,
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
