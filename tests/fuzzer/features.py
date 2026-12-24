from __future__ import annotations

import random

from .model import (
    NON_CORE_FEATURES,
    Expected,
    Feature,
    Program,
    Prop,
    Scope,
    Sym,
)

INT_POOL: tuple[str, ...] = ("0", "1", "2", "3", "5", "7", "11", "13", "17", "23", "42")


class GenCtx:
    def __init__(self, seed: int, enabled: Feature, max_depth: int = 3) -> None:
        self.rng = random.Random(seed)
        self.enabled = enabled | Feature.CORE
        self.program = Program(features=self.enabled)
        self.counter = 0
        self.max_depth = max_depth
        self.sabotage_target: Feature | None = None
        self.sabotage_done = False

    def fresh(self, prefix: str) -> str:
        self.counter += 1
        return f"{prefix}_{self.counter}"


def _setup_features(ctx: GenCtx, root_scope: Scope) -> list[str]:
    prologue: list[str] = []

    if Feature.WITH in ctx.enabled:
        ctx.program.decls.append(
            "\n".join(
                [
                    "_W_Log :: struct { acc: int, depth: int }",
                    "_wlog: _W_Log",
                    "",
                    "@(deferred_in=_w_end)",
                    "_w_begin :: proc(l: ^_W_Log, id: int) {",
                    "\tl.depth += 1",
                    "\tl.acc = l.acc * 31 + id * l.depth",
                    "}",
                    "",
                    "_w_end :: proc(l: ^_W_Log, id: int) {",
                    "\tl.acc = l.acc * 31 - id * l.depth",
                    "\tl.depth -= 1",
                    "}",
                    "",
                    "@(deferred_in_out=_w_end_val)",
                    "_w_begin_val :: proc(l: ^_W_Log, id: int) -> int {",
                    "\tl.depth += 1",
                    "\tl.acc += id",
                    "\treturn id * 7",
                    "}",
                    "",
                    "_w_end_val :: proc(l: ^_W_Log, id: int, val: int) {",
                    "\tl.acc -= val",
                    "\tl.depth -= 1",
                    "}",
                ]
            )
        )
        root_scope.add(Sym("_wlog", "_W_Log", Prop.NONE, is_global=True))

    if Feature.NO_COPY in ctx.enabled:
        decls = [
            "NC_Res :: struct #no_copy { id: int, tag: int }",
            "",
            "_nc_make :: proc(id: int) -> NC_Res {",
            "\treturn NC_Res{id = id, tag = id * 3 + 1}",
            "}",
            "",
            "_nc_bump :: proc(r: ^NC_Res, delta: int) -> int {",
            "\tr.tag += delta",
            "\treturn r.tag",
            "}",
            "",
            "_nc_consume :: proc(r: NC_Res) -> int {",
            "\treturn r.tag",
            "}",
        ]
        if Feature.WITH in ctx.enabled:
            decls.extend(
                [
                    "",
                    "_nc_close_ptr :: proc(r: ^NC_Res) {",
                    "\tr.tag = 0",
                    "}",
                    "",
                    "@(deferred_out_by_ptr=_nc_close_ptr)",
                    "_nc_open_ptr :: proc(id: int) -> NC_Res {",
                    "\treturn NC_Res{id = id, tag = id * 5 + 2}",
                    "}",
                ]
            )
        ctx.program.decls.append("\n".join(decls))

    if Feature.LAMBDA in ctx.enabled:
        ctx.program.decls.append("Fn_Box :: struct { f: lambda(int) -> int }")

    if Feature.ESCAPE in ctx.enabled:
        # _esc_bad_holder intentionally triggers a stack-escape warning, so only
        # emit it when injecting the stack_holder sabotage.
        pass

    if Feature.GUARDED_BY in ctx.enabled:
        ctx.program.imports.add("core:sync")
        ctx.program.decls.append(
            "\n".join(
                [
                    "_g_mu: sync.Mutex",
                    "@(guarded_by=_g_mu)",
                    "_g_val: int",
                    "",
                    "_Shared_State :: struct {",
                    "\tmu:    sync.Mutex,",
                    "\tcount: int #guarded_by(mu),",
                    "}",
                    "",
                    "_RW_State :: struct {",
                    "\tmu:    sync.RW_Mutex,",
                    "\tcount: int #guarded_by(mu),",
                    "}",
                    "",
                    "_st: _Shared_State",
                    "_rw: _RW_State",
                ]
            )
        )
        root_scope.add(Sym("_g_val", "int", Prop.MUTABLE | Prop.GUARDED, guard="_g_mu", is_global=True))
        root_scope.add(Sym("_st.count", "int", Prop.MUTABLE | Prop.GUARDED, guard="_st.mu", is_global=True))
        root_scope.add(Sym("_rw.count", "int", Prop.MUTABLE | Prop.GUARDED, guard="_rw.mu", is_global=True))

    # Seed one simple global and one Pair struct for core.
    ctx.program.decls.append("Pair :: struct { a: int, b: int }")
    ctx.program.decls.append("_g_acc: int = 3")
    root_scope.add(Sym("_g_acc", "int", Prop.MUTABLE, is_global=True))
    return prologue


