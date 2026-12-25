gb_internal ClDataId cb_intern_string_literal(cbGenerator *gen, String s) {
	if (ClDataId *found = string_map_get(&gen->string_literals, s)) {
		return *found;
	}
	gbString name_buf = gb_string_make(temporary_allocator(), ".str.");
	name_buf = gb_string_append_fmt(name_buf, "%llu", cast(unsigned long long)(++gen->str_counter));
	char *err = nullptr;
	ClDataId did = cl_declare_data(gen->mod, name_buf, CL_LINKAGE_LOCAL, false, false, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("cl_declare_data(string) failed", err);
		gen->had_error = true;
		return CL_INVALID_ID;
	}
	// Trailing NUL so cstring literals work cleanly without copying.
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, s.len + 1);
	if (s.len > 0) {
		gb_memmove(buf, s.text, s.len);
	}
	buf[s.len] = 0;
	if (!cl_define_data(gen->mod, did, buf, cast(size_t)(s.len + 1), false, 1, nullptr, nullptr, 0, &err)) {
		cb_report_error("cl_define_data(string) failed", err);
		gen->had_error = true;
	}
	string_map_set(&gen->string_literals, s, did);
	return did;
}

gb_internal ClDataId cb_intern_string16_literal(cbGenerator *gen, String16 s) {
	gbString name_buf = gb_string_make(temporary_allocator(), ".str16.");
	name_buf = gb_string_append_fmt(name_buf, "%llu", cast(unsigned long long)(++gen->str_counter));
	char *err = nullptr;
	ClDataId did = cl_declare_data(gen->mod, name_buf, CL_LINKAGE_LOCAL, false, false, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("cl_declare_data(string16) failed", err);
		gen->had_error = true;
		return CL_INVALID_ID;
	}
	isize byte_len = (s.len + 1) * 2;
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, byte_len);
	gb_zero_size(buf, byte_len);
	if (s.len > 0) {
		gb_memmove(buf, s.text, s.len * 2);
	}
	if (!cl_define_data(gen->mod, did, buf, cast(size_t)byte_len, false, 2, nullptr, nullptr, 0, &err)) {
		cb_report_error("cl_define_data(string16) failed", err);
		gen->had_error = true;
	}
	return did;
}

gb_internal void cb_exact_int_to_bytes(ExactValue const &ev, u8 *buf, i64 sz) {
	gb_zero_size(buf, sz);
	ExactValue iv = exact_value_to_integer(ev);
	bool neg = (iv.value_integer.sign != 0);
	BigInt cur = {};
	big_int_init(&cur, &iv.value_integer);
	if (neg) cur.sign = MP_ZPOS;
	BigInt s64 = {};
	big_int_from_u64(&s64, 64);
	u64 carry = neg ? 1 : 0;
	for (i64 off = 0; off < sz; off += 8) {
		u64 w = big_int_to_u64(&cur);
		if (neg) {
			u64 inv = ~w;
			u64 sum = inv + carry;
			carry = (sum < inv) ? 1 : 0;
			w = sum;
		}
		i64 n = gb_min(cast(i64)8, sz - off);
		gb_memmove(buf + off, &w, cast(size_t)n);
		BigInt next = {};
		big_int_shr(&next, &cur, &s64);
		big_int_dealloc(&cur);
		cur = next;
	}
	big_int_dealloc(&s64);
	big_int_dealloc(&cur);
}

gb_internal void cb_exact_to_u128(ExactValue const &ev, u64 *out_lo, u64 *out_hi) {
	ExactValue iv = exact_value_to_integer(ev);
	bool neg = (iv.value_integer.sign != 0);
	BigInt mag = {};
	big_int_init(&mag, &iv.value_integer);
	if (neg) mag.sign = MP_ZPOS;
	u64 lo = big_int_to_u64(&mag);
	BigInt shifted = {};
	BigInt s64 = {};
	big_int_from_u64(&s64, 64);
	big_int_shr(&shifted, &mag, &s64);
	u64 hi = big_int_to_u64(&shifted);
	big_int_dealloc(&shifted);
	big_int_dealloc(&s64);
	big_int_dealloc(&mag);
	if (neg) {
		lo = ~lo + 1;
		hi = ~hi + (lo == 0 ? 1 : 0);
	}
	*out_lo = lo;
	*out_hi = hi;
}

