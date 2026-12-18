#include <atomic>

template <typename Counter, typename Bottom, typename Index>
gb_internal void thread_pool_publish_task(Counter &tasks_left, Bottom &bottom, Index next_bottom) {
	// Count work before a thief can observe it, so completion and idle waits never precede accounting.
	tasks_left.fetch_add(1, std::memory_order_release);
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
	// NOTE: ThreadSanitizer does not model a standalone fence, so it would miss that the release fence below
	// publishes the task to a thief's acquire load of `bottom` and report every task's data as a race.
	// A release store is the same ordering and is what it can see; the release build keeps the fence.
	bottom.store(next_bottom, std::memory_order_release);
	return;
#endif
#endif
	std::atomic_thread_fence(std::memory_order_release);
	bottom.store(next_bottom, std::memory_order_relaxed);
}