def gen_int_expr(ctx: GenCtx, scope: Scope, depth: int = 0) -> str:
    readable_ints = scope.visible_syms(lambda s: s.odin_type == "int" and scope.can_read(s))
    readable_nc = scope.visible_syms(lambda s: s.odin_type == "NC_Res")
    if depth >= 2:
        if readable_ints and ctx.rng.random() < 0.65:
            return ctx.rng.choice(readable_ints).name
        if readable_nc and ctx.rng.random() < 0.3:
            return f"{ctx.rng.choice(readable_nc).name}.tag"
        return ctx.rng.choice(INT_POOL)

    choices: list[str] = ["lit", "lit"]
    if readable_ints:
        choices.extend(("sym", "sym", "sym"))
    if readable_nc:
        choices.append("nc_tag")
    choices.extend(("binop", "binop"))
    if Feature.LAMBDA in ctx.enabled and depth == 0 and ctx.rng.random() < 0.25:
        choices.append("inline_lambda")

    kind = ctx.rng.choice(choices)
    if kind == "lit":
        return ctx.rng.choice(INT_POOL)
    if kind == "sym":
        return ctx.rng.choice(readable_ints).name
    if kind == "nc_tag":
        return f"{ctx.rng.choice(readable_nc).name}.tag"
    if kind == "inline_lambda":
        p = ctx.fresh("lp")
        val = gen_int_expr(ctx, scope, depth + 1)
        return f"(lambda []({p}: int) -> int {{ return {p} + 1 }})({val})"
    op = ctx.rng.choice(("+", "-", "*", "|", "^"))
    left = gen_int_expr(ctx, scope, depth + 1)
    right = gen_int_expr(ctx, scope, depth + 1)
    if op == "^":
        op = "~"
    return f"(({left}) {op} ({right}))"


def gen_bool_expr(ctx: GenCtx, scope: Scope, depth: int = 0) -> str:
    if depth >= 2:
        return ctx.rng.choice(("true", "false"))
    kind = ctx.rng.choice(("cmp", "cmp", "lit", "not"))
    if kind == "lit":
        return ctx.rng.choice(("true", "false"))
    if kind == "not":
        return f"!({gen_bool_expr(ctx, scope, depth + 1)})"
    op = ctx.rng.choice(("==", "!=", "<", "<=", ">", ">="))
    return f"({gen_int_expr(ctx, scope, depth + 1)} {op} {gen_int_expr(ctx, scope, depth + 1)})"


def _indent(lines: list[str], tabs: int = 1) -> list[str]:
    prefix = "\t" * tabs
    return [f"{prefix}{line}" if line else line for line in lines]


