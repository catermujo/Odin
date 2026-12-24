from __future__ import annotations

import random
import re
from pathlib import Path

from .model import Expected, Feature, Program

MAX_CORPUS_FILE_BYTES = 16 * 1024

_INT_LITERAL_RE = re.compile(r"\b\d+\b")
_REPLACEMENT_INTS = ("0", "1", "-1", "2", "63", "255", "1024", "0x7fffffff", "(1 << 30)")
_OP_FLIPS = (
    (" + ", " - "),
    (" - ", " * "),
    (" * ", " + "),
    (" == ", " != "),
    (" != ", " == "),
    (" < ", " <= "),
    (" > ", " >= "),
)
_INJECT_SNIPPETS = (
    "\t_ = 0",
    "\tif true { _ = 1 }",
    "\tdefer { _ = 2 }",
    "\t_ = (lambda []() -> int { return 1 })()",
)


def collect_corpus(odin_root: Path) -> list[Path]:
    tests_dir = odin_root / "tests"
    candidates: list[Path] = []
    for sub in ("issues", "internal", "core"):
        base = tests_dir / sub
        if not base.is_dir():
            continue
        if sub == "core":
            for path in sorted(base.rglob("*.odin")):
                if _usable_seed(path):
                    candidates.append(path)
        else:
            for path in sorted(base.glob("*.odin")):
                if _usable_seed(path):
                    candidates.append(path)
            if sub == "issues":
                for path in sorted(base.glob("*/*.odin")):
                    if _usable_seed(path):
                        candidates.append(path)
    return candidates


def _usable_seed(path: Path) -> bool:
    try:
        size = path.stat().st_size
    except OSError:
        return False
    return 0 < size <= MAX_CORPUS_FILE_BYTES


def mutate_source(src: str, rng: random.Random, donor: str | None = None) -> str:
    lines = src.splitlines()
    if not lines:
        return "package main\n\nmain :: proc() {}\n"
    donor_lines = donor.splitlines() if donor else []
    n_ops = rng.randint(1, 4)

    for _ in range(n_ops):
        if not lines:
            break
        op = rng.choice(
            (
                "delete_line",
                "dup_line",
                "swap_lines",
                "splice_donor",
                "mutate_int",
                "flip_op",
                "inject_stmt",
                "keyword_splice",
                "duplicate_decl",
                "inject_when_cycle",
                "inject_where",
                "inject_fork_attr",
            )
        )
        if op == "delete_line" and len(lines) > 3:
            idx = _pick_non_header_index(lines, rng)
            if idx is not None:
                del lines[idx]
        elif op == "dup_line":
            idx = _pick_non_header_index(lines, rng)
            if idx is not None:
                lines.insert(idx + 1, lines[idx])
        elif op == "swap_lines" and len(lines) > 4:
            idx = _pick_non_header_index(lines, rng)
            if idx is not None and idx + 1 < len(lines):
                lines[idx], lines[idx + 1] = lines[idx + 1], lines[idx]
        elif op == "splice_donor" and donor_lines:
            d_idx = _pick_non_header_index(donor_lines, rng)
            t_idx = _pick_non_header_index(lines, rng)
            if d_idx is not None and t_idx is not None:
                lines.insert(t_idx, donor_lines[d_idx])
        elif op == "mutate_int":
            int_indices = [
                i
                for i, line in enumerate(lines)
                if not line.lstrip().startswith(("package ", "import ", "//"))
                and _INT_LITERAL_RE.search(line)
            ]
            if int_indices:
                idx = rng.choice(int_indices)
                replacement = rng.choice(_REPLACEMENT_INTS)
                lines[idx] = _INT_LITERAL_RE.sub(replacement, lines[idx], count=1)
        elif op == "flip_op":
            old, new = rng.choice(_OP_FLIPS)
            hits = [i for i, line in enumerate(lines) if old in line]
            if hits:
                idx = rng.choice(hits)
                lines[idx] = lines[idx].replace(old, new, 1)
        elif op == "inject_stmt":
            proc_lines = [i for i, line in enumerate(lines) if "{" in line and ":: proc" in line]
            if proc_lines:
                idx = rng.choice(proc_lines)
                lines.insert(idx + 1, rng.choice(_INJECT_SNIPPETS))
        elif op == "keyword_splice":
            choice = rng.choice(("no_copy", "with", "deferred"))
            if choice == "no_copy":
                hits = [i for i, line in enumerate(lines) if ":: struct {" in line]
                if hits:
                    idx = rng.choice(hits)
                    lines[idx] = lines[idx].replace(":: struct {", ":: struct #no_copy {", 1)
            elif choice == "with":
                hits = [i for i, line in enumerate(lines) if line.lstrip().startswith("defer ")]
                if hits:
                    idx = rng.choice(hits)
                    lines[idx] = lines[idx].replace("defer ", "with ", 1)
            else:
                hits = [i for i, line in enumerate(lines) if ":: proc(" in line]
                if hits:
                    idx = rng.choice(hits)
                    lines.insert(idx, "@(deferred_none)")
        elif op == "duplicate_decl":
            hits = [
                i
                for i, line in enumerate(lines)
                if " :: " in line and not line.lstrip().startswith("//")
            ]
            if hits:
                idx = rng.choice(hits)
                lines.insert(idx + 1, lines[idx])
        elif op == "inject_when_cycle":
            insert_at = 0
            for i, line in enumerate(lines):
                stripped = line.lstrip()
                if stripped.startswith(("package ", "import ", "#+", "//")) or not stripped:
                    insert_at = i + 1
                else:
                    break
            snippet = rng.choice(
                (
                    [
                        "when _FUZZ_CYC_B == 1 { _FUZZ_CYC_A :: 1 }",
                        "when _FUZZ_CYC_A == 1 { _FUZZ_CYC_B :: 1 }",
                    ],
                    [
                        "when size_of(int) == 8 { _FUZZ_NEST :: 1 }",
                        "when _FUZZ_NEST == 1 { when true { _FUZZ_NEST :: 1 } }",
                    ],
                )
            )
            for offset, sline in enumerate(snippet):
                lines.insert(insert_at + offset, sline)
        elif op == "inject_where":
            hits = [
                i
                for i, line in enumerate(lines)
                if ":: proc(" in line and "{" in line and " where " not in line
            ]
            if hits:
                idx = rng.choice(hits)
                clause = rng.choice((" where size_of(int) > 0", " where false"))
                lines[idx] = lines[idx].replace("{", f"{clause} {{", 1)
        elif op == "inject_fork_attr":
            choice = rng.choice(("no_nil", "shared_nil", "soa", "optional_ok", "no_downcast_assert"))
            if choice in ("no_nil", "shared_nil"):
                hits = [i for i, line in enumerate(lines) if ":: union {" in line]
                if hits:
                    idx = rng.choice(hits)
                    lines[idx] = lines[idx].replace(":: union {", f":: union #{choice} {{", 1)
            elif choice == "soa":
                hits = [i for i, line in enumerate(lines) if ":: struct {" in line]
                if hits:
                    idx = rng.choice(hits)
                    lines[idx] = lines[idx].replace(":: struct {", ":: struct #soa {", 1)
            else:
                hits = [i for i, line in enumerate(lines) if ":: proc(" in line and "{" in line]
                if hits:
                    idx = rng.choice(hits)
                    lines[idx] = lines[idx].replace("{", f"#{choice} {{", 1)

    return "\n".join(lines) + "\n"


