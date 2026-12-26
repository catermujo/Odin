package test_internal

import "base:intrinsics"
import "core:simd"
import "core:testing"

@(private = "file")
dsp_mul_widen_i8 :: #force_no_inline proc(a, b: #simd[8]i8) -> #simd[8]i16 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_mul_widen_u8 :: #force_no_inline proc(a, b: #simd[8]u8) -> #simd[8]u16 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_mul_widen_i16 :: #force_no_inline proc(a, b: #simd[4]i16) -> #simd[4]i32 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_mul_widen_u16 :: #force_no_inline proc(a, b: #simd[4]u16) -> #simd[4]u32 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_mul_widen_i32 :: #force_no_inline proc(a, b: #simd[2]i32) -> #simd[2]i64 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_mul_widen_u32 :: #force_no_inline proc(a, b: #simd[2]u32) -> #simd[2]u64 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_mul_widen_i8x16 :: #force_no_inline proc(a, b: #simd[16]i8) -> #simd[16]i16 {
	return intrinsics.simd_mul_widen(a, b)
}

@(private = "file")
dsp_madd_widen_i8 :: #force_no_inline proc(acc: #simd[8]i16, a, b: #simd[8]i8) -> #simd[8]i16 {
	return intrinsics.simd_madd_widen(acc, a, b)
}

@(private = "file")
dsp_madd_widen_u8 :: #force_no_inline proc(acc: #simd[8]u16, a, b: #simd[8]u8) -> #simd[8]u16 {
	return intrinsics.simd_madd_widen(acc, a, b)
}

@(private = "file")
dsp_madd_widen_i16 :: #force_no_inline proc(acc: #simd[4]i32, a, b: #simd[4]i16) -> #simd[4]i32 {
	return intrinsics.simd_madd_widen(acc, a, b)
}

@(private = "file")
dsp_madd_widen_u16 :: #force_no_inline proc(acc: #simd[4]u32, a, b: #simd[4]u16) -> #simd[4]u32 {
	return intrinsics.simd_madd_widen(acc, a, b)
}

@(private = "file")
dsp_madd_widen_i32 :: #force_no_inline proc(acc: #simd[2]i64, a, b: #simd[2]i32) -> #simd[2]i64 {
	return intrinsics.simd_madd_widen(acc, a, b)
}

@(private = "file")
dsp_madd_widen_u32 :: #force_no_inline proc(acc: #simd[2]u64, a, b: #simd[2]u32) -> #simd[2]u64 {
	return intrinsics.simd_madd_widen(acc, a, b)
}

@(private = "file")
dsp_shr_round_i8_1 :: #force_no_inline proc(a: #simd[16]i8) -> #simd[16]i8 {
	return intrinsics.simd_shr_round(a, 1)
}

@(private = "file")
dsp_shr_round_i8_7 :: #force_no_inline proc(a: #simd[16]i8) -> #simd[16]i8 {
	return intrinsics.simd_shr_round(a, 7)
}

@(private = "file")
dsp_shr_round_u8_1 :: #force_no_inline proc(a: #simd[16]u8) -> #simd[16]u8 {
	return intrinsics.simd_shr_round(a, 1)
}

@(private = "file")
dsp_shr_round_u8_7 :: #force_no_inline proc(a: #simd[16]u8) -> #simd[16]u8 {
	return intrinsics.simd_shr_round(a, 7)
}

@(private = "file")
dsp_shr_round_i16_4 :: #force_no_inline proc(a: #simd[8]i16) -> #simd[8]i16 {
	return intrinsics.simd_shr_round(a, 4)
}

@(private = "file")
dsp_shr_round_i16_15 :: #force_no_inline proc(a: #simd[8]i16) -> #simd[8]i16 {
	return intrinsics.simd_shr_round(a, 15)
}

@(private = "file")
dsp_shr_round_u16_15 :: #force_no_inline proc(a: #simd[8]u16) -> #simd[8]u16 {
	return intrinsics.simd_shr_round(a, 15)
}

