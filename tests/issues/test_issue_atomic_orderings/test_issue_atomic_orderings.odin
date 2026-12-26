// The atomic memory ordering warnings, each next to a case which must stay quiet
package test_issues

import "base:intrinsics"
import "core:sync"

// A release store which only relaxed loads read
release_flag: u32
release_set :: proc() { intrinsics.atomic_store_explicit(&release_flag, 1, .Release) } // warning
release_get :: proc() -> u32 { return intrinsics.atomic_load_explicit(&release_flag, .Relaxed) }

// An acquire load of what only relaxed stores write
acquire_flag: u32
acquire_set :: proc() { intrinsics.atomic_store_explicit(&acquire_flag, 1, .Relaxed) }
acquire_get :: proc() -> u32 { return intrinsics.atomic_load_explicit(&acquire_flag, .Acquire) } // warning

// A release read-modify-write is no different, but one only read-modify-written, e.g. a counter, is fine
rmw_flag: u32
rmw_set :: proc() { intrinsics.atomic_add_explicit(&rmw_flag, 1, .Release) } // warning
rmw_get :: proc() -> u32 { return intrinsics.atomic_load_explicit(&rmw_flag, .Relaxed) }
counter: u32
counter_add :: proc() { intrinsics.atomic_add_explicit(&counter, 1, .Release) }
counter_take :: proc() -> u32 { return intrinsics.atomic_exchange_explicit(&counter, 0, .Relaxed) }

// Fine: the address escapes, so it may be accessed through it
escaped_flag: u32
escaped_ptr :: proc() -> ^u32 { return &escaped_flag }
escaped_set :: proc() { intrinsics.atomic_store_explicit(&escaped_flag, 1, .Release) }
escaped_get :: proc() -> u32 { return intrinsics.atomic_load_explicit(&escaped_flag, .Relaxed) }

// Fine: an acquire fence after the relaxed load, in the same procedure, in a callee, or in a caller
fenced_a, fenced_b, fenced_c: u32
fenced_set :: proc() {
	intrinsics.atomic_store_explicit(&fenced_a, 1, .Release)
	intrinsics.atomic_store_explicit(&fenced_b, 1, .Release)
	intrinsics.atomic_store_explicit(&fenced_c, 1, .Release)
}
acquire_fence :: proc() { intrinsics.atomic_thread_fence(.Acquire) }
fenced_here :: proc() -> u32 {
	v := intrinsics.atomic_load_explicit(&fenced_a, .Relaxed)
	intrinsics.atomic_thread_fence(.Acquire)
	return v
}
fenced_callee :: proc() -> u32 {
	v := intrinsics.atomic_load_explicit(&fenced_b, .Relaxed)
	acquire_fence()
	return v
}
fenced_peek :: proc() -> u32 { return intrinsics.atomic_load_explicit(&fenced_c, .Relaxed) }
fenced_caller :: proc() -> u32 {
	v := fenced_peek()
	acquire_fence()
	return v
}

// An acquire fence before the load, or in another arm of a branch, does not count
before_flag: u32
before_set :: proc() { intrinsics.atomic_store_explicit(&before_flag, 1, .Release) } // warning
before_get :: proc() -> u32 {
	intrinsics.atomic_thread_fence(.Acquire)
	return intrinsics.atomic_load_explicit(&before_flag, .Relaxed)
}
arm_flag: u32
arm_set :: proc() { intrinsics.atomic_store_explicit(&arm_flag, 1, .Release) } // warning
arm_get :: proc(c: bool) -> u32 {
	if c {
		return intrinsics.atomic_load_explicit(&arm_flag, .Relaxed)
	} else {
		intrinsics.atomic_thread_fence(.Acquire)
	}
	return 0
}

// A weak compare-exchange whose `ok` is ignored
weak: u32
weak_ignored :: proc() -> u32 { return intrinsics.atomic_compare_exchange_weak(&weak, 0, 1) } // warning
weak_used :: proc() -> bool {
	_, ok := intrinsics.atomic_compare_exchange_weak(&weak, 0, 1)
	return ok
}

// A futex woken before it is written
Event :: struct {
	state: sync.Futex,
}
wake_early :: proc(e: ^Event) {
	sync.futex_broadcast(&e.state) // warning
	intrinsics.atomic_store_explicit(&e.state, 1, .Release)
}
wake_after :: proc(e: ^Event) {
	intrinsics.atomic_store_explicit(&e.state, 1, .Release)
	sync.futex_broadcast(&e.state)
}
event_wait :: proc(e: ^Event) {
	for intrinsics.atomic_load_explicit(&e.state, .Acquire) == 0 {
		sync.futex_wait(&e.state, 0)
	}
}

