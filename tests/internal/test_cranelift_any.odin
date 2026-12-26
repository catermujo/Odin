#+feature dynamic-literals
package test_internal

import "core:testing"

@(private="file")
Any_My_Int :: distinct int

@(private="file")
Any_Small :: struct {
	s: string,
	n: int,
}

@(private="file")
Any_Large :: struct {
	pad: [12]u64,
	s:   string,
	n:   int,
}

@(private="file")
Any_Outer :: struct {
	inner: Any_Small,
}

@(private="file")
Any_Holder :: struct {
	v: any,
}

@(private="file")
Any_Packed_0 :: struct #packed {
	n: i64,
}

@(private="file")
Any_Packed_Off :: struct #packed {
	b: u8,
	n: i64,
}

@(private="file")
any_set_direct :: proc(val: any, s: string) {
	switch &dst in val {
	case string:
		dst = s
	}
}

@(private="file")
any_set_direct_noinline :: #force_no_inline proc(val: any, s: string) {
	switch &dst in val {
	case string:
		dst = s
	}
}

@(private="file")
any_set_ptr :: proc(val: any, s: string) {
	if val.id == string {
		(^string)(val.data)^ = s
	}
}

@(private="file")
any_set_int :: proc(val: any, n: int) {
	switch &dst in val {
	case int:
		dst = n
	}
}

@(private="file")
any_set_i64 :: proc(val: any, n: i64) {
	switch &dst in val {
	case i64:
		dst = n
	}
}

@(private="file")
any_set_u8 :: proc(val: any, b: u8) {
	switch &dst in val {
	case u8:
		dst = b
	}
}

@(private="file")
any_set_small :: proc(val: any, s: string, n: int) {
	switch &dst in val {
	case Any_Small:
		dst.s = s
		dst.n = n
	}
}

@(private="file")
any_set_large :: proc(val: any, s: string, n: int) {
	switch &dst in val {
	case Any_Large:
		dst.s = s
		dst.n = n
	}
}

@(private="file")
any_set_variadic :: proc(vals: ..any) {
	for v in vals {
		switch &dst in v {
		case string:
			dst = "var"
		case i64:
			dst = 99
		}
	}
}

@(private="file")
any_param_helper :: proc(x: string) -> string {
	y := x
	any_set_direct(y, "mut_param")
	return y
}

@(private="file")
any_global_str: string = "g_init"

@(private="file")
any_global_src: string = "g_src0"

@(private="file")
any_global_alias: any = any_global_src

@(test)
test_cranelift_any_locals_and_forms :: proc(t: ^testing.T) {
	a: string = "a0"
	b: string = "b0"
	c: string = "c0"
	any_set_direct(a, "hi")
	any_set_ptr(b, "hi2")
	any_set_direct_noinline(c, "hi3")
	testing.expect_value(t, a, "hi")
	testing.expect_value(t, b, "hi2")
	testing.expect_value(t, c, "hi3")

	n: int = 1
	any_set_int(n, 42)
	testing.expect_value(t, n, 42)

	sm := Any_Small{s = "s0", n = 1}
	any_set_small(sm, "s1", 2)
	testing.expect_value(t, sm.s, "s1")
	testing.expect_value(t, sm.n, 2)

	lg := Any_Large{s = "l0", n = 3}
	any_set_large(lg, "l1", 4)
	testing.expect_value(t, lg.s, "l1")
	testing.expect_value(t, lg.n, 4)

	v1: string = "v0"
	v2: i64 = 1
	any_set_variadic(v1, v2)
	testing.expect_value(t, v1, "var")
	testing.expect_value(t, v2, i64(99))

	ex: string = "ex0"
	exa := any(ex)
	any_set_direct(exa, "ex1")
	testing.expect_value(t, ex, "ex1")

	cs: string = "cs0"
	csa := cast(any)cs
	any_set_direct(csa, "cs1")
	testing.expect_value(t, cs, "cs1")

	ac: string = "ac0"
	aca: any = auto_cast ac
	any_set_direct(aca, "ac1")
	testing.expect_value(t, ac, "ac1")

	vd: string = "vd0"
	vda: any = vd
	any_set_direct(vda, "vd1")
	testing.expect_value(t, vd, "vd1")

	sa: string = "sa0"
	saa: any
	saa = sa
	any_set_direct(saa, "sa1")
	testing.expect_value(t, sa, "sa1")

	na: string = "na0"
	any_set_direct(val = na, s = "na1")
	testing.expect_value(t, na, "na1")

	testing.expect_value(t, any_param_helper("orig"), "mut_param")

	mi: Any_My_Int = 5
	any_set_int(int(mi), 99)
	testing.expect_value(t, int(mi), 99)

	xp: int = 5
	any_set_int(+xp, 88)
	testing.expect_value(t, xp, 88)
}

