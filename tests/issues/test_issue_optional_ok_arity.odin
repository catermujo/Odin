package test_issues

bad_ok_1 :: proc(x: int) -> int #optional_ok { return x + 1 }
bad_ok_poly :: proc(v: $T) -> T #optional_ok { return v + 1 }
bad_alloc_1 :: proc(x: int) -> int #optional_allocator_error { return x + 1 }
bad_both_1 :: proc(x: int) -> int #optional_ok #optional_allocator_error { return x + 1 }

main :: proc() {
	_ = bad_ok_1(1)
	_ = bad_ok_poly(i64(2))
	_ = bad_alloc_1(3)
	_ = bad_both_1(4)
}
