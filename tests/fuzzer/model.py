from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass, field
from enum import Enum, Flag, auto


class Feature(Flag):
    CORE = auto()
    LAMBDA = auto()
    WITH = auto()
    NO_COPY = auto()
    ESCAPE = auto()
    GUARDED_BY = auto()
    DOWNCAST = auto()
    OPTIONAL_OK = auto()
    SOA = auto()
    PARAPOLY = auto()
    WHEN_TAGS = auto()
    BIT_FIELD = auto()
    OR_RETURN = auto()
    UNION_SWITCH = auto()
    USING_DISTINCT = auto()
    PROC_GROUP = auto()
    DEFER_CF = auto()
    WHERE_SIMD = auto()
    ARRAY_PROG = auto()
    MATRIX_OPS = auto()
    OPT_BCE_SIMD = auto()
    EXOTIC_ABI = auto()
    ITER_ALLOCA = auto()

    ALL = (
        CORE
        | LAMBDA
        | WITH
        | NO_COPY
        | ESCAPE
        | GUARDED_BY
        | DOWNCAST
        | OPTIONAL_OK
        | SOA
        | PARAPOLY
        | WHEN_TAGS
        | BIT_FIELD
        | OR_RETURN
        | UNION_SWITCH
        | USING_DISTINCT
        | PROC_GROUP
        | DEFER_CF
        | WHERE_SIMD
        | ARRAY_PROG
        | MATRIX_OPS
        | OPT_BCE_SIMD
        | EXOTIC_ABI
        | ITER_ALLOCA
    )


NON_CORE_FEATURES: tuple[Feature, ...] = (
    Feature.LAMBDA,
    Feature.WITH,
    Feature.NO_COPY,
    Feature.ESCAPE,
    Feature.GUARDED_BY,
    Feature.DOWNCAST,
    Feature.OPTIONAL_OK,
    Feature.SOA,
    Feature.PARAPOLY,
    Feature.WHEN_TAGS,
    Feature.BIT_FIELD,
    Feature.OR_RETURN,
    Feature.UNION_SWITCH,
    Feature.USING_DISTINCT,
    Feature.PROC_GROUP,
    Feature.DEFER_CF,
    Feature.WHERE_SIMD,
    Feature.ARRAY_PROG,
    Feature.MATRIX_OPS,
    Feature.OPT_BCE_SIMD,
    Feature.EXOTIC_ABI,
    Feature.ITER_ALLOCA,
)

_FEATURE_NAMES: dict[str, Feature] = {
    "core": Feature.CORE,
    "lambda": Feature.LAMBDA,
    "with": Feature.WITH,
    "no_copy": Feature.NO_COPY,
    "escape": Feature.ESCAPE,
    "guarded_by": Feature.GUARDED_BY,
    "downcast": Feature.DOWNCAST,
    "optional_ok": Feature.OPTIONAL_OK,
    "soa": Feature.SOA,
    "parapoly": Feature.PARAPOLY,
    "when_tags": Feature.WHEN_TAGS,
    "bit_field": Feature.BIT_FIELD,
    "or_return": Feature.OR_RETURN,
    "union_switch": Feature.UNION_SWITCH,
    "using_distinct": Feature.USING_DISTINCT,
    "proc_group": Feature.PROC_GROUP,
    "defer_cf": Feature.DEFER_CF,
    "where_simd": Feature.WHERE_SIMD,
    "array_prog": Feature.ARRAY_PROG,
    "matrix_ops": Feature.MATRIX_OPS,
    "opt_bce_simd": Feature.OPT_BCE_SIMD,
    "exotic_abi": Feature.EXOTIC_ABI,
    "iter_alloca": Feature.ITER_ALLOCA,
    "all": Feature.ALL,
}


def parse_features(spec: str) -> Feature:
    raw = spec.strip().lower()
    if not raw or raw == "all":
        return Feature.ALL
    result = Feature.CORE
    for part in raw.split(","):
        name = part.strip()
        if not name:
            continue
        if name not in _FEATURE_NAMES:
            valid = ", ".join(sorted(_FEATURE_NAMES))
            raise ValueError(f"unknown feature {name!r}; expected one of: {valid}")
        result |= _FEATURE_NAMES[name]
    return result


def feature_names(features: Feature) -> list[str]:
    names: list[str] = []
    for f in (Feature.CORE, *NON_CORE_FEATURES):
        if f in features:
            names.append(f.name.lower())
    return names


class Prop(Flag):
    NONE = 0
    MUTABLE = auto()
    NO_COPY = auto()
    TEMP_ALLOC = auto()
    DEFERRED_PROC = auto()
    GUARDED = auto()
    CONTAINER = auto()


class Expected(Enum):
    VALID = "valid"
    ERROR = "error"
    WARNING = "warning"
    RUNTIME_TRAP = "runtime_trap"
    ANY = "any"


@dataclass(frozen=True)
class Sym:
    name: str
    odin_type: str
    props: Prop = Prop.NONE
    guard: str = ""
    is_global: bool = False