def _pick_non_header_index(lines: list[str], rng: random.Random) -> int | None:
    candidates = [
        i
        for i, line in enumerate(lines)
        if not line.lstrip().startswith(("package ", "import ", "#+"))
    ]
    if not candidates:
        return None
    return rng.choice(candidates)


def _sibling_extra_files(seed_path: Path) -> dict[str, str]:
    parent = seed_path.parent
    if parent.parent.name != "issues":
        return {}
    siblings = sorted(p for p in parent.glob("*.odin") if p != seed_path)
    if not siblings or len(siblings) + 1 > 6:
        return {}
    extras: dict[str, str] = {}
    for sib in siblings:
        if not _usable_seed(sib):
            return {}
        rel_name = "main_sibling.odin" if sib.name == "main.odin" else sib.name
        extras[rel_name] = sib.read_text(encoding="utf-8", errors="replace")
    return extras


def generate_mutated_program(
    seed: int,
    corpus: list[Path],
) -> Program:
    rng = random.Random(seed)
    if not corpus:
        return Program(
            raw_source="package main\n\nmain :: proc() {}\n",
            expected=Expected.ANY,
            features=Feature.CORE,
            sabotage_kind="mutate:empty",
        )
    seed_path = rng.choice(corpus)
    donor_path = rng.choice(corpus) if len(corpus) > 1 else None
    src = seed_path.read_text(encoding="utf-8", errors="replace")
    donor = donor_path.read_text(encoding="utf-8", errors="replace") if donor_path else None
    mutated = mutate_source(src, rng, donor)
    extras = _sibling_extra_files(seed_path)
    return Program(
        raw_source=mutated,
        expected=Expected.ANY,
        extra_files=extras,
        features=Feature.CORE,
        sabotage_kind=f"mutate:{seed_path.name}",
    )
