package test_issues

main :: proc() {
	_, _ = **[(1 << 30)]int
	big: [(1 << 30)]u8
	_, _ = **big
	_, _ = expand_values(big)
}