def _gen_core_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    writable = scope.visible_syms(lambda s: s.odin_type == "int" and scope.can_write(s))
    choices = ["local", "mix"]
    if writable:
        choices.extend(("assign", "assign"))
    if scope.depth < ctx.max_depth:
        choices.extend(("if", "for"))
    choices.append("struct")
    kind = ctx.rng.choice(choices)

    if kind == "local":
        name = ctx.fresh("v")
        expr = gen_int_expr(ctx, scope)
        scope.add(Sym(name, "int", Prop.MUTABLE))
        return [f"{pad}{name} := {expr}", f"{pad}_ = {name}"]
    if kind == "assign":
        target = ctx.rng.choice(writable)
        op = ctx.rng.choice(("=", "+=", "-="))
        return [f"{pad}{target.name} {op} {gen_int_expr(ctx, scope)}"]
    if kind == "mix":
        return [f"{pad}_mix({gen_int_expr(ctx, scope)})"]
    if kind == "struct":
        name = ctx.fresh("pr")
        a = gen_int_expr(ctx, scope)
        b = gen_int_expr(ctx, scope)
        return [f"{pad}{name} := Pair{{a = {a}, b = {b}}}", f"{pad}_mix({name}.a + {name}.b)"]
    if kind == "if":
        cond = gen_bool_expr(ctx, scope)
        then_body = gen_block(ctx, scope.child(), ctx.rng.randint(1, 2), indent + 1)
        lines = [f"{pad}if {cond} {{", *then_body]
        if ctx.rng.random() < 0.5:
            else_body = gen_block(ctx, scope.child(), ctx.rng.randint(1, 2), indent + 1)
            lines.extend([f"{pad}}} else {{", *else_body])
        lines.append(f"{pad}}}")
        return lines
    # bounded for loop
    idx = ctx.fresh("i")
    n = ctx.rng.randint(1, 4)
    loop_scope = scope.child(in_loop=True)
    loop_scope.add(Sym(idx, "int", Prop.NONE))
    body = gen_block(ctx, loop_scope, ctx.rng.randint(1, 2), indent + 1)
    return [f"{pad}for {idx} in 0..<{n} {{", *body, f"{pad}}}"]


def _gen_lambda_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variant = ctx.rng.choice(("immediate", "immediate", "struct_box", "clone_escape"))

    if variant == "struct_box":
        box = ctx.fresh("fbox")
        base_expr = gen_int_expr(ctx, scope)
        base = ctx.fresh("base")
        p = ctx.fresh("x")
        arg = gen_int_expr(ctx, scope)
        return [
            f"{pad}{base} := {base_expr}",
            f"{pad}{box} := Fn_Box{{f = lambda [{base}]({p}: int) -> int {{ return {base} + {p} }}}}",
            f"{pad}_mix({box}.f({arg}))",
        ]

    if variant == "clone_escape":
        seed_expr = gen_int_expr(ctx, scope)
        acc = ctx.fresh("cacc")
        fn = ctx.fresh("cfn")
        cloned = ctx.fresh("ccl")
        return [
            f"{pad}{acc} := {seed_expr}",
            f"{pad}{fn} := lambda [{acc}]() -> int {{ {acc} += 1; return {acc} }}",
            f"{pad}{cloned} := closure_clone({fn}, context.allocator)",
            f"{pad}defer closure_free({cloned}, context.allocator)",
            f"{pad}_mix({cloned}())",
            f"{pad}_mix({cloned}())",
        ]

    # Immediate invocation: safe for both value and &ref captures (including #no_copy by ref).
    local_ints = scope.visible_syms(lambda s: s.odin_type == "int" and not s.is_global and Prop.GUARDED not in s.props)
    local_nc = scope.visible_syms(lambda s: s.odin_type == "NC_Res" and not s.is_global)
    captures: list[str] = []
    lam_scope = scope.child(in_lambda=True)

    ctx.rng.shuffle(local_ints)
    for sym in local_ints[: ctx.rng.randint(0, 2)]:
        if Prop.MUTABLE in sym.props and ctx.rng.random() < 0.55:
            captures.append(f"&{sym.name}")
            lam_scope.add(sym)
        else:
            captures.append(sym.name)
            lam_scope.add(Sym(sym.name, sym.odin_type, Prop.MUTABLE))

    if local_nc and ctx.rng.random() < 0.6:
        nc = ctx.rng.choice(local_nc)
        captures.append(f"&{nc.name}")
        lam_scope.add(nc)

    p = ctx.fresh("p")
    lam_scope.add(Sym(p, "int", Prop.NONE))
    body: list[str] = []
    if lam_scope.depth < ctx.max_depth:
        body = gen_block(ctx, lam_scope, 1, indent + 1)
    ret_expr = gen_int_expr(ctx, lam_scope)
    fn = ctx.fresh("lam")
    cap_str = ", ".join(captures)
    arg = gen_int_expr(ctx, scope)
    return [
        f"{pad}{fn} := lambda [{cap_str}]({p}: int) -> int {{",
        *body,
        f"{pad}\treturn {ret_expr}",
        f"{pad}}}",
        f"{pad}_mix({fn}({arg}))",
    ]


