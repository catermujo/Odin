#+build arm64
package test_issue_asm_macro_errors

// Direct recursion
self_rec :: asm(x: u64) -> (r: u64) {
	r = self_rec(x)
}

// Mutual recursion
mut_a :: asm(x: u64) -> (r: u64) {
	r = mut_b(x)
}
mut_b :: asm(x: u64) -> (r: u64) {
	r = mut_a(x)
}

// Bad operand counts
two_in :: asm(x, y: u64) -> (r: u64) {
	add r, x, y
}
bad_in_count :: asm(x: u64) -> (r: u64) {
	r = two_in(x)
}

one_out :: asm(x: u64) -> (r: u64) {
	add r, x, 1
}
bad_out_count :: asm(x: u64) {
	one_out(x)
}

// Bad operand type
vec16 :: asm(x: #simd[16]u8) -> (r: #simd[16]u8) {
	mov r, x
}
bad_simd_arg :: asm(x: #simd[8]i16) -> (r: #simd[8]i16) {
	r = vec16(x)
}

// Tied operand mismatch
tied_add :: asm(a: u64, $K: u64) -> (r: u64) [a -> r] {
	add r, a, K
}
bad_tied_call :: asm(x: u64) -> (r: u64) {
	r = tied_add(x, 3)
}

// Non-constant when condition
bad_when :: asm(x: u64) -> (r: u64) {
	when x == 1 {
		mov r, x
	} else {
		add r, x, 1
	}
}

// Dynamic when missing output on false branch
bad_when_out :: asm(x: u64, $F: bool) -> (r: u64) {
	when F {
		add r, x, 1
	}
}

// Compound `$`-param expression passed to macro immediate operand
imm_leaf :: asm(x: u64, $K: u64) -> (r: u64) {
	add r, x, K
}
bad_compound_imm :: asm(x: u64, $M: u64) -> (r: u64) {
	r = imm_leaf(x, M + 1)
}

// Pin mismatches on macro parameter
pinned_in :: asm(a: u64) -> (r: u64) [a = %x9] {
	mov r, a
}
bad_pin_non_reg :: asm(x: u64) -> (r: u64) {
	r = pinned_in(x)
}

main :: proc() {
	_ = self_rec(1)
	_ = mut_a(1)
	_ = bad_in_count(1)
	bad_out_count(1)
	v: #simd[8]i16
	_ = bad_simd_arg(v)
	_ = bad_tied_call(1)
	_ = bad_when(1)
	_ = bad_when_out(1, true)
	_ = bad_compound_imm(1, 2)
	_ = bad_pin_non_reg(1)
}
