package test_issues

Const_Val :: 42

main :: proc() {
	x := 1
	a := lambda [&undeclared]() -> int { return undeclared }
	b := lambda [undeclared]() -> int { return undeclared }
	c := lambda [Const_Val, x]() -> int { return x }
	_ = a
	_ = b
	_ = c
}
