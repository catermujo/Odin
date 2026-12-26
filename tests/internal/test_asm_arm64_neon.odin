#+build arm64
package test_internal

import "core:sys/info"
import "core:testing"

asm_neon_tbl16 :: asm(table, idx: #simd[16]u8) -> (r: #simd[16]u8) {
	tbl r, table, idx
}

asm_neon_ld1_16b :: asm(ptr: [^]u8) -> (r: #simd[16]u8) {
	ld1 r, [ptr]
}

asm_neon_st1_16b :: asm(ptr: [^]u8, val: #simd[16]u8) {
	st1 val, [ptr]
}

asm_neon_ld1_8h :: asm(ptr: [^]i16) -> (r: #simd[8]i16) {
	ld1 r, [ptr]
}

asm_neon_st1_8h :: asm(ptr: [^]i16, val: #simd[8]i16) {
	st1 val, [ptr]
}

asm_neon_ld1r_8h :: asm(ptr: [^]i16) -> (r: #simd[8]i16) {
	ld1r r, [ptr]
}

asm_neon_ld1r_4s :: asm(ptr: [^]i32) -> (r: #simd[4]i32) {
	ld1r r, [ptr]
}

asm_neon_ld1_lane_h :: asm(ptr: [^]i16, v: #simd[8]i16) -> (r: #simd[8]i16) {
	mov r, v
	ld1 r[3], [ptr]
}

asm_neon_bsl_i16 :: asm(mask, a, b: #simd[8]i16) -> (r: #simd[8]i16) {
	mov r, mask
	bsl r, a, b
}

asm_neon_bsl_4i16 :: asm(mask, a, b: #simd[4]i16) -> (r: #simd[4]i16) {
	mov r, mask
	bsl r, a, b
}

asm_neon_bitwise_i16 :: asm(a, b: #simd[8]i16) -> (r_and, r_orr, r_eor, r_bic: #simd[8]i16) {
	and r_and, a, b
	orr r_orr, a, b
	eor r_eor, a, b
	bic r_bic, a, b
}

@(enable_target_feature="neon,i8mm")
asm_neon_usdot :: asm(acc: #simd[4]i32, a: #simd[16]u8, b: #simd[16]i8) -> (r: #simd[4]i32) {
	mov r, acc
	usdot r, a, b
}

@(enable_target_feature="neon,i8mm")
asm_neon_usdot_lane :: asm(acc: #simd[4]i32, a: #simd[16]u8, b: #simd[16]i8) -> (r: #simd[4]i32) {
	mov r, acc
	usdot r, a, b[1]
}

asm_neon_dup_lane_h :: asm(a: #simd[8]i16) -> (r: #simd[8]i16) {
	dup r, a[2]
}

asm_neon_ins_lane_h :: asm(dst, src: #simd[8]i16) -> (r: #simd[8]i16) {
	mov r, dst
	ins r[1], src[5]
}

asm_neon_ins_gpr_h :: asm(dst: #simd[8]i16, x: i32) -> (r: #simd[8]i16) {
	mov r, dst
	ins r[3], x
}

asm_neon_ins_lane_h_tied :: asm(dst, src: #simd[8]i16) -> (r: #simd[8]i16) [dst -> r] {
	ins r[1], src[5]
}

asm_neon_umov_smov_h :: asm(a: #simd[8]i16) -> (u: u32, s: i32) {
	umov u, a[1]
	smov s, a[1]
}

asm_neon_sqrdmulh_lane :: asm(a, b: #simd[8]i16) -> (r: #simd[8]i16) {
	sqrdmulh r, a, b[2]
}

asm_neon_sqdmulh_lane :: asm(a, b: #simd[8]i16) -> (r: #simd[8]i16) {
	sqdmulh r, a, b[1]
}

asm_neon_smlal_lane :: asm(acc: #simd[4]i32, a, b: #simd[4]i16) -> (r: #simd[4]i32) {
	mov r, acc
	smlal r, a, b[2]
}

asm_neon_smlal2_lane :: asm(acc: #simd[4]i32, a, b: #simd[8]i16) -> (r: #simd[4]i32) {
	mov r, acc
	smlal2 r, a, b[5]
}

asm_neon_mul_mla_lane :: asm(a, b: #simd[8]i16) -> (rm, ra: #simd[8]i16) {
	mul rm, a, b[1]
	mov ra, rm
	mla ra, a, b[2]
}

asm_neon_ext_16b :: asm(a, b: #simd[16]u8) -> (r: #simd[16]u8) {
	ext r, a, b, 3
}

asm_neon_zip1_trn1_h :: asm(a, b: #simd[8]i16) -> (z, tr: #simd[8]i16) {
	zip1 z, a, b
	trn1 tr, a, b
}

asm_neon_narrow_sat :: asm(a, b: #simd[4]i32) -> (out8: #simd[8]u8) [
	p1: #simd[8]i16,
	p0: #simd[4]i16 = p1,
] {
	sqshrn p0, a, 6
	sqshrn2 p1, b, 6
	sqxtun out8, p1
}

asm_neon_cmhs_addv :: asm(a, b: #simd[8]u16) -> (sum: u32) [
	m: #simd[8]u16,
	h: f16 = m,
] {
	cmhs m, a, b
	addv h, m
	umov sum, m[0]
}

