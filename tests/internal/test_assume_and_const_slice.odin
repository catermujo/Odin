package test_internal

import "base:intrinsics"
import "core:testing"

@(rodata, private="file")
const_slice_a := [4]u8{10, 20, 30, 40}

@(rodata, private="file")
const_slice_b := [3]u8{5, 6, 7}

@(rodata, private="file")
const_slice_tbl := [2][3][]u8{
	{const_slice_a[:], const_slice_a[1:3], nil},
	{const_slice_b[:], const_slice_b[:2], const_slice_a[2:]},
}

@(private="file")
Const_Slice_Rec :: struct {
	data: []u8,
	ptr:  ^u8,
	tag:  u32,
}

@(rodata, private="file")
const_slice_rec := Const_Slice_Rec{
	data = const_slice_a[1:],
	ptr  = &const_slice_a[2],
	tag  = 42,
}

@(private="file")
sum_with_assume :: proc(src: []u8, w: int) -> int {
	intrinsics.assume(w >= 0)
	intrinsics.assume(len(src) >= w + 7)
	acc := 0
	for x in 0 ..< w {
		acc += int(src[x + 0]) + int(src[x + 7])
	}
	return acc
}

@(test)
test_const_global_slice_init :: proc(t: ^testing.T) {
	testing.expect_value(t, len(const_slice_tbl[0][0]), 4)
	testing.expect_value(t, const_slice_tbl[0][0][0], u8(10))
	testing.expect_value(t, const_slice_tbl[0][0][3], u8(40))
	testing.expect_value(t, len(const_slice_tbl[0][1]), 2)
	testing.expect_value(t, const_slice_tbl[0][1][0], u8(20))
	testing.expect_value(t, const_slice_tbl[0][1][1], u8(30))
	testing.expect(t, const_slice_tbl[0][2] == nil)

	testing.expect_value(t, len(const_slice_tbl[1][0]), 3)
	testing.expect_value(t, const_slice_tbl[1][1][1], u8(6))
	testing.expect_value(t, len(const_slice_tbl[1][2]), 2)
	testing.expect_value(t, const_slice_tbl[1][2][0], u8(30))
	testing.expect_value(t, const_slice_tbl[1][2][1], u8(40))

	testing.expect_value(t, len(const_slice_rec.data), 3)
	testing.expect_value(t, const_slice_rec.data[0], u8(20))
	testing.expect_value(t, const_slice_rec.ptr^, u8(30))
	testing.expect_value(t, const_slice_rec.tag, u32(42))
}

@(test)
test_intrinsics_assume :: proc(t: ^testing.T) {
	buf := [16]u8{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}
	got := sum_with_assume(buf[:], 4)
	// x=0: 1+8, x=1: 2+9, x=2: 3+10, x=3: 4+11
	testing.expect_value(t, got, 48)
	intrinsics.assume(true)
}
