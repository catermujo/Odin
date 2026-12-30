package test_internal

import "base:intrinsics"
import "core:slice"
import "core:strings"
import "core:testing"

@(private = "file")
CR_Color :: [4]f32

@(private = "file")
CR_WHITE :: CR_Color{1, 2, 3, 4}

@(private = "file")
cr_default_quad_colors :: proc(colors: [4]CR_Color = CR_WHITE) -> [4]CR_Color {
	return colors
}

@(private = "file")
cr_global_quad_colors: [4]CR_Color = CR_WHITE

@(test)
test_cranelift_nested_array_compound_broadcast :: proc(t: ^testing.T) {
	want := [4]CR_Color{
		{1, 2, 3, 4},
		{1, 2, 3, 4},
		{1, 2, 3, 4},
		{1, 2, 3, 4},
	}
	testing.expect_value(t, cr_default_quad_colors(), want)
	direct: [4]CR_Color = CR_WHITE
	testing.expect_value(t, direct, want)
	testing.expect_value(t, cr_global_quad_colors, want)
}

@(private = "file")
cr_read_context_user_index :: proc() -> int {
	return context.user_index
}

@(private = "file")
cr_context_in_switch :: proc(tag: int) -> (inside, after: int) {
	saved := context.user_index
	switch tag {
	case 0:
		context.user_index = saved + 10
		inside = cr_read_context_user_index()
	case 1:
		inside = cr_read_context_user_index()
	case:
		context.user_index = saved + 20
		inside = cr_read_context_user_index()
	}
	after = cr_read_context_user_index()
	return inside, after
}

@(private = "file")
cr_context_in_if :: proc(flag: bool) -> (inside, after: int) {
	saved := context.user_index
	if flag {
		context.user_index = saved + 30
		inside = cr_read_context_user_index()
	} else {
		inside = cr_read_context_user_index()
	}
	after = cr_read_context_user_index()
	return inside, after
}

@(test)
test_cranelift_context_branch_dominance :: proc(t: ^testing.T) {
	context.user_index = 7

	in0, af0 := cr_context_in_switch(0)
	testing.expect_value(t, in0, 17)
	testing.expect_value(t, af0, 7)

	in1, af1 := cr_context_in_switch(1)
	testing.expect_value(t, in1, 7)
	testing.expect_value(t, af1, 7)

	in2, af2 := cr_context_in_switch(2)
	testing.expect_value(t, in2, 27)
	testing.expect_value(t, af2, 7)

	it, at := cr_context_in_if(true)
	testing.expect_value(t, it, 37)
	testing.expect_value(t, at, 7)

	if_, af_ := cr_context_in_if(false)
	testing.expect_value(t, if_, 7)
	testing.expect_value(t, af_, 7)
}

@(private = "file")
cr_dirty_stack :: proc() {
	buf: [64]u8
	for i in 0..<len(buf) {
		buf[i] = 0xA5
	}
	_ = buf
}