def _gen_with_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    k = ctx.rng.randint(1, 9)
    variant = ctx.rng.choice(("block", "val", "inline", "label_break"))

    if variant == "inline":
        wv = ctx.fresh("wv")
        scope.add(Sym(wv, "int", Prop.NONE))
        return [f"{pad}with {wv} := _w_begin_val(&_wlog, {k})", f"{pad}_mix({wv})"]

    if variant == "val":
        wv = ctx.fresh("wv")
        inner = scope.child(in_with=True)
        inner.add(Sym(wv, "int", Prop.NONE))
        body = gen_block(ctx, inner, ctx.rng.randint(1, 2), indent + 1)
        return [f"{pad}with {wv} := _w_begin_val(&_wlog, {k}) {{", f"{pad}\t_ = {wv}", *body, f"{pad}}}"]

    if variant == "label_break":
        lbl = ctx.fresh("wlbl")
        inner = scope.child(in_with=True)
        body = gen_block(ctx, inner, 1, indent + 1)
        cond = gen_bool_expr(ctx, inner)
        return [
            f"{pad}{lbl}: with _w_begin(&_wlog, {k}) {{",
            f"{pad}\tdefer _mix({k})",
            *body,
            f"{pad}\tif {cond} {{ break {lbl} }}",
            f"{pad}\t_mix({k + 1})",
            f"{pad}}}",
        ]

    # plain block with
    inner = scope.child(in_with=True)
    body = gen_block(ctx, inner, ctx.rng.randint(1, 2), indent + 1)
    return [f"{pad}with _w_begin(&_wlog, {k}) {{", *body, f"{pad}}}"]


def _gen_no_copy_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    existing = scope.visible_syms(lambda s: s.odin_type == "NC_Res")
    if existing and ctx.rng.random() < 0.45:
        nc = ctx.rng.choice(existing)
        delta = gen_int_expr(ctx, scope)
        return [f"{pad}_mix(_nc_bump(&{nc.name}, {delta}))"]

    nc_name = ctx.fresh("nc")
    init_expr = gen_int_expr(ctx, scope)
    if Feature.WITH in ctx.enabled and scope.depth < ctx.max_depth and ctx.rng.random() < 0.55:
        inner = scope.child(in_with=True)
        inner.add(Sym(nc_name, "NC_Res", Prop.MUTABLE | Prop.NO_COPY))
        body = gen_block(ctx, inner, ctx.rng.randint(1, 2), indent + 1)
        return [
            f"{pad}with {nc_name} := _nc_open_ptr({init_expr}) {{",
            f"{pad}\t_mix({nc_name}.tag)",
            *body,
            f"{pad}}}",
        ]

    scope.add(Sym(nc_name, "NC_Res", Prop.MUTABLE | Prop.NO_COPY))
    return [
        f"{pad}{nc_name} := _nc_make({init_expr})",
        f"{pad}_mix(_nc_bump(&{nc_name}, 1))",
    ]


