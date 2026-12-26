#+build arm64
package test_internal

import "core:testing"

ASM_MACRO_USE_ADD :: true
ASM_MACRO_USE_SUB :: false
ASM_MACRO_MODE    :: 2

// 1. Grouped scratch/spec declarations
asm_grouped_scratch_neon :: asm(a, b: #simd[8]i16) -> (r: #simd[8]i16) [
	t0, t1, t2, t3: #simd[8]i16,
] {
	sqadd t0, a, b
	sqsub t1, a, b
	sqadd t2, t0, t1
	sqsub t3, t0, t1
	sqadd r, t2, t3
}

asm_grouped_mixed_specs :: asm(x, y: u64) -> (r: u64) [
	x -> r,
	t0, t1: u64,
] {
	add t0, r, y
	add t1, t0, 3
	add r, t1, 5
}

asm_grouped_views :: asm(x: u64) -> (r: u32) [
	a, b: u32 = x,
] {
	add r, a, b
}

@(test)
test_asm_grouped_specs :: proc(t: ^testing.T) {
	a: #simd[8]i16 = {10, 20, 30, 40, -10, -20, 30000, -30000}
	b: #simd[8]i16 = {1, 2, 3, 4, 5, 6, 10000, -10000}
	got := asm_grouped_scratch_neon(a, b)
	sa := transmute([8]i16)a
	sb := transmute([8]i16)b
	sg := transmute([8]i16)got
	sadd :: proc(x, y: i16) -> i16 {
		s := i32(x) + i32(y)
		if s > 32767 { return 32767 }
		if s < -32768 { return -32768 }
		return i16(s)
	}
	ssub :: proc(x, y: i16) -> i16 {
		s := i32(x) - i32(y)
		if s > 32767 { return 32767 }
		if s < -32768 { return -32768 }
		return i16(s)
	}
	for i in 0..<8 {
		t0 := sadd(sa[i], sb[i])
		t1 := ssub(sa[i], sb[i])
		t2 := sadd(t0, t1)
		t3 := ssub(t0, t1)
		want := sadd(t2, t3)
		testing.expect_value(t, sg[i], want)
	}

	testing.expect_value(t, asm_grouped_mixed_specs(10, 20), u64(38))
	testing.expect_value(t, asm_grouped_views(u64(0x1_0000_0007)), u32(14))
}

// 2. `when <const_cond> { ... } else { ... }` inside asm bodies
asm_when_pkg_const :: asm(a, b: u64) -> (r: u64) {
	when ASM_MACRO_USE_ADD {
		add r, a, b
	} else {
		sub r, a, b
	}
}

asm_when_else_when_nested :: asm(a: u64) -> (r: u64) {
	when ASM_MACRO_USE_SUB {
		not_a_real_mnemonic r, a
	} else when ASM_MACRO_MODE == 1 {
		add r, a, 100
	} else when ASM_MACRO_MODE == 2 {
		when ODIN_ARCH == .arm64 {
			add r, a, 42
		} else {
			also_not_a_mnemonic r, a
		}
	} else {
		add r, a, 999
	}
}

asm_when_param_bool :: asm(a: #simd[8]i16, $ROUND: bool) -> (r: #simd[8]i16) {
	when ROUND {
		srshr r, a, 3
	} else {
		sshr r, a, 3
	}
}

asm_when_param_chain :: asm(a: u64, $MODE: int, $EXTRA: bool) -> (r: u64) {
	when MODE == 0 {
		mov r, a
	} else when MODE == 1 {
		when EXTRA {
			add r, a, 11
		} else {
			add r, a, 1
		}
	} else {
		add r, a, 20
	}
}

asm_when_param_same_label :: asm(a: u64, $FAST: bool) -> (r: u64) {
	when FAST {
		mov r, a
		cbz r, .done
		add r, r, 10
	.done:
		nop
	} else {
		mov r, a
		cbz r, .done
		add r, r, 1
	.done:
		nop
	}
}

@(test)
test_asm_when_blocks :: proc(t: ^testing.T) {
	testing.expect_value(t, asm_when_pkg_const(7, 5), u64(12))
	testing.expect_value(t, asm_when_else_when_nested(8), u64(50))

	v: #simd[8]i16 = {4, 5, 7, 8, -4, -5, -7, -8}
	got_round := transmute([8]i16)asm_when_param_bool(v, true)
	got_trunc := transmute([8]i16)asm_when_param_bool(v, false)
	testing.expect_value(t, got_round, [8]i16{1, 1, 1, 1, 0, -1, -1, -1})
	testing.expect_value(t, got_trunc, [8]i16{0, 0, 0, 1, -1, -1, -1, -1})

	testing.expect_value(t, asm_when_param_chain(5, 0, false), u64(5))
	testing.expect_value(t, asm_when_param_chain(5, 1, false), u64(6))
	testing.expect_value(t, asm_when_param_chain(5, 1, true), u64(16))
	testing.expect_value(t, asm_when_param_chain(5, 2, true), u64(25))

	testing.expect_value(t, asm_when_param_same_label(0, true), u64(0))
	testing.expect_value(t, asm_when_param_same_label(3, true), u64(13))
	testing.expect_value(t, asm_when_param_same_label(0, false), u64(0))
	testing.expect_value(t, asm_when_param_same_label(3, false), u64(4))
}

// 3. Composable inlined asm macros
asm_macro_add_shift :: asm(a: #simd[8]i16, $SHIFT: uint, $ROUND: bool) -> (r: #simd[8]i16) {
	when ROUND {
		srshr r, a, SHIFT
	} else {
		sshr r, a, SHIFT
	}
}