// A signal fence where a thread fence would pair
signal_flag: u32
signal_set :: proc() { intrinsics.atomic_store_explicit(&signal_flag, 1, .Release) } // warning
signal_get :: proc() -> u32 {
	v := intrinsics.atomic_load_explicit(&signal_flag, .Relaxed)
	intrinsics.atomic_signal_fence(.Acquire)
	return v
}

// Atomics on a local which nothing else can reach
local_only :: proc() -> u32 {
	x: u32
	intrinsics.atomic_store(&x, 1) // warning
	return intrinsics.atomic_load(&x)
}
local_shared :: proc() -> u32 {
	x: u32
	local_store(&x)
	return intrinsics.atomic_load(&x)
}
local_store :: proc(p: ^u32) { intrinsics.atomic_store(p, 1) }
local_shared_by_loop :: proc(s: []u32) -> u32 {
	x: u32
	for p := &x; _ in s { local_store(p) }
	return intrinsics.atomic_load(&x)
}
local_shared_with_defer_unlock :: proc(mu: ^sync.Mutex) -> u32 {
	sync.mutex_lock(mu)
	defer sync.mutex_unlock(mu)
	x: u32
	local_store(&x)
	return intrinsics.atomic_load(&x)
}

// Atomics on a @(thread_local) whose address is never taken
@(thread_local) tls_count: u32
tls_add :: proc() { intrinsics.atomic_add(&tls_count, 1) } // warning
@(thread_local) tls_shared: u32
tls_shared_ptr :: proc() -> ^u32 { return &tls_shared }
tls_shared_add :: proc() { intrinsics.atomic_add(&tls_shared, 1) }

// Mixing volatile and atomic accesses of the same location
mixed: u32
mixed_volatile :: proc() -> u32 { return intrinsics.volatile_load(&mixed) } // warning
mixed_atomic :: proc() -> u32 { return intrinsics.atomic_load(&mixed) }
mmio: u32
mmio_read :: proc() -> u32 { return intrinsics.volatile_load(&mmio) }

// Dekker-style store-then-load pairs, unless .Seq_Cst orders both sides
dekker_a, dekker_b: u32
dekker_1 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&dekker_a, 1, .Release) // warning
	return intrinsics.atomic_load_explicit(&dekker_b, .Acquire)
}
dekker_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&dekker_b, 1, .Release)
	return intrinsics.atomic_load_explicit(&dekker_a, .Acquire)
}
seq_a, seq_b: u32
seq_1 :: proc() -> u32 {
	intrinsics.atomic_store(&seq_a, 1)
	return intrinsics.atomic_load(&seq_b)
}
seq_2 :: proc() -> u32 {
	intrinsics.atomic_store(&seq_b, 1)
	return intrinsics.atomic_load(&seq_a)
}

// Accessing the same location atomically with different sizes
Pair :: struct #align(8) {
	a, b: u32,
}
pair: Pair
pair_narrow :: proc() -> u32 { return intrinsics.atomic_load(&pair.a) }
pair_wide :: proc() -> u64 { return intrinsics.atomic_load((^u64)(&pair.a)) } // warning

// Distinct constant array indices do not form a Dekker pair
arr_a: [2]u32
arr_b: u32
arr_distinct_1 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&arr_a[0], 1, .Release)
	return intrinsics.atomic_load_explicit(&arr_b, .Acquire)
}
arr_distinct_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&arr_b, 1, .Release)
	return intrinsics.atomic_load_explicit(&arr_a[1], .Acquire)
}

// Real Dekker on distinct constant array elements
arr_dekker: [2]u32
arr_dekker_1 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&arr_dekker[0], 1, .Release) // warning
	return intrinsics.atomic_load_explicit(&arr_dekker[1], .Acquire)
}
arr_dekker_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&arr_dekker[1], 1, .Release)
	return intrinsics.atomic_load_explicit(&arr_dekker[0], .Acquire)
}

// Store-load separated on both sides by the same exclusive mutex
mu_shared: sync.Mutex
mu_a, mu_b: u32
mu_ordered_1 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_a, 1, .Release)
	sync.mutex_lock(&mu_shared)
	defer sync.mutex_unlock(&mu_shared)
	return intrinsics.atomic_load_explicit(&mu_b, .Acquire)
}
mu_ordered_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_b, 1, .Release)
	sync.mutex_lock(&mu_shared)
	defer sync.mutex_unlock(&mu_shared)
	return intrinsics.atomic_load_explicit(&mu_a, .Acquire)
}

