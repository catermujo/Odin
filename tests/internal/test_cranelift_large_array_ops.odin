package test_internal

import "core:testing"

@(test)
test_cranelift_large_array_ops :: proc(t: ^testing.T) {
	N :: 65536
	a := new([N]f32)
	b := new([N]f32)
	c := new([N]f32)
	d := new([N]f32)
	defer free(a)
	defer free(b)
	defer free(c)
	defer free(d)

	a^ += 2
	testing.expect_value(t, a[0], f32(2))
	testing.expect_value(t, a[N-1], f32(2))

	b^ = b^ + 10
	testing.expect_value(t, b[0], f32(10))
	testing.expect_value(t, b[N-1], f32(10))

	c^ = 7 + c^
	testing.expect_value(t, c[0], f32(7))
	testing.expect_value(t, c[N-1], f32(7))

	d^ += a^
	testing.expect_value(t, d[0], f32(2))
	testing.expect_value(t, d[N-1], f32(2))

	testing.expect(t, a^ == d^)
	testing.expect(t, a^ != b^)
	d[N-1] = 3
	testing.expect(t, a^ != d^)

	// Different element sizes on array relational expression ([32]i32 < 5 -> [32]bool)
	ints: [32]i32
	ints[0] = 2
	ints[31] = 9
	mask := ints < 5
	testing.expect_value(t, mask[0], true)
	testing.expect_value(t, mask[31], false)

	// Multi-megabyte array programming must not blow stack or time out Cranelift.
	BIG :: 2 * 1024 * 1024 + 3
	big_a := new([BIG]f32)
	big_b := new([BIG]f32)
	defer free(big_a)
	defer free(big_b)

	big_a^ += 2
	big_b^ = big_b^ + 10
	testing.expect_value(t, big_a[0], f32(2))
	testing.expect_value(t, big_a[BIG-1], f32(2))
	testing.expect_value(t, big_b[0], f32(10))
	testing.expect_value(t, big_b[BIG-1], f32(10))
}
