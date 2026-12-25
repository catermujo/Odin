package test_internal

import "base:runtime"
import "core:testing"

@(private="file")
@(disabled=true)
disabled_rawptr_target :: proc(p: ^int) {
	p^ += 99
}

@(private="file")
global_assert_ptr := rawptr(assert)

@(test)
test_disabled_proc_rawptr :: proc(t: ^testing.T) {
	n := 0
	disabled_rawptr_target(&n)
	testing.expect_value(t, n, 0)
	testing.expect(t, rawptr(disabled_rawptr_target) != nil)
	testing.expect(t, rawptr(runtime.assert) == global_assert_ptr)
}
