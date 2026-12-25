from __future__ import annotations

import argparse
import os
import random
import sys
import tempfile
import time
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path

from .features import generate_program
from .model import NON_CORE_FEATURES, Feature, Program, parse_features
from .mutate import collect_corpus, generate_mutated_program
from .runner import Outcome, evaluate_program, save_repro, shrink_failing_program


@dataclass(frozen=True)
class Task:
    seed: int
    compiler: str
    mode: str
    features_raw: int
    mix: int
    sabotage_rate: float
    backend: str
    diff_backend: bool
    diff_opt: bool
    diff_cache: bool
    diff_matrix: bool
    diff_cache_inval: bool
    timeout: float
    out_dir: str
    shrink: bool
    corpus: tuple[str, ...]


@dataclass(frozen=True)
class TaskOutcome:
    seed: int
    outcome: Outcome
    repro_path: str = ""
    detail: str = ""


def _pick_features(rng: random.Random, base: Feature, mix: int) -> Feature:
    if mix <= 0:
        return base | Feature.CORE
    pool = [f for f in NON_CORE_FEATURES if f in base]
    if not pool:
        return Feature.CORE
    k = min(mix, len(pool))
    chosen = Feature.CORE
    for f in rng.sample(pool, k):
        chosen |= f
    return chosen


def _build_program(task: Task) -> Program:
    rng = random.Random(task.seed ^ 0x5A5A5A5A)
    base_features = Feature(task.features_raw)
    if task.mode == "mutate":
        return generate_mutated_program(task.seed, [Path(p) for p in task.corpus])
    if task.mode == "hybrid" and task.corpus and rng.random() < 0.30:
        return generate_mutated_program(task.seed, [Path(p) for p in task.corpus])
    features = _pick_features(rng, base_features, task.mix)
    non_core = [f for f in NON_CORE_FEATURES if f in features]
    sabotage = bool(non_core) and (rng.random() < task.sabotage_rate)
    return generate_program(task.seed, features, sabotage=sabotage)


def _run_task(task: Task) -> TaskOutcome:
    compiler = Path(task.compiler)
    prog = _build_program(task)
    with tempfile.TemporaryDirectory(prefix=f"odin-fuzz-{task.seed}-") as tmp:
        result = evaluate_program(
            compiler,
            prog,
            Path(tmp),
            timeout=task.timeout,
            backend=task.backend,
            diff_backend=task.diff_backend,
            diff_opt=task.diff_opt,
            diff_cache=task.diff_cache,
            diff_matrix=task.diff_matrix,
            diff_cache_inval=task.diff_cache_inval,
        )
    if result.outcome == Outcome.PASS:
        return TaskOutcome(seed=task.seed, outcome=Outcome.PASS)

    shrunk = (
        shrink_failing_program(
            compiler,
            prog,
            result,
            timeout=task.timeout,
            backend=task.backend,
            diff_backend=task.diff_backend,
            diff_opt=task.diff_opt,
            diff_cache=task.diff_cache,
            diff_matrix=task.diff_matrix,
            diff_cache_inval=task.diff_cache_inval,
        )
        if task.shrink
        else prog.render()
    )
    repro_dir = save_repro(Path(task.out_dir), task.seed, prog, result, shrunk)
    return TaskOutcome(
        seed=task.seed,
        outcome=result.outcome,
        repro_path=str(repro_dir),
        detail=result.detail,
    )


def _default_odin_root() -> Path:
    return Path(__file__).resolve().parents[2]