@(private = "file")
cr_check_bool_vec_eq_false :: proc(a, b: #simd[4]f32) -> bool {
	return (#simd[4]bool)(intrinsics.simd_lanes_gt(a, b)) == false
}

@(private = "file")
cr_check_bool_vec_eq_true :: proc(a, b: #simd[4]f32) -> bool {
	return (#simd[4]bool)(intrinsics.simd_lanes_gt(a, b)) == true
}

@(test)
test_cranelift_bool_conversion_and_simd_bool_broadcast :: proc(t: ^testing.T) {
	cr_dirty_stack()

	v := (#simd[4]bool)(intrinsics.simd_lanes_gt(#simd[4]f32{5, 0, 5, 0}, #simd[4]f32{1, 1, 1, 1}))
	testing.expect_value(t, transmute([4]u8)v, [4]u8{1, 0, 1, 0})

	testing.expect_value(t, cr_check_bool_vec_eq_true({5, 5, 5, 5}, {1, 1, 1, 1}), true)
	testing.expect_value(t, cr_check_bool_vec_eq_false({0, 0, 0, 0}, {1, 1, 1, 1}), true)
	testing.expect_value(t, cr_check_bool_vec_eq_false({5, 0, 0, 0}, {1, 1, 1, 1}), false)

	b16_t := (#simd[16]bool)(intrinsics.simd_lanes_gt((#simd[16]u8)(5), (#simd[16]u8)(1)))
	b16_f := (#simd[16]bool)(intrinsics.simd_lanes_gt((#simd[16]u8)(0), (#simd[16]u8)(1)))
	testing.expect_value(t, b16_t == true, true)
	testing.expect_value(t, b16_f == false, true)
	testing.expect_value(t, transmute([16]u8)b16_t, [16]u8{0..=15 = 1})

	n256: u32 = 256
	nall: u32 = 0xFFFFFFFF
	testing.expect_value(t, bool(n256), true)
	testing.expect_value(t, bool(nall), true)
	testing.expect_value(t, transmute(u8)bool(nall), u8(1))

	dirty_byte: u8 = 255
	dirty_bool := transmute(bool)dirty_byte
	testing.expect_value(t, dirty_bool == true, true)
	testing.expect_value(t, dirty_bool != false, true)
}

@(test)
test_cranelift_saturating_and_simd_saturating :: proc(t: ^testing.T) {
	// Scalar signed boundaries (unsigned tested via existing paths too).
	testing.expect_value(t, intrinsics.saturating_add(i8(120), i8(20)), i8(127))
	testing.expect_value(t, intrinsics.saturating_add(i8(-120), i8(-20)), i8(-128))
	testing.expect_value(t, intrinsics.saturating_sub(i8(0), i8(-128)), i8(127))
	testing.expect_value(t, intrinsics.saturating_sub(i8(-128), i8(1)), i8(-128))
	testing.expect_value(t, intrinsics.saturating_sub(i8(127), i8(-128)), i8(127))
	testing.expect_value(t, intrinsics.saturating_add(i32(max(i32) - 5), i32(10)), max(i32))
	testing.expect_value(t, intrinsics.saturating_sub(i32(min(i32) + 5), i32(10)), min(i32))
	testing.expect_value(t, intrinsics.saturating_add(i64(max(i64) - 1), i64(5)), max(i64))
	testing.expect_value(t, intrinsics.saturating_sub(i64(min(i64) + 1), i64(5)), min(i64))
	testing.expect_value(t, intrinsics.saturating_add(u8(255), u8(1)), u8(255))
	testing.expect_value(t, intrinsics.saturating_sub(u8(0), u8(1)), u8(0))

	// Native 128-bit SIMD vectors.
	{
		a := #simd[16]u8{255, 200, 0, 10, 128, 254, 1, 0, 50, 255, 100, 0, 127, 128, 255, 1}
		b := #simd[16]u8{1, 100, 1, 5, 128, 1, 255, 0, 200, 255, 155, 255, 128, 127, 0, 255}
		add_got := transmute([16]u8)intrinsics.simd_saturating_add(a, b)
		sub_got := transmute([16]u8)intrinsics.simd_saturating_sub(a, b)
		add_want := [16]u8{255, 255, 1, 15, 255, 255, 255, 0, 250, 255, 255, 255, 255, 255, 255, 255}
		sub_want := [16]u8{254, 100, 0, 5, 0, 253, 0, 0, 0, 0, 0, 0, 0, 1, 255, 0}
		testing.expect_value(t, add_got, add_want)
		testing.expect_value(t, sub_got, sub_want)
	}
	{
		a := #simd[16]i8{127, -128, -128, 0, 127, -128, 100, -100, 50, -50, 127, -128, 10, -10, 0, -1}
		b := #simd[16]i8{1, -1, -128, -128, -128, 1, 50, -50, 60, -60, 127, 127, -5, 5, 127, -128}
		add_got := transmute([16]i8)intrinsics.simd_saturating_add(a, b)
		sub_got := transmute([16]i8)intrinsics.simd_saturating_sub(a, b)
		add_want := [16]i8{127, -128, -128, -128, -1, -127, 127, -128, 110, -110, 127, -1, 5, -5, 127, -128}
		sub_want := [16]i8{126, -127, 0, 127, 127, -128, 50, -50, -10, 10, 0, -128, 15, -15, -127, 127}
		testing.expect_value(t, add_got, add_want)
		testing.expect_value(t, sub_got, sub_want)
	}
	{
		a := #simd[8]i16{max(i16), min(i16), 0, max(i16), 30000, -30000, 10, -10}
		b := #simd[8]i16{1, -1, min(i16), min(i16), 10000, -10000, 5, 20}
		testing.expect_value(t, transmute([8]i16)intrinsics.simd_saturating_add(a, b), [8]i16{max(i16), min(i16), min(i16), -1, max(i16), min(i16), 15, 10})
		testing.expect_value(t, transmute([8]i16)intrinsics.simd_saturating_sub(a, b), [8]i16{max(i16) - 1, min(i16) + 1, max(i16), max(i16), 20000, -20000, 5, -30})
	}
	{
		a := #simd[4]i32{max(i32), min(i32), 0, 100}
		b := #simd[4]i32{10, -10, min(i32), -200}
		testing.expect_value(t, transmute([4]i32)intrinsics.simd_saturating_add(a, b), [4]i32{max(i32), min(i32), min(i32), -100})
		testing.expect_value(t, transmute([4]i32)intrinsics.simd_saturating_sub(a, b), [4]i32{max(i32) - 10, min(i32) + 10, max(i32), 300})
	}
	{
		a := #simd[2]i64{max(i64), min(i64)}
		b := #simd[2]i64{5, -5}
		testing.expect_value(t, transmute([2]i64)intrinsics.simd_saturating_add(a, b), [2]i64{max(i64), min(i64)})
		testing.expect_value(t, transmute([2]i64)intrinsics.simd_saturating_sub(a, b), [2]i64{max(i64) - 5, min(i64) + 5})
	}
	{
		a := #simd[2]u64{max(u64), 0}
		b := #simd[2]u64{5, 5}
		testing.expect_value(t, transmute([2]u64)intrinsics.simd_saturating_add(a, b), [2]u64{max(u64), 5})
		testing.expect_value(t, transmute([2]u64)intrinsics.simd_saturating_sub(a, b), [2]u64{max(u64) - 5, 0})
	}

	// Non-128-bit SIMD vectors (per-lane fallback path).
	{
		a := #simd[4]i8{127, -128, 0, -128}
		b := #simd[4]i8{1, -1, -128, 1}
		testing.expect_value(t, transmute([4]i8)intrinsics.simd_saturating_add(a, b), [4]i8{127, -128, -128, -127})
		testing.expect_value(t, transmute([4]i8)intrinsics.simd_saturating_sub(a, b), [4]i8{126, -127, 127, -128})
	}
	{
		a := #simd[8]u8{255, 0, 200, 10, 128, 254, 1, 0}
		b := #simd[8]u8{1, 1, 100, 20, 128, 2, 255, 0}
		testing.expect_value(t, transmute([8]u8)intrinsics.simd_saturating_add(a, b), [8]u8{255, 1, 255, 30, 255, 255, 255, 0})
		testing.expect_value(t, transmute([8]u8)intrinsics.simd_saturating_sub(a, b), [8]u8{254, 0, 100, 0, 0, 252, 0, 0})
	}
	{
		a := #simd[32]u8{0 = 255, 1 = 0, 15 = 200, 16 = 250, 31 = 3}
		b := #simd[32]u8{0 = 10, 1 = 5, 15 = 100, 16 = 20, 31 = 9}
		ag := transmute([32]u8)intrinsics.simd_saturating_add(a, b)
		sg := transmute([32]u8)intrinsics.simd_saturating_sub(a, b)
		testing.expect_value(t, ag[0], u8(255))
		testing.expect_value(t, ag[1], u8(5))
		testing.expect_value(t, ag[15], u8(255))
		testing.expect_value(t, ag[16], u8(255))
		testing.expect_value(t, ag[31], u8(12))
		testing.expect_value(t, sg[0], u8(245))
		testing.expect_value(t, sg[1], u8(0))
		testing.expect_value(t, sg[15], u8(100))
		testing.expect_value(t, sg[16], u8(230))
		testing.expect_value(t, sg[31], u8(0))
	}
}

@(test)
test_cranelift_fused_mul_add_scalar_and_simd :: proc(t: ^testing.T) {
	// Proves single-rounding FMA: (1 + 2^-23)*(1 - 2^-23) - 1 == -2^-46 (not 0.0).
	f32_p: f32 = 1.0 + 1.0 / f32(1 << 23)
	f32_m: f32 = 1.0 - 1.0 / f32(1 << 23)
	f32_want: f32 = -1.0 / f32(1 << 23) / f32(1 << 23)
	testing.expect_value(t, intrinsics.fused_mul_add(f32_p, f32_m, f32(-1.0)), f32_want)

	f64_p: f64 = 1.0 + 1.0 / f64(u64(1) << 52)
	f64_m: f64 = 1.0 - 1.0 / f64(u64(1) << 52)
	f64_want: f64 = -1.0 / f64(u64(1) << 52) / f64(u64(1) << 52)
	testing.expect_value(t, intrinsics.fused_mul_add(f64_p, f64_m, f64(-1.0)), f64_want)

	// f16 scalar and vector.
	testing.expect_value(t, intrinsics.fused_mul_add(f16(2.0), f16(3.0), f16(4.0)), f16(10.0))
	h8 := transmute([8]f16)intrinsics.fused_mul_add(#simd[8]f16{1, 2, 3, 4, 5, 6, 7, 8}, (#simd[8]f16)(2.0), (#simd[8]f16)(1.0))
	testing.expect_value(t, h8, [8]f16{3, 5, 7, 9, 11, 13, 15, 17})

	// Native 128-bit #simd[4]f32 & #simd[2]f64.
	v4 := transmute([4]f32)intrinsics.fused_mul_add(
		#simd[4]f32{f32_p, 2, -3, 0.5},
		#simd[4]f32{f32_m, 4, 5, 8},
		#simd[4]f32{-1.0, 1, 2, -1},
	)
	testing.expect_value(t, v4, [4]f32{f32_want, 9, -13, 3})

	d2 := transmute([2]f64)intrinsics.fused_mul_add(
		#simd[2]f64{f64_p, 3.0},
		#simd[2]f64{f64_m, 7.0},
		#simd[2]f64{-1.0, 4.0},
	)
	testing.expect_value(t, d2, [2]f64{f64_want, 25.0})

	// Non-128-bit #simd[8]f32 & #simd[4]f64 (per-lane path).
	v8 := transmute([8]f32)intrinsics.fused_mul_add(
		#simd[8]f32{f32_p, 1, 2, 3, 4, 5, 6, 7},
		#simd[8]f32{f32_m, 2, 2, 2, 2, 2, 2, 2},
		#simd[8]f32{-1.0, 10, 10, 10, 10, 10, 10, 10},
	)
	testing.expect_value(t, v8, [8]f32{f32_want, 12, 14, 16, 18, 20, 22, 24})

	d4 := transmute([4]f64)intrinsics.fused_mul_add(
		#simd[4]f64{f64_p, 1, 2, 3},
		#simd[4]f64{f64_m, 3, 3, 3},
		#simd[4]f64{-1.0, 1, 2, 3},
	)
	testing.expect_value(t, d4, [4]f64{f64_want, 4, 8, 12})
}

@(test)
test_cranelift_simd_unary_neg_and_bnot :: proc(t: ^testing.T) {
	// Scalar f16 negation.
	h_s: f16 = 3.5
	testing.expect_value(t, -h_s, f16(-3.5))
	testing.expect_value(t, transmute(u16)(-f16(0.0)), u16(0x8000))

	// Native 128-bit vectors.
	testing.expect_value(t, transmute([4]f32)(-#simd[4]f32{1, -2, 3.5, -0.25}), [4]f32{-1, 2, -3.5, 0.25})
	testing.expect_value(t, transmute([8]f16)(-#simd[8]f16{1, -2, 3, -4, 5, -6, 7, -8}), [8]f16{-1, 2, -3, 4, -5, 6, -7, 8})
	testing.expect_value(t, transmute([4]i32)(~#simd[4]i32{0, -1, 0x12345678, 0x0F0F0F0F}), [4]i32{-1, 0, ~i32(0x12345678), ~i32(0x0F0F0F0F)})

	// Non-128-bit vectors (the miscompiled path).
	testing.expect_value(
		t,
		transmute([8]f32)(-#simd[8]f32{1, 2, 3, 4, 5, 6, 7, 8}),
		[8]f32{-1, -2, -3, -4, -5, -6, -7, -8},
	)
	testing.expect_value(
		t,
		transmute([4]f64)(-#simd[4]f64{1.25, -2.5, 3.75, -4.0}),
		[4]f64{-1.25, 2.5, -3.75, 4.0},
	)
	testing.expect_value(
		t,
		transmute([4]f16)(-#simd[4]f16{1.0, -2.0, 3.5, -4.5}),
		[4]f16{-1.0, 2.0, -3.5, 4.5},
	)
	testing.expect_value(
		t,
		transmute([8]i32)(-#simd[8]i32{1, 2, 3, 4, 5, 6, 7, 8}),
		[8]i32{-1, -2, -3, -4, -5, -6, -7, -8},
	)
	testing.expect_value(
		t,
		transmute([4]i8)(-#simd[4]i8{1, -2, 127, -128}),
		[4]i8{-1, 2, -127, -128},
	)
	testing.expect_value(
		t,
		transmute([8]i32)(~#simd[8]i32{0, 1, -1, 0x55AA, 0x1234, -42, 7, 99}),
		[8]i32{-1, -2, 0, ~i32(0x55AA), ~i32(0x1234), 41, -8, -100},
	)
	{
		a := #simd[32]u8{0 = 0x00, 1 = 0xFF, 15 = 0x55, 16 = 0xAA, 31 = 0x0F}
		got := transmute([32]u8)(~a)
		testing.expect_value(t, got[0], u8(0xFF))
		testing.expect_value(t, got[1], u8(0x00))
		testing.expect_value(t, got[15], u8(0xAA))
		testing.expect_value(t, got[16], u8(0x55))
		testing.expect_value(t, got[31], u8(0xF0))
	}
}

@(test)
test_cranelift_simd_bitops_and_sqrt :: proc(t: ^testing.T) {
	// byte_swap across native and non-128-bit integer vectors.
	testing.expect_value(
		t,
		transmute([4]u32)intrinsics.byte_swap(#simd[4]u32{0x01020304, 0x05060708, 0x090A0B0C, 0x0D0E0F10}),
		[4]u32{0x04030201, 0x08070605, 0x0C0B0A09, 0x100F0E0D},
	)
	testing.expect_value(
		t,
		transmute([8]u32)intrinsics.byte_swap(#simd[8]u32{0x01020304, 0xAABBCCDD, 1, 2, 3, 4, 0x11223344, 0xFF0000EE}),
		[8]u32{0x04030201, 0xDDCCBBAA, 0x01000000, 0x02000000, 0x03000000, 0x04000000, 0x44332211, 0xEE0000FF},
	)
	testing.expect_value(
		t,
		transmute([8]u16)intrinsics.byte_swap(#simd[8]u16{0x0102, 0x0304, 0xAABB, 0x00FF, 0x1234, 0x5678, 0x0001, 0x8000}),
		[8]u16{0x0201, 0x0403, 0xBBAA, 0xFF00, 0x3412, 0x7856, 0x0100, 0x0080},
	)
	testing.expect_value(
		t,
		transmute([2]u64)intrinsics.byte_swap(#simd[2]u64{0x0102030405060708, 0x1122334455667788}),
		[2]u64{0x0807060504030201, 0x8877665544332211},
	)

	// Bit-count / reverse_bits scalar + native & wide vectors.
	testing.expect_value(t, intrinsics.count_zeros(u32(0x0000FFFF)), u32(16))
	testing.expect_value(t, intrinsics.count_zeros(u8(0x0F)), u8(4))
	v4 := #simd[4]u32{0, 1, 0x80000000, 0x0000000F}
	testing.expect_value(t, transmute([4]u32)intrinsics.count_ones(v4), [4]u32{0, 1, 1, 4})
	testing.expect_value(t, transmute([4]u32)intrinsics.count_zeros(v4), [4]u32{32, 31, 31, 28})
	testing.expect_value(t, transmute([4]u32)intrinsics.count_leading_zeros(v4), [4]u32{32, 31, 0, 28})
	testing.expect_value(t, transmute([4]u32)intrinsics.count_trailing_zeros(v4), [4]u32{32, 0, 31, 0})
	testing.expect_value(t, transmute([4]u32)intrinsics.reverse_bits(v4), [4]u32{0, 0x80000000, 1, 0xF0000000})

	v8 := #simd[8]u32{0, 1, 2, 4, 8, 0xF, 0xFFFFFFFF, 0x80000001}
	testing.expect_value(t, transmute([8]u32)intrinsics.count_ones(v8), [8]u32{0, 1, 1, 1, 1, 4, 32, 2})
	testing.expect_value(t, transmute([8]u32)intrinsics.count_zeros(v8), [8]u32{32, 31, 31, 31, 31, 28, 0, 30})
	testing.expect_value(t, transmute([8]u32)intrinsics.count_leading_zeros(v8), [8]u32{32, 31, 30, 29, 28, 28, 0, 0})
	testing.expect_value(t, transmute([8]u32)intrinsics.count_trailing_zeros(v8), [8]u32{32, 0, 1, 2, 3, 0, 0, 0})
	testing.expect_value(t, transmute([8]u32)intrinsics.reverse_bits(v8), [8]u32{0, 0x80000000, 0x40000000, 0x20000000, 0x10000000, 0xF0000000, 0xFFFFFFFF, 0x80000001})

	// sqrt scalar (including f16) and native / wide / f16 vectors.
	testing.expect_value(t, intrinsics.sqrt(f16(16.0)), f16(4.0))
	testing.expect_value(t, intrinsics.sqrt(f32(25.0)), f32(5.0))
	testing.expect_value(t, intrinsics.sqrt(f64(81.0)), f64(9.0))
	testing.expect_value(t, transmute([4]f32)intrinsics.sqrt(#simd[4]f32{0, 1, 4, 9}), [4]f32{0, 1, 2, 3})
	testing.expect_value(t, transmute([8]f32)intrinsics.sqrt(#simd[8]f32{0, 1, 4, 9, 16, 25, 36, 49}), [8]f32{0, 1, 2, 3, 4, 5, 6, 7})
	testing.expect_value(t, transmute([8]f16)intrinsics.sqrt(#simd[8]f16{0, 1, 4, 9, 16, 25, 36, 49}), [8]f16{0, 1, 2, 3, 4, 5, 6, 7})
	testing.expect_value(t, transmute([4]f64)intrinsics.sqrt(#simd[4]f64{1, 4, 9, 16}), [4]f64{1, 2, 3, 4})
}

@(private = "file")
cr_iter_string_ptr :: proc(sp: ^string, rev: bool) -> (runes: [dynamic]rune, offsets: [dynamic]int) {
	if rev {
		#reverse for r, off in sp {
			append(&runes, r)
			append(&offsets, off)
		}
	} else {
		for r, off in sp {
			append(&runes, r)
			append(&offsets, off)
		}
	}
	return
}

@(private = "file")
cr_iter_slice_ptr :: proc(sp: ^[]int, rev: bool) -> (vals: [dynamic]int, idxs: [dynamic]int) {
	if rev {
		#reverse for v, i in sp {
			append(&vals, v)
			append(&idxs, i)
		}
	} else {
		for v, i in sp {
			append(&vals, v)
			append(&idxs, i)
		}
	}
	return
}

@(test)
test_cranelift_range_pointer_deref :: proc(t: ^testing.T) {
	// Pointer to string (forward, reverse, UTF-8 multi-byte).
	s := "aé1"
	{
		rs, offs := cr_iter_string_ptr(&s, false)
		defer delete(rs)
		defer delete(offs)
		testing.expect(t, slice.equal(rs[:], []rune{'a', 'é', '1'}))
		testing.expect(t, slice.equal(offs[:], []int{0, 1, 3}))
	}
	{
		rs, offs := cr_iter_string_ptr(&s, true)
		defer delete(rs)
		defer delete(offs)
		testing.expect(t, slice.equal(rs[:], []rune{'1', 'é', 'a'}))
		testing.expect(t, slice.equal(offs[:], []int{3, 1, 0}))
	}

	// strings.fields_iterator iterates `for r, offset in s` where s is ^string.
	{
		rest := "pose 1"
		w0, ok0 := strings.fields_iterator(&rest)
		w1, ok1 := strings.fields_iterator(&rest)
		_, ok2 := strings.fields_iterator(&rest)
		testing.expect_value(t, ok0, true)
		testing.expect_value(t, w0, "pose")
		testing.expect_value(t, ok1, true)
		testing.expect_value(t, w1, "1")
		testing.expect_value(t, ok2, false)
	}
	{
		rest := "  foo\tbar  "
		w0, ok0 := strings.fields_iterator(&rest)
		w1, ok1 := strings.fields_iterator(&rest)
		_, ok2 := strings.fields_iterator(&rest)
		testing.expect_value(t, ok0, true)
		testing.expect_value(t, w0, "foo")
		testing.expect_value(t, ok1, true)
		testing.expect_value(t, w1, "bar")
		testing.expect_value(t, ok2, false)
	}

	// Pointer to slice (forward, reverse).
	sl := []int{10, 20, 30}
	{
		vs, idxs := cr_iter_slice_ptr(&sl, false)
		defer delete(vs)
		defer delete(idxs)
		testing.expect(t, slice.equal(vs[:], []int{10, 20, 30}))
		testing.expect(t, slice.equal(idxs[:], []int{0, 1, 2}))
	}
	{
		vs, idxs := cr_iter_slice_ptr(&sl, true)
		defer delete(vs)
		defer delete(idxs)
		testing.expect(t, slice.equal(vs[:], []int{30, 20, 10}))
		testing.expect(t, slice.equal(idxs[:], []int{2, 1, 0}))
	}
}

@(private = "file")
CR_Base_Move :: struct {
	x, y: f32,
}

@(private = "file")
CR_Distinct_Move :: distinct CR_Base_Move

@(private = "file")
CR_Move_Event :: union {
	CR_Base_Move,
	CR_Distinct_Move,
}

@(private = "file")
CR_Grad_Stop :: struct {
	pos:   f32,
	color: [4]f32,
}

@(private = "file")
CR_Grad_Style :: struct {
	speed: f32,
	stops: [dynamic; 8]CR_Grad_Stop,
}

@(private = "file")
CR_Big_Sret :: struct {
	data: [4096]u8,
	tag:  int,
}

@(private = "file")
cr_make_big_sret :: proc(tag: int) -> (out: CR_Big_Sret) {
	out.tag = tag
	out.data[0] = u8(tag & 0xff)
	out.data[4095] = u8((tag * 3) & 0xff)
	return
}

@(test)
test_cranelift_unary_neg_complex_quat_matrix :: proc(t: ^testing.T) {
	c64: complex64 = complex(f32(2.5), f32(-4.0))
	nc64 := -c64
	testing.expect_value(t, real(nc64), f32(-2.5))
	testing.expect_value(t, imag(nc64), f32(4.0))

	c128: complex128 = complex(f64(-1.25), f64(3.5))
	nc128 := -c128
	testing.expect_value(t, real(nc128), f64(1.25))
	testing.expect_value(t, imag(nc128), f64(-3.5))
	prod := (-c128) * complex(f64(2.0), f64(0.0))
	testing.expect_value(t, real(prod), f64(2.5))
	testing.expect_value(t, imag(prod), f64(-7.0))

	q128: quaternion128 = quaternion(w = f32(1.0), x = f32(-2.0), y = f32(3.0), z = f32(-4.0))
	nq128 := -q128
	testing.expect_value(t, real(nq128), f32(-1.0))
	testing.expect_value(t, imag(nq128), f32(2.0))
	testing.expect_value(t, jmag(nq128), f32(-3.0))
	testing.expect_value(t, kmag(nq128), f32(4.0))

	m := matrix[2, 2]f32{
		1, -2,
		-3, 4,
	}
	nm := -m
	testing.expect_value(t, nm[0, 0], f32(-1))
	testing.expect_value(t, nm[0, 1], f32(2))
	testing.expect_value(t, nm[1, 0], f32(3))
	testing.expect_value(t, nm[1, 1], f32(-4))
}

@(test)
test_cranelift_distinct_const_union_and_maybe_fixed_cap :: proc(t: ^testing.T) {
	ev: CR_Move_Event = CR_Distinct_Move(CR_Base_Move{12.0, 34.0})
	dm, is_distinct := ev.(CR_Distinct_Move)
	testing.expect_value(t, is_distinct, true)
	testing.expect_value(t, dm.x, f32(12.0))
	testing.expect_value(t, dm.y, f32(34.0))

	g := CR_Grad_Style{speed = 1.5}
	append(&g.stops, CR_Grad_Stop{0.0, {1, 0, 0, 1}})
	append(&g.stops, CR_Grad_Stop{1.0, {0, 0, 1, 1}})
	mg: Maybe(CR_Grad_Style) = g
	g2, ok := mg.?
	testing.expect_value(t, ok, true)
	testing.expect_value(t, g2.speed, f32(1.5))
	testing.expect_value(t, len(g2.stops), 2)
	if len(g2.stops) == 2 {
		testing.expect_value(t, g2.stops[0].pos, f32(0.0))
		testing.expect_value(t, g2.stops[1].pos, f32(1.0))
	}
}

@(test)
test_cranelift_multipointer_neg_u32_and_range_lit_and_sret :: proc(t: ^testing.T) {
	buf := [16]u8{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}
	p := raw_data(&buf)[10:]
	dist: u32 = 5
	q := p[-dist:]
	testing.expect_value(t, q[0], u8(5))

	ranged := [4]int{0 ..= 2 = 7, 3 = 9}
	testing.expect_value(t, ranged, [4]int{7, 7, 7, 9})

	a := cr_make_big_sret(19)
	testing.expect_value(t, a.tag, 19)
	testing.expect_value(t, a.data[0], u8(19))
	testing.expect_value(t, a.data[4095], u8(57))

	anon := proc(v: int) -> CR_Big_Sret {
		r: CR_Big_Sret
		r.tag = v
		r.data[0] = u8(v)
		return r
	}
	b := anon(42)
	testing.expect_value(t, b.tag, 42)
	testing.expect_value(t, b.data[0], u8(42))
}
