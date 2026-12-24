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

    if Feature.DOWNCAST in ctx.enabled:
        ctx.program.extra_flags.append("-emit-downcast-assert")
        ctx.program.decls.append(
            "\n".join(
                [
                    "_DC_BF :: bit_field u8 { a: u8 | 7, b: bool | 1 }",
                    "",
                    "_dc_trunc :: proc(v: u64) -> u8 #no_downcast_assert {",
                    "\treturn u8(v)",
                    "}",
                    "",
                    "_dc_checked :: proc(v: u64) -> u8 #downcast_assert {",
                    "\treturn u8(v)",
                    "}",
                ]
            )
        )

    if Feature.OPTIONAL_OK in ctx.enabled:
        ctx.program.imports.add("base:runtime")
        ctx.program.decls.append(
            "\n".join(
                [
                    "_opt_int :: proc(v: int, ok: bool) -> (int, bool) #optional_ok {",
                    "\tif !ok { return 0, false }",
                    "\treturn v + 1, true",
                    "}",
                    "",
                    "_opt_pair :: proc(v: int, ok: bool) -> (int, int, bool) #optional_ok {",
                    "\tif !ok { return 0, 0, false }",
                    "\treturn v, v * 2, true",
                    "}",
                    "",
                    "_opt_alloc :: proc(v: int, ok: bool) -> (int, runtime.Allocator_Error) #optional_allocator_error {",
                    "\tif !ok { return 0, .Out_Of_Memory }",
                    "\treturn v + 3, .None",
                    "}",
                ]
            )
        )

    if Feature.SOA in ctx.enabled:
        ctx.program.decls.append(
            "\n".join(
                [
                    "_Soa_Elem :: struct { x: int, y: int }",
                    "_Soa_Dir :: enum { N, E, S, W }",
                ]
            )
        )

    if Feature.PARAPOLY in ctx.enabled:
        ctx.program.decls.append(
            "\n".join(
                [
                    "_PP_Dir :: enum { N, E, S, W }",
                    "_PP_Box :: struct($T: typeid) { item: T, tag: int }",
                    "",
                    "_pp_id :: proc(x: $T) -> T { return x }",
                    "_pp_box_get :: proc(b: $B/_PP_Box($T)) -> T { return b.item }",
                    "_pp_arr_sum :: proc(a: [$N]$T) -> T { total: T; for v in a { total += v }; return total }",
                    "_pp_union_get :: proc(u: union{$T, bool}) -> T { v, _ := u.(T); return v }",
                    "_pp_map_put :: proc(m: ^map[$K]$V, k: K, v: V) -> V { m[k] = v; return m[k] }",
                    "_pp_ptr :: proc(p: ^$T) -> ^T { return p }",
                ]
            )
        )

    if Feature.WHEN_TAGS in ctx.enabled:
        ctx.program.extra_files = {
            "cfg/cfg.odin": "\n".join(
                [
                    "package cfg",
                    "",
                    "ENABLE_A :: true",
                    "ENABLE_B :: false",
                    "FACTOR   :: 3",
                    "",
                ]
            ),
            "config.odin": "\n".join(
                [
                    "package main",
                    "",
                    'import "./cfg"',
                    "",
                    "_WHEN_ON  :: cfg.ENABLE_A && #config(FUZZ_WHEN_ON, true)",
                    "_WHEN_OFF :: cfg.ENABLE_B",
                    "_WHEN_VAL :: cfg.FACTOR + 1",
                    "",
                ]
            ),
            "gated_on.odin": "\n".join(
                [
                    "#+when _WHEN_ON",
                    "package main",
                    "",
                    "_when_gated_fn :: proc(x: int) -> int {",
                    "\treturn x * _WHEN_VAL + _WHEN_VAL",
                    "}",
                    "",
                ]
            ),
            "gated_off.odin": "\n".join(
                [
                    "#+when _WHEN_OFF",
                    "package main",
                    "",
                    "_when_gated_fn :: proc(x: int) -> int {",
                    "\treturn undeclared_dead_when_symbol",
                    "}",
                    "",
                ]
            ),
        }
        ctx.program.decls.append(
            "\n".join(
                [
                    "when _WHEN_LATER_FLAG { _WHEN_RES :: 11 } else { _WHEN_RES :: 22 }",
                    "when true { _WHEN_LATER_FLAG :: true }",
                    "#assert(_WHEN_RES == 11)",
                ]
            )
        )

    if Feature.BIT_FIELD in ctx.enabled:
        bf_decls = [
            "_BF_Mode :: enum u8 { Idle = 0, Run = 1, Halt = 2, Err = 3 }",
            "_BF_Bits :: bit_field u16 {",
            "\tactive: bool     | 1,",
            "\tmode:   _BF_Mode | 2,",
            "\tcount:  u8       | 5,",
            "\tdelta:  i8       | 4,",
            "}",
            "_BF_Flags :: struct {",
            "\tusing bits: _BF_Bits,",
            "\ttag:        u8,",
            "}",
            "_BF_Nested :: struct {",
            "\tusing flags: _BF_Flags,",
            "}",
            "_BF_CONST_FULL :: _BF_Nested{active = true, mode = .Run, count = 13, delta = -3, tag = 7}",
        ]
        if Feature.PARAPOLY in ctx.enabled:
            bf_decls.extend(
                [
                    "",
                    "_pp_bf_sum :: proc(b: bit_field $T { a: u8 | 3, c: u8 | 5 }) -> u8 {",
                    "\treturn b.a + b.c",
                    "}",
                ]
            )
        ctx.program.decls.append("\n".join(bf_decls))

    if Feature.OR_RETURN in ctx.enabled:
        or_decls = [
            "_Or_Err :: enum { None, Bad, Empty }",
            "",
            "_or_step :: proc(v: int, fail: bool) -> (int, _Or_Err) {",
            "\tif fail { return 0, .Bad }",
            "\treturn v * 2 + 1, .None",
            "}",
            "",
            "_or_ok :: proc(v: int, ok: bool) -> (int, bool) {",
            "\tif !ok { return 0, false }",
            "\treturn v + 5, true",
            "}",
            "",
            "_or_chain_basic :: proc(x: int, fail: bool) -> (res: int, err: _Or_Err) {",
            "\tdefer _mix(x + 17)",
            "\ta := _or_step(x, false) or_return",
            "\tb := _or_step(a, fail) or_return",
            "\treturn b + 3, .None",
            "}",
        ]
        if Feature.WITH in ctx.enabled:
            or_decls.extend(
                [
                    "",
                    "_or_chain_with :: proc(x: int, fail: bool) -> (res: int, err: _Or_Err) {",
                    "\twith wv := _w_begin_val(&_wlog, 3) {",
                    "\t\ta := _or_step(x + wv, fail) or_return",
                    "\t\treturn a + 1, .None",
                    "\t}",
                    "}",
                ]
            )
        if Feature.WITH in ctx.enabled and Feature.NO_COPY in ctx.enabled:
            or_decls.extend(
                [
                    "",
                    "_or_chain_with_nc :: proc(x: int, fail: bool) -> (res: int, err: _Or_Err) {",
                    "\twith nc := _nc_open_ptr(x) {",
                    "\t\ta := _or_step(nc.tag, fail) or_return",
                    "\t\treturn a + 2, .None",
                    "\t}",
                    "}",
                ]
            )
        if Feature.GUARDED_BY in ctx.enabled:
            or_decls.extend(
                [
                    "",
                    "_or_chain_guarded :: proc(x: int, fail: bool) -> (res: int, err: _Or_Err) {",
                    "\tsync.mutex_lock(&_g_mu)",
                    "\tdefer sync.mutex_unlock(&_g_mu)",
                    "\t_g_val += x",
                    "\ta := _or_step(_g_val, fail) or_return",
                    "\treturn a, .None",
                    "}",
                ]
            )
        ctx.program.decls.append("\n".join(or_decls))

    if Feature.SOA in ctx.enabled and Feature.PARAPOLY in ctx.enabled:
        ctx.program.decls.append(
            "\n".join(
                [
                    "_pp_soa_sum :: proc(s: #soa[]$T) -> int {",
                    "\ttotal := 0",
                    "\tfor e in s { total += e.x + e.y }",
                    "\treturn total",
                    "}",
                    "",
                    "_pp_soa_col_sum :: proc(xs: []$T) -> T {",
                    "\ttotal: T",
                    "\tfor v in xs { total += v }",
                    "\treturn total",
                    "}",
                ]
            )
        )

    if Feature.SOA in ctx.enabled and Feature.WITH in ctx.enabled:
        soa_with_decls = [
            "_soa_close :: proc(d: ^#soa[dynamic]_Soa_Elem) {",
            "\tdelete(d^)",
            "}",
            "",
            "@(deferred_out_by_ptr=_soa_close)",
            "_soa_open :: proc(a, b: int) -> #soa[dynamic]_Soa_Elem {",
            "\td: #soa[dynamic]_Soa_Elem",
            "\tappend(&d, _Soa_Elem{x = a, y = b}, _Soa_Elem{x = b, y = a})",
            "\treturn d",
            "}",
        ]
        if Feature.OR_RETURN in ctx.enabled:
            soa_with_decls.extend(
                [
                    "",
                    "_or_chain_soa_with :: proc(a, b: int, fail: bool) -> (res: int, err: _Or_Err) {",
                    "\twith d := _soa_open(a, b) {",
                    "\t\tv := _or_step(d.x[0] + d.y[1], fail) or_return",
                    "\t\treturn v, .None",
                    "\t}",
                    "}",
                ]
            )
        ctx.program.decls.append("\n".join(soa_with_decls))

    if Feature.UNION_SWITCH in ctx.enabled:
        ctx.program.decls.append(
            "\n".join(
                [
                    "_US_Pair :: struct { x, y: int }",
                    "_US_Val :: union #no_nil { int, bool, _US_Pair }",
                    "_US_Opt :: union #shared_nil { ^int, []int }",
                ]
            )
        )

    if Feature.USING_DISTINCT in ctx.enabled:
        ctx.program.directives.append("#+feature using-stmt")
        ctx.program.decls.append(
            "\n".join(
                [
                    "_UD_Id :: distinct int",
                    "_UD_Base :: struct { base_v: int }",
                    "_UD_Wrap :: struct { using base: _UD_Base, extra: int }",
                    "_UD_Tag :: enum { Alpha = 2, Beta = 5, Gamma = 9 }",
                    "",
                    "_ud_read :: proc(using w: _UD_Wrap) -> int {",
                    "\treturn base_v + extra",
                    "}",
                ]
            )
        )

    if Feature.PROC_GROUP in ctx.enabled:
        pg_decls = [
            "_pg_i :: proc(x: int) -> int { return x * 3 + 1 }",
            "_pg_b :: proc(b: bool) -> int { return b ? 17 : 29 }",
            "_pg_p :: proc(p: Pair) -> int { return p.a - p.b }",
        ]
        pg_members = ["_pg_i", "_pg_b", "_pg_p"]
        if Feature.PARAPOLY in ctx.enabled:
            pg_decls.append("_pg_arr :: proc(a: [$N]$T) -> int { return int(N) + int(a[0]) }")
            pg_members.append("_pg_arr")
        pg_decls.append(f"_pg_eval :: proc{{{', '.join(pg_members)}}}")
        ctx.program.decls.append("\n".join(pg_decls))

    if Feature.DEFER_CF in ctx.enabled:
        dcf_body = [
            "_dcf_switch :: proc(x: int) -> int {",
            "\tacc := 0",
            "\tdefer _mix(acc + 3)",
            "\tswitch x & 3 {",
            "\tcase 0:",
            "\t\tacc += 10",
            "\t\tfallthrough",
            "\tcase 1:",
            "\t\tdefer _mix(11)",
            "\t\tacc += 20",
            "\tcase 2:",
            "\t\tdouter: for i in 0..<4 {",
            "\t\t\tdefer _mix(i + 5)",
            "\t\t\tif i == 1 { continue douter }",
            "\t\t\tif i == 3 { break douter }",
            "\t\t\tacc += i * 3",
            "\t\t}",
            "\tcase:",
            "\t\tacc += 7",
            "\t}",
        ]
        if Feature.WITH in ctx.enabled:
            dcf_body.extend(
                [
                    "\twith wv := _w_begin_val(&_wlog, 4) {",
                    "\t\tacc += wv",
                    "\t}",
                ]
            )
        dcf_body.extend(["\treturn acc", "}"])
        ctx.program.decls.append("\n".join(dcf_body))

    if Feature.WHERE_SIMD in ctx.enabled:
        ctx.program.imports.add("base:intrinsics")
        ctx.program.imports.add("core:simd")
        ctx.program.decls.append(
            "\n".join(
                [
                    "_ws_add :: proc(a, b: $T) -> T where intrinsics.type_is_numeric(T), size_of(T) >= 4 {",
                    "\treturn a + b",
                    "}",
                    "",
                    "_ws_mat_trace :: proc(a, b: int) -> int {",
                    "\tm := matrix[2, 2]int{a, 1, 2, b}",
                    "\tp := m * m",
                    "\tv: #simd[4]i32 = {i32(a), i32(b), 3, -1}",
                    "\tw := v + v",
                    "\treturn p[0, 0] + p[1, 1] + int(simd.reduce_add_ordered(w))",
                    "}",
                ]
            )
        )

    if Feature.MATRIX_OPS in ctx.enabled:
        ctx.program.imports.add("base:intrinsics")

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
    # Never re-lock a mutex already active in this scope or enclosing callers of
    # immediately-invoked lambdas (no self-deadlocks).
    targets = [
        ("_g_mu", "mutex", "exclusive"),
        ("_st.mu", "mutex", "exclusive"),
        ("_rw.mu", "rw", "exclusive"),
        ("_rw.mu", "rw", "shared"),
    ]
    free = [t for t in targets if scope.is_lock_active(t[0]) is None]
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