def build_parser() -> argparse.ArgumentParser:
    odin_root = _default_odin_root()
    exe_name = "odin.exe" if sys.platform == "win32" else "odin"
    parser = argparse.ArgumentParser(
        prog="python3 -m tests.fuzzer",
        description="Layered compiler fuzzer for Odin and fork features.",
    )
    parser.add_argument(
        "--compiler",
        type=Path,
        default=odin_root / exe_name,
        help="Path to odin compiler executable.",
    )
    parser.add_argument(
        "--mode",
        choices=("gen", "mutate", "hybrid"),
        default="hybrid",
        help="Generation mode (default: hybrid).",
    )
    parser.add_argument(
        "--features",
        default="all",
        help=(
            "Comma-separated features: core,lambda,with,no_copy,escape,guarded_by,"
            "downcast,optional_ok,soa,parapoly,when_tags,bit_field,or_return,"
            "union_switch,using_distinct,proc_group,defer_cf,where_simd,"
            "array_prog,matrix_ops,opt_bce_simd,exotic_abi,iter_alloca,all."
        ),
    )
    parser.add_argument(
        "--mix",
        type=int,
        default=0,
        help="If >0, randomly pick this many non-core features per seed.",
    )
    parser.add_argument(
        "--sabotage-rate",
        type=float,
        default=0.25,
        help="Probability of injecting a deliberate rule break (default: 0.25).",
    )
    parser.add_argument(
        "--backend",
        choices=("llvm", "cranelift"),
        default="llvm",
        help="Codegen backend to test (default: llvm).",
    )
    parser.add_argument(
        "--diff-backend",
        action="store_true",
        default=False,
        help="Compare -backend:llvm vs -backend:cranelift outputs.",
    )
    parser.add_argument(
        "--diff-opt",
        action=argparse.BooleanOptionalAction,
        default=True,
        help="Compare -o:none vs -o:aggressive outputs (default: true).",
    )
    parser.add_argument(
        "--diff-cache",
        action="store_true",
        default=False,
        help="Compare cold vs warm ODIN_OBJECT_CACHE=1 builds.",
    )
    parser.add_argument(
        "--diff-matrix",
        action="store_true",
        default=False,
        help="Compare -o:none against -no-threaded-checker, -use-separate-modules -debug, and -sanitize:address.",
    )
    parser.add_argument(
        "--diff-cache-inval",
        action="store_true",
        default=False,
        help="Mutate a file after warming ODIN_OBJECT_CACHE=1 and compare warm vs clean builds.",
    )
    parser.add_argument("--runs", type=int, default=100, help="Number of cases to run.")
    parser.add_argument("--seed", type=int, default=1, help="Starting integer seed.")
    parser.add_argument(
        "--jobs",
        type=int,
        default=min(4, os.cpu_count() or 1),
        help="Parallel worker processes.",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=15.0,
        help="Per-invocation compiler timeout in seconds.",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("/tmp/odin-fuzzer-repros"),
        help="Directory to write failing reproducers.",
    )
    parser.add_argument(
        "--no-shrink",
        action="store_true",
        default=False,
        help="Skip ddmin shrinking on failures.",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if not args.compiler.is_file():
        print(f"compiler not found: {args.compiler}", file=sys.stderr)
        return 2
    try:
        features = parse_features(args.features)
    except ValueError as exc:
        print(str(exc), file=sys.stderr)
        return 2

    odin_root = _default_odin_root()
    if not os.environ.get("ODIN_ROOT") and args.compiler.resolve().parent != odin_root:
        os.environ["ODIN_ROOT"] = str(odin_root)
    corpus = (
        tuple(str(p) for p in collect_corpus(odin_root))
        if args.mode in ("mutate", "hybrid")
        else ()
    )
    tasks = [
        Task(
            seed=args.seed + i,
            compiler=str(args.compiler.resolve()),
            mode=args.mode,
            features_raw=features.value,
            mix=args.mix,
            sabotage_rate=args.sabotage_rate,
            backend=args.backend,
            diff_backend=args.diff_backend,
            diff_opt=args.diff_opt,
            diff_cache=args.diff_cache,
            diff_matrix=args.diff_matrix,
            diff_cache_inval=args.diff_cache_inval,
            timeout=args.timeout,
            out_dir=str(args.out.resolve()),
            shrink=not args.no_shrink,
            corpus=corpus,
        )
        for i in range(args.runs)
    ]

    t0 = time.monotonic()
    counts: Counter[Outcome] = Counter()
    repros: list[TaskOutcome] = []

    if args.jobs <= 1 or len(tasks) <= 1:
        for task in tasks:
            res = _run_task(task)
            counts[res.outcome] += 1
            if res.outcome != Outcome.PASS:
                repros.append(res)
                print(
                    f"[{res.outcome.value}] seed={res.seed} -> {res.repro_path} ({res.detail})",
                    flush=True,
                )
    else:
        with ProcessPoolExecutor(max_workers=args.jobs) as pool:
            futs = [pool.submit(_run_task, task) for task in tasks]
            for fut in as_completed(futs):
                res = fut.result()
                counts[res.outcome] += 1
                if res.outcome != Outcome.PASS:
                    repros.append(res)
                    print(
                        f"[{res.outcome.value}] seed={res.seed} -> {res.repro_path} ({res.detail})",
                        flush=True,
                    )

    elapsed = time.monotonic() - t0
    summary = " ".join(f"{o.value}={counts[o]}" for o in Outcome if counts[o] > 0)
    print(f"done: runs={args.runs} elapsed={elapsed:.1f}s {summary}")
    return 1 if repros else 0
