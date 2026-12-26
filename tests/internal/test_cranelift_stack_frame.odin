package test_internal

import "base:intrinsics"
import "core:mem"
import "core:strings"
import "core:testing"

@(private = "file")
SF_Inner :: struct {
	payload: [8 * 1024]u8,
	tag:     int,
}

@(private = "file")
SF_Big :: struct {
	pad:   [48 * 1024]u8,
	inner: SF_Inner,
	other: SF_Inner,
	tag:   int,
}

@(private = "file")
sf_make_empty_big :: proc() -> SF_Big {
	return {}
}

@(private = "file")
sf_make_empty_pair :: proc() -> (res: SF_Big, err: int) {
	return {}, 7
}

@(private = "file")
sf_make_big_with_tag :: proc(tag: int) -> (SF_Big, int) {
	p := new(SF_Big)
	defer free(p)
	p.tag = tag
	p.inner.tag = tag * 3
	return p^, 11
}

@(private = "file")
SF_Contig_Enum :: enum {
	V000, V001, V002, V003, V004, V005, V006, V007, V008, V009,
	V010, V011, V012, V013, V014, V015, V016, V017, V018, V019,
	V020, V021, V022, V023, V024, V025, V026, V027, V028, V029,
	V030, V031, V032, V033, V034, V035, V036, V037, V038, V039,
	V040, V041, V042, V043, V044, V045, V046, V047, V048, V049,
	V050, V051, V052, V053, V054, V055, V056, V057, V058, V059,
	V060, V061, V062, V063, V064, V065, V066, V067, V068, V069,
	V070, V071, V072, V073, V074, V075, V076, V077, V078, V079,
	V080, V081, V082, V083, V084, V085, V086, V087, V088, V089,
	V090, V091, V092, V093, V094, V095, V096, V097, V098, V099,
	V100, V101, V102, V103, V104, V105, V106, V107, V108, V109,
	V110, V111,
}

@(private = "file")
SF_Sparse_Enum :: enum i64 {
	Neg = -100,
	Zero = 0,
	One = 1,
	Big = 1 << 40,
}

@(private = "file")
SF_Variant_A :: struct {
	a: int,
}

@(private = "file")
SF_Variant_B :: struct {
	x: int,
	y: f64,
}

@(private = "file")
SF_Union :: union {
	SF_Variant_A,
	SF_Variant_B,
}

@(private = "file")
sf_return_variant_b :: proc() -> SF_Union {
	return SF_Variant_B{}
}

@(private = "file")
sf_return_variant_b_pair :: proc() -> (SF_Union, int) {
	return SF_Variant_B{}, 1
}

@(private = "file")
sf_return_variant_b_named :: proc() -> (u: SF_Union, err: int) {
	return SF_Variant_B{}, 2
}

@test
test_cranelift_inplace_zero_and_compound_assign :: proc(t: ^testing.T) {
	p := new(SF_Big)
	defer free(p)

	// 16 repeated zero assignments on a ~64 KiB struct exceed a 512 KiB worker stack if not in-place.
	p.tag = 99
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	p^ = {}
	testing.expect_value(t, p.tag, 0)
	testing.expect_value(t, p.pad[0], u8(0))

	// Non-empty compound literal with self-aliasing field (`inner = p.other`).
	p.other.tag = 77
	p.other.payload[5] = 0x5A
	p.tag = 123
	p^ = {
		inner = p.other,
		tag   = 42,
	}
	testing.expect_value(t, p.tag, 42)
	testing.expect_value(t, p.inner.tag, 77)
	testing.expect_value(t, p.inner.payload[5], u8(0x5A))
	testing.expect_value(t, p.other.tag, 0)
	testing.expect_value(t, p.other.payload[5], u8(0))

	// Multi-assign with empty literal reading the sibling before zeroing it.
	a, b := 10, 20
	a, b = {}, a
	testing.expect_value(t, a, 0)
	testing.expect_value(t, b, 10)
}

