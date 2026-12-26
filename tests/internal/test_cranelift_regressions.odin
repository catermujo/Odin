package test_internal

import "base:intrinsics"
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
