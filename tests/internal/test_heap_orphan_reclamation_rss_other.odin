#+build !linux
#+build !darwin
#+build !freebsd
#+build !netbsd
#+build !openbsd
package test_internal

@(private="package")
heap_orphan_test_max_rss_bytes :: proc() -> (int, bool) {
	return 0, false
}
