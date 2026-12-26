#+build arm64
package test_internal

import "core:testing"

asm_me_pure_add :: asm(a, b: u64) -> (r: u64) [#pure] {
	add r, a, b
}

asm_me_reads_mem :: asm(p: [^]u64) -> (r: u64) [#reads memory] {
	ldr r, [p]
}

asm_me_reads_ptr :: asm(p: [^]u64) -> (r: u64) [#reads p] {
	ldr r, [p]
}

asm_me_writes_ptr :: asm(dst: [^]u64, v: u64) [#writes dst] {
	str v, [dst]
}

asm_me_copy_scoped :: asm(src, dst: [^]u64) [
	tmp: u64,
	#reads src,
	#writes dst,
] {
	ldr tmp, [src]
	str tmp, [dst]
}

asm_me_inc_rw :: asm(buf: [^]u64) [
	tmp: u64,
	#reads buf,
	#writes buf,
] {
	ldr tmp, [buf]
	add tmp, tmp, 1
	str tmp, [buf]
}

asm_me_reads_vec :: asm(src: [^]u8) -> (v: #simd[16]u8) [#reads src] {
	ld1 v, [src]
}

asm_me_writes_vec :: asm(dst: [^]u8, v: #simd[16]u8) [#writes dst] {
	st1 v, [dst]
}

asm_me_reads_untracked_fallback :: asm(p: [^]u64) -> (r: u64) [
	t: u64,
	#reads p,
] {
	mov t, p
	ldr r, [t]
}

asm_me_reads_mem_int_addr_fallback :: asm(addr: uintptr) -> (r: u64) [#reads memory] {
	ldr r, [addr]
}

asm_me_reads_barrier_fallback :: asm(p: [^]u64) -> (r: u64) [#reads p] {
	dmb 0xb
	ldr r, [p]
}

// Repro from #113: correlated `when` conditions inside polymorphic `asm`.
asm_when_dup_cond :: asm(dst, src: [^]u16, $W: int) [
	v0, v1, v2, v3: #simd[8]u16,
	#reads src,
	#writes dst,
] {
	ldp v0, v1, [src]
	when W == 32 {
		ldp v2, v3, [src + 32]
	}
	stp v0, v1, [dst]
	when W == 32 {
		stp v2, v3, [dst + 32]
	}
}

asm_when_correlated_taps :: asm(a: u64, $TAPS: int) -> (r: u64) [
	t0, t1: u64,
] {
	mov r, a
	when TAPS >= 6 {
		add t0, r, 10
	}
	when TAPS == 8 {
		add t1, t0, 20
	}
	when TAPS == 4 {
		add r, r, 4
	} else when TAPS == 6 {
		add r, t0, 6
	} else when TAPS == 8 {
		add r, t1, 8
	} else {
		add r, r, 1
	}
}

@(test)
test_asm_mem_effects :: proc(t: ^testing.T) {
	testing.expect_value(t, asm_me_pure_add(19, 23), u64(42))

	src := [2]u64{123456789, 987654321}
	dst := [2]u64{0, 0}

	testing.expect_value(t, asm_me_reads_mem(raw_data(src[:])), u64(123456789))
	testing.expect_value(t, asm_me_reads_ptr(raw_data(src[:])), u64(123456789))

	asm_me_writes_ptr(raw_data(dst[:]), 0xDEAD_BEEF_CAFE_BABE)
	testing.expect_value(t, dst[0], u64(0xDEAD_BEEF_CAFE_BABE))

	asm_me_copy_scoped(raw_data(src[1:]), raw_data(dst[1:]))
	testing.expect_value(t, dst[1], u64(987654321))

	asm_me_inc_rw(raw_data(dst[0:]))
	testing.expect_value(t, dst[0], u64(0xDEAD_BEEF_CAFE_BABF))

	vsrc: [16]u8 = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}
	vdst: [16]u8
	v := asm_me_reads_vec(raw_data(vsrc[:]))
	asm_me_writes_vec(raw_data(vdst[:]), v)
	testing.expect_value(t, vdst, vsrc)

	testing.expect_value(t, asm_me_reads_untracked_fallback(raw_data(src[:])), u64(123456789))
	testing.expect_value(t, asm_me_reads_mem_int_addr_fallback(uintptr(raw_data(src[:]))), u64(123456789))
	testing.expect_value(t, asm_me_reads_barrier_fallback(raw_data(src[1:])), u64(987654321))
}

@(test)
test_asm_when_correlated :: proc(t: ^testing.T) {
	src, dst: [32]u16
	for i in 0..<32 {
		src[i] = u16(i + 1)
	}
	asm_when_dup_cond(raw_data(dst[:]), raw_data(src[:]), 32)
	for i in 0..<32 {
		testing.expect_value(t, dst[i], u16(i + 1))
	}

	dst2: [32]u16
	asm_when_dup_cond(raw_data(dst2[:]), raw_data(src[:]), 16)
	for i in 0..<16 {
		testing.expect_value(t, dst2[i], u16(i + 1))
	}
	for i in 16..<32 {
		testing.expect_value(t, dst2[i], u16(0))
	}

	testing.expect_value(t, asm_when_correlated_taps(1, 4), u64(5))
	testing.expect_value(t, asm_when_correlated_taps(1, 6), u64(17))
	testing.expect_value(t, asm_when_correlated_taps(1, 8), u64(39))
}