def _gen_downcast_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variant = ctx.rng.choice(("safe_cast", "safe_bitfield", "no_assert_stmt", "no_assert_proc"))
    expr = gen_int_expr(ctx, scope)

    if variant == "safe_cast":
        v = ctx.fresh("dcv")
        return [
            f"{pad}{v} := u64(({expr}) & 0xff)",
            f"{pad}_mix(int(u8({v})))",
        ]
    if variant == "safe_bitfield":
        bf = ctx.fresh("dcbf")
        return [
            f"{pad}{bf} := _DC_BF{{a = u8(({expr}) & 0x7f), b = true}}",
            f"{pad}_mix(int({bf}.a))",
        ]
    if variant == "no_assert_stmt":
        big = ctx.fresh("dcbig")
        tr = ctx.fresh("dctr")
        return [
            f"{pad}{big} := u64(300) + u64(({expr}) & 0xff)",
            f"{pad}#no_downcast_assert {tr} := u8({big})",
            f"{pad}_mix(int({tr}))",
        ]
    return [f"{pad}_mix(int(_dc_trunc(u64(300) + u64(({expr}) & 0xff))))"]


def _gen_optional_ok_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variant = ctx.rng.choice(("single_ok", "multi_ok", "alloc_ok", "explicit_false", "explicit_alloc_false"))
    expr = gen_int_expr(ctx, scope)

    if variant == "single_ok":
        ov = ctx.fresh("ov")
        scope.add(Sym(ov, "int", Prop.MUTABLE))
        return [f"{pad}{ov} := _opt_int({expr}, true)", f"{pad}_mix({ov})"]
    if variant == "multi_ok":
        oa = ctx.fresh("oa")
        ob = ctx.fresh("ob")
        return [f"{pad}{oa}, {ob} := _opt_pair({expr}, true)", f"{pad}_mix({oa} + {ob})"]
    if variant == "alloc_ok":
        av = ctx.fresh("av")
        return [f"{pad}{av} := _opt_alloc({expr}, true)", f"{pad}_mix({av})"]
    if variant == "explicit_false":
        ov = ctx.fresh("ov")
        ok = ctx.fresh("ok")
        return [
            f"{pad}{ov}, {ok} := _opt_int({expr}, false)",
            f"{pad}if !{ok} {{ _mix({ov} + 7) }}",
        ]
    av = ctx.fresh("av")
    err = ctx.fresh("err")
    return [
        f"{pad}{av}, {err} := _opt_alloc({expr}, false)",
        f"{pad}if {err} != .None {{ _mix({av} + 9) }}",
    ]