gb_internal cbValue cb_emit_const_value(cbProcedure *p, ExactValue const &ev, Type *type) {
	Type *t = type != nullptr ? type : default_type(ev.kind == ExactValue_Integer ? t_untyped_integer : t_untyped_float);
	if (t != nullptr && is_type_untyped(t)) {
		t = default_type(t);
	}
	if (ev.kind == ExactValue_Invalid || t == nullptr) {
		return cb_zero_value(p, t);
	}
	switch (ev.kind) {
	case ExactValue_Bool: {
		Type *bt = base_type(t);
		if (bt != nullptr && bt->kind == Type_Array) {
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->Array.elem);
			return cb_broadcast_elem_to_array(p, ev_elem, t);
		}
		u32 cl = cb_scalar_cl_type(t);
		if (cl == CL_VOID) cl = CL_I8;
		return cb_scalar_value(cl_iconst(p->b, cl, ev.value_bool ? 1 : 0), t);
	}
	case ExactValue_Integer: {
		Type *bt = base_type(t);
		if (bt != nullptr && bt->kind == Type_Array) {
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->Array.elem);
			return cb_broadcast_elem_to_array(p, ev_elem, t);
		}
		if (bt != nullptr && bt->kind == Type_Matrix) {
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->Matrix.elem);
			return cb_emit_convert(p, ev_elem, t);
		}
		if (bt != nullptr && bt->kind == Type_SimdVector) {
			u32 vcl = cb_scalar_cl_type(t);
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->SimdVector.elem);
			if (vcl != CL_VOID) {
				return cb_scalar_value(cl_splat(p->b, vcl, cb_as_scalar(p, ev_elem)), t);
			}
			i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
			i64 esz = gb_max(1, type_size_of(bt->SimdVector.elem));
			ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
			for (i64 k = 0; k < bt->SimdVector.count; k++) {
				cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev_elem, bt->SimdVector.elem);
			}
			return cbValue{cbVal_Addr, t, {ptr}};
		}
		if (bt != nullptr && bt->kind == Type_BitSet && cb_scalar_cl_type(t) == CL_VOID) {
			i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
			u8 *bytes = gb_alloc_array(temporary_allocator(), u8, sz);
			cb_exact_int_to_bytes(ev, bytes, sz);
			ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
			Type *ut = base_type(bt->BitSet.underlying);
			Type *wt = (ut != nullptr && ut->kind == Type_Array) ? ut->Array.elem : t_u8;
			u32 wcl = cb_scalar_cl_type(wt);
			i64 wsz = gb_max(1, type_size_of(wt));
			if (wcl != CL_VOID && wsz <= 8) {
				for (i64 off = 0; off + wsz <= sz; off += wsz) {
					u64 w = 0;
					gb_memmove(&w, bytes + off, cast(size_t)wsz);
					cl_store(p->b, cl_iconst(p->b, wcl, cast(i64)w), ptr, cast(i32)off, CL_MEM_NORMAL);
				}
			} else {
				for (i64 off = 0; off < sz; off++) {
					cl_store(p->b, cl_iconst(p->b, CL_I8, cast(i64)bytes[off]), ptr, cast(i32)off, CL_MEM_NORMAL);
				}
			}
			return cbValue{cbVal_Addr, t, {ptr}};
		}
		bool be = is_type_endian_big(t) && build_context.endian_kind == TargetEndian_Little;
		auto bswap_u = [](u64 v, i64 sz) -> u64 {
			if (sz == 2) return cast(u64)(((v & 0x00FFu) << 8) | ((v & 0xFF00u) >> 8));
			if (sz == 4) {
				u32 x = cast(u32)v;
				x = ((x & 0x000000FFu) << 24) | ((x & 0x0000FF00u) << 8) | ((x & 0x00FF0000u) >> 8) | ((x & 0xFF000000u) >> 24);
				return cast(u64)x;
			}
			if (sz == 8) {
				v = ((v & 0x00000000FFFFFFFFull) << 32) | ((v & 0xFFFFFFFF00000000ull) >> 32);
				v = ((v & 0x0000FFFF0000FFFFull) << 16) | ((v & 0xFFFF0000FFFF0000ull) >> 16);
				v = ((v & 0x00FF00FF00FF00FFull) << 8)  | ((v & 0xFF00FF00FF00FF00ull) >> 8);
				return v;
			}
			return v;
		};
		u32 cl = cb_scalar_cl_type(t);
		if (cl == CL_F32) {
			f32 fv = cast(f32)exact_value_to_i64(ev);
			if (be) {
				u32 bits = 0;
				gb_memmove(&bits, &fv, 4);
				bits = cast(u32)bswap_u(bits, 4);
				return cb_scalar_value(cl_raw_bitcast(p->b, CL_F32, cl_iconst(p->b, CL_I32, cast(i64)bits)), t);
			}
			return cb_scalar_value(cl_f32const(p->b, fv), t);
		}
		if (cl == CL_F64) {
			f64 dv = cast(f64)exact_value_to_i64(ev);
			if (be) {
				u64 bits = 0;
				gb_memmove(&bits, &dv, 8);
				bits = bswap_u(bits, 8);
				return cb_scalar_value(cl_raw_bitcast(p->b, CL_F64, cl_iconst(p->b, CL_I64, cast(i64)bits)), t);
			}
			return cb_scalar_value(cl_f64const(p->b, dv), t);
		}
		if (cl == CL_I128) {
			u64 lo = 0, hi = 0;
			cb_exact_to_u128(ev, &lo, &hi);
			if (be) {
				u64 nlo = bswap_u(hi, 8);
				u64 nhi = bswap_u(lo, 8);
				lo = nlo; hi = nhi;
			}
			return cb_scalar_value(cl_iconst128(p->b, lo, hi), t);
		}
		if (cl == CL_VOID) cl = CL_I64;
		i64 iv = exact_value_to_i64(ev);
		if (be) iv = cast(i64)bswap_u(cast(u64)iv, cb_cl_type_size(cl));
		return cb_scalar_value(cl_iconst(p->b, cl, iv), t);
	}
	case ExactValue_Float:
	case ExactValue_Rational: {
		Type *bt = base_type(t);
		if (bt != nullptr && bt->kind == Type_Array) {
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->Array.elem);
			return cb_broadcast_elem_to_array(p, ev_elem, t);
		}
		if (bt != nullptr && bt->kind == Type_Matrix) {
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->Matrix.elem);
			return cb_emit_convert(p, ev_elem, t);
		}
		if (bt != nullptr && bt->kind == Type_SimdVector) {
			u32 vcl = cb_scalar_cl_type(t);
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->SimdVector.elem);
			if (vcl != CL_VOID) {
				return cb_scalar_value(cl_splat(p->b, vcl, cb_as_scalar(p, ev_elem)), t);
			}
			i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
			i64 esz = gb_max(1, type_size_of(bt->SimdVector.elem));
			ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
			for (i64 k = 0; k < bt->SimdVector.count; k++) {
				cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev_elem, bt->SimdVector.elem);
			}
			return cbValue{cbVal_Addr, t, {ptr}};
		}
		if (bt != nullptr && bt->kind == Type_BitSet && cb_scalar_cl_type(t) == CL_VOID) {
			i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
			u8 *bytes = gb_alloc_array(temporary_allocator(), u8, sz);
			cb_exact_int_to_bytes(ev, bytes, sz);
			ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
			Type *ut = base_type(bt->BitSet.underlying);
			Type *wt = (ut != nullptr && ut->kind == Type_Array) ? ut->Array.elem : t_u8;
			u32 wcl = cb_scalar_cl_type(wt);
			i64 wsz = gb_max(1, type_size_of(wt));
			if (wcl != CL_VOID && wsz <= 8) {
				for (i64 off = 0; off + wsz <= sz; off += wsz) {
					u64 w = 0;
					gb_memmove(&w, bytes + off, cast(size_t)wsz);
					cl_store(p->b, cl_iconst(p->b, wcl, cast(i64)w), ptr, cast(i32)off, CL_MEM_NORMAL);
				}
			} else {
				for (i64 off = 0; off < sz; off++) {
					cl_store(p->b, cl_iconst(p->b, CL_I8, cast(i64)bytes[off]), ptr, cast(i32)off, CL_MEM_NORMAL);
				}
			}
			return cbValue{cbVal_Addr, t, {ptr}};
		}
		u32 cl = cb_scalar_cl_type(t);
		f64 fv = exact_value_to_f64(ev);
		if (bt != nullptr && bt->kind == Type_Basic &&
		    (bt->Basic.kind == Basic_f16 || bt->Basic.kind == Basic_f16le || bt->Basic.kind == Basic_f16be)) {
			u16 bits = f32_to_f16(cast(f32)fv);
			if (bt->Basic.kind == Basic_f16be) bits = cast(u16)((bits >> 8) | (bits << 8));
			return cb_scalar_value(cl_iconst(p->b, CL_I16, cast(i64)bits), t);
		}
		bool be = is_type_endian_big(t) && build_context.endian_kind == TargetEndian_Little;
		if (cl == CL_F32) {
			f32 f32v = cast(f32)fv;
			if (be) {
				u32 bits = 0;
				gb_memmove(&bits, &f32v, 4);
				bits = ((bits & 0x000000FFu) << 24) | ((bits & 0x0000FF00u) << 8) | ((bits & 0x00FF0000u) >> 8) | ((bits & 0xFF000000u) >> 24);
				return cb_scalar_value(cl_raw_bitcast(p->b, CL_F32, cl_iconst(p->b, CL_I32, cast(i64)bits)), t);
			}
			return cb_scalar_value(cl_f32const(p->b, f32v), t);
		}
		if (be) {
			u64 bits = 0;
			gb_memmove(&bits, &fv, 8);
			bits = ((bits & 0x00000000FFFFFFFFull) << 32) | ((bits & 0xFFFFFFFF00000000ull) >> 32);
			bits = ((bits & 0x0000FFFF0000FFFFull) << 16) | ((bits & 0xFFFF0000FFFF0000ull) >> 16);
			bits = ((bits & 0x00FF00FF00FF00FFull) << 8)  | ((bits & 0xFF00FF00FF00FF00ull) >> 8);
			return cb_scalar_value(cl_raw_bitcast(p->b, CL_F64, cl_iconst(p->b, CL_I64, cast(i64)bits)), t);
		}
		return cb_scalar_value(cl_f64const(p->b, fv), t);
	}
	case ExactValue_String: {
		String s = ev.value_string;
		ClDataId did = cb_intern_string_literal(p->gen, s);
		ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
		ClValue ptr = cl_symbol_value(p->b, CL_I64, gv);
		Type *bt = base_type(t);
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_cstring) {
			return cb_scalar_value(ptr, t);
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = t;
		v.scalars.count = 2;
		v.scalars.vals[0] = ptr;
		v.scalars.vals[1] = cl_iconst(p->b, CL_I64, s.len);
		return v;
	}
	case ExactValue_String16: {
		String16 s = ev.value_string16;
		ClDataId did = cb_intern_string16_literal(p->gen, s);
		ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
		ClValue ptr = cl_symbol_value(p->b, CL_I64, gv);
		Type *bt = base_type(t);
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_cstring16) {
			return cb_scalar_value(ptr, t);
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = t;
		v.scalars.count = 2;
		v.scalars.vals[0] = ptr;
		v.scalars.vals[1] = cl_iconst(p->b, CL_I64, s.len);
		return v;
	}
	case ExactValue_Pointer: {
		return cb_scalar_value(cl_iconst(p->b, CL_I64, ev.value_pointer), t);
	}
	case ExactValue_Complex: {
		Type *bt = base_type(t);
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = t;
		v.scalars.count = 2;
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_complex32) {
			u16 r = f32_to_f16(cast(f32)exact_value_to_f64(ev.value_complex->real));
			u16 i = f32_to_f16(cast(f32)exact_value_to_f64(ev.value_complex->imag));
			v.scalars.vals[0] = cl_iconst(p->b, CL_I16, cast(i64)r);
			v.scalars.vals[1] = cl_iconst(p->b, CL_I16, cast(i64)i);
		} else if (bt->kind == Type_Basic && bt->Basic.kind == Basic_complex64) {
			v.scalars.vals[0] = cl_f32const(p->b, cast(f32)exact_value_to_f64(ev.value_complex->real));
			v.scalars.vals[1] = cl_f32const(p->b, cast(f32)exact_value_to_f64(ev.value_complex->imag));
		} else {
			v.scalars.vals[0] = cl_f64const(p->b, exact_value_to_f64(ev.value_complex->real));
			v.scalars.vals[1] = cl_f64const(p->b, exact_value_to_f64(ev.value_complex->imag));
		}
		return v;
	}
	case ExactValue_Quaternion: {
		Type *bt = base_type(t);
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = t;
		v.scalars.count = 4;
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_quaternion64) {
			v.scalars.vals[0] = cl_iconst(p->b, CL_I16, cast(i64)f32_to_f16(cast(f32)exact_value_to_f64(ev.value_quaternion->imag)));
			v.scalars.vals[1] = cl_iconst(p->b, CL_I16, cast(i64)f32_to_f16(cast(f32)exact_value_to_f64(ev.value_quaternion->jmag)));
			v.scalars.vals[2] = cl_iconst(p->b, CL_I16, cast(i64)f32_to_f16(cast(f32)exact_value_to_f64(ev.value_quaternion->kmag)));
			v.scalars.vals[3] = cl_iconst(p->b, CL_I16, cast(i64)f32_to_f16(cast(f32)exact_value_to_f64(ev.value_quaternion->real)));
		} else if (bt->kind == Type_Basic && bt->Basic.kind == Basic_quaternion128) {
			v.scalars.vals[0] = cl_f32const(p->b, cast(f32)exact_value_to_f64(ev.value_quaternion->imag));
			v.scalars.vals[1] = cl_f32const(p->b, cast(f32)exact_value_to_f64(ev.value_quaternion->jmag));
			v.scalars.vals[2] = cl_f32const(p->b, cast(f32)exact_value_to_f64(ev.value_quaternion->kmag));
			v.scalars.vals[3] = cl_f32const(p->b, cast(f32)exact_value_to_f64(ev.value_quaternion->real));
		} else {
			v.scalars.vals[0] = cl_f64const(p->b, exact_value_to_f64(ev.value_quaternion->imag));
			v.scalars.vals[1] = cl_f64const(p->b, exact_value_to_f64(ev.value_quaternion->jmag));
			v.scalars.vals[2] = cl_f64const(p->b, exact_value_to_f64(ev.value_quaternion->kmag));
			v.scalars.vals[3] = cl_f64const(p->b, exact_value_to_f64(ev.value_quaternion->real));
		}
		return v;
	}
	case ExactValue_Compound:
		if (ev.value_compound != nullptr && ev.value_compound->kind == Ast_CompoundLit) {
			return cb_emit_comp_lit(p, ev.value_compound, t);
		}
		return cb_zero_value(p, t);
	case ExactValue_Typeid: {
		u64 id = ev.value_typeid != nullptr ? type_hash_canonical_type(default_type(ev.value_typeid)) : 0;
		return cb_scalar_value(cl_iconst(p->b, CL_I64, cast(i64)id), t);
	}
	case ExactValue_Procedure: {
		if (ev.value_procedure != nullptr && ev.value_procedure->kind == Ast_ProcLit) {
			Type *pt = t != nullptr ? t : ev.value_procedure->tav.type;
			ClFuncId fid = cb_declare_anon_proc(p->gen, ev.value_procedure, pt);
			if (fid == CL_INVALID_ID) return cb_zero_value(p, t);
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), t);
		}
		Entity *pe = entity_of_node(ev.value_procedure);
		if (pe != nullptr && pe->kind == Entity_Procedure) {
			ClFuncRef fref = cb_import_proc(p, pe);
			return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), t);
		}
		return cb_zero_value(p, t);
	}
	case ExactValue_Variant: {
		if (ev.value_variant != nullptr) {
			return cb_emit_expr(p, ev.value_variant, t);
		}
		return cb_zero_value(p, t);
	}
	default:
		cb_errorf(p->gen, "cranelift: unsupported constant kind %d", cast(int)ev.kind);
		return cb_zero_value(p, t);
	}
}

