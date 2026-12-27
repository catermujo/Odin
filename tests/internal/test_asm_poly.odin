#+build arm64
package test_internal

import "core:testing"

// 1. Type-polymorphic asm template with `$V` scratches (`t0, t1: V`)
asm_poly_add_sub :: asm(a, b: $V) -> (r: V) [
	t0, t1: V,
] {
	sqadd t0, a, b
	sqsub t1, a, b
	sqadd r, t0, t1
}

// 2. `when size_of(V) == ...` and `when V == #simd[4]i16`
asm_poly_when_size :: asm(a, b: $V) -> (r: V) [
	t0: V,
] {
	when size_of(V) == 8 {
		sqadd t0, a, b
		sqadd r, t0, b
	} else when size_of(V) == 16 {
		sqsub t0, a, b
		sqsub r, t0, b
	}
}

asm_poly_when_type :: asm(a, b: $V) -> (r: V) [
	k: V,
] {
	when V == #simd[4]i16 {
		movi k, 3
		add r, a, b
		add r, r, k
	} else when V == #simd[8]i16 {
		movi k, 7
		add r, a, b
		add r, r, k
	}
}

// 3. `$V` macro with forwarded caller `$` imm in a combined `when`
asm_poly_shift_when :: asm(a: $V, $ROUND: bool) -> (r: V) {
	when size_of(V) == 8 && ROUND {
		srshr r, a, 1
	} else when size_of(V) == 8 {
		sshr r, a, 1
	} else when ROUND {
		srshr r, a, 2
	} else {
		sshr r, a, 2
	}
}

// 4. Nested `$V` macro-in-macro
asm_poly_nested_inner :: asm(a, b: $V) -> (r: V) [t: V] {
	sqadd t, a, b
	sqadd r, t, a
}

asm_poly_nested_outer :: asm(a, b: $V) -> (r: V) [t0, t1: V] {
	t0 = asm_poly_nested_inner(a, b)
	t1 = asm_poly_when_size(t0, b)
	r = asm_poly_add_sub(t0, t1)
}

// 5. Concrete outer asm templates expanding `$V` macros
asm_poly_outer_4h :: asm(x, y: #simd[4]i16) -> (r: #simd[4]i16) [t: #simd[4]i16] {
	t = asm_poly_nested_outer(x, y)
	r = asm_poly_when_type(t, y)
}

asm_poly_outer_8h :: asm(x, y: #simd[8]i16) -> (r: #simd[8]i16) [t: #simd[8]i16] {
	t = asm_poly_nested_outer(x, y)
	r = asm_poly_when_type(t, y)
}

asm_poly_outer_fwd_4h :: asm(x: #simd[4]i16, $ROUND: bool) -> (r: #simd[4]i16) {
	r = asm_poly_shift_when(x, ROUND)
}

asm_poly_outer_fwd_8h :: asm(x: #simd[8]i16, $ROUND: bool) -> (r: #simd[8]i16) {
	r = asm_poly_shift_when(x, ROUND)
}

// 6. `$V: typeid` and `p: [^]$T` direct Odin calls
asm_poly_typeid_add :: asm($V: typeid, a, b: V) -> (r: V) {
	sqadd r, a, b
}

asm_poly_ptr_ld1_add1 :: asm(p: [^]$T) -> (r: #simd[4]T) [k: #simd[4]T] {
	ld1 r, [p]
	when T == i16 {
		movi k, 1
		add r, r, k
	} else when T == i32 {
		movi k, 10
		add r, r, k
	}
}

