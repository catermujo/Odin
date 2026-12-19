// A slice of a local #soa array read back from a variable may still refer to its stack memory. The escape analysis
// reports a value read back from a variable as a warning ("may refer"), not as an error, so this case is kept apart
// from test_issue_soa_slice_escape, whose errors would keep the warning from being printed.
package test_issue_soa_slice_escape_local

P :: struct {
	x, y: f32,
}

through_local :: proc() -> #soa[]P {
	a: #soa[4]P
	s := a[1:]
	return s
}
