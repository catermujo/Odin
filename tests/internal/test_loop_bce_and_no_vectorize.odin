package test_internal

import "core:testing"

run_mc_like :: proc(dst: []u8, src: []u8, w: int, f: [8]i8) {
	for x in 0 ..< w {
		sum := i32(src[x + 0]) * i32(f[0]) +
		       i32(src[x + 1]) * i32(f[1]) +
		       i32(src[x + 2]) * i32(f[2]) +
		       i32(src[x + 3]) * i32(f[3]) +
		       i32(src[x + 4]) * i32(f[4]) +
		       i32(src[x + 5]) * i32(f[5]) +
		       i32(src[x + 6]) * i32(f[6]) +
		       i32(src[x + 7]) * i32(f[7])
		dst[x] = u8(clamp((sum + 64) >> 7, 0, 255))
	}
}

run_offset_and_base :: proc(s: []u8, base, n: int) -> int {
	sum := 0
	for i in 1 ..< n {
		sum += int(s[i - 1]) + int(s[base + i + 1])
	}
	return sum
}

run_inclusive :: proc(s: []int, last: int) -> int {
	sum := 0
	for i in 0 ..= last {
		sum += s[i]
	}
	return sum
}

run_early_break :: proc(s: []int, n: int) -> int {
	sum := 0
	for i in 0 ..< n {
		if i == 2 do break
		sum += s[i]
	}
	return sum
}

run_no_vectorize_loops :: proc(cdf: []u16, val, n_symbols: int, rate: u32) {
	i := 0
	#no_vectorize for ; i < val; i += 1 {
		cdf[i] += u16((32768 - u32(cdf[i])) >> rate)
	}
	#no_vectorize for ; i < n_symbols; i += 1 {
		cdf[i] -= u16(u32(cdf[i]) >> rate)
	}
}

run_no_vectorize_range :: proc(dst: []u32, src: []u32) {
	#no_vectorize for i in 0 ..< len(dst) {
		dst[i] = src[i] + 1
	}
	#no_vectorize {
		for v, idx in src {
			if idx < len(dst) {
				dst[idx] += v
			}
		}
	}
}

@(test)
test_loop_bce_and_no_vectorize :: proc(t: ^testing.T) {
	src: [80]u8
	for i in 0 ..< len(src) {
		src[i] = u8((i * 7 + 13) & 0xff)
	}
	dst: [64]u8
	f := [8]i8{-2, 6, -18, 80, 74, -16, 6, -2}
	run_mc_like(dst[:], src[:], 64, f)
	for x in 0 ..< 64 {
		sum := i32(src[x + 0]) * i32(f[0]) +
		       i32(src[x + 1]) * i32(f[1]) +
		       i32(src[x + 2]) * i32(f[2]) +
		       i32(src[x + 3]) * i32(f[3]) +
		       i32(src[x + 4]) * i32(f[4]) +
		       i32(src[x + 5]) * i32(f[5]) +
		       i32(src[x + 6]) * i32(f[6]) +
		       i32(src[x + 7]) * i32(f[7])
		want := u8(clamp((sum + 64) >> 7, 0, 255))
		testing.expect_value(t, dst[x], want)
	}

	// Empty range edge case.
	run_mc_like(dst[:0], src[:0], 0, f)

	// Offset + invariant base.
	got := run_offset_and_base(src[:], 10, 10)
	want := 0
	for i in 1 ..< 10 {
		want += int(src[i - 1]) + int(src[10 + i + 1])
	}
	testing.expect_value(t, got, want)

	// Inclusive range.
	arr := [5]int{1, 2, 3, 4, 5}
	testing.expect_value(t, run_inclusive(arr[:], 4), 15)

	// Early break prevents out-of-bounds access on slow path.
	testing.expect_value(t, run_early_break(arr[:3], 100), 3)

	// #no_vectorize correctness.
	cdf := [8]u16{1000, 2000, 3000, 4000, 5000, 6000, 7000, 0}
	run_no_vectorize_loops(cdf[:], 3, 7, 4)
	testing.expect_value(t, cdf[0], u16(1000 + ((32768 - 1000) >> 4)))
	testing.expect_value(t, cdf[3], u16(4000 - (4000 >> 4)))
	testing.expect_value(t, cdf[6], u16(7000 - (7000 >> 4)))

	dst32: [4]u32
	src32 := [4]u32{10, 20, 30, 40}
	run_no_vectorize_range(dst32[:], src32[:])
	testing.expect_value(t, dst32[0], u32(21))
	testing.expect_value(t, dst32[3], u32(81))
}
