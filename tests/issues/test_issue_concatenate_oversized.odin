package test_issues

import "base:intrinsics"

main :: proc() {
	a := intrinsics.concatenate([0]int{9}, [2]int{})
	b := intrinsics.concatenate([1]int{1}, [0]int{2})
	_ = a
	_ = b
}