def _gen_escape_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variant = ctx.rng.choice(("dyn_refresh", "map_safe", "temp_safe"))

    if variant == "dyn_refresh":
        arr = ctx.fresh("arr")
        p = ctx.fresh("ap")
        v1 = gen_int_expr(ctx, scope)
        v2 = gen_int_expr(ctx, scope)
        return [
            f"{pad}{arr} := make([dynamic]int)",
            f"{pad}defer delete({arr})",
            f"{pad}append(&{arr}, {v1})",
            f"{pad}{p} := &{arr}[0]",
            f"{pad}_mix({p}^)",
            f"{pad}append(&{arr}, {v2})",
            f"{pad}{p} = &{arr}[0]",
            f"{pad}_mix({p}^)",
        ]

    if variant == "map_safe":
        m = ctx.fresh("mp")
        v1 = gen_int_expr(ctx, scope)
        return [
            f"{pad}{m} := make(map[int]int)",
            f"{pad}defer delete({m})",
            f"{pad}{m}[1] = {v1}",
            f"{pad}_mix({m}[1])",
        ]

    # temp_safe
    s = ctx.fresh("ts")
    v1 = gen_int_expr(ctx, scope)
    return [
        f"{pad}{s} := make([]int, 4, context.temp_allocator)",
        f"{pad}{s}[0] = {v1}",
        f"{pad}_mix({s}[0])",
    ]


def _gen_guarded_by_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    # Never re-lock a mutex already held in this scope (no deadlocks).
    targets = [
        ("_g_mu", "mutex", "exclusive"),
        ("_st.mu", "mutex", "exclusive"),
        ("_rw.mu", "rw", "exclusive"),
        ("_rw.mu", "rw", "shared"),
    ]
    free = [t for t in targets if scope.is_lock_held(t[0]) is None]
    if not free:
        return _gen_core_stmt(ctx, scope, indent)

    lock_expr, kind, mode = ctx.rng.choice(free)
    inner = scope.child(in_locked_region=True, add_lock=(lock_expr, mode))
    body = gen_block(ctx, inner, ctx.rng.randint(1, 2), indent + 1)

    if kind == "mutex":
        guard_call = f"sync.mutex_guard(&{lock_expr})"
    elif mode == "exclusive":
        guard_call = f"sync.rw_mutex_guard(&{lock_expr})"
    else:
        guard_call = f"sync.rw_mutex_shared_guard(&{lock_expr})"

    if Feature.WITH in ctx.enabled:
        opener = f"{pad}with {guard_call} {{"
    elif ctx.rng.random() < 0.65:
        opener = f"{pad}if {guard_call} {{"
    else:
        if kind == "mutex":
            lock_fn, unlock_fn = "sync.mutex_lock", "sync.mutex_unlock"
        elif mode == "exclusive":
            lock_fn, unlock_fn = "sync.rw_mutex_lock", "sync.rw_mutex_unlock"
        else:
            lock_fn, unlock_fn = "sync.rw_mutex_shared_lock", "sync.rw_mutex_shared_unlock"
        return [
            f"{pad}{{",
            f"{pad}\t{lock_fn}(&{lock_expr})",
            f"{pad}\tdefer {unlock_fn}(&{lock_expr})",
            *body,
            f"{pad}}}",
        ]
    return [opener, *body, f"{pad}}}"]