@test
test_cranelift_large_array_range_and_nil_map :: proc(t: ^testing.T) {
	arr := new([16]SF_Big)
	defer free(arr)
	for &item, i in arr {
		item.tag = i + 1
	}
	sum := 0
	for &item in arr {
		sum += item.tag
	}
	testing.expect_value(t, sum, 136)

	// Nil-map array/enumerated-array iteration must yield zeroed elements without allocating a stack copy.
	m: map[string][4]int
	defer delete(m)
	for v in m["missing"] {
		testing.expect_value(t, v, 0)
	}
	Axis :: enum { X, Y, Z }
	me: map[string][Axis]int
	defer delete(me)
	cnt := 0
	for v in me["missing"] {
		testing.expect_value(t, v, 0)
		cnt += 1
	}
	testing.expect_value(t, cnt, 3)
}

@test
test_cranelift_enum_range_loop :: proc(t: ^testing.T) {
	count := 0
	idx_sum := 0
	for e, i in SF_Contig_Enum {
		if i == 2 {
			continue
		}
		if i == 10 {
			break
		}
		testing.expect_value(t, int(e), i)
		count += 1
		idx_sum += i
	}
	testing.expect_value(t, count, 9)
	testing.expect_value(t, idx_sum, 43)

	expected := [?]SF_Sparse_Enum{.Neg, .Zero, .One, .Big}
	n := 0
	for e, i in SF_Sparse_Enum {
		testing.expect_value(t, e, expected[i])
		n += 1
	}
	testing.expect_value(t, n, len(expected))
}

@test
test_cranelift_large_returns :: proc(t: ^testing.T) {
	out := new(SF_Big)
	defer free(out)
	out^ = sf_make_empty_big()
	testing.expect_value(t, out.tag, 0)

	err := 0
	out^, err = sf_make_empty_pair()
	testing.expect_value(t, out.tag, 0)
	testing.expect_value(t, err, 7)

	code := 0
	out^, code = sf_make_big_with_tag(13)
	testing.expect_value(t, out.tag, 13)
	testing.expect_value(t, out.inner.tag, 39)
	testing.expect_value(t, code, 11)
}

@test
test_cranelift_union_and_any_empty_lit :: proc(t: ^testing.T) {
	u: SF_Union
	u = SF_Variant_B{}
	vb, ok := u.(SF_Variant_B)
	testing.expect(t, ok)
	testing.expect_value(t, vb.x, 0)
	testing.expect_value(t, u.(SF_Variant_B).x, 0)

	u2: SF_Union = SF_Variant_B{}
	vb2, ok2 := u2.(SF_Variant_B)
	testing.expect(t, ok2)
	testing.expect_value(t, vb2.x, 0)

	u3, u4: SF_Union
	u3, u4 = SF_Variant_A{}, SF_Variant_B{}
	va3, ok3 := u3.(SF_Variant_A)
	vb4, ok4 := u4.(SF_Variant_B)
	testing.expect(t, ok3)
	testing.expect(t, ok4)
	testing.expect_value(t, va3.a, 0)
	testing.expect_value(t, vb4.x, 0)

	ur := sf_return_variant_b()
	_, okr := ur.(SF_Variant_B)
	testing.expect(t, okr)

	up, ep := sf_return_variant_b_pair()
	_, okp := up.(SF_Variant_B)
	testing.expect(t, okp)
	testing.expect_value(t, ep, 1)

	un, en := sf_return_variant_b_named()
	_, okn := un.(SF_Variant_B)
	testing.expect(t, okn)
	testing.expect_value(t, en, 2)

	a: any
	a = SF_Variant_B{}
	testing.expect_value(t, a.id, typeid_of(SF_Variant_B))
}

@test
test_cranelift_cstring_empty_cmp :: proc(t: ^testing.T) {
	c: cstring = nil
	testing.expect(t, c == "")
	testing.expect(t, !(c != ""))
	testing.expect(t, "" == c)
	testing.expect(t, !("" != c))

	c2: cstring = ""
	testing.expect(t, c2 == "")
	testing.expect(t, !(c2 != ""))

	c3: cstring = "main"
	testing.expect(t, !(c3 == ""))
	testing.expect(t, c3 != "")

	// Matches LLVM: is_type_string excludes cstring16, so c16 == "" uses cstring16_eq(nil, "").
	c16: cstring16 = nil
	testing.expect(t, !(c16 == ""))
	testing.expect(t, c16 != "")
}