// 7. >64 non-view decls (80 scratches coalescing cleanly)
asm_80_scratches :: asm(x: u64) -> (r: u64) [
	s00, s01, s02, s03, s04, s05, s06, s07, s08, s09: u64,
	s10, s11, s12, s13, s14, s15, s16, s17, s18, s19: u64,
	s20, s21, s22, s23, s24, s25, s26, s27, s28, s29: u64,
	s30, s31, s32, s33, s34, s35, s36, s37, s38, s39: u64,
	s40, s41, s42, s43, s44, s45, s46, s47, s48, s49: u64,
	s50, s51, s52, s53, s54, s55, s56, s57, s58, s59: u64,
	s60, s61, s62, s63, s64, s65, s66, s67, s68, s69: u64,
	s70, s71, s72, s73, s74, s75, s76, s77, s78, s79: u64,
] {
	add s00, x, 1;   add s01, s00, 1; add s02, s01, 1; add s03, s02, 1; add s04, s03, 1
	add s05, s04, 1; add s06, s05, 1; add s07, s06, 1; add s08, s07, 1; add s09, s08, 1
	add s10, s09, 1; add s11, s10, 1; add s12, s11, 1; add s13, s12, 1; add s14, s13, 1
	add s15, s14, 1; add s16, s15, 1; add s17, s16, 1; add s18, s17, 1; add s19, s18, 1
	add s20, s19, 1; add s21, s20, 1; add s22, s21, 1; add s23, s22, 1; add s24, s23, 1
	add s25, s24, 1; add s26, s25, 1; add s27, s26, 1; add s28, s27, 1; add s29, s28, 1
	add s30, s29, 1; add s31, s30, 1; add s32, s31, 1; add s33, s32, 1; add s34, s33, 1
	add s35, s34, 1; add s36, s35, 1; add s37, s36, 1; add s38, s37, 1; add s39, s38, 1
	add s40, s39, 1; add s41, s40, 1; add s42, s41, 1; add s43, s42, 1; add s44, s43, 1
	add s45, s44, 1; add s46, s45, 1; add s47, s46, 1; add s48, s47, 1; add s49, s48, 1
	add s50, s49, 1; add s51, s50, 1; add s52, s51, 1; add s53, s52, 1; add s54, s53, 1
	add s55, s54, 1; add s56, s55, 1; add s57, s56, 1; add s58, s57, 1; add s59, s58, 1
	add s60, s59, 1; add s61, s60, 1; add s62, s61, 1; add s63, s62, 1; add s64, s63, 1
	add s65, s64, 1; add s66, s65, 1; add s67, s66, 1; add s68, s67, 1; add s69, s68, 1
	add s70, s69, 1; add s71, s70, 1; add s72, s71, 1; add s73, s72, 1; add s74, s73, 1
	add s75, s74, 1; add s76, s75, 1; add s77, s76, 1; add s78, s77, 1; add s79, s78, 1
	mov r, s79
}

