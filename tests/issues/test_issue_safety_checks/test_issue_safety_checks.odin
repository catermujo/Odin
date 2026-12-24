// Container invalidation, context.temp_allocator escape, and guarded_by checks
package test_issues

import "core:strings"
import "core:sync"

// --- Container invalidation ---

bad_append_ptr :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	p := &arr[0]
	append(&arr, 2)
	return p^ // warning
}

bad_param_append_ptr :: proc(arr: ^[dynamic]int) -> int {
	p := &arr[0]
	append(arr, 2)
	return p^ // warning
}

bad_resize_slice :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	s := arr[:]
	resize(&arr, 100)
	return s[0] // warning
}

bad_delete_ptr :: proc() -> int {
	arr := make([dynamic]int)
	append(&arr, 1)
	p := &arr[0]
	delete(arr)
	return p^ // warning
}

bad_map_insert_ptr :: proc() -> int {
	m := make(map[int]int)
	defer delete(m)
	m[1] = 10
	p := &m[1]
	m[2] = 20
	return p^ // warning
}

bad_loop_invalidation :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	p := &arr[0]
	sum := 0
	for i in 0..<5 {
		sum += p^ // warning
		append(&arr, i)
	}
	return sum
}

consume_slice :: proc(s: []int) -> int {
	return len(s)
}

bad_call_arg_invalidated :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	s := arr[:]
	resize(&arr, 100)
	return consume_slice(s) // warning
}

ok_refresh_after_append :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	p := &arr[0]
	append(&arr, 2)
	p = &arr[0]
	return p^
}

ok_loop_refresh :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	sum := 0
	for i in 0..<5 {
		append(&arr, i)
		p := &arr[i]
		sum += p^
	}
	return sum
}

ok_len_after_invalidation :: proc() -> int {
	arr := make([dynamic]int)
	defer delete(arr)
	append(&arr, 1)
	s := arr[:]
	resize(&arr, 100)
	return len(s)
}

Tree_Node :: struct {
	name:     string,
	children: [dynamic]Tree_Node,
}

// `curr` is the node that owns the array it grows, never an element of it, also once it walked down to one
ok_tree_walk_append :: proc(root: ^Tree_Node, path: []string) {
	curr := root
	for name in path {
		append(&curr.children, Tree_Node{name = name})
		curr = &curr.children[len(curr.children)-1]
	}
}

ok_tree_walk_search_inject :: proc(root: ^Tree_Node, path: []string) {
	curr := root
	outer: for name in path {
		for &child in curr.children {
			if child.name == name {
				curr = &child
				continue outer
			}
		}
		inject_at(&curr.children, 0, Tree_Node{name = name})
		curr = &curr.children[0]
	}
}

ok_tree_walk_local_root :: proc() -> int {
	root: Tree_Node
	curr := &root
	for _ in 0..<3 {
		append(&curr.children, Tree_Node{})
		curr = &curr.children[0]
	}
	return len(curr.children)
}

bad_tree_walk_sibling :: proc(root: ^Tree_Node) -> string {
	append(&root.children, Tree_Node{})
	first := &root.children[0]
	append(&root.children, Tree_Node{})
	return first.name // warning
}

// --- temp_allocator escape ---

g_slice: []int
g_str:   string

make_temp_str :: proc() -> string {
	return strings.clone("hello", context.temp_allocator)
}

bad_temp_global :: proc() {
	g_slice = make([]int, 4, context.temp_allocator) // warning
}

bad_temp_global_via_helper :: proc() {
	g_str = make_temp_str() // warning
}

bad_temp_use_after_free_all :: proc() -> int {
	s := make([]int, 4, context.temp_allocator)
	free_all(context.temp_allocator)
	return s[0] // warning
}

ok_temp_global_cleared :: proc() {
	g_slice = make([]int, 4, context.temp_allocator)
	defer g_slice = nil
	_ = g_slice[0]
}

ok_temp_realloc_after_free_all :: proc() -> int {
	s := make([]int, 4, context.temp_allocator)
	free_all(context.temp_allocator)
	s = make([]int, 4, context.temp_allocator)
	return s[0]
}

// --- guarded_by ---

g_mu: sync.Mutex

@(guarded_by=g_mu)
g_val: int

Shared_State :: struct {
	mu:    sync.Mutex,
	count: int #guarded_by(mu),
}

RW_State :: struct {
	mu:    sync.RW_Mutex,
	count: int #guarded_by(mu),
}

bad_global_unlocked_write :: proc() {
	g_val = 42 // warning
}

bad_global_unlocked_read :: proc() -> int {
	return g_val // warning
}

bad_global_after_unlock :: proc() {
	sync.mutex_lock(&g_mu)
	sync.mutex_unlock(&g_mu)
	g_val = 99 // warning
}

bad_struct_unlocked_write :: proc(st: ^Shared_State) {
	st.count += 1 // warning
}

bad_rw_write_under_shared :: proc(rw: ^RW_State) {
	sync.rw_mutex_shared_lock(&rw.mu)
	defer sync.rw_mutex_shared_unlock(&rw.mu)
	rw.count = 1 // warning
}

ok_global_locked :: proc() -> int {
	sync.mutex_lock(&g_mu)
	defer sync.mutex_unlock(&g_mu)
	g_val = 42
	return g_val
}

ok_global_guard :: proc() {
	if sync.mutex_guard(&g_mu) {
		g_val = 42
	}
}

ok_struct_locked :: proc(st: ^Shared_State) {
	sync.mutex_lock(&st.mu)
	defer sync.mutex_unlock(&st.mu)
	st.count += 1
}

ok_rw_read_under_shared :: proc(rw: ^RW_State) -> int {
	sync.rw_mutex_shared_lock(&rw.mu)
	defer sync.rw_mutex_shared_unlock(&rw.mu)
	return rw.count
}

ok_local_constructor :: proc() -> Shared_State {
	s: Shared_State
	s.count = 0
	return s
}

bad_global_after_if_guard :: proc() {
	if sync.mutex_guard(&g_mu) {
		g_val = 1
	}
	g_val = 2 // warning
}

bad_global_after_with_guard :: proc() {
	with sync.mutex_guard(&g_mu) {
		g_val = 1
	}
	g_val = 2 // warning
}

bad_global_after_block_defer_unlock :: proc() {
	{
		sync.mutex_lock(&g_mu)
		defer sync.mutex_unlock(&g_mu)
		g_val = 1
	}
	g_val = 2 // warning
}

bad_rw_shared_after_scoped_exclusive :: proc(rw: ^RW_State) {
	{
		sync.rw_mutex_lock(&rw.mu)
		defer sync.rw_mutex_unlock(&rw.mu)
		rw.count = 1
	}
	if sync.rw_mutex_shared_guard(&rw.mu) {
		rw.count = 2 // warning
	}
}