// Store-load separated on both sides by the same .Acq_Rel RMW barrier
rmw_barrier: i32
rmw_a, rmw_b: u32
rmw_ordered_1 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&rmw_a, 1, .Release)
	intrinsics.atomic_sub_explicit(&rmw_barrier, 1, .Acq_Rel)
	return intrinsics.atomic_load_explicit(&rmw_b, .Acquire)
}
rmw_ordered_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&rmw_b, 1, .Release)
	intrinsics.atomic_sub_explicit(&rmw_barrier, 1, .Acq_Rel)
	return intrinsics.atomic_load_explicit(&rmw_a, .Acquire)
}

// Store-load with lock on only one side still warns
mu_one: sync.Mutex
mu_one_a, mu_one_b: u32
mu_one_1 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_one_a, 1, .Release)
	sync.mutex_lock(&mu_one)
	defer sync.mutex_unlock(&mu_one)
	return intrinsics.atomic_load_explicit(&mu_one_b, .Acquire)
}
mu_one_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_one_b, 1, .Release) // warning
	return intrinsics.atomic_load_explicit(&mu_one_a, .Acquire)
}

// Store-load separated by the same mutex inside the store's branch arm
mu_arm: sync.Mutex
mu_arm_a, mu_arm_b: u32
mu_arm_1 :: proc(cond: bool) -> u32 {
	if cond {
		intrinsics.atomic_store_explicit(&mu_arm_a, 1, .Release)
		sync.mutex_lock(&mu_arm)
		sync.mutex_unlock(&mu_arm)
	}
	return intrinsics.atomic_load_explicit(&mu_arm_b, .Acquire)
}
mu_arm_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_arm_b, 1, .Release)
	sync.mutex_lock(&mu_arm)
	defer sync.mutex_unlock(&mu_arm)
	return intrinsics.atomic_load_explicit(&mu_arm_a, .Acquire)
}

// Conditional mutex in a separate arm enclosing neither store nor load still warns
mu_cond: sync.Mutex
mu_cond_a, mu_cond_b: u32
mu_cond_1 :: proc(cond: bool) -> u32 {
	intrinsics.atomic_store_explicit(&mu_cond_a, 1, .Release) // warning
	if cond {
		sync.mutex_lock(&mu_cond)
		sync.mutex_unlock(&mu_cond)
	}
	return intrinsics.atomic_load_explicit(&mu_cond_b, .Acquire)
}
mu_cond_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_cond_b, 1, .Release)
	sync.mutex_lock(&mu_cond)
	defer sync.mutex_unlock(&mu_cond)
	return intrinsics.atomic_load_explicit(&mu_cond_a, .Acquire)
}

// Early break from a labeled block bypasses a mutex barrier before the load
mu_brk: sync.Mutex
mu_brk_a, mu_brk_b: u32
mu_brk_1 :: proc(cond, early: bool) -> u32 {
	blk: if cond {
		intrinsics.atomic_store_explicit(&mu_brk_a, 1, .Release) // warning
		if early {
			break blk
		}
		sync.mutex_lock(&mu_brk)
		sync.mutex_unlock(&mu_brk)
	}
	return intrinsics.atomic_load_explicit(&mu_brk_b, .Acquire)
}
mu_brk_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_brk_b, 1, .Release)
	sync.mutex_lock(&mu_brk)
	defer sync.mutex_unlock(&mu_brk)
	return intrinsics.atomic_load_explicit(&mu_brk_a, .Acquire)
}

// Early continue in a loop bypasses a mutex barrier before a later iteration's load
mu_cont: sync.Mutex
mu_cont_a, mu_cont_b: u32
mu_cont_1 :: proc(n: int, cond, early: bool) -> u32 {
	for _ in 0..<n {
		if cond {
			intrinsics.atomic_store_explicit(&mu_cont_a, 1, .Release) // warning
			if early {
				continue
			}
			sync.mutex_lock(&mu_cont)
			sync.mutex_unlock(&mu_cont)
		}
		return intrinsics.atomic_load_explicit(&mu_cont_b, .Acquire)
	}
	return 0
}
mu_cont_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_cont_b, 1, .Release)
	sync.mutex_lock(&mu_cont)
	defer sync.mutex_unlock(&mu_cont)
	return intrinsics.atomic_load_explicit(&mu_cont_a, .Acquire)
}

// or_break bypasses a mutex barrier before the load
orbrk_helper :: proc(ok: bool) -> (int, bool) { return 0, ok }
mu_orbrk: sync.Mutex
mu_orbrk_a, mu_orbrk_b: u32
mu_orbrk_1 :: proc(cond, ok: bool) -> u32 {
	blk: if cond {
		intrinsics.atomic_store_explicit(&mu_orbrk_a, 1, .Release) // warning
		_ = orbrk_helper(ok) or_break blk
		sync.mutex_lock(&mu_orbrk)
		sync.mutex_unlock(&mu_orbrk)
	}
	return intrinsics.atomic_load_explicit(&mu_orbrk_b, .Acquire)
}
mu_orbrk_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_orbrk_b, 1, .Release)
	sync.mutex_lock(&mu_orbrk)
	defer sync.mutex_unlock(&mu_orbrk)
	return intrinsics.atomic_load_explicit(&mu_orbrk_a, .Acquire)
}

