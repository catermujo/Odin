package test_internal

import "core:math"
import "core:testing"

@(private="file")
no_fold :: #force_no_inline proc(v: $T) -> T { return v }

@(test)
minmax_mixed_float_loop :: proc(t: ^testing.T) {
	N :: 64
	a := make([]f32, N); defer delete(a)
	b := make([]f32, N); defer delete(b)
	c := make([]f64, N); defer delete(c)
	d := make([]f64, N); defer delete(d)

	for i in 0 ..< N {
		a[i] = f32(i)
		b[i] = f32(i) - f32(i == 42 ? 12.5 : 1.0)
		c[i] = f64(i)
		d[i] = f64(i) - f64(i == 17 ? 99.25 : 2.0)
	}

	// Mixed f32/f64 max reductions in one loop (triggered LLVM 22 LoopVectorizePass fcmp uno mismatch).
	ms: f32 = 0
	md: f64 = 0
	for i in 0 ..< N {
		ms = max(ms, abs(a[i] - b[i]))
		md = max(md, abs(c[i] - d[i]))
	}
	testing.expect_value(t, ms, f32(12.5))
	testing.expect_value(t, md, f64(99.25))

	// Mixed f32/f64 min reductions in one loop.
	lo_s: f32 = 1000
	lo_d: f64 = 1000
	for i in 0 ..< N {
		lo_s = min(lo_s, -abs(a[i] - b[i]))
		lo_d = min(lo_d, -abs(c[i] - d[i]))
	}
	testing.expect_value(t, lo_s, f32(-12.5))
	testing.expect_value(t, lo_d, f64(-99.25))

	// Mixed min and max reductions across f32 and f64 in one loop.
	hi_s: f32 = 0
	lo_d2: f64 = 1000
	for i in 0 ..< N {
		hi_s = max(hi_s, abs(a[i] - b[i]))
		lo_d2 = min(lo_d2, -abs(c[i] - d[i]))
	}
	testing.expect_value(t, hi_s, f32(12.5))
	testing.expect_value(t, lo_d2, f64(-99.25))
}

@(test)
minmax_float_nan_and_signed_zero :: proc(t: ^testing.T) {
	nan32 := no_fold(math.nan_f32())
	one32 := no_fold(f32(1.0))
	testing.expect_value(t, min(nan32, one32), f32(1.0))
	testing.expect_value(t, min(one32, nan32), f32(1.0))
	testing.expect_value(t, max(nan32, one32), f32(1.0))
	testing.expect_value(t, max(one32, nan32), f32(1.0))
	testing.expect(t, math.is_nan(min(nan32, nan32)))
	testing.expect(t, math.is_nan(max(nan32, nan32)))

	pos0_32 := no_fold(f32(0.0))
	neg0_32 := no_fold(f32(-0.0))
	testing.expect(t, math.sign_bit(min(neg0_32, pos0_32)))
	testing.expect(t, math.sign_bit(min(pos0_32, neg0_32)))
	testing.expect(t, !math.sign_bit(max(neg0_32, pos0_32)))
	testing.expect(t, !math.sign_bit(max(pos0_32, neg0_32)))

	nan64 := no_fold(math.nan_f64())
	one64 := no_fold(f64(1.0))
	testing.expect_value(t, min(nan64, one64), f64(1.0))
	testing.expect_value(t, min(one64, nan64), f64(1.0))
	testing.expect_value(t, max(nan64, one64), f64(1.0))
	testing.expect_value(t, max(one64, nan64), f64(1.0))
	testing.expect(t, math.is_nan(min(nan64, nan64)))
	testing.expect(t, math.is_nan(max(nan64, nan64)))

	pos0_64 := no_fold(f64(0.0))
	neg0_64 := no_fold(f64(-0.0))
	testing.expect(t, math.sign_bit(min(neg0_64, pos0_64)))
	testing.expect(t, math.sign_bit(min(pos0_64, neg0_64)))
	testing.expect(t, !math.sign_bit(max(neg0_64, pos0_64)))
	testing.expect(t, !math.sign_bit(max(pos0_64, neg0_64)))
}