gb_internal bool cb_encode_const_bytes(
	cbGenerator *gen,
	Ast *expr,
	Type *type,
	u8 *buf,
	i64 base_off,
	Array<ClDataReloc> *relocs
) {
	if (expr == nullptr || type == nullptr) return true;
	if (expr->kind == Ast_ParenExpr) {
		return cb_encode_const_bytes(gen, expr->ParenExpr.expr, type, buf, base_off, relocs);
	}
	Type *bt = base_type(type);
	if (bt != nullptr && bt->kind == Type_Basic && bt->Basic.kind == Basic_any) {
		if (expr->tav.mode != Addressing_Constant) return false;
		ExactValue ev = expr->tav.value();
		Type *val_t = expr->tav.type;
		if (val_t == nullptr || is_type_any(val_t) || is_type_untyped(val_t)) {
			switch (ev.kind) {
			case ExactValue_Bool:     val_t = t_bool; break;
			case ExactValue_Integer:  val_t = t_int; break;
			case ExactValue_Float:
			case ExactValue_Rational: val_t = t_f64; break;
			case ExactValue_String:   val_t = t_string; break;
			case ExactValue_String16: val_t = t_string16; break;
			default:                  val_t = val_t != nullptr ? default_type(val_t) : nullptr; break;
			}
		}
		if (val_t == nullptr || ev.kind == ExactValue_Invalid) return true;
		i64 vsz = gb_max(1, type_size_of(val_t));
		i64 val_al = gb_max(1, type_align_of(val_t));
		u8 *vbuf = gb_alloc_array(temporary_allocator(), u8, vsz);
		gb_zero_size(vbuf, vsz);
		Array<ClDataReloc> vrelocs = {};
		array_init(&vrelocs, temporary_allocator());
		if (!cb_encode_const_bytes(gen, expr, val_t, vbuf, 0, &vrelocs)) return false;
		gbString name = gb_string_make(temporary_allocator(), "__$any_const_");
		name = gb_string_append_fmt(name, "%llu", cast(unsigned long long)(++gen->rodata_counter));
		char *err = nullptr;
		ClDataId vdid = cl_declare_data(gen->mod, name, CL_LINKAGE_LOCAL, true, false, &err);
		if (vdid == CL_INVALID_ID) {
			cb_report_error("cl_declare_data(any const) failed", err);
			gen->had_error = true;
			return false;
		}
		if (!cl_define_data(gen->mod, vdid, vbuf, cast(size_t)vsz, false, cast(u64)val_al, nullptr, vrelocs.data, cast(size_t)vrelocs.count, &err)) {
			cb_report_error("cl_define_data(any const) failed", err);
			gen->had_error = true;
			return false;
		}
		ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, vdid, 0};
		array_add(relocs, r);
		u64 tid = type_hash_canonical_type(default_type(val_t));
		gb_memmove(buf + base_off + 8, &tid, 8);
		return true;
	}
	if (expr->tav.mode == Addressing_Constant) {
		ExactValue ev = expr->tav.value();
		if (bt->kind == Type_Array &&
		    (ev.kind == ExactValue_Bool || ev.kind == ExactValue_Integer || ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational)) {
			i64 esz = type_size_of(bt->Array.elem);
			for (i64 k = 0; k < bt->Array.count; k++) {
				if (!cb_encode_const_bytes(gen, expr, bt->Array.elem, buf, base_off + k * esz, relocs)) return false;
			}
			return true;
		}
		i64 sz = type_size_of(type);
		switch (ev.kind) {
		case ExactValue_Bool:
			if (sz >= 1) buf[base_off] = ev.value_bool ? 1 : 0;
			return true;
		case ExactValue_Integer: {
			bool be = is_type_endian_big(type) && build_context.endian_kind == TargetEndian_Little;
			auto reverse_bytes = [](u8 *p, i64 n) {
				for (i64 i = 0; i < n / 2; i++) { u8 tmp = p[i]; p[i] = p[n - 1 - i]; p[n - 1 - i] = tmp; }
			};
			if (is_type_float(bt)) {
				if (sz == 4) {
					f32 f = cast(f32)exact_value_to_i64(ev);
					gb_memmove(buf + base_off, &f, 4);
				} else if (sz == 8) {
					f64 d = cast(f64)exact_value_to_i64(ev);
					gb_memmove(buf + base_off, &d, 8);
				}
				if (be && sz >= 2) reverse_bytes(buf + base_off, sz);
				return true;
			}
			if (bt != nullptr && bt->kind == Type_BitSet && cb_scalar_cl_type(type) == CL_VOID) {
				cb_exact_int_to_bytes(ev, buf + base_off, sz);
				return true;
			}
			i64 iv = exact_value_to_i64(ev);
			if (sz <= 8) {
				gb_memmove(buf + base_off, &iv, sz);
			} else if (sz == 16) {
				u64 lo = 0, hi = 0;
				cb_exact_to_u128(ev, &lo, &hi);
				gb_memmove(buf + base_off, &lo, 8);
				gb_memmove(buf + base_off + 8, &hi, 8);
			}
			if (be && sz >= 2 && sz <= 16) reverse_bytes(buf + base_off, sz);
			return true;
		}
		case ExactValue_Float:
		case ExactValue_Rational: {
			bool be = is_type_endian_big(type) && build_context.endian_kind == TargetEndian_Little;
			f64 d = exact_value_to_f64(ev);
			if (sz == 2) {
				u16 h = f32_to_f16(cast(f32)d);
				if (be) {
					h = cast(u16)((h >> 8) | (h << 8));
				}
				gb_memmove(buf + base_off, &h, 2);
			} else if (sz == 4) {
				f32 f = cast(f32)d;
				gb_memmove(buf + base_off, &f, 4);
				if (be) {
					u8 *bp = buf + base_off;
					u8 t0 = bp[0], t1 = bp[1]; bp[0] = bp[3]; bp[1] = bp[2]; bp[2] = t1; bp[3] = t0;
				}
			} else if (sz == 8) {
				gb_memmove(buf + base_off, &d, 8);
				if (be) {
					u8 *bp = buf + base_off;
					for (i64 i = 0; i < 4; i++) { u8 tmp = bp[i]; bp[i] = bp[7 - i]; bp[7 - i] = tmp; }
				}
			}
			return true;
		}
		case ExactValue_Compound:
			if (ev.value_compound != nullptr && ev.value_compound->kind == Ast_CompoundLit) {
				// Fall through to Ast_CompoundLit encoder below
				expr = ev.value_compound;
				break;
			}
			return false;
		case ExactValue_String: {
			String s = ev.value_string;
			ClDataId did = cb_intern_string_literal(gen, s);
			ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, 0};
			array_add(relocs, r);
			if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string) {
				i64 len = s.len;
				gb_memmove(buf + base_off + 8, &len, 8);
			}
			return true;
		}
		case ExactValue_String16: {
			String16 s = ev.value_string16;
			ClDataId did = cb_intern_string16_literal(gen, s);
			ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, 0};
			array_add(relocs, r);
			if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string16) {
				i64 len = s.len;
				gb_memmove(buf + base_off + 8, &len, 8);
			}
			return true;
		}
		case ExactValue_Pointer: {
			i64 pv = ev.value_pointer;
			gb_memmove(buf + base_off, &pv, 8);
			return true;
		}
		case ExactValue_Typeid: {
			u64 id = ev.value_typeid != nullptr ? type_hash_canonical_type(default_type(ev.value_typeid)) : 0;
			gb_memmove(buf + base_off, &id, 8);
			return true;
		}
		case ExactValue_Procedure: {
			if (ev.value_procedure != nullptr && ev.value_procedure->kind == Ast_ProcLit) {
				Type *pt = type != nullptr ? type : ev.value_procedure->tav.type;
				ClFuncId fid = cb_declare_anon_proc(gen, ev.value_procedure, pt);
				if (fid == CL_INVALID_ID) return false;
				ClDataReloc r = {cast(u32)base_off, CL_RELOC_FUNC, fid, 0};
				array_add(relocs, r);
				return true;
			}
			Entity *pe = entity_of_node(ev.value_procedure);
			if (pe != nullptr && pe->kind == Entity_Procedure) {
				ClFuncId fid = cb_declare_proc(gen, pe);
				ClDataReloc r = {cast(u32)base_off, CL_RELOC_FUNC, fid, 0};
				array_add(relocs, r);
				return true;
			}
			return true;
		}
		default:
			return false;
		}
	}
	if (expr->kind == Ast_ProcLit) {
		Type *pt = type != nullptr ? type : expr->tav.type;
		ClFuncId fid = cb_declare_anon_proc(gen, expr, pt);
		if (fid == CL_INVALID_ID) return false;
		ClDataReloc r = {cast(u32)base_off, CL_RELOC_FUNC, fid, 0};
		array_add(relocs, r);
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Slice) {
		isize n = expr->CompoundLit.elems.count;
		if (n == 0) return true;
		Type *elem_t = bt->Slice.elem;
		i64 esz = type_size_of(elem_t);
		i64 al = gb_max(1, type_align_of(elem_t));
		i64 arr_sz = esz * n;
		u8 *abuf = gb_alloc_array(temporary_allocator(), u8, gb_max(1, arr_sz));
		gb_zero_size(abuf, gb_max(1, arr_sz));
		Array<ClDataReloc> arelocs = {};
		array_init(&arelocs, temporary_allocator());
		for (isize i = 0; i < n; i++) {
			if (!cb_encode_const_bytes(gen, expr->CompoundLit.elems[i], elem_t, abuf, i * esz, &arelocs)) {
				return false;
			}
		}
		ClDataId arr_id = cb_intern_rodata_blob(gen, abuf, arr_sz, al, arelocs.data, arelocs.count, ".sarr.");
		ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, arr_id, 0};
		array_add(relocs, r);
		i64 len = n;
		gb_memmove(buf + base_off + 8, &len, 8);
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_BitSet) {
		i64 sz = type_size_of(bt);
		i64 total_bits = sz * 8;
		u8 *tmp = buf + base_off;
		gb_zero_size(tmp, sz);
		auto set_bit = [&](i64 v) {
			i64 bit = v - bt->BitSet.lower;
			if (bit >= 0 && bit < total_bits) {
				tmp[bit / 8] |= cast(u8)(1u << (bit % 8));
			}
		};
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_BinaryExpr &&
			    (elem->BinaryExpr.op.kind == Token_RangeFull || elem->BinaryExpr.op.kind == Token_RangeHalf)) {
				if (elem->BinaryExpr.left->tav.mode != Addressing_Constant || elem->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
				i64 lo = exact_value_to_i64(elem->BinaryExpr.left->tav.value());
				i64 hi = exact_value_to_i64(elem->BinaryExpr.right->tav.value());
				if (elem->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
				for (i64 v = lo; v <= hi; v++) set_bit(v);
			} else if (elem->tav.mode == Addressing_Constant) {
				set_bit(exact_value_to_i64(elem->tav.value()));
			} else {
				return false;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_BitField) {
		u64 bits = 0;
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			isize fi = i;
			Ast *vexpr = elem;
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				vexpr = elem->FieldValue.value;
				fi = -1;
				for (isize k = 0; k < bt->BitField.fields.count; k++) {
					if (bt->BitField.fields[k]->token.string == fname) { fi = k; break; }
				}
			}
			if (fi < 0 || fi >= bt->BitField.fields.count || vexpr->tav.mode != Addressing_Constant) return false;
			u64 v = 0;
			ExactValue ev = vexpr->tav.value();
			if (ev.kind == ExactValue_Integer && ev.value_integer.sign != 0) {
				u64 hi = 0;
				cb_exact_to_u128(ev, &v, &hi);
			} else {
				v = exact_value_to_u64(ev);
			}
			i64 bsz = bt->BitField.bit_sizes[fi];
			i64 boff = bt->BitField.bit_offsets[fi];
			u64 mask = bsz >= 64 ? ~0ull : ((1ull << bsz) - 1ull);
			bits |= (v & mask) << boff;
		}
		i64 sz = type_size_of(bt);
		if (sz <= 8) gb_memmove(buf + base_off, &bits, sz);
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Matrix) {
		i64 rows = bt->Matrix.row_count;
		i64 cols = bt->Matrix.column_count;
		i64 stride = matrix_type_stride_in_elems(bt);
		i64 esz = type_size_of(bt->Matrix.elem);
		bool rm = bt->Matrix.is_row_major;
		i64 total = rows * cols;
		for (isize i = 0; i < expr->CompoundLit.elems.count && i < total; i++) {
			i64 r = i / cols;
			i64 c = i % cols;
			i64 off = (rm ? (r * stride + c) : (c * stride + r)) * esz;
			if (!cb_encode_const_bytes(gen, expr->CompoundLit.elems[i], bt->Matrix.elem, buf, base_off + off, relocs)) {
				return false;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_EnumeratedArray) {
		i64 elem_sz = type_size_of(bt->EnumeratedArray.elem);
		i64 minv = exact_value_to_i64(*bt->EnumeratedArray.min_value);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				if (elem->FieldValue.field->tav.mode != Addressing_Constant) return false;
				i64 k = exact_value_to_i64(elem->FieldValue.field->tav.value()) - minv;
				if (!cb_encode_const_bytes(gen, elem->FieldValue.value, bt->EnumeratedArray.elem, buf, base_off + k * elem_sz, relocs)) {
					return false;
				}
				idx = k + 1;
			} else {
				if (idx < bt->EnumeratedArray.count) {
					if (!cb_encode_const_bytes(gen, elem, bt->EnumeratedArray.elem, buf, base_off + idx * elem_sz, relocs)) {
						return false;
					}
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_SimdVector) {
		i64 elem_sz = type_size_of(bt->SimdVector.elem);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				if (elem->FieldValue.field->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(elem->FieldValue.field->tav.value());
					if (!cb_encode_const_bytes(gen, elem->FieldValue.value, bt->SimdVector.elem, buf, base_off + k * elem_sz, relocs)) {
						return false;
					}
					idx = k + 1;
				} else {
					return false;
				}
			} else {
				if (idx < bt->SimdVector.count) {
					if (!cb_encode_const_bytes(gen, elem, bt->SimdVector.elem, buf, base_off + idx * elem_sz, relocs)) {
						return false;
					}
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Array) {
		i64 elem_sz = type_size_of(bt->Array.elem);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				if (elem->FieldValue.field->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(elem->FieldValue.field->tav.value());
					if (!cb_encode_const_bytes(gen, elem->FieldValue.value, bt->Array.elem, buf, base_off + k * elem_sz, relocs)) {
						return false;
					}
					idx = k + 1;
				} else {
					return false;
				}
			} else {
				if (idx < bt->Array.count) {
					if (!cb_encode_const_bytes(gen, elem, bt->Array.elem, buf, base_off + idx * elem_sz, relocs)) {
						return false;
					}
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Struct && !bt->Struct.is_raw_union && bt->Struct.soa_kind == StructSoa_None) {
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				Selection sel = lookup_field(bt, string_interner_insert(fname), false, true);
				if (sel.entity == nullptr) return false;
				i64 off = type_offset_of_from_selection(bt, sel);
				if (!cb_encode_const_bytes(gen, elem->FieldValue.value, sel.entity->type, buf, base_off + off, relocs)) {
					return false;
				}
			} else if (i < bt->Struct.fields.count) {
				Entity *f = bt->Struct.fields[i];
				i64 off = type_offset_of(bt, i);
				if (!cb_encode_const_bytes(gen, elem, f->type, buf, base_off + off, relocs)) {
					return false;
				}
			}
		}
		return true;
	}
	return false;
}

gb_internal bool cb_define_zero_global(cbGenerator *gen, Entity *e) {
	ClDataId did = cb_declare_global(gen, e);
	if (e->Variable.is_foreign) return true;
	i64 sz = gb_max(1, type_size_of(e->type));
	i64 al = gb_max(1, type_align_of(e->type));
	if (e->kind == Entity_Variable && entity_variable_cold(e)->custom_align > 0) {
		al = gb_max(al, cast(i64)entity_variable_cold(e)->custom_align);
	}
	char *err = nullptr;
	if (!cl_define_data(gen->mod, did, nullptr, cast(size_t)sz, true, cast(u64)al, nullptr, nullptr, 0, &err)) {
		cb_report_error("cl_define_data(zero global) failed", err);
		gen->had_error = true;
		return false;
	}
	return true;
}

gb_internal bool cb_try_define_static_global(cbGenerator *gen, Entity *e, Ast *init_expr) {
	ClDataId did = cb_declare_global(gen, e);
	if (e->Variable.is_foreign) return true;
	if (init_expr == nullptr) {
		return cb_define_zero_global(gen, e);
	}
	i64 sz = gb_max(1, type_size_of(e->type));
	i64 al = gb_max(1, type_align_of(e->type));
	if (e->kind == Entity_Variable && entity_variable_cold(e)->custom_align > 0) {
		al = gb_max(al, cast(i64)entity_variable_cold(e)->custom_align);
	}
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, sz);
	gb_zero_size(buf, sz);
	Array<ClDataReloc> relocs = {};
	array_init(&relocs, temporary_allocator());
	if (!cb_encode_const_bytes(gen, init_expr, e->type, buf, 0, &relocs)) {
		return false;
	}
	char *err = nullptr;
	if (!cl_define_data(gen->mod, did, buf, cast(size_t)sz, false, cast(u64)al, nullptr, relocs.data, cast(size_t)relocs.count, &err)) {
		cb_report_error("cl_define_data(static global) failed", err);
		gen->had_error = true;
	}
	return true;
}