@test
test_cranelift_range_dynamic_array_append :: proc(t: ^testing.T) {
	todo := make([dynamic]int, 0, 2)
	defer delete(todo)
	append(&todo, 0)
	visited := 0
	for cur in todo {
		testing.expect_value(t, cur, visited)
		visited += 1
		if cur < 64 {
			append(&todo, cur + 1)
		}
	}
	testing.expect_value(t, visited, 65)

	fixed: [dynamic; 32]int
	append(&fixed, 0)
	f_visited := 0
	for cur in fixed {
		testing.expect_value(t, cur, f_visited)
		f_visited += 1
		if cur < 19 {
			append(&fixed, cur + 1)
		}
	}
	testing.expect_value(t, f_visited, 20)

	Item :: struct { a, b: int }
	soa_dyn := make(#soa[dynamic]Item, 0, 2)
	defer delete(soa_dyn)
	append(&soa_dyn, Item{0, 0})
	s_visited := 0
	for item in soa_dyn {
		testing.expect_value(t, item.a, s_visited)
		testing.expect_value(t, item.b, s_visited * 2)
		s_visited += 1
		if item.a < 19 {
			append(&soa_dyn, Item{item.a + 1, (item.a + 1) * 2})
		}
	}
	testing.expect_value(t, s_visited, 1)
	testing.expect_value(t, len(soa_dyn), 2)
}

@test
test_cranelift_endian_slice_and_index :: proc(t: ^testing.T) {
	buf: [32]u8
	for i in 0 ..< len(buf) {
		buf[i] = u8(i)
	}
	n_u32be := u32be(12)
	lo_u16be := u16be(3)
	hi_i32be := i32be(15)
	idx_i64be := i64be(7)

	s_hi := buf[:n_u32be]
	testing.expect_value(t, len(s_hi), 12)
	testing.expect_value(t, s_hi[11], u8(11))

	s_lohi := buf[lo_u16be:hi_i32be]
	testing.expect_value(t, len(s_lohi), 12)
	testing.expect_value(t, s_lohi[0], u8(3))
	testing.expect_value(t, s_lohi[11], u8(14))

	testing.expect_value(t, buf[idx_i64be], u8(7))
	buf[idx_i64be] = 0x55
	testing.expect_value(t, buf[7], u8(0x55))

	s := buf[:]
	testing.expect_value(t, s[u32be(5)], u8(5))

	dyn := make([dynamic]u8, 16)
	defer delete(dyn)
	dyn[u32be(4)] = 0xAB
	testing.expect_value(t, dyn[u16be(4)], u8(0xAB))

	tag := u32be(2)
	sw := 0
	switch tag {
	case 0: sw = 10
	case 1: sw = 20
	case 2: sw = 30
	case 3: sw = 40
	}
	testing.expect_value(t, sw, 30)

	p := intrinsics.ptr_offset(&buf[0], u32be(5))
	testing.expect_value(t, p^, u8(5))
	intrinsics.mem_zero(&buf[16], u32be(4))
	testing.expect_value(t, buf[16], u8(0))
	testing.expect_value(t, buf[19], u8(0))
	testing.expect_value(t, buf[20], u8(20))

	BS :: bit_set[0 ..< 8]
	bs := BS{int(u32be(2))}
	testing.expect(t, int(u32be(2)) in bs)
	testing.expect(t, int(u32be(3)) not_in bs)
}

@test
test_cranelift_map_struct_and_aggregate_keys :: proc(t: ^testing.T) {
	// Struct with string fields and padding (matches flame.Slot_Site_Key pattern).
	Site_Key :: struct {
		name, file_path: string,
		color:           u32,
		line:            i32,
	}
	sites := make(map[Site_Key]int)
	defer delete(sites)
	n1 := strings.clone("render_pass")
	f1 := strings.clone("renderer.odin")
	defer delete(n1)
	defer delete(f1)
	k_owned := Site_Key{n1, f1, 0x11223344, 42}
	sites[k_owned] = 7

	k_lit := Site_Key{"render_pass", "renderer.odin", 0x11223344, 42}
	v, ok := sites[k_lit]
	testing.expect(t, ok)
	testing.expect_value(t, v, 7)

	sites[k_lit] = 99
	testing.expect_value(t, sites[k_owned], 99)

	n2 := strings.clone("render_pass")
	f2 := strings.clone("renderer.odin")
	defer delete(n2)
	defer delete(f2)
	delete_key(&sites, Site_Key{n2, f2, 0x11223344, 42})
	testing.expect_value(t, len(sites), 0)

	// Non-simple-compare struct with explicit padding bytes between fields.
	Pad_Key :: struct {
		a:    u8,
		b:    u64,
		name: string,
	}
	pk1: Pad_Key
	pk2: Pad_Key
	mem.set(&pk1, 0xAA, size_of(Pad_Key))
	mem.set(&pk2, 0x55, size_of(Pad_Key))
	pk1.a, pk1.b, pk1.name = 3, 12345, n1
	pk2.a, pk2.b, pk2.name = 3, 12345, "render_pass"
	pm := make(map[Pad_Key]int)
	defer delete(pm)
	pm[pk1] = 17
	pv, pok := pm[pk2]
	testing.expect(t, pok)
	testing.expect_value(t, pv, 17)

	// Array and enumerated-array keys holding strings.
	arr_m := make(map[[2]string]int)
	defer delete(arr_m)
	arr_m[{n1, f1}] = 12
	testing.expect_value(t, arr_m[{"render_pass", "renderer.odin"}], 12)

	Slot :: enum { A, B }
	earr_m := make(map[[Slot]string]int)
	defer delete(earr_m)
	earr_m[{.A = n1, .B = f1}] = 34
	testing.expect_value(t, earr_m[{.A = "render_pass", .B = "renderer.odin"}], 34)

	// Union key holding strings.
	UKey :: union { string, int }
	um := make(map[UKey]int)
	defer delete(um)
	um[n1] = 56
	testing.expect_value(t, um["render_pass"], 56)
	um[7] = 78
	testing.expect_value(t, um[7], 78)

	// Float struct key: -0.0 and +0.0 must collide cleanly.
	FKey :: struct { x: f32, y: f64 }
	fm := make(map[FKey]int)
	defer delete(fm)
	neg_zero_f32 := f32(-0.0)
	neg_zero_f64 := f64(-0.0)
	fm[{neg_zero_f32, neg_zero_f64}] = 91
	fv, fok := fm[{0.0, 0.0}]
	testing.expect(t, fok)
	testing.expect_value(t, fv, 91)

	// Complex64 key: -0.0 and +0.0 real parts must collide cleanly.
	cm := make(map[complex64]int)
	defer delete(cm)
	cm[complex(neg_zero_f32, f32(1.0))] = 63
	cv, cok := cm[complex(f32(0.0), f32(1.0))]
	testing.expect(t, cok)
	testing.expect_value(t, cv, 63)
}

@test
test_cranelift_map_range_skips_tombstones :: proc(t: ^testing.T) {
	m := make(map[int]^int)
	defer delete(m)
	for i in 0 ..< 64 {
		p := new(int)
		p^ = i * 10
		m[i] = p
	}
	for i in 0 ..< 64 {
		if i % 2 == 0 {
			val := m[i]
			delete_key(&m, i)
			free(val)
		}
	}
	visited := 0
	for k, p in m {
		testing.expect_value(t, k % 2, 1)
		testing.expect_value(t, p^, k * 10)
		visited += 1
	}
	testing.expect_value(t, visited, 32)
	testing.expect_value(t, len(m), 32)
	for _, p in m {
		free(p)
	}
}