def _gen_soa_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variants = ["fixed", "dynamic", "capped", "enum_dense", "compound_and_view"]
    if Feature.WITH in ctx.enabled and scope.depth < ctx.max_depth:
        variants.extend(("with_soa", "with_soa"))
    if Feature.PARAPOLY in ctx.enabled:
        variants.extend(("poly_soa", "poly_soa"))
    variant = ctx.rng.choice(variants)
    v1 = gen_int_expr(ctx, scope)
    v2 = gen_int_expr(ctx, scope)

    if variant == "compound_and_view":
        sa = ctx.fresh("sac")
        sp = ctx.fresh("sap")
        sv = ctx.fresh("sav")
        return [
            f"{pad}{sa} := #soa[4]_Soa_Elem{{{{x = {v1}, y = {v2}}}, {{x = {v2}, y = {v1}}}, {{x = 1, y = 2}}, {{x = 3, y = 4}}}}",
            f"{pad}{sp} := &{sa}[1]",
            f"{pad}{sp}.x += 5",
            f"{pad}{sa}[2].y -= 1",
            f"{pad}{sv}: #soa[]_Soa_Elem = {sa}[:]",
            f"{pad}_mix({sv}.x[1] + {sv}.y[2] + {sa}[0].x)",
        ]

    if variant == "with_soa":
        sd = ctx.fresh("sd")
        inner = scope.child(in_with=True)
        body = gen_block(ctx, inner, 1, indent + 1)
        if Feature.PARAPOLY in ctx.enabled:
            sink = f"{pad}\t_mix(_pp_soa_sum({sd}[:]) + _pp_soa_col_sum({sd}.x))"
        else:
            sink = f"{pad}\t_mix({sd}.x[0] + {sd}.y[1])"
        return [
            f"{pad}with {sd} := _soa_open({v1}, {v2}) {{",
            *body,
            sink,
            f"{pad}}}",
        ]
    if variant == "poly_soa":
        sa = ctx.fresh("sa")
        sd = ctx.fresh("sd")
        return [
            f"{pad}{sa}: #soa[4]_Soa_Elem",
            f"{pad}{sa}[0] = _Soa_Elem{{x = {v1}, y = {v2}}}",
            f"{pad}{sa}[1] = _Soa_Elem{{x = {v2}, y = {v1}}}",
            f"{pad}{sd}: #soa[dynamic]_Soa_Elem",
            f"{pad}defer delete({sd})",
            f"{pad}append(&{sd}, _Soa_Elem{{x = {v1}, y = {v2}}}, _Soa_Elem{{x = {v2}, y = {v1}}})",
            f"{pad}_mix(_pp_soa_col_sum({sa}.x[:]) + _pp_soa_sum({sd}[:]) + _pp_soa_col_sum({sd}.y))",
        ]
    if variant == "fixed":
        sa = ctx.fresh("sa")
        idx = ctx.fresh("sx")
        return [
            f"{pad}{sa}: #soa[4]_Soa_Elem",
            f"{pad}{sa}[0] = _Soa_Elem{{x = {v1}, y = {v2}}}",
            f"{pad}{sa}[3] = _Soa_Elem{{x = {v2}, y = {v1}}}",
            f"{pad}for &{idx} in {sa}.x {{ {idx} += 1 }}",
            f"{pad}_mix({sa}.x[0] + {sa}.y[3])",
        ]
    if variant == "dynamic":
        sd = ctx.fresh("sd")
        sub = ctx.fresh("ssub")
        xs = ctx.fresh("sxs")
        ys = ctx.fresh("sys")
        return [
            f"{pad}{sd}: #soa[dynamic]_Soa_Elem",
            f"{pad}defer delete({sd})",
            f"{pad}append(&{sd}, _Soa_Elem{{x = {v1}, y = {v2}}})",
            f"{pad}append(&{sd}, _Soa_Elem{{x = {v2}, y = {v1}}})",
            f"{pad}{sub} := {sd}.x[0:len({sd})]",
            f"{pad}{xs}, {ys} := soa_unzip({sd}[:])",
            f"{pad}_mix({sub}[0] + {xs}[0] + {ys}[0])",
        ]
    if variant == "capped":
        sc = ctx.fresh("sc")
        el = ctx.fresh("sel")
        return [
            f"{pad}{sc}: #soa[dynamic; 4]_Soa_Elem",
            f"{pad}append(&{sc}, _Soa_Elem{{x = {v1}, y = {v2}}})",
            f"{pad}append(&{sc}, _Soa_Elem{{x = {v2}, y = {v1}}})",
            f"{pad}for {el} in {sc} {{ _mix({el}.x + {el}.y) }}",
        ]
    se = ctx.fresh("se")
    de = ctx.fresh("de")
    return [
        f"{pad}{se}: #soa[_Soa_Dir]_Soa_Elem",
        f"{pad}{se}[.N] = _Soa_Elem{{x = {v1}, y = {v2}}}",
        f"{pad}{se}[.E] = _Soa_Elem{{x = {v2}, y = {v1}}}",
        f"{pad}{de}: [_Soa_Dir]int = {{ .N = 1, .E = 2, .S = 3, .W = 4 }}",
        f"{pad}_mix({se}.x[.N] + {de}[.E])",
    ]