asm_macro_butterfly_i16 :: asm(a, b: #simd[8]i16) [
	tmp: #simd[8]i16,
] {
	mov tmp, a
	sqadd a, a, b
	sqsub b, tmp, b
}

asm_macro_minmax_u8 :: asm(a, b: #simd[16]u8) -> (lo, hi: #simd[16]u8) {
	umin lo, a, b
	umax hi, a, b
}

asm_macro_countdown :: asm(n: u64) -> (r: u64) [c: u64] {
	mov c, n
	mov r, 0
.loop:
	cbz c, .end
	add r, r, c
	sub c, c, 1
	b .loop
.end:
	nop
}

asm_macro_leaf :: asm(x: u64, $K: u64) -> (r: u64) {
	add r, x, K
}

asm_macro_mid :: asm(x: u64, $K: u64) -> (r: u64) [t: u64] {
	t = asm_macro_leaf(x, K)
	lsl r, t, 1
}

asm_macro_outer_nested :: asm(x: u64) -> (r: u64) {
	r = asm_macro_mid(x, 3)
}

asm_macro_outer_dual_labels :: asm(a, b: u64) -> (r: u64) [r0, r1: u64] {
	r0 = asm_macro_countdown(a)
	r1 = asm_macro_countdown(b)
	add r, r0, r1
}

asm_macro_outer_neon :: asm(x, y: #simd[8]i16) -> (out_a, out_b: #simd[8]i16) [
	a, b: #simd[8]i16,
] {
	mov a, x
	mov b, y
	asm_macro_butterfly_i16(a, b)
	out_a = asm_macro_add_shift(a, 1, true)
	out_b = asm_macro_add_shift(b, 1, false)
}

asm_macro_outer_multi_ret :: asm(a, b: #simd[16]u8) -> (sum_lo, sum_hi: #simd[16]u8) [
	lo, hi, c1, c2: #simd[16]u8,
] {
	lo, hi = asm_macro_minmax_u8(a, b)
	movi c1, 1
	movi c2, 2
	add sum_lo, lo, c1
	add sum_hi, hi, c2
}

asm_macro_forward_when :: asm(a: #simd[8]i16, $ROUND: bool) -> (r: #simd[8]i16) {
	r = asm_macro_add_shift(a, 2, ROUND)
}

asm_macro_view_helper :: asm(x: u64) -> (r: u32) [xv: u32 = x] {
	add r, xv, 10
}

asm_macro_view_caller :: asm(v: u64) -> (r: u32) {
	r = asm_macro_view_helper(v)
}

asm_macro_tied_inc :: asm(a: u64, $K: u64) -> (r: u64) [a -> r] {
	add r, a, K
}

asm_macro_tied_caller :: asm(x: u64) -> (r: u64) [x -> r] {
	r = asm_macro_tied_inc(r, 7)
}

asm_macro_min_i64_check :: asm($K: i64) -> (r: i64) {
	when K == min(i64) {
		mov r, K
	} else {
		mov r, 0
	}
}

asm_macro_min_i64_caller :: asm() -> (r: i64) {
	r = asm_macro_min_i64_check(min(i64))
}

@(test)
test_asm_macro_composition :: proc(t: ^testing.T) {
	// Nested 3-level macro call
	testing.expect_value(t, asm_macro_outer_nested(4), u64(14))

	// Same macro with internal labels called twice (label freshening)
	testing.expect_value(t, asm_macro_outer_dual_labels(4, 5), u64(10 + 15))

	// Real ARM64 NEON: grouped scratch + macro butterfly + macro with `when`
	x: #simd[8]i16 = {10, 20, -10, -20, 3, 5, 7, 9}
	y: #simd[8]i16 = {3, 1, 3, 1, 2, 2, 2, 2}
	oa, ob := asm_macro_outer_neon(x, y)
	got_a := transmute([8]i16)oa
	got_b := transmute([8]i16)ob
	testing.expect_value(t, got_a, [8]i16{7, 11, -3, -9, 3, 4, 5, 6})
	testing.expect_value(t, got_b, [8]i16{3, 9, -7, -11, 0, 1, 2, 3})

	// Multi-output macro
	u: #simd[16]u8 = {1, 20, 3, 40, 5, 60, 7, 80, 9, 100, 11, 120, 13, 140, 15, 160}
	w: #simd[16]u8 = {10, 2, 30, 4, 50, 6, 70, 8, 90, 10, 110, 12, 130, 14, 150, 16}
	slo, shi := asm_macro_outer_multi_ret(u, w)
	g_lo := transmute([16]u8)slo
	g_hi := transmute([16]u8)shi
	for i in 0..<16 {
		su := (transmute([16]u8)u)[i]
		sw := (transmute([16]u8)w)[i]
		testing.expect_value(t, g_lo[i], min(su, sw) + 1)
		testing.expect_value(t, g_hi[i], max(su, sw) + 2)
	}

	// Forwarding caller's `$` param into callee macro's `when`
	fv: #simd[8]i16 = {5, 6, 7, -5, -6, -7, 0, 2}
	testing.expect_value(t, transmute([8]i16)asm_macro_forward_when(fv, true),  [8]i16{1, 2, 2, -1, -1, -2, 0, 1})
	testing.expect_value(t, transmute([8]i16)asm_macro_forward_when(fv, false), [8]i16{1, 1, 1, -2, -2, -2, 0, 0})

	// Width-view & tied macro parameters
	testing.expect_value(t, asm_macro_view_caller(u64(0x1_0000_0005)), u32(15))
	testing.expect_value(t, asm_macro_tied_caller(10), u64(17))

	// min(i64) constant passed to signed `$` immediate macro parameter
	testing.expect_value(t, asm_macro_min_i64_caller(), min(i64))
}