// Short-circuit && bypasses an .Acq_Rel RMW barrier before the load
rmw_sc: i32
rmw_sc_a, rmw_sc_b: u32
rmw_sc_1 :: proc(cond: bool) -> u32 {
	intrinsics.atomic_store_explicit(&rmw_sc_a, 1, .Release) // warning
	_ = cond && intrinsics.atomic_sub_explicit(&rmw_sc, 1, .Acq_Rel) != 0
	return intrinsics.atomic_load_explicit(&rmw_sc_b, .Acquire)
}
rmw_sc_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&rmw_sc_b, 1, .Release)
	intrinsics.atomic_sub_explicit(&rmw_sc, 1, .Acq_Rel)
	return intrinsics.atomic_load_explicit(&rmw_sc_a, .Acquire)
}

// Early return exits before the load, so remaining paths still pass the mutex barrier
mu_ret: sync.Mutex
mu_ret_a, mu_ret_b: u32
mu_ret_1 :: proc(cond, early: bool) -> u32 {
	if cond {
		intrinsics.atomic_store_explicit(&mu_ret_a, 1, .Release)
		if early {
			return 0
		}
		sync.mutex_lock(&mu_ret)
		sync.mutex_unlock(&mu_ret)
	}
	return intrinsics.atomic_load_explicit(&mu_ret_b, .Acquire)
}
mu_ret_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_ret_b, 1, .Release)
	sync.mutex_lock(&mu_ret)
	defer sync.mutex_unlock(&mu_ret)
	return intrinsics.atomic_load_explicit(&mu_ret_a, .Acquire)
}

// Both arms of a branch lock the same mutex before the load
mu_dia: sync.Mutex
mu_dia_a, mu_dia_b: u32
mu_dia_1 :: proc(cond: bool) -> u32 {
	intrinsics.atomic_store_explicit(&mu_dia_a, 1, .Release)
	if cond {
		sync.mutex_lock(&mu_dia)
		sync.mutex_unlock(&mu_dia)
	} else {
		sync.mutex_lock(&mu_dia)
		sync.mutex_unlock(&mu_dia)
	}
	return intrinsics.atomic_load_explicit(&mu_dia_b, .Acquire)
}
mu_dia_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&mu_dia_b, 1, .Release)
	sync.mutex_lock(&mu_dia)
	defer sync.mutex_unlock(&mu_dia)
	return intrinsics.atomic_load_explicit(&mu_dia_a, .Acquire)
}

// Load is unreachable from store due to unconditional return in the store branch
unreach_a, unreach_b: u32
unreach_1 :: proc(cond: bool) -> u32 {
	if cond {
		intrinsics.atomic_store_explicit(&unreach_a, 1, .Release)
		return 0
	}
	return intrinsics.atomic_load_explicit(&unreach_b, .Acquire)
}
unreach_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&unreach_b, 1, .Release)
	return intrinsics.atomic_load_explicit(&unreach_a, .Acquire)
}

// Conditional .Seq_Cst fence does not cut all CFG paths from store to load
seq_cond_a, seq_cond_b: u32
seq_cond_1 :: proc(c: bool) -> u32 {
	intrinsics.atomic_store_explicit(&seq_cond_a, 1, .Release) // warning
	if c {
		intrinsics.atomic_thread_fence(.Seq_Cst)
	}
	return intrinsics.atomic_load_explicit(&seq_cond_b, .Acquire)
}
seq_cond_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&seq_cond_b, 1, .Release)
	intrinsics.atomic_thread_fence(.Seq_Cst)
	return intrinsics.atomic_load_explicit(&seq_cond_a, .Acquire)
}

// Both arms of a branch execute a .Seq_Cst fence between store and load
seq_dia_a, seq_dia_b: u32
seq_dia_1 :: proc(c: bool) -> u32 {
	intrinsics.atomic_store_explicit(&seq_dia_a, 1, .Release)
	if c {
		intrinsics.atomic_thread_fence(.Seq_Cst)
	} else {
		intrinsics.atomic_thread_fence(.Seq_Cst)
	}
	return intrinsics.atomic_load_explicit(&seq_dia_b, .Acquire)
}
seq_dia_2 :: proc() -> u32 {
	intrinsics.atomic_store_explicit(&seq_dia_b, 1, .Release)
	intrinsics.atomic_thread_fence(.Seq_Cst)
	return intrinsics.atomic_load_explicit(&seq_dia_a, .Acquire)
}