@(test)
test_asm_poly_direct_calls :: proc(t: ^testing.T) {
	a4: #simd[4]i16 = {10, 20, -10, -20}
	b4: #simd[4]i16 = {3, 4, 5, 6}
	a8: #simd[8]i16 = {1, 2, 3, 4, -5, -6, -7, -8}
	b8: #simd[8]i16 = {2, 2, 2, 2, 1, 1, 1, 1}

	// Direct `$V` calls with scratches
	testing.expect_value(t, transmute([4]i16)asm_poly_add_sub(a4, b4), [4]i16{20, 40, -20, -40})
	testing.expect_value(t, transmute([8]i16)asm_poly_add_sub(a8, b8), [8]i16{2, 4, 6, 8, -10, -12, -14, -16})

	// Direct `$V` calls with `when size_of(V) == ...`
	testing.expect_value(t, transmute([4]i16)asm_poly_when_size(a4, b4), [4]i16{16, 28, 0, -8})
	testing.expect_value(t, transmute([8]i16)asm_poly_when_size(a8, b8), [8]i16{-3, -2, -1, 0, -7, -8, -9, -10})

	// Direct `$V` calls with `when V == #simd[...]`
	testing.expect_value(t, transmute([4]i16)asm_poly_when_type(a4, b4), [4]i16{16, 27, -2, -11})
	testing.expect_value(t, transmute([8]i16)asm_poly_when_type(a8, b8), [8]i16{10, 11, 12, 13, 3, 2, 1, 0})

	// Nested `$V` macro-in-macro called directly from Odin
	// 4h: t0 = 2*a + b, t1 = t0 + 2*b = 2*a + 3*b, r = 2*t0 = 4*a + 2*b
	testing.expect_value(t, transmute([4]i16)asm_poly_nested_outer(a4, b4), [4]i16{46, 88, -30, -68})
	// 8h: t0 = 2*a + b, t1 = t0 - 2*b = 2*a - b, r = 2*t0 = 4*a + 2*b
	testing.expect_value(t, transmute([8]i16)asm_poly_nested_outer(a8, b8), [8]i16{8, 12, 16, 20, -18, -22, -26, -30})

	// `$V: typeid` direct calls
	testing.expect_value(t, transmute([4]i16)asm_poly_typeid_add(#simd[4]i16, a4, b4), [4]i16{13, 24, -5, -14})
	testing.expect_value(t, transmute([8]i16)asm_poly_typeid_add(#simd[8]i16, a8, b8), [8]i16{3, 4, 5, 6, -4, -5, -6, -7})

	// `p: [^]$T` direct calls
	src16 := [4]i16{10, 20, 30, 40}
	src32 := [4]i32{1, 2, 3, 4}
	testing.expect_value(t, transmute([4]i16)asm_poly_ptr_ld1_add1(raw_data(src16[:])), [4]i16{11, 21, 31, 41})
	testing.expect_value(t, transmute([4]i32)asm_poly_ptr_ld1_add1(raw_data(src32[:])), [4]i32{11, 12, 13, 14})
}

@(test)
test_asm_poly_macro_expansion :: proc(t: ^testing.T) {
	a4: #simd[4]i16 = {10, 20, -10, -20}
	b4: #simd[4]i16 = {3, 4, 5, 6}
	a8: #simd[8]i16 = {1, 2, 3, 4, -5, -6, -7, -8}
	b8: #simd[8]i16 = {2, 2, 2, 2, 1, 1, 1, 1}

	testing.expect_value(t, transmute([4]i16)asm_poly_outer_4h(a4, b4), [4]i16{52, 95, -22, -59})
	testing.expect_value(t, transmute([8]i16)asm_poly_outer_8h(a8, b8), [8]i16{17, 21, 25, 29, -10, -14, -18, -22})

	s4: #simd[4]i16 = {3, 5, -3, -5}
	testing.expect_value(t, transmute([4]i16)asm_poly_outer_fwd_4h(s4, true),  [4]i16{2, 3, -1, -2})
	testing.expect_value(t, transmute([4]i16)asm_poly_outer_fwd_4h(s4, false), [4]i16{1, 2, -2, -3})

	s8: #simd[8]i16 = {6, 7, 8, 9, -6, -7, -8, -9}
	testing.expect_value(t, transmute([8]i16)asm_poly_outer_fwd_8h(s8, true),  [8]i16{2, 2, 2, 2, -1, -2, -2, -2})
	testing.expect_value(t, transmute([8]i16)asm_poly_outer_fwd_8h(s8, false), [8]i16{1, 1, 2, 2, -2, -2, -2, -3})
}

@(test)
test_asm_80_scratches :: proc(t: ^testing.T) {
	testing.expect_value(t, asm_80_scratches(100), u64(180))
}

// `#simd[4]$T` element-polymorphic vectors (direct call, macro, scratch, `when T == i16`)
asm_poly_simd4_elem :: asm(a, b: #simd[4]$T) -> (r: #simd[4]T) [
	tmp: #simd[4]T,
] {
	when T == i16 {
		sqadd tmp, a, b
		mov r, tmp
	} else {
		uqadd tmp, a, b
		mov r, tmp
	}
}

asm_poly_simd4_outer_i16 :: asm(a, b: #simd[4]i16) -> (r: #simd[4]i16) {
	r = asm_poly_simd4_elem(a, b)
}

asm_poly_simd4_outer_u16 :: asm(a, b: #simd[4]u16) -> (r: #simd[4]u16) {
	r = asm_poly_simd4_elem(a, b)
}

@(test)
test_asm_poly_simd_elem :: proc(t: ^testing.T) {
	si: #simd[4]i16 = {30000, -30000, 10, -5}
	bi: #simd[4]i16 = {10000, -10000, 20, -6}
	testing.expect_value(t, transmute([4]i16)asm_poly_simd4_elem(si, bi),      [4]i16{32767, -32768, 30, -11})
	testing.expect_value(t, transmute([4]i16)asm_poly_simd4_outer_i16(si, bi), [4]i16{32767, -32768, 30, -11})

	su: #simd[4]u16 = {60000, 10, 0, 65535}
	bu: #simd[4]u16 = {10000, 20, 5, 1}
	testing.expect_value(t, transmute([4]u16)asm_poly_simd4_elem(su, bu),      [4]u16{65535, 30, 5, 65535})
	testing.expect_value(t, transmute([4]u16)asm_poly_simd4_outer_u16(su, bu), [4]u16{65535, 30, 5, 65535})
}
