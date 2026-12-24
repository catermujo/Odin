package test_issues

NC_Lambda_Res :: struct #no_copy {
	tag: int,
}

main :: proc() {
	nc := NC_Lambda_Res{tag = 1}
	by_val := lambda [nc]() -> int { return nc.tag }
	_ = by_val()
	by_ref := lambda [&nc]() -> int { return nc.tag }
	_ = by_ref()
}