def _gen_when_tags_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    expr = gen_int_expr(ctx, scope)
    return [
        f"{pad}_mix(_when_gated_fn({expr}) + _WHEN_RES)",
        f"{pad}when _WHEN_ON {{ _mix({expr}) }} else {{ _mix(0) }}",
    ]


def _gen_bit_field_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variants = ["promoted_const", "promoted_runtime", "direct_mutate"]
    if Feature.PARAPOLY in ctx.enabled:
        variants.append("poly_bf")
    variant = ctx.rng.choice(variants)
    expr = gen_int_expr(ctx, scope)

    if variant == "promoted_const":
        return [
            f"{pad}_mix(int(_BF_CONST_FULL.count) + int(_BF_CONST_FULL.delta) + int(_BF_CONST_FULL.tag))"
        ]
    if variant == "promoted_runtime":
        n = ctx.fresh("bfn")
        return [
            f"{pad}{n} := _BF_Nested{{active = true, mode = .Run, count = u8(({expr}) & 0x1f), delta = i8((({expr}) & 7) - 3), tag = u8(({expr}) & 0xff)}}",
            f"{pad}_mix(int({n}.count) + int({n}.delta) + int({n}.tag))",
        ]
    if variant == "direct_mutate":
        b = ctx.fresh("bfb")
        return [
            f"{pad}{b}: _BF_Bits",
            f"{pad}{b}.active = true",
            f"{pad}{b}.mode = .Halt",
            f"{pad}{b}.count = u8(({expr}) & 0x1f)",
            f"{pad}{b}.delta = i8((({expr}) & 7) - 3)",
            f"{pad}_mix(int({b}.count) + int({b}.delta) + int({b}.mode))",
        ]
    b8 = ctx.fresh("bf8")
    b16 = ctx.fresh("bf16")
    return [
        f"{pad}{b8}: bit_field u8 {{ a: u8 | 3, c: u8 | 5 }}",
        f"{pad}{b8}.a = u8(({expr}) & 7)",
        f"{pad}{b8}.c = u8(({expr}) & 0x1f)",
        f"{pad}{b16}: bit_field u16 {{ a: u8 | 3, c: u8 | 5 }}",
        f"{pad}{b16}.a = u8(({expr}) & 7)",
        f"{pad}{b16}.c = u8(({expr}) & 0x1f)",
        f"{pad}_mix(int(_pp_bf_sum({b8})) + int(_pp_bf_sum({b16})))",
    ]