@(private = "file")
dsp_shr_round_i32_31 :: #force_no_inline proc(a: #simd[4]i32) -> #simd[4]i32 {
	return intrinsics.simd_shr_round(a, 31)
}

@(private = "file")
dsp_shr_round_u32_31 :: #force_no_inline proc(a: #simd[4]u32) -> #simd[4]u32 {
	return intrinsics.simd_shr_round(a, 31)
}

@(private = "file")
dsp_shr_round_i64_63 :: #force_no_inline proc(a: #simd[2]i64) -> #simd[2]i64 {
	return intrinsics.simd_shr_round(a, 63)
}

@(private = "file")
dsp_shr_round_u64_63 :: #force_no_inline proc(a: #simd[2]u64) -> #simd[2]u64 {
	return intrinsics.simd_shr_round(a, 63)
}

@(private = "file")
dsp_narrow_i16_i8 :: #force_no_inline proc(a: #simd[8]i16) -> #simd[8]i8 {
	return intrinsics.simd_narrow_sat(a, i8)
}

@(private = "file")
dsp_narrow_i16_u8 :: #force_no_inline proc(a: #simd[8]i16) -> #simd[8]u8 {
	return intrinsics.simd_narrow_sat(a, u8)
}

@(private = "file")
dsp_narrow_u16_u8 :: #force_no_inline proc(a: #simd[8]u16) -> #simd[8]u8 {
	return intrinsics.simd_narrow_sat(a, u8)
}

@(private = "file")
dsp_narrow_i32_i16 :: #force_no_inline proc(a: #simd[4]i32) -> #simd[4]i16 {
	return intrinsics.simd_narrow_sat(a, i16)
}

@(private = "file")
dsp_narrow_i32_u16 :: #force_no_inline proc(a: #simd[4]i32) -> #simd[4]u16 {
	return intrinsics.simd_narrow_sat(a, u16)
}

@(private = "file")
dsp_narrow_u32_u16 :: #force_no_inline proc(a: #simd[4]u32) -> #simd[4]u16 {
	return intrinsics.simd_narrow_sat(a, u16)
}

@(private = "file")
dsp_narrow_i64_i32 :: #force_no_inline proc(a: #simd[2]i64) -> #simd[2]i32 {
	return intrinsics.simd_narrow_sat(a, i32)
}

@(private = "file")
dsp_narrow_i64_u32 :: #force_no_inline proc(a: #simd[2]i64) -> #simd[2]u32 {
	return intrinsics.simd_narrow_sat(a, u32)
}

@(private = "file")
dsp_narrow_u64_u32 :: #force_no_inline proc(a: #simd[2]u64) -> #simd[2]u32 {
	return intrinsics.simd_narrow_sat(a, u32)
}

@(private = "file")
dsp_narrow_i16x16_i8 :: #force_no_inline proc(a: #simd[16]i16) -> #simd[16]i8 {
	return intrinsics.simd_narrow_sat(a, i8)
}

@(private = "file")
dsp_narrow_i16x16_u8 :: #force_no_inline proc(a: #simd[16]i16) -> #simd[16]u8 {
	return intrinsics.simd_narrow_sat(a, u8)
}

@(private = "file")
dsp_narrow_u16x16_u8 :: #force_no_inline proc(a: #simd[16]u16) -> #simd[16]u8 {
	return intrinsics.simd_narrow_sat(a, u8)
}

@(private = "file")
dsp_table_lookup :: #force_no_inline proc(tbl, idx: #simd[16]u8) -> #simd[16]u8 {
	return intrinsics.simd_table_lookup(tbl, idx)
}

@(private = "file")
ref_shr_round_signed :: proc(x: i64, s: u64) -> i64 {
	xi := i128(x)
	return i64((xi >> s) + ((xi >> (s - 1)) & 1))
}

@(private = "file")
ref_shr_round_unsigned :: proc(x: u64, s: u64) -> u64 {
	xu := u128(x)
	return u64((xu >> s) + ((xu >> (s - 1)) & 1))
}

