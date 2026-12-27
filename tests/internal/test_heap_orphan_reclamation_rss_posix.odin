#+build linux, darwin, freebsd, netbsd, openbsd
package test_internal

import "core:sys/posix"

@(private="package")
heap_orphan_test_max_rss_bytes :: proc() -> (int, bool) {
	ru: posix.rusage
	if posix.getrusage(.SELF, &ru) != .OK {
		return 0, false
	}
	when ODIN_OS == .Darwin {
		return int(ru.ru_maxrss), true
	} else {
		return int(ru.ru_maxrss) * 1024, true
	}
}
