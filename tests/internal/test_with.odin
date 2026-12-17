package test_internal

import "core:testing"

@(private="file")
With_Log :: struct {
	events: [32]int,
	count:  int,
}

@(private="file")
with_log_push :: proc(l: ^With_Log, ev: int) {
	l.events[l.count] = ev
	l.count += 1
}

@(private="file")
@(deferred_in=with_end)
with_begin :: proc(l: ^With_Log, id: int) {
	with_log_push(l, id)
}

@(private="file")
with_end :: proc(l: ^With_Log, id: int) {
	with_log_push(l, -id)
}

@(private="file")
@(deferred_in_out=with_end_val)
with_begin_val :: proc(l: ^With_Log, id: int) -> int {
	with_log_push(l, id)
	return id * 10
}

@(private="file")
with_end_val :: proc(l: ^With_Log, id: int, val: int) {
	with_log_push(l, -(id + val))
}

@(private="file")
with_group :: proc{
	with_begin,
	with_begin_pair,
}

@(private="file")
@(deferred_in=with_end_pair)
with_begin_pair :: proc(l: ^With_Log, a, b: int) {
	with_log_push(l, a + b)
}

@(private="file")
with_end_pair :: proc(l: ^With_Log, a, b: int) {
	with_log_push(l, -(a + b))
}

@(test)
test_with_scoped_siblings :: proc(t: ^testing.T) {
	l: With_Log
	with with_begin(&l, 1) {
		with_log_push(&l, 100)
	}
	with with_begin(&l, 2) {
		with_log_push(&l, 200)
	}
	expected := [?]int{1, 100, -1, 2, 200, -2}
	testing.expect_value(t, l.count, len(expected))
	for i in 0..<len(expected) {
		testing.expect_value(t, l.events[i], expected[i])
	}
}

@(test)
test_with_bindings_and_inline :: proc(t: ^testing.T) {
	l: With_Log
	outer_val := 0

	{
		with v := with_begin_val(&l, 1) {
			testing.expect_value(t, v, 10)
			with_log_push(&l, v)
		}
		with outer_val = with_begin_val(&l, 2) {
			testing.expect_value(t, outer_val, 20)
			with_log_push(&l, outer_val)
		}
		// Inline with defers to the enclosing block
		with inline_v := with_begin_val(&l, 3)
		testing.expect_value(t, inline_v, 30)
		with with_begin(&l, 4)
		with_log_push(&l, 99)
	}
	testing.expect_value(t, outer_val, 20)

	// Block 1: 1, 10, -11
	// Block 2: 2, 20, -22
	// Inline 3, Inline 4, body 99, then LIFO defers: -4, -33
	expected := [?]int{1, 10, -11, 2, 20, -22, 3, 4, 99, -4, -33}
	testing.expect_value(t, l.count, len(expected))
	for i in 0..<len(expected) {
		testing.expect_value(t, l.events[i], expected[i])
	}
}

@(test)
test_with_newline_brace_and_explicit_semi :: proc(t: ^testing.T) {
	l: With_Log
	{
		with with_begin(&l, 1)
		{
			with_log_push(&l, 10)
		}
		with with_begin(&l, 2);
		{
			with_log_push(&l, 20)
		}
		with_log_push(&l, 30)
	}
	// First attaches `{` as block body: 1, 10, -1.
	// Second has explicit `;`, so it's inline and ends at the outer block: 2, 20, 30, -2.
	expected := [?]int{1, 10, -1, 2, 20, 30, -2}
	testing.expect_value(t, l.count, len(expected))
	for i in 0..<len(expected) {
		testing.expect_value(t, l.events[i], expected[i])
	}
}

@(test)
test_with_label_break_and_defer_order :: proc(t: ^testing.T) {
	l: With_Log
	done: with with_begin(&l, 1) {
		defer with_log_push(&l, 50)
		with_log_push(&l, 10)
		if true {
			break done
		}
		with_log_push(&l, 999)
	}
	with with_group(&l, 2, 3) {
		with_log_push(&l, 20)
	}
	// Inside `done`: 1, 10, then body defer 50, then opener defer -1.
	// Then proc group: 5, 20, -5.
	expected := [?]int{1, 10, 50, -1, 5, 20, -5}
	testing.expect_value(t, l.count, len(expected))
	for i in 0..<len(expected) {
		testing.expect_value(t, l.events[i], expected[i])
	}
}