class Scope:
    def __init__(
        self,
        parent: Scope | None = None,
        *,
        in_lambda: bool = False,
        in_loop: bool = False,
        in_with: bool = False,
        in_locked_region: bool = False,
        held_locks: dict[str, str] | None = None,
        active_locks: dict[str, str] | None = None,
    ) -> None:
        self.parent = parent
        self.syms: list[Sym] = []
        self.depth = 0 if parent is None else parent.depth + 1
        self.in_lambda = in_lambda or (parent.in_lambda if parent is not None else False)
        self.lambda_boundary = in_lambda
        self.in_loop = in_loop or (parent.in_loop if parent is not None else False)
        self.in_with = in_with or (parent.in_with if parent is not None else False)
        self.in_locked_region = in_locked_region or (
            parent.in_locked_region if parent is not None else False
        )
        if held_locks is not None:
            self.held_locks = dict(held_locks)
        elif parent is not None:
            self.held_locks = dict(parent.held_locks)
        else:
            self.held_locks = {}
        if active_locks is not None:
            self.active_locks = dict(active_locks)
        elif parent is not None:
            self.active_locks = dict(parent.active_locks)
        else:
            self.active_locks = {}

    def add(self, sym: Sym) -> Sym:
        self.syms.append(sym)
        return sym

    def child(
        self,
        *,
        in_lambda: bool = False,
        in_loop: bool = False,
        in_with: bool = False,
        in_locked_region: bool = False,
        add_lock: tuple[str, str] | None = None,
    ) -> Scope:
        # guarded_by checking is intraprocedural, so lambdas do not inherit
        # statically held locks; immediately-invoked lambdas still run on the
        # caller's thread, so dynamic active_locks stay intact to avoid deadlock.
        locks = {} if in_lambda else dict(self.held_locks)
        active = dict(self.active_locks)
        if add_lock is not None:
            locks[add_lock[0]] = add_lock[1]
            active[add_lock[0]] = add_lock[1]
        return Scope(
            parent=self,
            in_lambda=in_lambda,
            in_loop=in_loop,
            in_with=in_with,
            in_locked_region=in_locked_region,
            held_locks=locks,
            active_locks=active,
        )

    def is_lock_held(self, lock_expr: str) -> str | None:
        return self.held_locks.get(lock_expr)

    def is_lock_active(self, lock_expr: str) -> str | None:
        return self.active_locks.get(lock_expr)

    def _collect_visible(self, out: list[Sym], seen: set[str], globals_only: bool) -> None:
        for sym in reversed(self.syms):
            if sym.name in seen:
                continue
            if globals_only and not sym.is_global:
                continue
            seen.add(sym.name)
            out.append(sym)
        if self.parent is not None:
            next_globals_only = globals_only or self.lambda_boundary
            self.parent._collect_visible(out, seen, next_globals_only)

    def visible_syms(self, pred: Callable[[Sym], bool] | None = None) -> list[Sym]:
        collected: list[Sym] = []
        self._collect_visible(collected, set(), globals_only=False)
        if pred is None:
            return collected
        return [s for s in collected if pred(s)]

    def can_read(self, sym: Sym) -> bool:
        if Prop.GUARDED in sym.props:
            return self.is_lock_held(sym.guard) in ("exclusive", "shared")
        return True

    def can_write(self, sym: Sym) -> bool:
        if Prop.MUTABLE not in sym.props:
            return False
        if Prop.GUARDED in sym.props:
            return self.is_lock_held(sym.guard) == "exclusive"
        return True


@dataclass
class Program:
    imports: set[str] = field(default_factory=lambda: {"core:fmt"})
    directives: list[str] = field(default_factory=list)
    decls: list[str] = field(default_factory=list)
    procs: list[str] = field(default_factory=list)
    main_body: list[str] = field(default_factory=list)
    expected: Expected = Expected.VALID
    expected_substr: str = ""
    extra_flags: list[str] = field(default_factory=list)
    extra_files: dict[str, str] = field(default_factory=dict)
    features: Feature = Feature.CORE
    sabotage_kind: str = ""
    raw_source: str | None = None

    def render(self) -> str:
        if self.raw_source is not None:
            return self.raw_source
        lines: list[str] = [*self.directives, "package main", ""]
        for imp in sorted(self.imports):
            lines.append(f'import "{imp}"')
        lines.append("")
        lines.extend(
            [
                "_fuzz_hash: u64 = 0xcbf29ce484222325",
                "",
                "_mix :: proc(v: int) #no_downcast_assert {",
                "\t_fuzz_hash = (_fuzz_hash ~ u64(v)) * 0x100000001b3",
                "}",
                "",
            ]
        )
        for decl in self.decls:
            lines.append(decl)
            lines.append("")
        for proc in self.procs:
            lines.append(proc)
            lines.append("")
        lines.append("main :: proc() {")
        for stmt in self.main_body:
            lines.append(stmt)
        lines.append("\tfmt.println(_fuzz_hash)")
        lines.append("}")
        lines.append("")
        return "\n".join(lines)