def _maybe_inject_sabotage(ctx: GenCtx, scope: Scope, indent: int) -> list[str] | None:
    if ctx.sabotage_done or ctx.sabotage_target is None:
        return None
    pad = "\t" * indent
    target = ctx.sabotage_target

    if target == Feature.WITH:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "requires a 'with' statement"
        ctx.program.extra_flags.append("-vet-require-with")
        ctx.program.sabotage_kind = "with:missing_with"
        return [f"{pad}_w_begin(&_wlog, 1)"]

    if target == Feature.NO_COPY:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "Invalid use of #no_copy"
        nc = ctx.fresh("nc_s")
        choice = ctx.rng.choice(("copy_init", "copy_assign", "pass_by_value"))
        ctx.program.sabotage_kind = f"no_copy:{choice}"
        if choice == "copy_init":
            bad = ctx.fresh("nc_bad")
            return [f"{pad}{nc} := _nc_make(5)", f"{pad}{bad} := {nc}", f"{pad}_mix({bad}.tag)"]
        if choice == "copy_assign":
            dst = ctx.fresh("nc_dst")
            return [
                f"{pad}{nc} := _nc_make(5)",
                f"{pad}{dst}: NC_Res",
                f"{pad}{dst} = {nc}",
                f"{pad}_mix({dst}.tag)",
            ]
        return [f"{pad}{nc} := _nc_make(5)", f"{pad}_mix(_nc_consume({nc}))"]

    if target == Feature.ESCAPE:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.WARNING
        choice = ctx.rng.choice(("append_ptr", "resize_slice", "temp_uaf", "stack_holder"))
        ctx.program.sabotage_kind = f"escape:{choice}"
        if choice == "append_ptr":
            ctx.program.expected_substr = "may have been invalidated by"
            arr = ctx.fresh("earr")
            p = ctx.fresh("ep")
            return [
                f"{pad}{arr} := make([dynamic]int)",
                f"{pad}defer delete({arr})",
                f"{pad}append(&{arr}, 1)",
                f"{pad}{p} := &{arr}[0]",
                f"{pad}append(&{arr}, 2)",
                f"{pad}_mix({p}^)",
            ]
        if choice == "resize_slice":
            ctx.program.expected_substr = "may have been invalidated by"
            arr = ctx.fresh("earr")
            s = ctx.fresh("es")
            return [
                f"{pad}{arr} := make([dynamic]int)",
                f"{pad}defer delete({arr})",
                f"{pad}append(&{arr}, 1)",
                f"{pad}{s} := {arr}[:]",
                f"{pad}resize(&{arr}, 64)",
                f"{pad}_mix({s}[0])",
            ]
        if choice == "temp_uaf":
            ctx.program.expected_substr = "context.temp_allocator"
            s = ctx.fresh("etmp")
            return [
                f"{pad}{s} := make([]int, 4, context.temp_allocator)",
                f"{pad}free_all(context.temp_allocator)",
                f"{pad}_mix({s}[0])",
            ]
        ctx.program.decls.append(
            "\n".join(
                [
                    "_Esc_Holder :: struct { p: ^int }",
                    "",
                    "_esc_hold :: proc(p: ^int) -> _Esc_Holder {",
                    "\treturn _Esc_Holder{p = p}",
                    "}",
                    "",
                    "_esc_bad_holder :: proc() -> _Esc_Holder {",
                    "\tx := 7",
                    "\th := _esc_hold(&x)",
                    "\treturn h",
                    "}",
                ]
            )
        )
        ctx.program.expected_substr = "It is unsafe to return"
        return [f"{pad}_mix(int(uintptr(_esc_bad_holder().p)))"]

    if target == Feature.GUARDED_BY:
        choice = ctx.rng.choice(("global_unlocked", "struct_unlocked", "rw_write_shared"))
        if choice == "global_unlocked" and scope.is_lock_held("_g_mu") is None:
            ctx.sabotage_done = True
            ctx.program.expected = Expected.WARNING
            ctx.program.expected_substr = "without holding its guard"
            ctx.program.sabotage_kind = "guarded_by:global_unlocked"
            return [f"{pad}_g_val += 1"]
        if choice == "struct_unlocked" and scope.is_lock_held("_st.mu") is None:
            ctx.sabotage_done = True
            ctx.program.expected = Expected.WARNING
            ctx.program.expected_substr = "without holding its guard"
            ctx.program.sabotage_kind = "guarded_by:struct_unlocked"
            return [f"{pad}_st.count += 1"]
        if scope.is_lock_held("_rw.mu") is None:
            ctx.sabotage_done = True
            ctx.program.expected = Expected.WARNING
            ctx.program.expected_substr = "without holding its guard"
            ctx.program.sabotage_kind = "guarded_by:rw_write_shared"
            return [
                f"{pad}if sync.rw_mutex_shared_guard(&_rw.mu) {{",
                f"{pad}\t_rw.count = 1",
                f"{pad}}}",
            ]
        return None

    return None