def _gen_or_return_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variants = ["chain_basic", "or_else", "or_break"]
    if Feature.WITH in ctx.enabled:
        variants.append("chain_with")
    if Feature.WITH in ctx.enabled and Feature.NO_COPY in ctx.enabled:
        variants.append("chain_with_nc")
    if Feature.GUARDED_BY in ctx.enabled and scope.is_lock_active("_g_mu") is None:
        variants.append("chain_guarded")
    if Feature.LAMBDA in ctx.enabled:
        variants.append("lambda_or_return")
    if Feature.SOA in ctx.enabled and Feature.WITH in ctx.enabled:
        variants.append("chain_soa_with")

    variant = ctx.rng.choice(variants)
    expr = gen_int_expr(ctx, scope)

    if variant == "or_else":
        v = ctx.fresh("orv")
        cond = gen_bool_expr(ctx, scope)
        fallback = gen_int_expr(ctx, scope)
        return [f"{pad}{v} := _or_ok({expr}, {cond}) or_else ({fallback})", f"{pad}_mix({v})"]
    if variant == "or_break":
        i = ctx.fresh("ori")
        v = ctx.fresh("orv")
        return [
            f"{pad}for {i} in 0..<4 {{",
            f"{pad}\t{v} := _or_ok({i} + ({expr}), {i} < 2) or_break",
            f"{pad}\t_mix({v})",
            f"{pad}}}",
        ]
    if variant == "lambda_or_return":
        x = ctx.fresh("orx")
        fn = ctx.fresh("orlam")
        r1 = ctx.fresh("orr1")
        o1 = ctx.fresh("oro1")
        r2 = ctx.fresh("orr2")
        o2 = ctx.fresh("oro2")
        v = ctx.fresh("orv")
        return [
            f"{pad}{x} := {expr}",
            f"{pad}{fn} := lambda [{x}](fail: bool) -> (res: int, ok: bool) {{",
            f"{pad}\t{v} := _or_ok({x}, !fail) or_return",
            f"{pad}\treturn {v} * 2, true",
            f"{pad}}}",
            f"{pad}{r1}, {o1} := {fn}(false)",
            f"{pad}{r2}, {o2} := {fn}(true)",
            f"{pad}_mix({r1} + int({o1}) + {r2} + int({o2}))",
        ]
    if variant == "chain_soa_with":
        expr2 = gen_int_expr(ctx, scope)
        r1, e1, r2, e2 = ctx.fresh("r1"), ctx.fresh("e1"), ctx.fresh("r2"), ctx.fresh("e2")
        return [
            f"{pad}{r1}, {e1} := _or_chain_soa_with({expr}, {expr2}, false)",
            f"{pad}{r2}, {e2} := _or_chain_soa_with({expr}, {expr2}, true)",
            f"{pad}_mix({r1} + int({e1}) + {r2} + int({e2}))",
        ]

    fn_name = {
        "chain_basic": "_or_chain_basic",
        "chain_with": "_or_chain_with",
        "chain_with_nc": "_or_chain_with_nc",
        "chain_guarded": "_or_chain_guarded",
    }[variant]
    r1, e1, r2, e2 = ctx.fresh("r1"), ctx.fresh("e1"), ctx.fresh("r2"), ctx.fresh("e2")
    return [
        f"{pad}{r1}, {e1} := {fn_name}({expr}, false)",
        f"{pad}{r2}, {e2} := {fn_name}({expr}, true)",
        f"{pad}_mix({r1} + int({e1}) + {r2} + int({e2}))",
    ]


def _gen_parapoly_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    variants = ["box", "arr_fixed_enum", "anon_union", "poly_map"]
    local_nc = scope.visible_syms(lambda s: s.odin_type == "NC_Res")
    if local_nc:
        variants.append("nc_ptr")
    if Feature.LAMBDA in ctx.enabled:
        variants.append("box_lambda")

    variant = ctx.rng.choice(variants)
    expr = gen_int_expr(ctx, scope)

    if variant == "box":
        b1 = ctx.fresh("ppb")
        b2 = ctx.fresh("ppi")
        return [
            f"{pad}{b1} := _PP_Box(int){{item = {expr}, tag = 1}}",
            f"{pad}{b2} := _PP_Box(i32){{item = i32(({expr}) & 0x7fff), tag = 2}}",
            f"{pad}_mix(_pp_box_get({b1}) + int(_pp_id(_pp_box_get({b2}))))",
        ]
    if variant == "arr_fixed_enum":
        fa = ctx.fresh("ppfa")
        ea = ctx.fresh("ppea")
        return [
            f"{pad}{fa} := [3]int{{{expr}, 2, 3}}",
            f"{pad}{ea}: [_PP_Dir]int = {{ .N = 1, .E = 2, .S = 3, .W = 4 }}",
            f"{pad}_mix(_pp_arr_sum({fa}) + _pp_arr_sum({ea}))",
        ]
    if variant == "anon_union":
        u = ctx.fresh("ppu")
        return [
            f"{pad}{u}: union{{int, bool}} = {expr}",
            f"{pad}_mix(_pp_union_get({u}))",
        ]
    if variant == "poly_map":
        pm = ctx.fresh("ppm")
        return [
            f"{pad}{pm} := make(map[int]int)",
            f"{pad}defer delete({pm})",
            f"{pad}_mix(_pp_map_put(&{pm}, 1, {expr}))",
        ]
    if variant == "nc_ptr":
        nc = ctx.rng.choice(local_nc)
        return [f"{pad}_mix(_pp_ptr(&{nc.name}).tag)"]
    pb = ctx.fresh("pplb")
    lp = ctx.fresh("ppx")
    return [
        f"{pad}{pb} := _PP_Box(lambda(int) -> int){{item = lambda []({lp}: int) -> int {{ return {lp} + 2 }}, tag = 1}}",
        f"{pad}_mix(_pp_box_get({pb})({expr}))",
    ]


