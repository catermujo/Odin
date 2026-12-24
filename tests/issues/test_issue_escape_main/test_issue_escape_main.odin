// Container invalidation and temp_allocator checks still run in the entry point,
// while local-to-global stack escapes remain muted until process exit.
package test_issues

g_main_ptr: ^int

main :: proc() {
	local := 1
	g_main_ptr = &local // no warning in main

	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	p := &arr[0]
	append(&arr, 2)
	_ = p^ // warning: invalidated by append

	arr2 := make([dynamic]int)
	defer delete(arr2)
	append(&arr2, 1)
	s := arr2[:]
	resize(&arr2, 64)
	_ = s[0] // warning: invalidated by resize

	t := make([]int, 4, context.temp_allocator)
	free_all(context.temp_allocator)
	_ = t[0] // warning: temp_allocator freed
}