@(test)
simd_dsp_mul_widen :: proc(t: ^testing.T) {
	{
		a := #simd[8]i8{min(i8), min(i8), max(i8), -1, 0, 1, -12, 100}
		b := #simd[8]i8{min(i8), max(i8), max(i8), -1, 42, -1, 11, -3}
		r := simd.to_array(dsp_mul_widen_i8(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<8 {
			testing.expect_value(t, r[i], i16(aa[i]) * i16(ba[i]))
		}
	}
	{
		a := #simd[8]u8{0, 1, 255, 128, 200, 17, 255, 127}
		b := #simd[8]u8{0, 255, 255, 2, 150, 13, 1, 128}
		r := simd.to_array(dsp_mul_widen_u8(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<8 {
			testing.expect_value(t, r[i], u16(aa[i]) * u16(ba[i]))
		}
	}
	{
		a := #simd[4]i16{min(i16), min(i16), max(i16), -12345}
		b := #simd[4]i16{min(i16), max(i16), max(i16), 23456}
		r := simd.to_array(dsp_mul_widen_i16(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<4 {
			testing.expect_value(t, r[i], i32(aa[i]) * i32(ba[i]))
		}
	}
	{
		a := #simd[4]u16{0, 1, max(u16), 50000}
		b := #simd[4]u16{max(u16), max(u16), max(u16), 40000}
		r := simd.to_array(dsp_mul_widen_u16(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<4 {
			testing.expect_value(t, r[i], u32(aa[i]) * u32(ba[i]))
		}
	}
	{
		a := #simd[2]i32{min(i32), max(i32)}
		b := #simd[2]i32{min(i32), min(i32)}
		r := simd.to_array(dsp_mul_widen_i32(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<2 {
			testing.expect_value(t, r[i], i64(aa[i]) * i64(ba[i]))
		}
	}
	{
		a := #simd[2]u32{max(u32), 0x8000_0001}
		b := #simd[2]u32{max(u32), 0x7FFF_FFFF}
		r := simd.to_array(dsp_mul_widen_u32(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<2 {
			testing.expect_value(t, r[i], u64(aa[i]) * u64(ba[i]))
		}
	}
	{
		// 128-bit input vector splits across smull/smull2 on ARM64.
		a := #simd[16]i8{-128, -100, -50, -1, 0, 1, 50, 127, -128, 127, -64, 64, -3, 3, -99, 99}
		b := #simd[16]i8{-128, 2, -3, 127, 99, -128, 5, 127, 127, -128, -64, 64, 7, -7, -99, 99}
		r := simd.to_array(dsp_mul_widen_i8x16(a, b))
		aa, ba := simd.to_array(a), simd.to_array(b)
		for i in 0..<16 {
			testing.expect_value(t, r[i], i16(aa[i]) * i16(ba[i]))
		}
	}
	{
		// Non-NEON width fallback.
		a := #simd[4]i8{min(i8), max(i8), -1, 10}
		b := #simd[4]i8{max(i8), max(i8), 50, -20}
		r := simd.to_array(intrinsics.simd_mul_widen(a, b))
		testing.expect_value(t, r[0], i16(min(i8)) * i16(max(i8)))
		testing.expect_value(t, r[1], i16(max(i8)) * i16(max(i8)))
		testing.expect_value(t, r[2], i16(-50))
		testing.expect_value(t, r[3], i16(-200))
	}
}

@(test)
simd_dsp_madd_widen :: proc(t: ^testing.T) {
	{
		acc := #simd[8]i16{-1000, 1000, 0, min(i16), max(i16), 5, -5, 300}
		a := #simd[8]i8{min(i8), max(i8), min(i8), 10, -10, -7, 7, 127}
		b := #simd[8]i8{max(i8), max(i8), min(i8), 20, 20, 8, -8, -2}
		r := simd.to_array(dsp_madd_widen_i8(acc, a, b))
		ca, aa, ba := simd.to_array(acc), simd.to_array(a), simd.to_array(b)
		for i in 0..<8 {
			testing.expect_value(t, r[i], ca[i] + i16(aa[i]) * i16(ba[i]))
		}
	}
	{
		acc := #simd[8]u16{0, 500, 100, 10, 20, 30, 40, 50}
		a := #simd[8]u8{0, 255, 200, 1, 2, 3, 254, 128}
		b := #simd[8]u8{255, 255, 300 % 256, 255, 200, 100, 255, 255}
		r := simd.to_array(dsp_madd_widen_u8(acc, a, b))
		ca, aa, ba := simd.to_array(acc), simd.to_array(a), simd.to_array(b)
		for i in 0..<8 {
			testing.expect_value(t, r[i], ca[i] + u16(aa[i]) * u16(ba[i]))
		}
	}
	{
		acc := #simd[4]i32{10, -10, 1_000_000, -1_000_000}
		a := #simd[4]i16{min(i16), max(i16), -20000, 20000}
		b := #simd[4]i16{max(i16), max(i16), 30000, -30000}
		r := simd.to_array(dsp_madd_widen_i16(acc, a, b))
		ca, aa, ba := simd.to_array(acc), simd.to_array(a), simd.to_array(b)
		for i in 0..<4 {
			testing.expect_value(t, r[i], ca[i] + i32(aa[i]) * i32(ba[i]))
		}
	}
	{
		acc := #simd[4]u32{0, 1000, 123456, 7}
		a := #simd[4]u16{max(u16), 50000, 1000, 65534}
		b := #simd[4]u16{max(u16), 40000, 2000, 65535}
		r := simd.to_array(dsp_madd_widen_u16(acc, a, b))
		ca, aa, ba := simd.to_array(acc), simd.to_array(a), simd.to_array(b)
		for i in 0..<4 {
			testing.expect_value(t, r[i], ca[i] + u32(aa[i]) * u32(ba[i]))
		}
	}
	{
		acc := #simd[2]i64{100, -100}
		a := #simd[2]i32{min(i32), max(i32)}
		b := #simd[2]i32{max(i32), max(i32)}
		r := simd.to_array(dsp_madd_widen_i32(acc, a, b))
		ca, aa, ba := simd.to_array(acc), simd.to_array(a), simd.to_array(b)
		for i in 0..<2 {
			testing.expect_value(t, r[i], ca[i] + i64(aa[i]) * i64(ba[i]))
		}
	}
	{
		acc := #simd[2]u64{1, 1000}
		a := #simd[2]u32{max(u32), 0x1000_0000}
		b := #simd[2]u32{max(u32), 0x2000_0000}
		r := simd.to_array(dsp_madd_widen_u32(acc, a, b))
		ca, aa, ba := simd.to_array(acc), simd.to_array(a), simd.to_array(b)
		for i in 0..<2 {
			testing.expect_value(t, r[i], ca[i] + u64(aa[i]) * u64(ba[i]))
		}
	}
}

@(test)
simd_dsp_shr_round :: proc(t: ^testing.T) {
	{
		a := #simd[16]i8{-128, -127, -126, -65, -64, -63, -2, -1, 0, 1, 2, 63, 64, 65, 126, 127}
		aa := simd.to_array(a)
		r1 := simd.to_array(dsp_shr_round_i8_1(a))
		r7 := simd.to_array(dsp_shr_round_i8_7(a))
		for i in 0..<16 {
			testing.expect_value(t, r1[i], i8(ref_shr_round_signed(i64(aa[i]), 1)))
			testing.expect_value(t, r7[i], i8(ref_shr_round_signed(i64(aa[i]), 7)))
		}
	}
	{
		a := #simd[16]u8{0, 1, 2, 3, 63, 64, 65, 126, 127, 128, 129, 191, 192, 253, 254, 255}
		aa := simd.to_array(a)
		r1 := simd.to_array(dsp_shr_round_u8_1(a))
		r7 := simd.to_array(dsp_shr_round_u8_7(a))
		for i in 0..<16 {
			testing.expect_value(t, r1[i], u8(ref_shr_round_unsigned(u64(aa[i]), 1)))
			testing.expect_value(t, r7[i], u8(ref_shr_round_unsigned(u64(aa[i]), 7)))
		}
	}
	{
		a := #simd[8]i16{min(i16), min(i16) + 1, -16384, -16385, -1, 0, 16384, max(i16)}
		aa := simd.to_array(a)
		r4 := simd.to_array(dsp_shr_round_i16_4(a))
		r15 := simd.to_array(dsp_shr_round_i16_15(a))
		for i in 0..<8 {
			testing.expect_value(t, r4[i], i16(ref_shr_round_signed(i64(aa[i]), 4)))
			testing.expect_value(t, r15[i], i16(ref_shr_round_signed(i64(aa[i]), 15)))
		}
	}
	{
		a := #simd[8]u16{0, 1, 16383, 16384, 32767, 32768, max(u16) - 1, max(u16)}
		aa := simd.to_array(a)
		r15 := simd.to_array(dsp_shr_round_u16_15(a))
		for i in 0..<8 {
			testing.expect_value(t, r15[i], u16(ref_shr_round_unsigned(u64(aa[i]), 15)))
		}
	}
	{
		a := #simd[4]i32{min(i32), -(1 << 30) - 1, -(1 << 30), max(i32)}
		aa := simd.to_array(a)
		r31 := simd.to_array(dsp_shr_round_i32_31(a))
		for i in 0..<4 {
			testing.expect_value(t, r31[i], i32(ref_shr_round_signed(i64(aa[i]), 31)))
		}
	}
	{
		a := #simd[4]u32{0, (1 << 30) - 1, 1 << 30, max(u32)}
		aa := simd.to_array(a)
		r31 := simd.to_array(dsp_shr_round_u32_31(a))
		for i in 0..<4 {
			testing.expect_value(t, r31[i], u32(ref_shr_round_unsigned(u64(aa[i]), 31)))
		}
	}
	{
		a := #simd[2]i64{min(i64), max(i64)}
		aa := simd.to_array(a)
		r63 := simd.to_array(dsp_shr_round_i64_63(a))
		for i in 0..<2 {
			testing.expect_value(t, r63[i], ref_shr_round_signed(aa[i], 63))
		}
	}
	{
		a := #simd[2]u64{1 << 62, max(u64)}
		aa := simd.to_array(a)
		r63 := simd.to_array(dsp_shr_round_u64_63(a))
		for i in 0..<2 {
			testing.expect_value(t, r63[i], ref_shr_round_unsigned(aa[i], 63))
		}
	}
	{
		// Non-NEON width fallback.
		a := #simd[4]u8{0, 1, 254, 255}
		r := simd.to_array(intrinsics.simd_shr_round(a, 1))
		testing.expect_value(t, r[0], u8(0))
		testing.expect_value(t, r[1], u8(1))
		testing.expect_value(t, r[2], u8(127))
		testing.expect_value(t, r[3], u8(128))
	}
}

@(test)
simd_dsp_narrow_sat :: proc(t: ^testing.T) {
	{
		a := #simd[8]i16{min(i16), -129, -128, -1, 0, 127, 128, max(i16)}
		r := simd.to_array(dsp_narrow_i16_i8(a))
		testing.expect_value(t, r, [8]i8{-128, -128, -128, -1, 0, 127, 127, 127})
	}
	{
		a := #simd[8]i16{min(i16), -1, 0, 1, 127, 255, 256, max(i16)}
		r := simd.to_array(dsp_narrow_i16_u8(a))
		testing.expect_value(t, r, [8]u8{0, 0, 0, 1, 127, 255, 255, 255})
	}
	{
		a := #simd[8]u16{0, 1, 127, 254, 255, 256, 30000, max(u16)}
		r := simd.to_array(dsp_narrow_u16_u8(a))
		testing.expect_value(t, r, [8]u8{0, 1, 127, 254, 255, 255, 255, 255})
	}
	{
		a := #simd[4]i32{min(i32), -32769, 32768, max(i32)}
		r := simd.to_array(dsp_narrow_i32_i16(a))
		testing.expect_value(t, r, [4]i16{min(i16), min(i16), max(i16), max(i16)})
	}
	{
		a := #simd[4]i32{min(i32), -1, 65535, max(i32)}
		r := simd.to_array(dsp_narrow_i32_u16(a))
		testing.expect_value(t, r, [4]u16{0, 0, max(u16), max(u16)})
	}
	{
		a := #simd[4]u32{0, 65535, 65536, max(u32)}
		r := simd.to_array(dsp_narrow_u32_u16(a))
		testing.expect_value(t, r, [4]u16{0, max(u16), max(u16), max(u16)})
	}
	{
		a := #simd[2]i64{min(i64), max(i64)}
		r := simd.to_array(dsp_narrow_i64_i32(a))
		testing.expect_value(t, r, [2]i32{min(i32), max(i32)})
	}
	{
		a := #simd[2]i64{-1, i64(max(u32)) + 1}
		r := simd.to_array(dsp_narrow_i64_u32(a))
		testing.expect_value(t, r, [2]u32{0, max(u32)})
	}
	{
		a := #simd[2]u64{123, max(u64)}
		r := simd.to_array(dsp_narrow_u64_u32(a))
		testing.expect_value(t, r, [2]u32{123, max(u32)})
	}
	{
		// 256-bit input vectors split across sqxtn/sqxtn2, sqxtun/sqxtun2, uqxtn/uqxtn2.
		a := #simd[16]i16{-500, -129, -128, -127, -1, 0, 1, 127, 128, 255, 256, 300, -32768, 32767, 42, -42}
		rs := simd.to_array(dsp_narrow_i16x16_i8(a))
		ru := simd.to_array(dsp_narrow_i16x16_u8(a))
		testing.expect_value(t, rs, [16]i8{-128, -128, -128, -127, -1, 0, 1, 127, 127, 127, 127, 127, -128, 127, 42, -42})
		testing.expect_value(t, ru, [16]u8{0, 0, 0, 0, 0, 0, 1, 127, 128, 255, 255, 255, 0, 255, 42, 0})

		au := #simd[16]u16{0, 1, 127, 128, 254, 255, 256, 65535, 10, 20, 30, 40, 255, 256, 1000, 50000}
		ruu := simd.to_array(dsp_narrow_u16x16_u8(au))
		testing.expect_value(t, ruu, [16]u8{0, 1, 127, 128, 254, 255, 255, 255, 10, 20, 30, 40, 255, 255, 255, 255})
	}
	{
		// Non-NEON width fallback.
		a := #simd[4]i16{-200, -5, 50, 200}
		r := simd.to_array(intrinsics.simd_narrow_sat(a, i8))
		testing.expect_value(t, r, [4]i8{-128, -5, 50, 127})
	}
}

@(test)
simd_dsp_table_lookup :: proc(t: ^testing.T) {
	tbl := #simd[16]u8{
		0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
		0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
	}
	// Valid indices (including 0 and 15).
	idx_valid := #simd[16]u8{15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}
	r_valid := simd.to_array(dsp_table_lookup(tbl, idx_valid))
	testing.expect_value(t, r_valid, [16]u8{
		0x1F, 0x1E, 0x1D, 0x1C, 0x1B, 0x1A, 0x19, 0x18,
		0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11, 0x10,
	})

	// Out-of-range indices covering 16..127 (would wrap on raw pshufb) and 128..255.
	idx_oob := #simd[16]u8{0, 15, 16, 17, 31, 32, 64, 126, 127, 128, 129, 144, 200, 254, 255, 5}
	r_oob := simd.to_array(dsp_table_lookup(tbl, idx_oob))
	testing.expect_value(t, r_oob, [16]u8{
		0x10, 0x1F, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0x15,
	})
}