def gen_block(ctx: GenCtx, scope: Scope, stmts_budget: int, indent: int = 1) -> list[str]:
    lines: list[str] = []
    # Build weighted pool so enabled fork features appear frequently.
    pool: list[Feature] = [Feature.CORE]
    for feat in NON_CORE_FEATURES:
        if feat in ctx.enabled:
            pool.extend((feat, feat))

    for _ in range(stmts_budget):
        chosen = ctx.rng.choice(pool)
        if chosen == Feature.CORE:
            lines.extend(_gen_core_stmt(ctx, scope, indent))
        elif chosen == Feature.LAMBDA:
            lines.extend(_gen_lambda_stmt(ctx, scope, indent))
        elif chosen == Feature.WITH:
            lines.extend(_gen_with_stmt(ctx, scope, indent))
        elif chosen == Feature.NO_COPY:
            lines.extend(_gen_no_copy_stmt(ctx, scope, indent))
        elif chosen == Feature.ESCAPE:
            lines.extend(_gen_escape_stmt(ctx, scope, indent))
        elif chosen == Feature.GUARDED_BY:
            lines.extend(_gen_guarded_by_stmt(ctx, scope, indent))
    return lines


def _sabotage_candidates(features: Feature) -> list[Feature]:
    # By-value #no_copy capture in lambda is not rejected on current master,
    # so only with/no_copy/escape/guarded_by are registered as sabotage targets.
    supported = (Feature.WITH, Feature.NO_COPY, Feature.ESCAPE, Feature.GUARDED_BY)
    return [f for f in supported if f in features]


def generate_program(
    seed: int,
    features: Feature,
    *,
    sabotage: bool = False,
) -> Program:
    ctx = GenCtx(seed=seed, enabled=features)
    root = Scope()
    prologue = _setup_features(ctx, root)

    if sabotage:
        cands = _sabotage_candidates(ctx.enabled)
        if cands:
            ctx.sabotage_target = ctx.rng.choice(cands)

    # Seed a couple of local ints so captures and expressions have rich bindings.
    seed_locals: list[str] = []
    for _ in range(2):
        name = ctx.fresh("a")
        val = ctx.rng.choice(INT_POOL)
        seed_locals.append(f"\t{name} := {val}")
        seed_locals.append(f"\t_ = {name}")
        root.add(Sym(name, "int", Prop.MUTABLE))

    body = gen_block(ctx, root, ctx.rng.randint(3, 5), indent=1)

    if ctx.sabotage_target is not None and not ctx.sabotage_done:
        injected = _maybe_inject_sabotage(ctx, root, indent=1)
        if injected:
            body.extend(injected)

    epilogue: list[str] = []
    if Feature.WITH in ctx.enabled:
        epilogue.append("\t_mix(_wlog.acc)")

    ctx.program.main_body = [*prologue, *seed_locals, *body, *epilogue]
    return ctx.program