@(test)
test_cranelift_any_compounds_and_lvalues :: proc(t: ^testing.T) {
	d: string = "d0"
	sl := []any{d}
	any_set_direct(sl[0], "d1")
	testing.expect_value(t, d, "d1")

	fa_src: string = "fa0"
	fa := [1]any{fa_src}
	any_set_direct(fa[0], "fa1")
	testing.expect_value(t, fa_src, "fa1")

	hs: string = "h0"
	h := Any_Holder{v = hs}
	any_set_direct(h.v, "h1")
	testing.expect_value(t, hs, "h1")

	ms: string = "m0"
	am := map[int]any{1 = ms}
	defer delete(am)
	any_set_direct(am[1], "m1")
	testing.expect_value(t, ms, "m1")

	o := Any_Outer{inner = Any_Small{s = "o0", n = 1}}
	any_set_direct(o.inner.s, "o1")
	any_set_int(o.inner.n, 2)
	testing.expect_value(t, o.inner.s, "o1")
	testing.expect_value(t, o.inner.n, 2)

	op := &o.inner
	any_set_direct(op.s, "op1")
	testing.expect_value(t, o.inner.s, "op1")

	arr := [2]Any_Small{{s = "r0", n = 10}, {s = "r1", n = 20}}
	any_set_direct(arr[0].s, "r0_mut")
	any_set_int(arr[1].n, 21)
	testing.expect_value(t, arr[0].s, "r0_mut")
	testing.expect_value(t, arr[1].n, 21)

	asl := arr[:]
	any_set_int(asl[1].n, 22)
	testing.expect_value(t, arr[1].n, 22)

	pv: string = "p0"
	p := &pv
	any_set_direct(p^, "p1")
	testing.expect_value(t, pv, "p1")

	buf := [3]u8{'a', 'b', 'c'}
	str := string(buf[:])
	any_set_u8(str[0], 'z')
	testing.expect_value(t, buf[0], u8('z'))

	any_global_str = "g_init"
	any_set_direct(any_global_str, "g1")
	testing.expect_value(t, any_global_str, "g1")

	any_global_src = "g_src0"
	any_set_direct(any_global_alias, "g_src1")
	testing.expect_value(t, any_global_src, "g_src1")
}

@(test)
test_cranelift_any_non_aliasing_and_rvalues :: proc(t: ^testing.T) {
	e: string = "e0"
	va: any
	va, e = e, "e_new"
	testing.expect_value(t, va.(string), "e0")
	testing.expect_value(t, e, "e_new")

	e2: string = "e2_0"
	va2: any
	va2, e2 = any(e2), "e2_new"
	testing.expect_value(t, va2.(string), "e2_new")
	testing.expect_value(t, e2, "e2_new")

	pk0 := Any_Packed_0{n = 10}
	any_set_i64(pk0.n, 20)
	testing.expect_value(t, pk0.n, i64(10))

	pko := Any_Packed_Off{b = 1, n = 10}
	any_set_i64(pko.n, 20)
	testing.expect_value(t, pko.n, i64(10))

	m := make(map[int]string)
	defer delete(m)
	m[1] = "mv0"
	any_set_direct(m[1], "mv1")
	testing.expect_value(t, m[1], "mv0")

	r1: any = any(123)
	r2: any = any("lit")
	x := 10
	y := 32
	r3: any = any(x + y)
	testing.expect_value(t, r1.(int), 123)
	testing.expect_value(t, r2.(string), "lit")
	testing.expect_value(t, r3.(int), 42)
}