def _gen_union_switch_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    expr = gen_int_expr(ctx, scope)
    u = ctx.fresh("usv")
    opt = ctx.fresh("uso")
    out = ctx.fresh("usr")
    lines = [
        f"{pad}{u}: _US_Val = {expr}",
        f"{pad}{out} := 0",
        f"{pad}switch &v in {u} {{",
        f"{pad}case int:",
        f"{pad}\tv += 1",
        f"{pad}\t{out} = v",
        f"{pad}case bool:",
        f"{pad}\t{out} = v ? 5 : 9",
        f"{pad}case _US_Pair:",
        f"{pad}\t{out} = v.x + v.y",
        f"{pad}}}",
        f"{pad}{u} = _US_Pair{{x = {expr}, y = {out}}}",
        f"{pad}switch v in {u} {{",
        f"{pad}case int:",
        f"{pad}\t_mix(v)",
        f"{pad}case bool:",
        f"{pad}\t_mix(v ? 1 : 0)",
        f"{pad}case _US_Pair:",
        f"{pad}\t_mix(v.x + v.y)",
        f"{pad}}}",
        f"{pad}{opt}: _US_Opt",
        f"{pad}if {opt} == nil {{ _mix({u}.(int) or_else 13) }}",
    ]
    if Feature.LAMBDA in ctx.enabled:
        fn = ctx.fresh("uslam")
        lines.extend(
            [
                f"{pad}{fn} := lambda [](x: _US_Val) -> int {{",
                f"{pad}\treturn x.(int) or_else 7",
                f"{pad}}}",
                f"{pad}_mix({fn}({u}))",
            ]
        )
    if Feature.WITH in ctx.enabled and scope.depth < ctx.max_depth:
        lines.extend(
            [
                f"{pad}with _w_begin(&_wlog, 6) {{",
                f"{pad}\t_mix({out})",
                f"{pad}}}",
            ]
        )
    return lines


def _gen_using_distinct_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    expr = gen_int_expr(ctx, scope)
    a = ctx.fresh("uda")
    b = ctx.fresh("udb")
    w = ctx.fresh("udw")
    lines = [
        f"{pad}{a} := _UD_Id({expr})",
        f"{pad}{b} := {a} + _UD_Id(3)",
        f"{pad}{w} := _UD_Wrap{{base = _UD_Base{{base_v = int({b})}}, extra = 4}}",
        f"{pad}_mix({w}.base_v + _ud_read({w}))",
        f"{pad}{{",
        f"{pad}\tusing _UD_Tag",
        f"{pad}\t_mix(int(Alpha) + int(Beta) + int(Gamma))",
        f"{pad}}}",
    ]
    if Feature.BIT_FIELD in ctx.enabled:
        n = ctx.fresh("udbf")
        lines.extend(
            [
                f"{pad}{n} := _BF_Nested{{active = true, mode = .Run, count = u8(int({a}) & 0x1f), delta = 1, tag = 2}}",
                f"{pad}_mix(int({n}.count) + int({n}.tag))",
            ]
        )
    if Feature.PARAPOLY in ctx.enabled:
        lines.append(f"{pad}_mix(int(_pp_id({a})))")
    return lines


def _gen_proc_group_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    expr = gen_int_expr(ctx, scope)
    cond = gen_bool_expr(ctx, scope)
    lines = [
        f"{pad}_mix(_pg_eval({expr}) + _pg_eval({cond}) + _pg_eval(Pair{{a = {expr}, b = 2}}))",
    ]
    if Feature.PARAPOLY in ctx.enabled:
        lines.append(f"{pad}_mix(_pg_eval([2]int{{{expr}, 5}}))")
    if Feature.LAMBDA in ctx.enabled:
        lp = ctx.fresh("pgp")
        fn = ctx.fresh("pglam")
        lines.extend(
            [
                f"{pad}{fn} := lambda []({lp}: int) -> int {{ return _pg_eval({lp}) }}",
                f"{pad}_mix({fn}({expr}))",
            ]
        )
    return lines


def _gen_defer_cf_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    expr = gen_int_expr(ctx, scope)
    lbl = ctx.fresh("dflbl")
    i = ctx.fresh("dfi")
    lines = [
        f"{pad}_mix(_dcf_switch({expr}))",
        f"{pad}{lbl}: for {i} in 0..<4 {{",
        f"{pad}\tdefer _mix({i} + 1)",
        f"{pad}\tif {i} == 1 {{ continue {lbl} }}",
        f"{pad}\tif {i} == 2 {{ break {lbl} }}",
        f"{pad}\t_mix({i})",
        f"{pad}}}",
        f"{pad}switch ({expr}) & 1 {{",
        f"{pad}case 0:",
        f"{pad}\tdefer _mix(19)",
        f"{pad}\tfallthrough",
        f"{pad}case 1:",
        f"{pad}\tdefer _mix(23)",
        f"{pad}\t_mix(29)",
        f"{pad}}}",
    ]
    return lines


def _gen_where_simd_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    e1 = gen_int_expr(ctx, scope)
    e2 = gen_int_expr(ctx, scope)
    v = ctx.fresh("wsv")
    w = ctx.fresh("wsw")
    return [
        f"{pad}_mix(int(_ws_add(i32({e1}), i32({e2}))) + int(_ws_add(i64({e1}), i64({e2}))))",
        f"{pad}_mix(int(_ws_add(f64({e1}), f64({e2}))))",
        f"{pad}_mix(_ws_mat_trace({e1}, {e2}))",
        f"{pad}{v}: #simd[4]i32 = {{i32({e1}), 2, i32({e2}), 4}}",
        f"{pad}{w} := {v} * {{1, 2, 3, 4}}",
        f"{pad}_mix(int(simd.reduce_add_ordered({w})))",
    ]


