package test_internal

import "core:testing"

@(test)
test_cranelift_slice_compound :: proc(t: ^testing.T) {
	a := [4]i32{1, 2, 3, 4}
	b := [4]i32{10, 20, 30, 40}
	d := a[:]
	src := b[:]

	d += 1
	testing.expect_value(t, a, [4]i32{2, 3, 4, 5})
	d *= 2
	testing.expect_value(t, a, [4]i32{4, 6, 8, 10})
	d += src
	testing.expect_value(t, a, [4]i32{14, 26, 38, 50})
	d -= b[:]
	testing.expect_value(t, a, [4]i32{4, 6, 8, 10})
	d /= 2
	testing.expect_value(t, a, [4]i32{2, 3, 4, 5})

	// Empty/nil slice must be a no-op.
	empty: []i32
	empty += 5
	empty += []i32{}
	testing.expect_value(t, len(empty), 0)

	// Float slices.
	fa := [3]f32{1.0, 2.0, 3.0}
	fb := [3]f32{0.5, 1.5, 2.5}
	fs := fa[:]
	fs += 2.0
	fs += fb[:]
	testing.expect_value(t, fa, [3]f32{3.5, 5.5, 7.5})

	// Dynamic array compound assignment.
	da := make([dynamic]i32, 3)
	defer delete(da)
	da[0], da[1], da[2] = 1, 2, 3
	da += 4
	testing.expect_value(t, da[0], i32(5))
	testing.expect_value(t, da[1], i32(6))
	testing.expect_value(t, da[2], i32(7))
	da2 := make([dynamic]i32, 3)
	defer delete(da2)
	da2[0], da2[1], da2[2] = 10, 20, 30
	da += da2
	testing.expect_value(t, da[0], i32(15))
	testing.expect_value(t, da[1], i32(26))
	testing.expect_value(t, da[2], i32(37))

	// Fixed-capacity dynamic array compound assignment.
	fca: [dynamic; 4]i32
	append(&fca, 2, 4, 6)
	fca *= 3
	testing.expect_value(t, fca[0], i32(6))
	testing.expect_value(t, fca[1], i32(12))
	testing.expect_value(t, fca[2], i32(18))
	fcb: [dynamic; 4]i32
	append(&fcb, 1, 2, 3)
	fca += fcb
	testing.expect_value(t, fca[0], i32(7))
	testing.expect_value(t, fca[1], i32(14))
	testing.expect_value(t, fca[2], i32(21))
}
