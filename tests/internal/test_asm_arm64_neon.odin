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