@(test)
test_asm_arm64_neon_tbl_ld1_st1 :: proc(t: ^testing.T) {
	tbl_data := [16]u8{10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25}
	idx_data := [16]u8{15, 0, 1, 2, 14, 3, 4, 5, 13, 6, 7, 8, 12, 9, 10, 11}
	got_tbl := transmute([16]u8)asm_neon_tbl16(transmute(#simd[16]u8)tbl_data, transmute(#simd[16]u8)idx_data)
	want_tbl := [16]u8{25, 10, 11, 12, 24, 13, 14, 15, 23, 16, 17, 18, 22, 19, 20, 21}
	testing.expect_value(t, got_tbl, want_tbl)

	out_b: [16]u8
	v16 := asm_neon_ld1_16b(&tbl_data[0])
	asm_neon_st1_16b(&out_b[0], v16)
	testing.expect_value(t, out_b, tbl_data)

	src_h := [8]i16{-100, 200, -300, 400, 500, -600, 700, -800}
	out_h: [8]i16
	v8 := asm_neon_ld1_8h(&src_h[0])
	asm_neon_st1_8h(&out_h[0], v8)
	testing.expect_value(t, out_h, src_h)

	scalar_h: i16 = 42
	testing.expect_value(t, transmute([8]i16)asm_neon_ld1r_8h(&scalar_h), [8]i16{42, 42, 42, 42, 42, 42, 42, 42})

	scalar_s: i32 = -77
	testing.expect_value(t, transmute([4]i32)asm_neon_ld1r_4s(&scalar_s), [4]i32{-77, -77, -77, -77})

	got_lane_ld := transmute([8]i16)asm_neon_ld1_lane_h(&scalar_h, v8)
	want_lane_ld := src_h
	want_lane_ld[3] = 42
	testing.expect_value(t, got_lane_ld, want_lane_ld)
}

@(test)
test_asm_arm64_neon_bitwise_and_bsl :: proc(t: ^testing.T) {
	mask := [8]i16{-1, 0, -1, 0, -1, 0, -1, 0}
	a    := [8]i16{1, 2, 3, 4, 5, 6, 7, 8}
	b    := [8]i16{10, 20, 30, 40, 50, 60, 70, 80}
	got_bsl := transmute([8]i16)asm_neon_bsl_i16(transmute(#simd[8]i16)mask, transmute(#simd[8]i16)a, transmute(#simd[8]i16)b)
	testing.expect_value(t, got_bsl, [8]i16{1, 20, 3, 40, 5, 60, 7, 80})

	mask4 := [4]i16{-1, 0, -1, 0}
	a4    := [4]i16{1, 2, 3, 4}
	b4    := [4]i16{9, 8, 7, 6}
	got_bsl4 := transmute([4]i16)asm_neon_bsl_4i16(transmute(#simd[4]i16)mask4, transmute(#simd[4]i16)a4, transmute(#simd[4]i16)b4)
	testing.expect_value(t, got_bsl4, [4]i16{1, 8, 3, 6})

	ra, ro, re, rb := asm_neon_bitwise_i16(transmute(#simd[8]i16)a, transmute(#simd[8]i16)b)
	for i in 0..<8 {
		testing.expect_value(t, (transmute([8]i16)ra)[i], a[i] & b[i])
		testing.expect_value(t, (transmute([8]i16)ro)[i], a[i] | b[i])
		testing.expect_value(t, (transmute([8]i16)re)[i], a[i] ~ b[i])
		testing.expect_value(t, (transmute([8]i16)rb)[i], a[i] &~ b[i])
	}
}

@(test)
test_asm_arm64_neon_lanes_and_mul :: proc(t: ^testing.T) {
	a := [8]i16{10, -20, 30, -40, 50, -60, 70, -80}
	b := [8]i16{2, 3, 4, 5, 6, 7, 8, 9}
	va := transmute(#simd[8]i16)a
	vb := transmute(#simd[8]i16)b

	testing.expect_value(t, transmute([8]i16)asm_neon_dup_lane_h(va), [8]i16{30, 30, 30, 30, 30, 30, 30, 30})

	got_ins := transmute([8]i16)asm_neon_ins_lane_h(va, vb)
	want_ins := a
	want_ins[1] = b[5]
	testing.expect_value(t, got_ins, want_ins)

	got_ins_tied := transmute([8]i16)asm_neon_ins_lane_h_tied(va, vb)
	testing.expect_value(t, got_ins_tied, want_ins)

	got_ins_gpr := transmute([8]i16)asm_neon_ins_gpr_h(va, 1234)
	want_ins_gpr := a
	want_ins_gpr[3] = 1234
	testing.expect_value(t, got_ins_gpr, want_ins_gpr)

	u, s := asm_neon_umov_smov_h(va)
	testing.expect_value(t, u, u32(u16(a[1])))
	testing.expect_value(t, s, i32(a[1]))

	rm, ra := asm_neon_mul_mla_lane(va, vb)
	for i in 0..<8 {
		want_m := a[i] * b[1]
		want_a := want_m + a[i] * b[2]
		testing.expect_value(t, (transmute([8]i16)rm)[i], want_m)
		testing.expect_value(t, (transmute([8]i16)ra)[i], want_a)
	}

	acc := [4]i32{1, 2, 3, 4}
	a4 := [4]i16{10, -20, 30, -40}
	b4 := [4]i16{5, 6, 7, 8}
	got_smlal := transmute([4]i32)asm_neon_smlal_lane(transmute(#simd[4]i32)acc, transmute(#simd[4]i16)a4, transmute(#simd[4]i16)b4)
	for i in 0..<4 {
		testing.expect_value(t, got_smlal[i], acc[i] + i32(a4[i]) * i32(b4[2]))
	}
	got_smlal2 := transmute([4]i32)asm_neon_smlal2_lane(transmute(#simd[4]i32)acc, va, vb)
	for i in 0..<4 {
		testing.expect_value(t, got_smlal2[i], acc[i] + i32(a[i+4]) * i32(b[5]))
	}

	big_a := [8]i16{16384, -16384, 10000, -10000, 32767, -32767, 1234, -5678}
	big_b := [8]i16{0, 16384, 8192, 0, 0, 0, 0, 0}
	got_sqd := transmute([8]i16)asm_neon_sqdmulh_lane(transmute(#simd[8]i16)big_a, transmute(#simd[8]i16)big_b)
	got_sqr := transmute([8]i16)asm_neon_sqrdmulh_lane(transmute(#simd[8]i16)big_a, transmute(#simd[8]i16)big_b)
	for i in 0..<8 {
		testing.expect_value(t, got_sqd[i], i16((i32(big_a[i]) * i32(big_b[1]) * 2) >> 16))
		testing.expect_value(t, got_sqr[i], i16((i32(big_a[i]) * i32(big_b[2]) * 2 + (1 << 15)) >> 16))
	}
}

@(test)
test_asm_arm64_neon_i8mm_usdot :: proc(t: ^testing.T) {
	if .i8mm not_in info.cpu_features() {
		return
	}
	test_asm_arm64_neon_i8mm_usdot_impl(t)
}

@(private="file", enable_target_feature="neon,i8mm")
test_asm_arm64_neon_i8mm_usdot_impl :: proc(t: ^testing.T) {
	acc := [4]i32{10, 20, 30, 40}
	a := [16]u8{1, 2, 3, 4, 5, 6, 7, 8, 10, 20, 30, 40, 100, 150, 200, 250}
	b := [16]i8{1, -1, 2, -2, 3, -3, 4, -4, 5, 6, -5, -6, 1, 2, -1, -2}
	got := transmute([4]i32)asm_neon_usdot(transmute(#simd[4]i32)acc, transmute(#simd[16]u8)a, transmute(#simd[16]i8)b)
	for i in 0..<4 {
		sum := acc[i]
		for k in 0..<4 {
			sum += i32(a[i*4 + k]) * i32(b[i*4 + k])
		}
		testing.expect_value(t, got[i], sum)
	}
	got_l := transmute([4]i32)asm_neon_usdot_lane(transmute(#simd[4]i32)acc, transmute(#simd[16]u8)a, transmute(#simd[16]i8)b)
	for i in 0..<4 {
		sum := acc[i]
		for k in 0..<4 {
			sum += i32(a[i*4 + k]) * i32(b[1*4 + k])
		}
		testing.expect_value(t, got_l[i], sum)
	}
}

@(test)
test_asm_arm64_neon_permute_and_narrow :: proc(t: ^testing.T) {
	a := [16]u8{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}
	b := [16]u8{16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31}
	got_ext := transmute([16]u8)asm_neon_ext_16b(transmute(#simd[16]u8)a, transmute(#simd[16]u8)b)
	want_ext := [16]u8{3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18}
	testing.expect_value(t, got_ext, want_ext)

	ah := [8]i16{0, 1, 2, 3, 4, 5, 6, 7}
	bh := [8]i16{10, 11, 12, 13, 14, 15, 16, 17}
	z, tr := asm_neon_zip1_trn1_h(transmute(#simd[8]i16)ah, transmute(#simd[8]i16)bh)
	testing.expect_value(t, transmute([8]i16)z, [8]i16{0, 10, 1, 11, 2, 12, 3, 13})
	testing.expect_value(t, transmute([8]i16)tr, [8]i16{0, 10, 2, 12, 4, 14, 6, 16})

	sa := [4]i32{-100, 0, 64, 20000}
	sb := [4]i32{64 * 128, 64 * 255, 64 * 300, -1}
	got_n := transmute([8]u8)asm_neon_narrow_sat(transmute(#simd[4]i32)sa, transmute(#simd[4]i32)sb)
	testing.expect_value(t, got_n, [8]u8{0, 0, 1, 255, 128, 255, 255, 0})

	ca := [8]u16{10, 5, 20, 1, 30, 30, 0, 100}
	cb := [8]u16{10, 6, 15, 2, 30, 31, 0, 99}
	got_sum := asm_neon_cmhs_addv(transmute(#simd[8]u16)ca, transmute(#simd[8]u16)cb)
	// 5 lanes satisfy a >= b, each produces 0xFFFF (-1), sum mod 65536 = 0xFFFB
	testing.expect_value(t, got_sum, u32(0xFFFB))
}

asm_neon_sub_mul_cmp_64 :: asm(a, b: #simd[4]u16) -> (rs, rm, req, rhi: #simd[4]u16) {
	sub rs, a, b
	mul rm, a, b
	cmeq req, a, b
	cmhi rhi, a, b
}

asm_neon_ushl_d :: asm(x, s: f64) -> (r: f64) {
	ushl r, x, s
}

@(test)
test_asm_arm64_neon_64bit_sub_mul_cmp_shift :: proc(t: ^testing.T) {
	a := [4]u16{10, 5, 20, 3}
	b := [4]u16{4, 5, 30, 1}
	rs, rm, req, rhi := asm_neon_sub_mul_cmp_64(transmute(#simd[4]u16)a, transmute(#simd[4]u16)b)
	testing.expect_value(t, transmute([4]u16)rs, [4]u16{6, 0, u16(0xFFF6), 2})
	testing.expect_value(t, transmute([4]u16)rm, [4]u16{40, 25, 600, 3})
	testing.expect_value(t, transmute([4]u16)req, [4]u16{0, 0xFFFF, 0, 0})
	testing.expect_value(t, transmute([4]u16)rhi, [4]u16{0xFFFF, 0, 0, 0xFFFF})

	got_d := transmute(u64)asm_neon_ushl_d(transmute(f64)u64(0x1234), transmute(f64)u64(8))
	testing.expect_value(t, got_d, u64(0x123400))
}

asm_neon_sqneg_8h :: asm(a: #simd[8]i16) -> (r: #simd[8]i16) {
	sqneg r, a
}

asm_neon_sqneg_4h :: asm(a: #simd[4]i16) -> (r: #simd[4]i16) {
	sqneg r, a
}

@(test)
test_asm_arm64_neon_sqneg :: proc(t: ^testing.T) {
	a8 := [8]i16{0, 1, -1, 32767, -32768, 1234, -5678, -32767}
	want8 := [8]i16{0, -1, 1, -32767, 32767, -1234, 5678, 32767}
	testing.expect_value(t, transmute([8]i16)asm_neon_sqneg_8h(transmute(#simd[8]i16)a8), want8)

	a4 := [4]i16{-32768, 32767, 0, -42}
	want4 := [4]i16{32767, -32767, 0, 42}
	testing.expect_value(t, transmute([4]i16)asm_neon_sqneg_4h(transmute(#simd[4]i16)a4), want4)
}

// Force LLVM to allocate >16 vector registers simultaneously while using a
// halfword by-element smull/smlal operand that AArch64 restricts to v0..v15.
asm_neon_v0_v15_pressure :: asm(
	r0, r1, r2, r3, r4, r5, r6, r7: #simd[8]i16,
	c_ptr: [^]i16,
) -> (
	o0, o1, o2, o3, o4, o5, o6, o7: #simd[8]i16,
) [
	r0 -> o0, r1 -> o1, r2 -> o2, r3 -> o3,
	r4 -> o4, r5 -> o5, r6 -> o6, r7 -> o7,
	o0_lo: #simd[4]i16 = o0,
	o1_lo: #simd[4]i16 = o1,
	c0: #simd[8]i16,
	c1: #simd[8]i16,
	c2: #simd[8]i16,
	t0: #simd[4]i32,
	t1: #simd[4]i32,
	t2: #simd[4]i32,
	t3: #simd[4]i32,
	t4: #simd[4]i32,
	t5: #simd[4]i32,
	t6: #simd[4]i32,
	t7: #simd[4]i32,
	p: [^]i16,
] {
	ld1 c0, [c_ptr]
	add p, c_ptr, 16
	ld1 c1, [p]
	ld1 c2, [c_ptr]
	smull t0, o0_lo, c0[0]
	smlal t0, o1_lo, c1[1]
	smull2 t1, o0, c2[2]
	smlal2 t1, o1, c1[3]
	smull t2, o0_lo, c1[0]
	smull t3, o1_lo, c1[1]
	smull t4, o0_lo, c1[2]
	smull t5, o1_lo, c1[3]
	smull t6, o0_lo, c1[4]
	smull t7, o1_lo, c1[5]
	add t0, t0, t2
	add t0, t0, t3
	add t0, t0, t4
	add t0, t0, t5
	add t0, t0, t6
	add t0, t0, t7
	add t0, t0, t1
	mov o0, t0
}

@(test)
test_asm_arm64_neon_v0_v15_elem_h_constraint :: proc(t: ^testing.T) {
	c := [16]i16{2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53}
	a := [8]i16{1, 2, 3, 4, 5, 6, 7, 8}
	b := [8]i16{10, 20, 30, 40, 50, 60, 70, 80}
	va := transmute(#simd[8]i16)a
	vb := transmute(#simd[8]i16)b
	o0, _, _, _, _, _, _, _ := asm_neon_v0_v15_pressure(va, vb, va, vb, va, vb, va, vb, &c[0])
	got := transmute([4]i32)o0
	for i in 0 ..< 4 {
		want := i32(a[i]) * i32(c[0]) + i32(b[i]) * i32(c[9]) +
		        i32(a[i+4]) * i32(c[2]) + i32(b[i+4]) * i32(c[11]) +
		        i32(a[i]) * i32(c[8]) + i32(b[i]) * i32(c[9]) +
		        i32(a[i]) * i32(c[10]) + i32(b[i]) * i32(c[11]) +
		        i32(a[i]) * i32(c[12]) + i32(b[i]) * i32(c[13])
		testing.expect_value(t, got[i], want)
	}
}

asm_neon_cmlt_cmle_8h :: asm(a: #simd[8]i16) -> (lt, le: #simd[8]i16) {
	cmlt lt, a
	cmle le, a
}

asm_neon_fcmlt_fcmle_4s :: asm(a: #simd[4]f32) -> (lt, le: #simd[4]u32) {
	fcmlt lt, a
	fcmle le, a
}

@(test)
test_asm_arm64_neon_cmp_zero :: proc(t: ^testing.T) {
	ai := [8]i16{-32768, -1, 0, 1, 32767, -100, 0, 42}
	lt_i, le_i := asm_neon_cmlt_cmle_8h(transmute(#simd[8]i16)ai)
	testing.expect_value(t, transmute([8]i16)lt_i, [8]i16{-1, -1, 0, 0, 0, -1, 0, 0})
	testing.expect_value(t, transmute([8]i16)le_i, [8]i16{-1, -1, -1, 0, 0, -1, -1, 0})

	af := [4]f32{-1.5, -0.0, 0.0, 2.5}
	lt_f, le_f := asm_neon_fcmlt_fcmle_4s(transmute(#simd[4]f32)af)
	testing.expect_value(t, transmute([4]u32)lt_f, [4]u32{0xFFFFFFFF, 0, 0, 0})
	testing.expect_value(t, transmute([4]u32)le_f, [4]u32{0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0})
}

// Item 1: views must not consume the 64-decl CFG parameter cap.
// 36 non-view decls + 32 views = 68 total declarations.
asm_neon_many_views_over_64 :: asm(a: #simd[8]i16, b: #simd[8]i16) -> (out: #simd[8]i16) [
	s0:  #simd[8]i16, v0:  #simd[4]i16 = s0,
	s1:  #simd[8]i16, v1:  #simd[4]i16 = s1,
	s2:  #simd[8]i16, v2:  #simd[4]i16 = s2,
	s3:  #simd[8]i16, v3:  #simd[4]i16 = s3,
	s4:  #simd[8]i16, v4:  #simd[4]i16 = s4,
	s5:  #simd[8]i16, v5:  #simd[4]i16 = s5,
	s6:  #simd[8]i16, v6:  #simd[4]i16 = s6,
	s7:  #simd[8]i16, v7:  #simd[4]i16 = s7,
	s8:  #simd[8]i16, v8:  #simd[4]i16 = s8,
	s9:  #simd[8]i16, v9:  #simd[4]i16 = s9,
	s10: #simd[8]i16, v10: #simd[4]i16 = s10,
	s11: #simd[8]i16, v11: #simd[4]i16 = s11,
	s12: #simd[8]i16, v12: #simd[4]i16 = s12,
	s13: #simd[8]i16, v13: #simd[4]i16 = s13,
	s14: #simd[8]i16, v14: #simd[4]i16 = s14,
	s15: #simd[8]i16, v15: #simd[4]i16 = s15,
	s16: #simd[8]i16, v16: #simd[4]i16 = s16,
	s17: #simd[8]i16, v17: #simd[4]i16 = s17,
	s18: #simd[8]i16, v18: #simd[4]i16 = s18,
	s19: #simd[8]i16, v19: #simd[4]i16 = s19,
	s20: #simd[8]i16, v20: #simd[4]i16 = s20,
	s21: #simd[8]i16, v21: #simd[4]i16 = s21,
	s22: #simd[8]i16, v22: #simd[4]i16 = s22,
	s23: #simd[8]i16, v23: #simd[4]i16 = s23,
	s24: #simd[8]i16, v24: #simd[4]i16 = s24,
	s25: #simd[8]i16, v25: #simd[4]i16 = s25,
	s26: #simd[8]i16, v26: #simd[4]i16 = s26,
	s27: #simd[8]i16, v27: #simd[4]i16 = s27,
	s28: #simd[8]i16, v28: #simd[4]i16 = s28,
	s29: #simd[8]i16, v29: #simd[4]i16 = s29,
	s30: #simd[8]i16, v30: #simd[4]i16 = s30,
	s31: #simd[8]i16, v31: #simd[4]i16 = s31,
	acc: #simd[8]i16,
] {
	add s0,  a, b; add v0,  v0, v0
	add s1,  a, b; add v1,  v1, v1
	add s2,  a, b; add v2,  v2, v2
	add s3,  a, b; add v3,  v3, v3
	add s4,  a, b; add v4,  v4, v4
	add s5,  a, b; add v5,  v5, v5
	add s6,  a, b; add v6,  v6, v6
	add s7,  a, b; add v7,  v7, v7
	add s8,  a, b; add v8,  v8, v8
	add s9,  a, b; add v9,  v9, v9
	add s10, a, b; add v10, v10, v10
	add s11, a, b; add v11, v11, v11
	add s12, a, b; add v12, v12, v12
	add s13, a, b; add v13, v13, v13
	add s14, a, b; add v14, v14, v14
	add s15, a, b; add v15, v15, v15
	add s16, a, b; add v16, v16, v16
	add s17, a, b; add v17, v17, v17
	add s18, a, b; add v18, v18, v18
	add s19, a, b; add v19, v19, v19
	add s20, a, b; add v20, v20, v20
	add s21, a, b; add v21, v21, v21
	add s22, a, b; add v22, v22, v22
	add s23, a, b; add v23, v23, v23
	add s24, a, b; add v24, v24, v24
	add s25, a, b; add v25, v25, v25
	add s26, a, b; add v26, v26, v26
	add s27, a, b; add v27, v27, v27
	add s28, a, b; add v28, v28, v28
	add s29, a, b; add v29, v29, v29
	add s30, a, b; add v30, v30, v30
	add s31, a, b; add v31, v31, v31
	mov acc, s0
	add acc, acc, s31
	mov out, acc
}

// Item 2: intra-block and CFG scratch register coalescing.
// 40 distinct unpinned #simd[8]i16 scratch names exceed the 32 hardware v-regs unless coalesced.
asm_neon_coalesce_40_scratches :: asm(a, b, c: #simd[8]i16, n: i32) -> (out: #simd[8]i16) [
	s0: #simd[8]i16, s1: #simd[8]i16, s2: #simd[8]i16, s3: #simd[8]i16, s4: #simd[8]i16,
	s5: #simd[8]i16, s6: #simd[8]i16, s7: #simd[8]i16, s8: #simd[8]i16, s9: #simd[8]i16,
	s10: #simd[8]i16, s11: #simd[8]i16, s12: #simd[8]i16, s13: #simd[8]i16, s14: #simd[8]i16,
	s15: #simd[8]i16, s16: #simd[8]i16, s17: #simd[8]i16, s18: #simd[8]i16, s19: #simd[8]i16,
	s20: #simd[8]i16, s21: #simd[8]i16, s22: #simd[8]i16, s23: #simd[8]i16, s24: #simd[8]i16,
	s25: #simd[8]i16, s26: #simd[8]i16, s27: #simd[8]i16, s28: #simd[8]i16, s29: #simd[8]i16,
	s30: #simd[8]i16, s31: #simd[8]i16, s32: #simd[8]i16, s33: #simd[8]i16, s34: #simd[8]i16,
	s35: #simd[8]i16, s36: #simd[8]i16, s37: #simd[8]i16, s38: #simd[8]i16, s39: #simd[8]i16,
	x0: #simd[8]i16, x1: #simd[8]i16,
	acc: #simd[8]i16,
] {
	mov acc, a
	add s0,  acc, b; add acc, acc, s0
	add s1,  acc, b; add acc, acc, s1
	add s2,  acc, b; add acc, acc, s2
	add s3,  acc, b; add acc, acc, s3
	add s4,  acc, b; add acc, acc, s4
	add s5,  acc, b; add acc, acc, s5
	add s6,  acc, b; add acc, acc, s6
	add s7,  acc, b; add acc, acc, s7
	add s8,  acc, b; add acc, acc, s8
	add s9,  acc, b; add acc, acc, s9
	add s10, acc, b; add acc, acc, s10
	add s11, acc, b; add acc, acc, s11
	add s12, acc, b; add acc, acc, s12
	add s13, acc, b; add acc, acc, s13
	add s14, acc, b; add acc, acc, s14
	add s15, acc, b; add acc, acc, s15
	add s16, acc, b; add acc, acc, s16
	add s17, acc, b; add acc, acc, s17
	add s18, acc, b; add acc, acc, s18
	add s19, acc, b; add acc, acc, s19
	add s20, acc, b; add acc, acc, s20
	add s21, acc, b; add acc, acc, s21
	add s22, acc, b; add acc, acc, s22
	add s23, acc, b; add acc, acc, s23
	add s24, acc, b; add acc, acc, s24
	add s25, acc, b; add acc, acc, s25
	add s26, acc, b; add acc, acc, s26
	add s27, acc, b; add acc, acc, s27
	add s28, acc, b; add acc, acc, s28
	add s29, acc, b; add acc, acc, s29
	add s30, acc, b; add acc, acc, s30
	add s31, acc, b; add acc, acc, s31
	add s32, acc, b; add acc, acc, s32
	add s33, acc, b; add acc, acc, s33
	add s34, acc, b; add acc, acc, s34
	add s35, acc, b; add acc, acc, s35
	add s36, acc, b; add acc, acc, s36
	add s37, acc, b; add acc, acc, s37
	add s38, acc, b; add acc, acc, s38
	add s39, acc, b; add acc, acc, s39
	cbz n, .skip
	mov x0, c
	sqrdmulh acc, acc, x0[0]
	mov x1, c
	sqrdmulh acc, acc, x1[1]
.skip:
	mov out, acc
}

// Item 3: #simd[1]u64 / #simd[1]i64 must match D_REG, not OP_V_8B.
asm_neon_ushl_1u64 :: asm(v: #simd[1]u64, sh: #simd[1]i64) -> (r: #simd[1]u64) {
	ushl r, v, sh
}

asm_neon_sshl_1i64 :: asm(v: #simd[1]i64, sh: #simd[1]i64) -> (r: #simd[1]i64) {
	sshl r, v, sh
}

asm_neon_movi_d_zero :: asm() -> (r: #simd[1]u64) {
	movi r, 0
}

// Item 4: full-coverage lane loads/inserts satisfy definite assignment without dead movi 0.
asm_neon_lane_def_assign :: asm(
	p0, p1: [^]u32,
	r0, r1: #simd[4]i16,
) -> (out_u8: #simd[8]u8, out_i16: #simd[8]i16) [
	d0: #simd[4]u32,
	d0_b: #simd[8]u8 = d0,
	a: #simd[8]i16,
	a_d2: #simd[2]u64 = a,
	r0_d: #simd[1]u64 = r0,
	r1_d: #simd[1]u64 = r1,
	#clobber memory,
] {
	ins a_d2[0], r0_d[0]
	ins a_d2[1], r1_d[0]
	srshr a, a, 4
	ld1 d0[0], [p0]
	ld1 d0[1], [p1]
	uaddw a, a, d0_b
	sqxtun d0_b, a
	mov out_u8, d0_b
	mov out_i16, a
}

// Item 5: %wzr/%xzr, LD1/ST1/LD1R post-index (imm and reg), and multi-register lists.
asm_arm64_zero_regs :: asm(dst16: [^]i16, dst64: [^]u64, x: u64) -> (v: u64) [
	#clobber memory,
] {
	strh %wzr, [dst16]
	str %xzr, [dst64]
	add v, %xzr, x
}

asm_neon_ld1_st1_post :: asm(
	src, dst: [^]i16,
	stride: int,
) -> (next_src, next_dst: [^]i16, lane0: #simd[8]i16, rep: #simd[8]i16) [
	src -> next_src,
	dst -> next_dst,
	v: #simd[8]i16,
	p: [^]i16,
	#clobber memory,
] {
	ld1 v, #post [next_src + 16]
	st1 v, #post [next_dst + 16]
	ld1 v, #post [next_src + stride]
	st1 v, #post [next_dst + stride]
	mov p, next_src
	ld1r rep, #post [p + stride]
	ld1 lane0[0], #post [p + stride]
	mov lane0, rep
}

asm_neon_ld1_st1_post_lane :: asm(
	src: [^]u32,
	stride: int,
) -> (out: #simd[4]u32, next_src: [^]u32) [
	src -> next_src,
	#clobber memory,
] {
	ld1 out[0], #post [next_src + stride]
	ld1 out[1], #post [next_src + stride]
	ld1 out[2], #post [next_src + stride]
	ld1 out[3], #post [next_src + stride]
}

asm_neon_ld1_st1_reg_list :: asm(src, dst: [^]i16) [
	r0: #simd[8]i16 = %v0,
	r1: #simd[8]i16 = %v1,
	r2: #simd[8]i16 = %v2,
	r3: #simd[8]i16 = %v3,
	ps: [^]i16,
	pd: [^]i16,
	#clobber memory,
] {
	mov ps, src
	mov pd, dst
	ld1 {r0, r1}, #post [ps + 32]
	st1 {r0, r1}, #post [pd + 32]
	ld1 {r0, r1, r2, r3}, #post [ps + 64]
	st1 {r0, r1, r2, r3}, #post [pd + 64]
	ld1 {r0}, [src]
	ld1 {%v0..=%v3}, [src]
	st1 {%v0..=%v3}, [dst]
}

@(test)
test_asm_arm64_neon_improvements :: proc(t: ^testing.T) {
	// Item 1
	a := [8]i16{1, 2, 3, 4, 5, 6, 7, 8}
	b := [8]i16{10, 20, 30, 40, 50, 60, 70, 80}
	got_mv := transmute([8]i16)asm_neon_many_views_over_64(transmute(#simd[8]i16)a, transmute(#simd[8]i16)b)
	for i in 0..<8 {
		// 64-bit NEON writes to v0/v31 zero the upper 64 bits of s0/s31.
		want := i < 4 ? (a[i] + b[i]) * 4 : 0
		testing.expect_value(t, got_mv[i], want)
	}

	// Item 2
	c := [8]i16{16384, 8192, 0, 0, 0, 0, 0, 0}
	got_c0 := transmute([8]i16)asm_neon_coalesce_40_scratches(transmute(#simd[8]i16)a, transmute(#simd[8]i16)b, transmute(#simd[8]i16)c, 0)
	want_c0 := a
	for _ in 0..<40 {
		for i in 0..<8 {
			want_c0[i] += want_c0[i] + b[i]
		}
	}
	testing.expect_value(t, got_c0, want_c0)

	// Item 3
	u_in := #simd[1]u64{0x0000_0000_0000_00FF}
	u_got := asm_neon_ushl_1u64(u_in, #simd[1]i64{8})
	testing.expect_value(t, (transmute([1]u64)u_got)[0], u64(0x0000_0000_0000_FF00))
	u_shr := asm_neon_ushl_1u64(#simd[1]u64{0x0100_0000_0000_0000}, #simd[1]i64{-12})
	testing.expect_value(t, (transmute([1]u64)u_shr)[0], u64(0x0000_1000_0000_0000))
	s_got := asm_neon_sshl_1i64(#simd[1]i64{-256}, #simd[1]i64{-4})
	testing.expect_value(t, (transmute([1]i64)s_got)[0], i64(-16))
	testing.expect_value(t, (transmute([1]u64)asm_neon_movi_d_zero())[0], u64(0))

	// Item 4
	p0_val: u32 = 0x0403_0201
	p1_val: u32 = 0x0807_0605
	r0 := [4]i16{16, 32, 48, 64}
	r1 := [4]i16{80, 96, 112, 128}
	got_u8, got_i16 := asm_neon_lane_def_assign(&p0_val, &p1_val, transmute(#simd[4]i16)r0, transmute(#simd[4]i16)r1)
	testing.expect_value(t, transmute([8]u8)got_u8, [8]u8{2, 4, 6, 8, 10, 12, 14, 16})
	testing.expect_value(t, transmute([8]i16)got_i16, [8]i16{2, 4, 6, 8, 10, 12, 14, 16})

	// Item 5a: %wzr / %xzr
	z16: i16 = 1234
	z64: u64 = 0xDEAD_BEEF
	v42 := asm_arm64_zero_regs(&z16, &z64, 42)
	testing.expect_value(t, z16, i16(0))
	testing.expect_value(t, z64, u64(0))
	testing.expect_value(t, v42, u64(42))

	// Item 5b: post-index imm and reg
	src := [32]i16{}
	dst := [32]i16{}
	for i in 0..<32 { src[i] = i16(i + 1) }
	ns, nd, _, rep := asm_neon_ld1_st1_post(&src[0], &dst[0], 32)
	testing.expect_value(t, ns, &src[24])
	testing.expect_value(t, nd, &dst[24])
	for i in 0..<16 { testing.expect_value(t, dst[i], src[i]) }
	testing.expect_value(t, transmute([8]i16)rep, [8]i16{25, 25, 25, 25, 25, 25, 25, 25})

	rows := [8]u32{10, 0, 20, 0, 30, 0, 40, 0}
	got_rows, next_row := asm_neon_ld1_st1_post_lane(&rows[0], 8)
	testing.expect_value(t, transmute([4]u32)got_rows, [4]u32{10, 20, 30, 40})
	testing.expect_value(t, next_row, raw_data(rows[8:]))

	// Item 5c: multi-register lists
	lsrc := [48]i16{}
	ldst := [48]i16{}
	for i in 0..<48 { lsrc[i] = i16(100 + i) }
	asm_neon_ld1_st1_reg_list(&lsrc[0], &ldst[0])
	for i in 0..<48 { testing.expect_value(t, ldst[i], lsrc[i]) }
}

// AArch64 non-lane writes to a 64-bit FP/SIMD view architecturally zero the upper 64 bits,
// so the full 128-bit parent vector is defined.
asm_neon_view_write_zero_extends :: asm(src: #simd[4]i16) -> (out: #simd[8]i16) [
	rr: #simd[8]i16,
	rr_lo: #simd[4]i16 = rr,
] {
	rev64 rr_lo, src
	mov out, rr
}

@(test)
test_asm_arm64_neon_view_write_zero_extends :: proc(t: ^testing.T) {
	in4 := [4]i16{1, 2, 3, 4}
	got := transmute([8]i16)asm_neon_view_write_zero_extends(transmute(#simd[4]i16)in4)
	testing.expect_value(t, got, [8]i16{4, 3, 2, 1, 0, 0, 0, 0})
}

// A scratch read solely through a shifted operand (BinaryExpr) must stay live
// across subsequent writes so coalescing cannot reuse its register.
asm_arm64_coalesce_shifted_read :: asm(a, b, sh: u64) -> (out: u64) [
	s1: u64,
	s2: u64,
	acc: u64,
] {
	mov acc, a
	mov s1, b
	lsr s1, s1, sh
	mov s2, 0xFF
	lsl s2, s2, 16
	sub acc, acc, s1 << 8
	add out, acc, s2
}

@(test)
test_asm_arm64_coalesce_shifted_read :: proc(t: ^testing.T) {
	testing.expect_value(t, asm_arm64_coalesce_shifted_read(0x10_0000, 0x0123, 4), u64(0x10_0000 - (0x12 << 8) + 0x00FF_0000))
}

// Mixed-width tied SIMD operands: 128-bit input tied to 64-bit output must not
// truncate the input before reading its upper lane via a width-view.
asm_neon_tied_split_8h_to_4h :: asm(r0: #simd[8]i16) -> (lo: #simd[4]i16, hi: #simd[4]i16) [
	r0 -> lo,
	r0d: #simd[2]u64 = r0,
	hid: #simd[1]u64 = hi,
] {
	mov hid, r0d[1]
}

// Mixed-width tied SIMD operands: 64-bit input tied to 128-bit output must widen
// the input to 128-bit so LLVM's matching constraint types agree.
asm_neon_tied_pack_4h_to_8h :: asm(lo, hi: #simd[4]i16) -> (out: #simd[8]i16) [
	lo -> out,
	outd: #simd[2]u64 = out,
	hid: #simd[1]u64 = hi,
] {
	ins outd[1], hid[0]
}

@(test)
test_asm_arm64_neon_mixed_width_tied_simd :: proc(t: ^testing.T) {
	src := [8]i16{1, 2, 3, 4, 5, 6, 7, 8}
	lo, hi := asm_neon_tied_split_8h_to_4h(transmute(#simd[8]i16)src)
	testing.expect_value(t, transmute([4]i16)lo, [4]i16{1, 2, 3, 4})
	testing.expect_value(t, transmute([4]i16)hi, [4]i16{5, 6, 7, 8})

	packed := transmute([8]i16)asm_neon_tied_pack_4h_to_8h(lo, hi)
	testing.expect_value(t, packed, src)
}