def _gen_array_prog_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    e1 = gen_int_expr(ctx, scope)
    e2 = gen_int_expr(ctx, scope)
    ai = ctx.fresh("api")
    bi = ctx.fresh("bpi")
    af = ctx.fresh("apf")
    sw = ctx.fresh("apsw")
    sx = ctx.fresh("apsx")
    sy = ctx.fresh("apsy")
    arr = ctx.fresh("aparr")
    fm = ctx.fresh("apfm")
    return [
        f"{pad}{ai} := [4]i32{{i32({e1} & 0xff), 2, i32({e2} & 0xff), -3}}",
        f"{pad}{bi} := [4]i32{{1, 4, -2, 5}}",
        f"{pad}{ai} = ({ai} + {bi}) * {bi} - {bi}",
        f"{pad}{ai} += 3",
        f"{pad}{ai} *= 2",
        f"{pad}{af} := [4]f32{{f32({e1} & 0xf), 1, f32({e2} & 0xf), 2}}",
        f"{pad}{af} += 2",
        f"{pad}{af} *= 3",
        f"{pad}{sw} := {ai}.wzyx",
        f"{pad}{ai}.xy = {ai}.yx",
        f"{pad}{fm} := int({e1}) %% ((int({e2}) & 7) | 1)",
        f"{pad}{sx} := int({e1})",
        f"{pad}{sy} := int({e2})",
        f"{pad}{sx}, {sy} = {sy}, {sx}",
        f"{pad}{arr} := [2]int{{{sx}, {sy}}}",
        f"{pad}{arr}[0], {arr}[1] = {arr}[1], {arr}[0]",
        f"{pad}_mix(int({sw}[0]) + int({ai}[0]) + int({af}[2]) + {fm} + {sx} + {arr}[0])",
    ]


