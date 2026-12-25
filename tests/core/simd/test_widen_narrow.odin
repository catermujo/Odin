package test_core_simd

import "core:simd"
import "core:testing"

@(test)
test_simd_widen_narrow :: proc(t: ^testing.T) {
	// saturating_cast: signed -> unsigned narrowing
	s16_vals := #simd[8]i16{-100, -1, 0, 127, 128, 255, 256, 32767}
	u8_sat := simd.saturating_cast(#simd[8]u8, s16_vals)
	testing.expect_value(t, simd.to_array(u8_sat), [8]u8{0, 0, 0, 127, 128, 255, 255, 255})

	// saturating_cast: signed -> signed narrowing
	i8_sat := simd.saturating_cast(#simd[8]i8, s16_vals)
	testing.expect_value(t, simd.to_array(i8_sat), [8]i8{-100, -1, 0, 127, 127, 127, 127, 127})

	// saturating_cast: unsigned -> unsigned narrowing
	u16_vals := #simd[8]u16{0, 1, 255, 256, 1000, 65535, 42, 128}
	u8_usat := simd.saturating_cast(#simd[8]u8, u16_vals)
	testing.expect_value(t, simd.to_array(u8_usat), [8]u8{0, 1, 255, 255, 255, 255, 42, 128})

	// saturating_cast: unsigned -> signed narrowing
	i8_usat := simd.saturating_cast(#simd[8]i8, u16_vals)
	testing.expect_value(t, simd.to_array(i8_usat), [8]i8{0, 1, 127, 127, 127, 127, 42, 127})

	// saturating_cast: i32 -> u8 and same-width signed/unsigned
	s32_vals := #simd[4]i32{-50, 0, 200, 500}
	testing.expect_value(t, simd.to_array(simd.saturating_cast(#simd[4]u8, s32_vals)), [4]u8{0, 0, 200, 255})
	testing.expect_value(t, simd.to_array(simd.saturating_cast(#simd[4]u32, s32_vals)), [4]u32{0, 0, 200, 500})
	u32_big := #simd[4]u32{0, 100, 2147483647, 4000000000}
	testing.expect_value(t, simd.to_array(simd.saturating_cast(#simd[4]i32, u32_big)), [4]i32{0, 100, 2147483647, 2147483647})

	// narrow_saturating: two #simd[4]i32 -> #simd[8]u16
	lo := #simd[4]i32{-10, 0, 30000, 70000}
	hi := #simd[4]i32{1, 65535, 65536, -1}
	n16 := simd.narrow_saturating(#simd[8]u16, lo, hi)
	testing.expect_value(t, simd.to_array(n16), [8]u16{0, 0, 30000, 65535, 1, 65535, 65535, 0})

	// widen_lo / widen_hi
	wlo := simd.widen_lo(#simd[4]i32, s16_vals)
	whi := simd.widen_hi(#simd[4]i32, s16_vals)
	testing.expect_value(t, simd.to_array(wlo), [4]i32{-100, -1, 0, 127})
	testing.expect_value(t, simd.to_array(whi), [4]i32{128, 255, 256, 32767})

	// widening_mul / widening_add / widening_sub
	a := #simd[4]u8{200, 100, 255, 0}
	b := #simd[4]u8{200, 200, 2, 255}
	testing.expect_value(t, simd.to_array(simd.widening_mul(#simd[4]u16, a, b)), [4]u16{40000, 20000, 510, 0})
	testing.expect_value(t, simd.to_array(simd.widening_add(#simd[4]u16, a, b)), [4]u16{400, 300, 257, 255})
	testing.expect_value(t, simd.to_array(simd.widening_sub(#simd[4]i16, a, b)), [4]i16{0, -100, 253, -255})
}
