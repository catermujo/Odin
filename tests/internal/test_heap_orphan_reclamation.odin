package test_internal

import "base:intrinsics"
import "base:runtime"
import "core:sync"
import "core:testing"
import "core:thread"

when runtime.ODIN_VIRTUAL_MEMORY_SUPPORTED {

@(private="file")
heap_orphan_test_mutex: sync.Mutex

@(private="file")
Heap_Orphan_Worker_Batch :: struct {
	small_a:   [^]u8,
	small_b:   [^]u8,
	large_buf: [^]u8,
	huge_buf:  [^]u8,
	tag:       u8,
}

@(private="file")
HEAP_ORPHAN_SMALL_A_SIZE :: 64
@(private="file")
HEAP_ORPHAN_SMALL_B_SIZE :: 2048
@(private="file")
HEAP_ORPHAN_LARGE_SIZE   :: 64 * runtime.Kilobyte
@(private="file")
HEAP_ORPHAN_HUGE_SIZE    :: runtime.Megabyte

@(private="file")
touch_pages_with_tag :: proc(buf: [^]u8, size: int, tag: u8) {
	for i := 0; i < size; i += 4096 {
		buf[i] = tag
	}
	if size > 0 {
		buf[size - 1] = tag ~ 0x5A
	}
}

@(private="file")
verify_pages_with_tag :: proc(buf: [^]u8, size: int, tag: u8) -> bool {
	for i := 0; i < size; i += 4096 {
		if buf[i] != tag {
			return false
		}
	}
	if size > 0 && buf[size - 1] != (tag ~ 0x5A) {
		return false
	}
	return true
}

@(private="file", no_sanitize_address)
count_in_use_orphans :: proc() -> int {
	runtime.heap_orphanage_lock(&runtime.heap_orphanage.in_use_lock)
	defer intrinsics.atomic_store_explicit(&runtime.heap_orphanage.in_use_lock, 0, .Release)
	count := 0
	for seg := runtime.heap_orphanage.in_use_head; seg != nil; seg = seg.next_segment {
		count += 1
	}
	return count
}

@(private="file", no_sanitize_address)
count_empty_orphans :: proc() -> int {
	head := transmute(runtime.Tagged_Pointer)intrinsics.atomic_load_explicit(cast(^u64)&runtime.heap_orphanage.empty, .Acquire)
	return int(head.pointer & runtime.ODIN_HEAP_ORPHANAGE_COUNT_BITS)
}

// Exiting worker threads with live allocations hand their segments to
// `heap_orphanage.in_use_head`. When another thread frees all of those
// allocations without triggering adoption, the orphaned segments must be
// reclaimed directly so memory stays bounded across repeated cycles.
@(test)
test_heap_orphan_direct_reclamation_bounded_memory :: proc(t: ^testing.T) {
	sync.mutex_guard(&heap_orphan_test_mutex)

	CYCLES  :: 14
	WORKERS :: 48

	// Warm up this thread's local heap so freeing worker allocations never
	// needs to allocate new slabs or call `heap_adopt_orphan`.
	warm_small := runtime.heap_alloc(HEAP_ORPHAN_SMALL_A_SIZE)
	warm_large := runtime.heap_alloc(HEAP_ORPHAN_LARGE_SIZE)
	runtime.heap_free(warm_small)
	runtime.heap_free(warm_large)

	Worker_Arg :: struct {
		batch:   ^Heap_Orphan_Worker_Batch,
		barrier: ^sync.Barrier,
	}

	worker_proc :: proc(arg: ^Worker_Arg) {
		batch := arg.batch
		batch.small_a   = cast([^]u8)runtime.heap_alloc(HEAP_ORPHAN_SMALL_A_SIZE)
		batch.small_b   = cast([^]u8)runtime.heap_alloc(HEAP_ORPHAN_SMALL_B_SIZE)
		batch.large_buf = cast([^]u8)runtime.heap_alloc(HEAP_ORPHAN_LARGE_SIZE)
		batch.huge_buf  = cast([^]u8)runtime.heap_alloc(HEAP_ORPHAN_HUGE_SIZE)

		touch_pages_with_tag(batch.small_a,   HEAP_ORPHAN_SMALL_A_SIZE, batch.tag)
		touch_pages_with_tag(batch.small_b,   HEAP_ORPHAN_SMALL_B_SIZE, batch.tag + 1)
		touch_pages_with_tag(batch.large_buf, HEAP_ORPHAN_LARGE_SIZE,   batch.tag + 2)
		touch_pages_with_tag(batch.huge_buf,  HEAP_ORPHAN_HUGE_SIZE,    batch.tag + 3)

		// Hold all workers alive until every worker has its own segments so
		// exiting produces WORKERS distinct Small/Large/Huge orphans per cycle.
		sync.barrier_wait(arg.barrier)
	}

	batches: [WORKERS]Heap_Orphan_Worker_Batch
	args:    [WORKERS]Worker_Arg
	workers: [WORKERS]^thread.Thread

	rss_after_warmup: int
	has_rss := false

	for cycle in 0..<CYCLES {
		barrier: sync.Barrier
		sync.barrier_init(&barrier, WORKERS)

		for i in 0..<WORKERS {
			batches[i] = Heap_Orphan_Worker_Batch{
				tag = u8((cycle * WORKERS + i) & 0xFF),
			}
			args[i] = Worker_Arg{
				batch   = &batches[i],
				barrier = &barrier,
			}
			workers[i] = thread.create_and_start_with_poly_data(&args[i], worker_proc)
			testing.expect(t, workers[i] != nil)
		}
		for i in 0..<WORKERS {
			if workers[i] != nil {
				thread.join(workers[i])
				thread.destroy(workers[i])
				workers[i] = nil
			}
		}

		// Free every allocation produced by the exited workers.
		for i in 0..<WORKERS {
			b := &batches[i]
			testing.expect(t, b.small_a != nil && verify_pages_with_tag(b.small_a, HEAP_ORPHAN_SMALL_A_SIZE, b.tag))
			testing.expect(t, b.small_b != nil && verify_pages_with_tag(b.small_b, HEAP_ORPHAN_SMALL_B_SIZE, b.tag + 1))
			testing.expect(t, b.large_buf != nil && verify_pages_with_tag(b.large_buf, HEAP_ORPHAN_LARGE_SIZE, b.tag + 2))
			testing.expect(t, b.huge_buf != nil && verify_pages_with_tag(b.huge_buf, HEAP_ORPHAN_HUGE_SIZE, b.tag + 3))

			runtime.heap_free(b.small_a)
			runtime.heap_free(b.small_b)
			runtime.heap_free(b.large_buf)
			runtime.heap_free(b.huge_buf)
		}

		in_use := count_in_use_orphans()
		empty  := count_empty_orphans()
		testing.expectf(t, in_use == 0, "cycle %d: expected 0 in-use orphaned segments after freeing all worker allocations, got %d", cycle, in_use)
		testing.expectf(t, empty <= runtime.ODIN_HEAP_MAX_EMPTY_ORPHANED_SEGMENTS, "cycle %d: empty orphanage exceeded cap (%d > %d)", cycle, empty, runtime.ODIN_HEAP_MAX_EMPTY_ORPHANED_SEGMENTS)

		if cycle == 1 {
			rss_after_warmup, has_rss = heap_orphan_test_max_rss_bytes()
		}
	}

	if has_rss {
		rss_end, ok := heap_orphan_test_max_rss_bytes()
		testing.expect(t, ok)
		if ok {
			// 12 post-warmup cycles * 48 workers touch > 600 MiB of dirty pages
			// if orphaned segments leak; reclaimed memory stays tightly bounded.
			growth := rss_end - rss_after_warmup
			testing.expectf(t, growth < 192 * runtime.Megabyte, "max RSS grew by %d MiB across %d cycles (warmup=%d MiB, end=%d MiB)", growth / runtime.Megabyte, CYCLES - 2, rss_after_warmup / runtime.Megabyte, rss_end / runtime.Megabyte)
		}
	}
}

// Adopting partially-used non-Huge segments must not latch `may_return = false`
// or strand empty slabs/segments on the adopting thread once remaining live
// allocations are freed.
@(test)
test_heap_orphan_adopted_partial_segment_returns :: proc(t: ^testing.T) {
	sync.mutex_guard(&heap_orphan_test_mutex)

	WORKERS :: 32

	Pair :: struct {
		small_a, small_b: rawptr,
		large_a, large_b: rawptr,
	}

	Producer_Arg :: struct {
		pair:    ^Pair,
		barrier: ^sync.Barrier,
	}

	producer_proc :: proc(arg: ^Producer_Arg) {
		p := arg.pair
		p.small_a = runtime.heap_alloc(64)
		p.small_b = runtime.heap_alloc(64)
		p.large_a = runtime.heap_alloc(64 * runtime.Kilobyte)
		p.large_b = runtime.heap_alloc(64 * runtime.Kilobyte)
		sync.barrier_wait(arg.barrier)
	}

	Consumer_State :: struct {
		pairs:                 []Pair,
		segments_after_adopt:  int,
		segments_after_free:   int,
	}

	@(no_sanitize_address)
	count_local_segments :: proc() -> int {
		if runtime.local_heap == nil {
			return 0
		}
		n := 0
		for seg := runtime.local_heap.segments; seg != nil; seg = seg.next_segment {
			n += 1
		}
		return n
	}

	consumer_proc :: proc(state: ^Consumer_State) {
		// Requesting a Huge block drains `heap_orphanage.in_use_head` onto this
		// thread while each adopted segment still has 1 live allocation.
		trigger := runtime.heap_alloc(runtime.ODIN_HEAP_MAX_BIN_SIZE + runtime.Kilobyte)
		state.segments_after_adopt = count_local_segments()
		runtime.heap_free(trigger)

		// Now free every remaining live allocation on the adopted segments.
		for p in state.pairs {
			runtime.heap_free(p.small_b)
			runtime.heap_free(p.large_b)
		}

		// Trigger a local merge just in case, then inspect remaining segments.
		ping := runtime.heap_alloc(64)
		runtime.heap_free(ping)
		state.segments_after_free = count_local_segments()
	}

	barrier: sync.Barrier
	sync.barrier_init(&barrier, WORKERS)

	pairs: [WORKERS]Pair
	args:  [WORKERS]Producer_Arg
	producers: [WORKERS]^thread.Thread
	for i in 0..<WORKERS {
		args[i] = Producer_Arg{pair = &pairs[i], barrier = &barrier}
		producers[i] = thread.create_and_start_with_poly_data(&args[i], producer_proc)
		testing.expect(t, producers[i] != nil)
	}
	for i in 0..<WORKERS {
		if producers[i] != nil {
			thread.join(producers[i])
			thread.destroy(producers[i])
		}
	}

	// Free half of each worker's allocations while segments are still orphaned
	// so every segment remains live (1 Small + 1 Large allocation) when adopted.
	for p in pairs {
		runtime.heap_free(p.small_a)
		runtime.heap_free(p.large_a)
	}

	state := Consumer_State{pairs = pairs[:]}
	consumer := thread.create_and_start_with_poly_data(&state, consumer_proc)
	testing.expect(t, consumer != nil)
	if consumer != nil {
		thread.join(consumer)
		thread.destroy(consumer)
	}

	// After adopting 64 partially-used segments and freeing their remaining
	// objects, at most 1 cached empty slab per rank may remain on `local_heap`.
	testing.expectf(t, state.segments_after_adopt >= WORKERS, "expected consumer to adopt live orphan segments, got %d", state.segments_after_adopt)
	testing.expectf(t, state.segments_after_free <= 4, "expected adopted segments to return once freed, but %d remained on local_heap", state.segments_after_free)
	testing.expect_value(t, count_in_use_orphans(), 0)
}

// Stress concurrent thread exits (orphaning), remote frees completing the
// final live allocation, concurrent orphan adoption/re-orphaning, and
// empty-orphanage reclamation across repeated multi-thread cycles.
@(test)
test_heap_orphan_concurrent_adopt_and_reclaim_stress :: proc(t: ^testing.T) {
	sync.mutex_guard(&heap_orphan_test_mutex)

	CYCLES    :: 12
	PRODUCERS :: 32
	CONSUMERS :: 4

	Item :: struct {
		small: [^]u8,
		large: [^]u8,
		huge:  [^]u8,
		tag:   u8,
		ready: b32,
	}

	Shared :: struct {
		items:      [PRODUCERS]Item,
		next_claim: int,
		bad_data:   int,
		stop:       b32,
	}

	producer_proc :: proc(item: ^Item) {
		item.small = cast([^]u8)runtime.heap_alloc(128)
		item.large = cast([^]u8)runtime.heap_alloc(32 * runtime.Kilobyte)
		item.huge  = cast([^]u8)runtime.heap_alloc(runtime.ODIN_HEAP_MAX_BIN_SIZE + 4096)

		touch_pages_with_tag(item.small, 128, item.tag)
		touch_pages_with_tag(item.large, 32 * runtime.Kilobyte, item.tag + 1)
		touch_pages_with_tag(item.huge,  runtime.ODIN_HEAP_MAX_BIN_SIZE + 4096, item.tag + 2)
		intrinsics.atomic_store_explicit(&item.ready, true, .Release)
	}

	consumer_proc :: proc(shared: ^Shared) {
		for {
			idx := intrinsics.atomic_add_explicit(&shared.next_claim, 1, .Acq_Rel)
			if idx >= PRODUCERS {
				break
			}
			item := &shared.items[idx]
			for !intrinsics.atomic_load_explicit(&item.ready, .Acquire) {
				intrinsics.cpu_relax()
			}
			if !verify_pages_with_tag(item.small, 128, item.tag) ||
			   !verify_pages_with_tag(item.large, 32 * runtime.Kilobyte, item.tag + 1) ||
			   !verify_pages_with_tag(item.huge,  runtime.ODIN_HEAP_MAX_BIN_SIZE + 4096, item.tag + 2) {
				intrinsics.atomic_add_explicit(&shared.bad_data, 1, .Relaxed)
			}

			// Mix local allocations with remote frees to race adoption against direct reclamation.
			scratch_s := runtime.heap_alloc(256)
			scratch_l := runtime.heap_alloc(64 * runtime.Kilobyte)
			runtime.heap_free(item.small)
			runtime.heap_free(item.large)
			runtime.heap_free(item.huge)
			runtime.heap_free(scratch_s)
			runtime.heap_free(scratch_l)
		}
	}

	reclaimer_proc :: proc(stop: ^b32) {
		for !intrinsics.atomic_load_explicit(stop, .Acquire) {
			runtime.heap_release_empty_orphans()
			intrinsics.cpu_relax()
		}
	}

	shared: Shared
	reclaimer := thread.create_and_start_with_poly_data(&shared.stop, reclaimer_proc)
	testing.expect(t, reclaimer != nil)

	for cycle in 0..<CYCLES {
		shared.items = {}
		intrinsics.atomic_store_explicit(&shared.next_claim, 0, .Release)

		producers: [PRODUCERS]^thread.Thread
		consumers: [CONSUMERS]^thread.Thread

		for i in 0..<PRODUCERS {
			shared.items[i].tag = u8((cycle * PRODUCERS + i) & 0xFF)
			producers[i] = thread.create_and_start_with_poly_data(&shared.items[i], producer_proc)
			testing.expect(t, producers[i] != nil)
		}
		for i in 0..<CONSUMERS {
			consumers[i] = thread.create_and_start_with_poly_data(&shared, consumer_proc)
			testing.expect(t, consumers[i] != nil)
		}

		for i in 0..<PRODUCERS {
			if producers[i] != nil {
				thread.join(producers[i])
				thread.destroy(producers[i])
			}
		}
		for i in 0..<CONSUMERS {
			if consumers[i] != nil {
				thread.join(consumers[i])
				thread.destroy(consumers[i])
			}
		}
	}

	intrinsics.atomic_store_explicit(&shared.stop, true, .Release)
	if reclaimer != nil {
		thread.join(reclaimer)
		thread.destroy(reclaimer)
	}

	testing.expect_value(t, intrinsics.atomic_load_explicit(&shared.bad_data, .Acquire), 0)
	testing.expect_value(t, count_in_use_orphans(), 0)
	testing.expectf(t, count_empty_orphans() <= runtime.ODIN_HEAP_MAX_EMPTY_ORPHANED_SEGMENTS, "empty orphanage exceeded cap")
}

}