def _gen_matrix_ops_stmt(ctx: GenCtx, scope: Scope, indent: int) -> list[str]:
    pad = "\t" * indent
    e1 = gen_int_expr(ctx, scope)
    e2 = gen_int_expr(ctx, scope)
    a = ctx.fresh("mxa")
    b = ctx.fresh("mxb")
    m = ctx.fresh("mxm")
    v3 = ctx.fresh("mxv3")
    v2 = ctx.fresh("mxv2")
    mv = ctx.fresh("mxmv")
    vm = ctx.fresh("mxvm")
    mt = ctx.fresh("mxmt")
    op = ctx.fresh("mxop")
    fl = ctx.fresh("mxfl")
    return [
        f"{pad}{a} := f32(({e1}) & 0xf)",
        f"{pad}{b} := f32(({e2}) & 0xf)",
        f"{pad}{m} := matrix[2, 3]f32{{{a}, 1, 2, {b}, 3, 4}}",
        f"{pad}{v3} := [3]f32{{1, {a}, 2}}",
        f"{pad}{v2} := [2]f32{{{b}, 3}}",
        f"{pad}{mv} := {m} * {v3}",
        f"{pad}{vm} := {v2} * {m}",
        f"{pad}{mt} := intrinsics.transpose({m})",
        f"{pad}{op} := intrinsics.outer_product({v2}, {v3})",
        f"{pad}{fl} := intrinsics.matrix_flatten({mt})",
        f"{pad}_mix(int({mv}[0, 0] + {mv}[1, 0]) + int({vm}[0, 0] + {vm}[0, 2]) + int({op}[1, 2]) + int({fl}[0] + {fl}[5]))",
    ]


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
        choices = ["copy_init", "copy_assign", "pass_by_value"]
        if Feature.LAMBDA in ctx.enabled:
            choices.append("lambda_by_val")
        choice = ctx.rng.choice(choices)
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
        if choice == "lambda_by_val":
            lam = ctx.fresh("nc_lam")
            return [
                f"{pad}{nc} := _nc_make(5)",
                f"{pad}{lam} := lambda [{nc}]() -> int {{ return {nc}.tag }}",
                f"{pad}_mix({lam}())",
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
        if scope.is_lock_active("_rw.mu") is None:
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

    if target == Feature.DOWNCAST:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.RUNTIME_TRAP
        ctx.program.expected_substr = "Invalid downcast from"
        choice = ctx.rng.choice(("narrow_u8", "signedness", "bitfield", "proc_tag"))
        ctx.program.sabotage_kind = f"downcast:{choice}"
        if choice == "narrow_u8":
            x = ctx.fresh("dcx")
            return [f"{pad}{x} := u64(256)", f"{pad}_mix(int(u8({x})))"]
        if choice == "signedness":
            x = ctx.fresh("dcx")
            return [f"{pad}{x} := max(u64)", f"{pad}_mix(int(i64({x})))"]
        if choice == "bitfield":
            x = ctx.fresh("dcx")
            bf = ctx.fresh("dcbf")
            return [
                f"{pad}{x} := u8(128)",
                f"{pad}{bf} := _DC_BF{{a = {x}, b = true}}",
                f"{pad}_mix(int({bf}.a))",
            ]
        return [f"{pad}_mix(int(_dc_checked(256)))"]

    if target == Feature.OPTIONAL_OK:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.RUNTIME_TRAP
        ctx.program.expected_substr = "Invalid optional value"
        choice = ctx.rng.choice(("single", "alloc", "multi"))
        ctx.program.sabotage_kind = f"optional_ok:{choice}"
        if choice == "single":
            return [f"{pad}_ = _opt_int(1, false)"]
        if choice == "alloc":
            return [f"{pad}_ = _opt_alloc(1, false)"]
        return [f"{pad}_, _ = _opt_pair(1, false)"]

    if target == Feature.SOA:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.WARNING
        ctx.program.expected_substr = "It is unsafe to return"
        ctx.program.sabotage_kind = "soa:slice_escape"
        ctx.program.decls.append(
            "\n".join(
                [
                    "_soa_bad_escape :: proc() -> []int {",
                    "\ta: #soa[4]_Soa_Elem",
                    "\ts := a.x[:]",
                    "\treturn s",
                    "}",
                ]
            )
        )
        return [f"{pad}_mix(len(_soa_bad_escape()))"]

    if target == Feature.PARAPOLY:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "does not satisfy the polymorphic constraint"
        ctx.program.sabotage_kind = "parapoly:bad_constraint"
        return [f"{pad}_mix(_pp_box_get(42))"]

    if target == Feature.WHEN_TAGS:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "Contradictory global 'when' conditions"
        ctx.program.sabotage_kind = "when_tags:cycle"
        ctx.program.decls.append(
            "when _CYC_B == 1 { _CYC_A :: 1 }\nwhen _CYC_A == 1 { _CYC_B :: 1 }"
        )
        return []

    if target == Feature.BIT_FIELD:
        ctx.sabotage_done = True
        if Feature.DOWNCAST in ctx.enabled and ctx.rng.random() < 0.5:
            ctx.program.expected = Expected.RUNTIME_TRAP
            ctx.program.expected_substr = "Invalid downcast from"
            ctx.program.sabotage_kind = "bit_field:downcast_overflow"
            x = ctx.fresh("bfx")
            b = ctx.fresh("bfb")
            return [
                f"{pad}{x} := u8(32)",
                f"{pad}{b}: _BF_Bits",
                f"{pad}{b}.count = {x}",
                f"{pad}_mix(int({b}.count))",
            ]
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "The total bit size of a bit_field's fields"
        ctx.program.sabotage_kind = "bit_field:oversized"
        ctx.program.decls.append("_BF_Oversized :: bit_field u8 { x: u8 | 6, y: u8 | 4 }")
        b = ctx.fresh("bfbad")
        return [f"{pad}{b}: _BF_Oversized", f"{pad}_ = {b}"]

    if target == Feature.OR_RETURN:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = (
            "'or_return' requires the current procedure to have at least one return value"
        )
        ctx.program.sabotage_kind = "or_return:void_proc"
        return [f"{pad}_ = _or_ok(1, true) or_return"]

    if target == Feature.UNION_SWITCH:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "Unhandled switch case"
        ctx.program.sabotage_kind = "union_switch:non_exhaustive"
        u = ctx.fresh("usbad")
        return [
            f"{pad}{u}: _US_Val = 1",
            f"{pad}switch v in {u} {{",
            f"{pad}case int: _mix(v)",
            f"{pad}case bool: _mix(v ? 1 : 0)",
            f"{pad}}}",
        ]

    if target == Feature.USING_DISTINCT:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "Cannot assign value"
        ctx.program.sabotage_kind = "using_distinct:implicit_assign"
        x = ctx.fresh("udbad")
        return [f"{pad}{x}: int = _UD_Id(7)", f"{pad}_mix({x})"]

    if target == Feature.PROC_GROUP:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "No procedures or ambiguous call for procedure group"
        ctx.program.sabotage_kind = "proc_group:no_match"
        return [f"{pad}_mix(_pg_eval(\"nope\"))"]

    if target == Feature.DEFER_CF:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "'return' cannot be used within a defer statement"
        ctx.program.sabotage_kind = "defer_cf:return_in_defer"
        ctx.program.decls.append(
            "\n".join(
                [
                    "_dcf_bad_ret :: proc() -> int {",
                    "\tdefer { return 1 }",
                    "\treturn 0",
                    "}",
                ]
            )
        )
        return [f"{pad}_mix(_dcf_bad_ret())"]

    if target == Feature.WHERE_SIMD:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "'where' clause evaluated to false"
        ctx.program.sabotage_kind = "where_simd:where_false"
        return [f"{pad}_mix(int(_ws_add(i8(1), i8(2))))"]

    if target == Feature.ARRAY_PROG:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "Mixture of swizzle kinds"
        ctx.program.sabotage_kind = "array_prog:bad_swizzle"
        v = ctx.fresh("apbad")
        return [f"{pad}{v} := [4]i32{{1, 2, 3, 4}}", f"{pad}_ = {v}.xr"]

    if target == Feature.MATRIX_OPS:
        ctx.sabotage_done = True
        ctx.program.expected = Expected.ERROR
        ctx.program.expected_substr = "Mismatched types in binary matrix expression"
        ctx.program.sabotage_kind = "matrix_ops:dim_mismatch"
        m1 = ctx.fresh("mxbad1")
        m2 = ctx.fresh("mxbad2")
        return [
            f"{pad}{m1} := matrix[2, 3]int{{1, 2, 3, 4, 5, 6}}",
            f"{pad}{m2} := matrix[2, 2]int{{1, 2, 3, 4}}",
            f"{pad}_ = {m1} * {m2}",
        ]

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
        elif chosen == Feature.DOWNCAST:
            lines.extend(_gen_downcast_stmt(ctx, scope, indent))
        elif chosen == Feature.OPTIONAL_OK:
            lines.extend(_gen_optional_ok_stmt(ctx, scope, indent))
        elif chosen == Feature.SOA:
            lines.extend(_gen_soa_stmt(ctx, scope, indent))
        elif chosen == Feature.PARAPOLY:
            lines.extend(_gen_parapoly_stmt(ctx, scope, indent))
        elif chosen == Feature.WHEN_TAGS:
            lines.extend(_gen_when_tags_stmt(ctx, scope, indent))
        elif chosen == Feature.BIT_FIELD:
            lines.extend(_gen_bit_field_stmt(ctx, scope, indent))
        elif chosen == Feature.OR_RETURN:
            lines.extend(_gen_or_return_stmt(ctx, scope, indent))
        elif chosen == Feature.UNION_SWITCH:
            lines.extend(_gen_union_switch_stmt(ctx, scope, indent))
        elif chosen == Feature.USING_DISTINCT:
            lines.extend(_gen_using_distinct_stmt(ctx, scope, indent))
        elif chosen == Feature.PROC_GROUP:
            lines.extend(_gen_proc_group_stmt(ctx, scope, indent))
        elif chosen == Feature.DEFER_CF:
            lines.extend(_gen_defer_cf_stmt(ctx, scope, indent))
        elif chosen == Feature.WHERE_SIMD:
            lines.extend(_gen_where_simd_stmt(ctx, scope, indent))
        elif chosen == Feature.ARRAY_PROG:
            lines.extend(_gen_array_prog_stmt(ctx, scope, indent))
        elif chosen == Feature.MATRIX_OPS:
            lines.extend(_gen_matrix_ops_stmt(ctx, scope, indent))
    return lines


def _sabotage_candidates(features: Feature) -> list[Feature]:
    supported = (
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
    )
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
