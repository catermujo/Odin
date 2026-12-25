#+build arm64
package test_core_simd

import "base:intrinsics"
import "core:simd"
import arm "core:simd/arm"
import "core:testing"

@(test, enable_target_feature = "neon")
test_arm_narrow :: proc(t: ^testing.T) {
	s16 := arm.int16x8_t{-10, 0, 1, 127, 128, 255, 256, 32767}
	testing.expect_value(t, simd.to_array(arm.vqmovun_s16(s16)), [8]u8{0, 0, 1, 127, 128, 255, 255, 255})
	testing.expect_value(t, simd.to_array(arm.vqmovn_s16(s16)),  [8]i8{-10, 0, 1, 127, 127, 127, 127, 127})

	u16v := arm.uint16x8_t{0, 1, 127, 255, 256, 1000, 65534, 65535}
	testing.expect_value(t, simd.to_array(arm.vqmovn_u16(u16v)), [8]u8{0, 1, 127, 255, 255, 255, 255, 255})

	s32 := arm.int32x4_t{-5, 42, 32767, 70000}
	testing.expect_value(t, simd.to_array(arm.vqmovun_s32(s32)), [4]u16{0, 42, 32767, 65535})
	testing.expect_value(t, simd.to_array(arm.vqmovn_s32(s32)),  [4]i16{-5, 42, 32767, 32767})

	u32v := arm.uint32x4_t{0, 123, 65535, 999999}
	testing.expect_value(t, simd.to_array(arm.vqmovn_u32(u32v)), [4]u16{0, 123, 65535, 65535})
}

@(test, enable_target_feature = "dotprod,i8mm")
test_arm_dotprod_i8mm :: proc(t: ^testing.T) {
	if !intrinsics.has_target_feature("dotprod,i8mm") {
		return
	}
	a_s8 := arm.int8x8_t{1, 2, 3, 4, -1, -2, -3, -4}
	b_s8 := arm.int8x8_t{5, 6, 7, 8, 2, 2, 2, 2}
	acc2 := arm.int32x2_t{10, 20}
	testing.expect_value(t, simd.to_array(arm.vdot_s32(acc2, a_s8, b_s8)), [2]i32{10 + 5 + 12 + 21 + 32, 20 - 2 - 4 - 6 - 8})

	a_u8 := arm.uint8x8_t{1, 2, 3, 4, 200, 1, 0, 2}
	b_u8 := arm.uint8x8_t{2, 2, 2, 2, 1, 10, 5, 3}
	uacc2 := arm.uint32x2_t{0, 5}
	testing.expect_value(t, simd.to_array(arm.vdot_u32(uacc2, a_u8, b_u8)), [2]u32{20, 5 + 200 + 10 + 0 + 6})

	a_s16 := arm.int8x16_t{1, 2, 3, 4, 5, 6, 7, 8, -1, -1, -1, -1, 10, 0, 0, 0}
	b_s16 := arm.int8x16_t{1, 1, 1, 1, 2, 2, 2, 2, 3, 4, 5, 6, -2, 5, 5, 5}
	acc4 := arm.int32x4_t{0, 0, 0, 0}
	testing.expect_value(t, simd.to_array(arm.vdotq_s32(acc4, a_s16, b_s16)), [4]i32{10, 52, -18, -20})

	au16 := arm.uint8x16_t{255, 1, 2, 3, 10, 20, 30, 40, 1, 2, 3, 4, 5, 6, 7, 8}
	bs16 := arm.int8x16_t{-1, 10, 2, -3, 1, 1, 1, -1, 2, 2, 2, 2, -1, -1, -1, -1}
	testing.expect_value(t, simd.to_array(arm.vusdotq_s32(acc4, au16, bs16)), [4]i32{-250, 20, 20, -26})

	aus := arm.uint8x8_t{250, 2, 3, 4, 1, 1, 1, 1}
	bss := arm.int8x8_t{-1, 5, 2, -1, 10, 20, 30, 40}
	testing.expect_value(t, simd.to_array(arm.vusdot_s32(acc2, aus, bss)), [2]i32{10 - 250 + 10 + 6 - 4, 20 + 100})

	// usmmlaq: 2x8 u8 row-major * (2x8 i8 transposed = 8x2) -> 2x2 i32
	m_a := arm.uint8x16_t{1, 2, 3, 4, 0, 0, 0, 0,  2, 0, 1, 0, 0, 0, 0, 0}
	m_b := arm.int8x16_t{1, 1, 1, 1, 0, 0, 0, 0,   2, -1, 3, 0, 0, 0, 0, 0}
	testing.expect_value(t, simd.to_array(arm.vusmmlaq_s32(acc4, m_a, m_b)), [4]i32{10, 9, 3, 7})
}
