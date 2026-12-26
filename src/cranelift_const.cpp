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

gb_internal ClDataId cb_intern_string_slice_data(cbGenerator *gen, String s, Type *slice_type, i64 *out_len) {
	Type *bt = base_type(slice_type);
	GB_ASSERT(bt->kind == Type_Slice);
	i64 data_len = s.len;
	i64 align = 1;
	if (!is_type_u8_slice(slice_type)) {
		Type *elem = bt->Slice.elem;
		i64 sz = type_size_of(elem);
		align = gb_max(type_align_of(elem), cast(i64)MINIMUM_SLICE_ALIGNMENT);
		GB_ASSERT(sz > 0);
		data_len /= sz;
	}
	*out_len = data_len;
	if (s.len == 0) return CL_INVALID_ID;
	if (align <= 1) return cb_intern_string_literal(gen, s);
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, s.len + 1);
	gb_memmove(buf, s.text, s.len);
	buf[s.len] = 0;
	return cb_intern_rodata_blob(gen, buf, s.len + 1, align, nullptr, 0, ".sload.");
}

gb_internal ClDataId cb_intern_string16_slice_data(cbGenerator *gen, String16 s, Type *slice_type, i64 *out_len) {
	Type *bt = base_type(slice_type);
	GB_ASSERT(bt->kind == Type_Slice);
	i64 data_len = s.len;
	i64 align = 2;
	if (!is_type_u16_slice(slice_type)) {
		Type *elem = bt->Slice.elem;
		i64 sz = type_size_of(elem);
		align = gb_max(type_align_of(elem), cast(i64)MINIMUM_SLICE_ALIGNMENT);
		GB_ASSERT(sz > 0);
		data_len /= sz;
	}
	*out_len = data_len;
	if (s.len == 0) return CL_INVALID_ID;
	if (align <= 2) return cb_intern_string16_literal(gen, s);
	isize byte_len = (s.len + 1) * 2;
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, byte_len);
	gb_zero_size(buf, byte_len);
	gb_memmove(buf, s.text, s.len * 2);
	return cb_intern_rodata_blob(gen, buf, byte_len, align, nullptr, 0, ".sload16.");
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

gb_internal Type *cb_find_broadcast_or_nested_union_variant(Type *ut, Type *vt) {
	if (ut == nullptr || vt == nullptr) return nullptr;
	ut = base_type(ut);
	if (ut->kind != Type_Union) return nullptr;
	if (cb_union_variant_index(ut, vt) >= 0) return nullptr;
	for_array(i, ut->Union.variants) {
		Type *cand = base_type(ut->Union.variants[i]);
		if (cand->kind == Type_Union) {
			if (cb_union_variant_index(cand, vt) >= 0 || cb_find_broadcast_or_nested_union_variant(cand, vt) != nullptr) {
				return ut->Union.variants[i];
			}
		}
	}
	for_array(i, ut->Union.variants) {
		Type *cand = base_type(ut->Union.variants[i]);
		if (cand->kind == Type_Array &&
		    (are_types_identical(cand->Array.elem, vt) ||
		     (is_type_boolean(cand->Array.elem) && is_type_boolean(vt)) ||
		     (is_type_numeric(cand->Array.elem) && is_type_numeric(vt)))) {
			return ut->Union.variants[i];
		}
		if (cand->kind == Type_EnumeratedArray &&
		    (are_types_identical(cand->EnumeratedArray.elem, vt) ||
		     (is_type_boolean(cand->EnumeratedArray.elem) && is_type_boolean(vt)) ||
		     (is_type_numeric(cand->EnumeratedArray.elem) && is_type_numeric(vt)))) {
			return ut->Union.variants[i];
		}
		if (cand->kind == Type_Matrix && is_type_numeric(vt)) {
			return ut->Union.variants[i];
		}
	}
	return nullptr;
}

gb_internal Type *cb_infer_union_variant_for_exact_value(Type *ut, ExactValue const &ev) {
	if (ut == nullptr) return nullptr;
	ut = base_type(ut);
	if (ut->kind != Type_Union) return nullptr;
	// 1. Direct match on scalar kind
	for_array(i, ut->Union.variants) {
		Type *cand = ut->Union.variants[i];
		Type *cbt = base_type(cand);
		if (ev.kind == ExactValue_Bool && is_type_boolean(cbt)) return cand;
		if (ev.kind == ExactValue_Integer && (is_type_integer(cbt) || cbt->kind == Type_Enum || is_type_rune(cbt))) {
			if (is_type_integer(cbt)) {
				i64 sz = type_size_of(cbt);
				if (sz > 0 && sz <= 8) {
					bool is_sig = cb_is_signed_type(cbt);
					i64 bits = sz * 8;
					if (ev.value_integer.sign != 0) {
						if (!is_sig) continue;
						i64 v = exact_value_to_i64(ev);
						if (bits < 64) {
							i64 lo = -(1LL << (bits - 1));
							i64 hi = (1LL << (bits - 1)) - 1;
							if (v < lo || v > hi) continue;
						}
					} else {
						u64 uv = exact_value_to_u64(ev);
						if (is_sig) {
							u64 hi = (bits >= 64) ? (cast(u64)I64_MAX) : ((1ULL << (bits - 1)) - 1);
							if (uv > hi) continue;
						} else if (bits < 64) {
							u64 hi = (1ULL << bits) - 1;
							if (uv > hi) continue;
						}
					}
				}
			}
			return cand;
		}
		if ((ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational) && is_type_float(cbt)) return cand;
		if (ev.kind == ExactValue_String && is_type_string(cbt)) return cand;
		if (ev.kind == ExactValue_String16 && (cbt->kind == Type_Basic && (cbt->Basic.kind == Basic_string16 || cbt->Basic.kind == Basic_cstring16))) return cand;
	}
	// 2. Integer -> float fallback
	if (ev.kind == ExactValue_Integer) {
		for_array(i, ut->Union.variants) {
			Type *cand = ut->Union.variants[i];
			if (is_type_float(base_type(cand))) return cand;
		}
	}
	// 3. Nested union variant
	for_array(i, ut->Union.variants) {
		Type *cand = ut->Union.variants[i];
		if (base_type(cand)->kind == Type_Union && cb_infer_union_variant_for_exact_value(cand, ev) != nullptr) {
			return cand;
		}
	}
	// 4. Broadcast array / matrix variant
	for_array(i, ut->Union.variants) {
		Type *cand = ut->Union.variants[i];
		Type *cbt = base_type(cand);
		if (cbt->kind == Type_Array) {
			if (ev.kind == ExactValue_Bool && is_type_boolean(cbt->Array.elem)) return cand;
			if (ev.kind == ExactValue_Integer && (is_type_integer(cbt->Array.elem) || is_type_float(cbt->Array.elem))) return cand;
			if ((ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational) && is_type_float(cbt->Array.elem)) return cand;
		}
		if (cbt->kind == Type_Matrix && (ev.kind == ExactValue_Integer || ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational)) {
			return cand;
		}
	}
	return nullptr;
}

gb_internal cbValue cb_emit_const_value(cbProcedure *p, ExactValue const &ev_in, Type *type) {
	Type *t = type != nullptr ? type : default_type(ev_in.kind == ExactValue_Integer ? t_untyped_integer : t_untyped_float);
	if (t != nullptr && is_type_untyped(t)) {
		t = default_type(t);
	}
	if (ev_in.kind == ExactValue_Invalid || t == nullptr) {
		return cb_zero_value(p, t);
	}
	ExactValue ev = ev_in;
	Type *top_bt = base_type(t);
	if (top_bt != nullptr && top_bt->kind == Type_Array &&
	    (ev.kind == ExactValue_Variant || (ev.variant_type != nullptr && !are_types_identical(ev.variant_type, t)))) {
		cbValue ev_elem = cb_emit_const_value(p, ev, top_bt->Array.elem);
		return cb_broadcast_elem_to_array(p, ev_elem, t);
	}
	if (top_bt != nullptr && top_bt->kind == Type_EnumeratedArray &&
	    (ev.kind == ExactValue_Variant || (ev.variant_type != nullptr && !are_types_identical(ev.variant_type, t)))) {
		cbValue ev_elem = cb_emit_const_value(p, ev, top_bt->EnumeratedArray.elem);
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		i64 esz = type_size_of(top_bt->EnumeratedArray.elem);
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memset_zero(p, ptr, sz, al);
		for (i64 k = 0; k < top_bt->EnumeratedArray.count; k++) {
			cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev_elem, top_bt->EnumeratedArray.elem);
		}
		return cbValue{cbVal_Addr, t, {ptr}};
	}
	if (top_bt != nullptr && top_bt->kind == Type_Union) {
		if (top_bt->Union.variants.count == 0) {
			return cb_zero_value(p, t);
		}
		Ast *variant_expr = nullptr;
		while (ev.kind == ExactValue_Variant &&
		       (ev.variant_type == nullptr || are_types_identical(ev.variant_type, t))) {
			if (ev.value_variant == nullptr) return cb_zero_value(p, t);
			variant_expr = ev.value_variant;
			ev = variant_expr->tav.value();
		}
		Type *vt = ev.variant_type;
		if (vt == nullptr && ev.kind == ExactValue_Integer && big_int_cmp_zero(&ev.value_integer) == 0) {
			return cb_zero_value(p, t);
		}
		if (ev.kind == ExactValue_Invalid) {
			if (vt == nullptr || are_types_identical(vt, t)) {
				return cb_zero_value(p, t);
			}
		}
		if (ev.kind == ExactValue_Compound && ev.value_compound != nullptr && ev.value_compound->kind == Ast_CompoundLit &&
		    (vt == nullptr || are_types_identical(vt, t)) &&
		    (ev.value_compound->tav.type == nullptr || are_types_identical(ev.value_compound->tav.type, t)) &&
		    ev.value_compound->CompoundLit.elems.count == 0) {
			return cb_zero_value(p, t);
		}
		if (ev.kind == ExactValue_Variant && ev.value_variant != nullptr) {
			variant_expr = ev.value_variant;
			if (vt == nullptr || are_types_identical(vt, t)) {
				vt = type_of_expr(variant_expr);
			}
			ev = variant_expr->tav.value();
		}
		if (vt == t_untyped_nil) {
			return cb_zero_value(p, t);
		}
		if (vt == nullptr || are_types_identical(vt, t)) {
			if (ev.kind == ExactValue_Compound && ev.value_compound != nullptr && ev.value_compound->tav.type != nullptr &&
			    !are_types_identical(ev.value_compound->tav.type, t)) {
				vt = ev.value_compound->tav.type;
			} else if (variant_expr != nullptr) {
				Type *st = type_of_expr(variant_expr);
				if (st != nullptr && !are_types_identical(st, t)) {
					vt = st;
				}
			}
		}
		if (vt == nullptr || are_types_identical(vt, t)) {
			vt = cb_infer_union_variant_for_exact_value(top_bt, ev);
		}
		if (vt == nullptr || vt == t_untyped_nil) {
			return cb_zero_value(p, t);
		}
		if (cb_union_variant_index(top_bt, vt) < 0) {
			if (Type *nv = cb_find_broadcast_or_nested_union_variant(top_bt, vt)) {
				cbValue inner = cb_emit_const_value(p, ev, vt);
				cbValue wrapped = cb_emit_convert(p, inner, nv);
				return cb_emit_convert(p, wrapped, t);
			}
		}
		cbValue inner = (ev.kind == ExactValue_Invalid && variant_expr != nullptr && variant_expr->tav.mode != Addressing_Constant)
			? cb_emit_expr(p, variant_expr, vt)
			: cb_emit_const_value(p, ev, vt);
		return cb_emit_convert(p, inner, t);
	}
	switch (ev.kind) {
	case ExactValue_Bool: {
		Type *bt = base_type(t);
		if (bt != nullptr && bt->kind == Type_Array) {
			cbValue ev_elem = cb_emit_const_value(p, ev, bt->Array.elem);
			return cb_broadcast_elem_to_array(p, ev_elem, t);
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
		Type *bt = base_type(t);
		if (bt->kind == Type_Slice) {
			i64 elem_len = 0;
			ClDataId did = cb_intern_string_slice_data(p->gen, s, t, &elem_len);
			ClValue ptr = did != CL_INVALID_ID
				? cl_symbol_value(p->b, CL_I64, cl_import_data(p->gen->mod, p->func, did))
				: cl_iconst(p->b, CL_I64, 0);
			cbValue v = {};
			v.kind = cbVal_Scalars;
			v.type = t;
			v.scalars.count = 2;
			v.scalars.vals[0] = ptr;
			v.scalars.vals[1] = cl_iconst(p->b, CL_I64, elem_len);
			return v;
		}
		if (bt->kind == Type_Basic && (bt->Basic.kind == Basic_string16 || bt->Basic.kind == Basic_cstring16)) {
			String16 s16 = string_to_string16(temporary_allocator(), s);
			if (bt->Basic.kind == Basic_cstring16) {
				ClDataId did = cb_intern_string16_literal(p->gen, s16);
				ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
				return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), t);
			}
			ClValue ptr = cl_iconst(p->b, CL_I64, 0);
			if (s16.len > 0) {
				ClDataId did = cb_intern_string16_literal(p->gen, s16);
				ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
				ptr = cl_symbol_value(p->b, CL_I64, gv);
			}
			cbValue v = {};
			v.kind = cbVal_Scalars;
			v.type = t;
			v.scalars.count = 2;
			v.scalars.vals[0] = ptr;
			v.scalars.vals[1] = cl_iconst(p->b, CL_I64, s16.len);
			return v;
		}
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_cstring) {
			ClDataId did = cb_intern_string_literal(p->gen, s);
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), t);
		}
		ClValue ptr = cl_iconst(p->b, CL_I64, 0);
		if (s.len > 0) {
			ClDataId did = cb_intern_string_literal(p->gen, s);
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			ptr = cl_symbol_value(p->b, CL_I64, gv);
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
		Type *bt = base_type(t);
		if (bt->kind == Type_Slice) {
			i64 elem_len = 0;
			ClDataId did = cb_intern_string16_slice_data(p->gen, s, t, &elem_len);
			ClValue ptr = did != CL_INVALID_ID
				? cl_symbol_value(p->b, CL_I64, cl_import_data(p->gen->mod, p->func, did))
				: cl_iconst(p->b, CL_I64, 0);
			cbValue v = {};
			v.kind = cbVal_Scalars;
			v.type = t;
			v.scalars.count = 2;
			v.scalars.vals[0] = ptr;
			v.scalars.vals[1] = cl_iconst(p->b, CL_I64, elem_len);
			return v;
		}
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_cstring16) {
			ClDataId did = cb_intern_string16_literal(p->gen, s);
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), t);
		}
		ClValue ptr = cl_iconst(p->b, CL_I64, 0);
		if (s.len > 0) {
			ClDataId did = cb_intern_string16_literal(p->gen, s);
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			ptr = cl_symbol_value(p->b, CL_I64, gv);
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
			Type *lit_t = ev.value_compound->tav.type;
			if (lit_t != nullptr && !are_types_identical(base_type(lit_t), base_type(t))) {
				cbValue inner = cb_emit_comp_lit(p, ev.value_compound, lit_t);
				return cb_emit_convert(p, inner, t);
			}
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

gb_internal bool cb_try_const_global_addr(cbGenerator *gen, Ast *expr, ClDataId *out_did, i64 *out_off, Type **out_type) {
	expr = unparen_expr(expr);
	if (expr == nullptr) {
		return false;
	}
	switch (expr->kind) {
	case Ast_Ident:
	case Ast_SelectorExpr: {
		if (expr->kind == Ast_SelectorExpr) {
			ast_node(se, SelectorExpr, expr);
			Entity *ve = entity_of_node(expr);
			if (ve != nullptr && ve->kind == Entity_Variable &&
			    ve->scope != nullptr &&
			    ((ve->scope->flags & (ScopeFlag_Global|ScopeFlag_File|ScopeFlag_Pkg)) != 0 || (ve->flags & EntityFlag_Static) != 0) &&
			    (ve->flags & EntityFlag_Using) == 0 &&
			    entity_variable_cold(ve)->thread_local_model.len == 0) {
				*out_did = cb_declare_global(gen, ve);
				*out_off = 0;
				*out_type = ve->type;
				return *out_did != CL_INVALID_ID && *out_type != nullptr;
			}
			ClDataId base_did = CL_INVALID_ID;
			i64 base_off = 0;
			Type *base_t = nullptr;
			if (!cb_try_const_global_addr(gen, se->expr, &base_did, &base_off, &base_t)) {
				return false;
			}
			Type *bt = base_type(base_t);
			if (bt->kind != Type_Struct || bt->Struct.is_raw_union || bt->Struct.soa_kind != StructSoa_None) {
				return false;
			}
			Selection sel = lookup_field(bt, se->selector->Ident.interned, false);
			if (sel.index.count == 0 || sel.indirect) {
				return false;
			}
			*out_did = base_did;
			*out_off = base_off + type_offset_of_from_selection(bt, sel);
			*out_type = sel.entity->type;
			return *out_type != nullptr;
		}
		Entity *ve = entity_of_node(expr);
		if (ve == nullptr || ve->kind != Entity_Variable) {
			return false;
		}
		if (ve->scope == nullptr ||
		    ((ve->scope->flags & (ScopeFlag_Global|ScopeFlag_File|ScopeFlag_Pkg)) == 0 && (ve->flags & EntityFlag_Static) == 0)) {
			return false;
		}
		if ((ve->flags & EntityFlag_Using) != 0 || entity_variable_cold(ve)->thread_local_model.len != 0) {
			return false;
		}
		*out_did = cb_declare_global(gen, ve);
		*out_off = 0;
		*out_type = ve->type;
		return *out_did != CL_INVALID_ID && *out_type != nullptr;
	}
	case Ast_IndexExpr: {
		ast_node(ie, IndexExpr, expr);
		if (ie->index == nullptr || ie->index->tav.mode != Addressing_Constant) {
			return false;
		}
		ClDataId base_did = CL_INVALID_ID;
		i64 base_off = 0;
		Type *base_t = nullptr;
		if (!cb_try_const_global_addr(gen, ie->expr, &base_did, &base_off, &base_t)) {
			return false;
		}
		Type *bt = base_type(base_t);
		if (bt->kind != Type_Array && bt->kind != Type_EnumeratedArray) {
			return false;
		}
		i64 count = bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count;
		i64 idx = exact_value_to_i64(ie->index->tav.value());
		if (bt->kind == Type_EnumeratedArray) {
			idx -= exact_value_to_i64(*bt->EnumeratedArray.min_value);
		}
		if (idx < 0 || idx >= count) {
			return false;
		}
		Type *elem_t = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
		*out_did = base_did;
		*out_off = base_off + idx * type_size_of(elem_t);
		*out_type = elem_t;
		return elem_t != nullptr;
	}
	}
	return false;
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
	if (expr->kind == Ast_SliceExpr && bt != nullptr && bt->kind == Type_Slice) {
		ast_node(se, SliceExpr, expr);
		ClDataId did = CL_INVALID_ID;
		i64 off = 0;
		Type *base_t = nullptr;
		if (!cb_try_const_global_addr(gen, se->expr, &did, &off, &base_t)) {
			return false;
		}
		Type *abt = base_type(base_t);
		if (abt->kind != Type_Array && abt->kind != Type_EnumeratedArray) {
			return false;
		}
		i64 count = abt->kind == Type_Array ? abt->Array.count : abt->EnumeratedArray.count;
		i64 lo = 0;
		i64 hi = count;
		if (se->low != nullptr) {
			if (se->low->tav.mode != Addressing_Constant) return false;
			lo = exact_value_to_i64(se->low->tav.value());
		}
		if (se->high != nullptr) {
			if (se->high->tav.mode != Addressing_Constant) return false;
			hi = exact_value_to_i64(se->high->tav.value());
		}
		if (lo < 0 || lo > hi || hi > count) {
			return false;
		}
		Type *elem_t = abt->kind == Type_Array ? abt->Array.elem : abt->EnumeratedArray.elem;
		i64 addend = off + lo * type_size_of(elem_t);
		ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, addend};
		array_add(relocs, r);
		i64 len = hi - lo;
		gb_memmove(buf + base_off + 8, &len, 8);
		return true;
	}
	if (expr->kind == Ast_UnaryExpr && expr->UnaryExpr.op.kind == Token_And && bt != nullptr && bt->kind == Type_Pointer) {
		ClDataId did = CL_INVALID_ID;
		i64 off = 0;
		Type *addr_t = nullptr;
		if (!cb_try_const_global_addr(gen, expr->UnaryExpr.expr, &did, &off, &addr_t)) {
			return false;
		}
		ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, off};
		array_add(relocs, r);
		return true;
	}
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
	if (bt != nullptr && bt->kind == Type_Union) {
		if (expr->tav.mode != Addressing_Constant) return false;
		if (bt->Union.variants.count == 0) return true;
		ExactValue ev = expr->tav.value();
		Ast *val_expr = expr;
		while (ev.kind == ExactValue_Variant &&
		       (ev.variant_type == nullptr || are_types_identical(ev.variant_type, type))) {
			if (ev.value_variant == nullptr) return true;
			val_expr = ev.value_variant;
			ev = val_expr->tav.value();
		}
		Type *vt = ev.variant_type;
		if (vt == nullptr && ev.kind == ExactValue_Integer && big_int_cmp_zero(&ev.value_integer) == 0) {
			return true;
		}
		if (ev.kind == ExactValue_Invalid && (vt == nullptr || are_types_identical(vt, type))) {
			return true;
		}
		if (ev.kind == ExactValue_Compound && ev.value_compound != nullptr && ev.value_compound->kind == Ast_CompoundLit &&
		    (vt == nullptr || are_types_identical(vt, type)) &&
		    (ev.value_compound->tav.type == nullptr || are_types_identical(ev.value_compound->tav.type, type)) &&
		    ev.value_compound->CompoundLit.elems.count == 0) {
			return true;
		}
		if (ev.kind == ExactValue_Variant && ev.value_variant != nullptr) {
			val_expr = ev.value_variant;
			if (vt == nullptr || are_types_identical(vt, type)) {
				vt = type_of_expr(val_expr);
			}
			ev = val_expr->tav.value();
		}
		if (vt == t_untyped_nil) return true;
		if (vt == nullptr || are_types_identical(vt, type)) {
			if (ev.kind == ExactValue_Compound && ev.value_compound != nullptr && ev.value_compound->tav.type != nullptr &&
			    !are_types_identical(ev.value_compound->tav.type, type)) {
				vt = ev.value_compound->tav.type;
			} else if (val_expr != nullptr) {
				Type *st = type_of_expr(val_expr);
				if (st != nullptr && !are_types_identical(st, type)) {
					vt = st;
				}
			}
		}
		if (vt == nullptr || are_types_identical(vt, type)) {
			vt = cb_infer_union_variant_for_exact_value(bt, ev);
		}
		if (vt == nullptr) return false;
		if (vt == t_untyped_nil) return true;
		// Check if payload needs nested union or broadcast wrapping
		i64 tag_idx = cb_union_variant_index(bt, vt);
		if (tag_idx < 0) {
			Type *nv = cb_find_broadcast_or_nested_union_variant(bt, vt);
			if (nv == nullptr) return false;
			tag_idx = cb_union_variant_index(bt, nv);
			if (tag_idx < 0) return false;
			vt = nv;
		}
		if (val_expr->tav.mode != Addressing_Constant) return false;
		if (!cb_encode_const_bytes(gen, val_expr, vt, buf, base_off, relocs)) return false;
		if (!is_type_union_maybe_pointer(bt)) {
			i64 ts = union_tag_size(bt);
			if (ts > 0) {
				i64 toff = align_formula(bt->Union.variant_block_size, ts);
				gb_memmove(buf + base_off + toff, &tag_idx, cast(size_t)ts);
			}
		}
		return true;
	}
	if (expr->tav.mode == Addressing_Constant) {
		ExactValue ev = expr->tav.value();
		if (bt->kind == Type_Array &&
		    (ev.kind == ExactValue_Bool || ev.kind == ExactValue_Integer || ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational || ev.kind == ExactValue_Variant)) {
			i64 esz = type_size_of(bt->Array.elem);
			for (i64 k = 0; k < bt->Array.count; k++) {
				if (!cb_encode_const_bytes(gen, expr, bt->Array.elem, buf, base_off + k * esz, relocs)) return false;
			}
			return true;
		}
		i64 sz = type_size_of(type);
		switch (ev.kind) {
		case ExactValue_Bool:
			if (bt->kind == Type_SimdVector) {
				i64 esz = gb_max(1, type_size_of(bt->SimdVector.elem));
				for (i64 k = 0; k < bt->SimdVector.count; k++) {
					if (esz >= 1) buf[base_off + k * esz] = ev.value_bool ? 1 : 0;
				}
				return true;
			}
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
				Type *lit_t = ev.value_compound->tav.type;
				if (lit_t != nullptr && bt->kind == Type_Array &&
				    !are_types_identical(base_type(lit_t), bt)) {
					return false;
				}
				// Fall through to Ast_CompoundLit encoder below
				expr = ev.value_compound;
				break;
			}
			return false;
		case ExactValue_String: {
			String s = ev.value_string;
			if (bt->kind == Type_Slice) {
				i64 elem_len = 0;
				ClDataId did = cb_intern_string_slice_data(gen, s, type, &elem_len);
				if (did != CL_INVALID_ID) {
					ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, 0};
					array_add(relocs, r);
				}
				gb_memmove(buf + base_off + 8, &elem_len, 8);
				return true;
			}
			if (bt->kind == Type_Array) {
				if (is_type_u8_array(bt)) {
					i64 n = gb_min(cast(i64)s.len, bt->Array.count);
					if (n > 0) gb_memmove(buf + base_off, s.text, cast(size_t)n);
					return true;
				}
				if (is_type_rune_array(bt) && !is_type_u8(core_array_type(bt))) {
					isize offset = 0;
					for (i64 i = 0; i < bt->Array.count && offset < s.len; i++) {
						Rune rune = 0;
						isize width = utf8_decode(s.text + offset, s.len - offset, &rune);
						offset += width;
						gb_memmove(buf + base_off + i * gb_size_of(Rune), &rune, gb_size_of(Rune));
					}
					return true;
				}
				if (is_type_u16_array(bt) && !is_type_u8(core_array_type(bt))) {
					String16 s16 = string_to_string16(temporary_allocator(), s);
					i64 n = gb_min(cast(i64)s16.len, bt->Array.count);
					if (n > 0) gb_memmove(buf + base_off, s16.text, cast(size_t)(n * 2));
					return true;
				}
			}
			if (bt->kind == Type_Basic && (bt->Basic.kind == Basic_string16 || bt->Basic.kind == Basic_cstring16)) {
				String16 s16 = string_to_string16(temporary_allocator(), s);
				if (bt->Basic.kind == Basic_cstring16 || s16.len > 0) {
					ClDataId did = cb_intern_string16_literal(gen, s16);
					ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, 0};
					array_add(relocs, r);
				}
				if (bt->Basic.kind == Basic_string16) {
					i64 len = s16.len;
					gb_memmove(buf + base_off + 8, &len, 8);
				}
				return true;
			}
			if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string && s.len == 0) {
				return true;
			}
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
			if (bt->kind == Type_Slice) {
				i64 elem_len = 0;
				ClDataId did = cb_intern_string16_slice_data(gen, s, type, &elem_len);
				if (did != CL_INVALID_ID) {
					ClDataReloc r = {cast(u32)base_off, CL_RELOC_DATA, did, 0};
					array_add(relocs, r);
				}
				gb_memmove(buf + base_off + 8, &elem_len, 8);
				return true;
			}
			if (bt->kind == Type_Array && is_type_u16_array(bt)) {
				i64 n = gb_min(cast(i64)s.len, bt->Array.count);
				if (n > 0) gb_memmove(buf + base_off, s.text, cast(size_t)(n * 2));
				return true;
			}
			if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string16 && s.len == 0) {
				return true;
			}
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
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value()) - minv;
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value()) - minv;
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < bt->EnumeratedArray.count; k++) {
						if (k >= 0 && !cb_encode_const_bytes(gen, elem->FieldValue.value, bt->EnumeratedArray.elem, buf, base_off + k * elem_sz, relocs)) {
							return false;
						}
					}
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(fe->tav.value()) - minv;
					if (!cb_encode_const_bytes(gen, elem->FieldValue.value, bt->EnumeratedArray.elem, buf, base_off + k * elem_sz, relocs)) {
						return false;
					}
					idx = k + 1;
				} else {
					return false;
				}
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
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_FixedCapacityDynamicArray) {
		i64 elem_sz = type_size_of(bt->FixedCapacityDynamicArray.elem);
		i64 cap = bt->FixedCapacityDynamicArray.capacity;
		i64 max_len = 0;
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < cap; k++) {
						if (!cb_encode_const_bytes(gen, elem->FieldValue.value, bt->FixedCapacityDynamicArray.elem, buf, base_off + k * elem_sz, relocs)) {
							return false;
						}
						if (k + 1 > max_len) max_len = k + 1;
					}
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k >= 0 && k < cap) {
						if (!cb_encode_const_bytes(gen, elem->FieldValue.value, bt->FixedCapacityDynamicArray.elem, buf, base_off + k * elem_sz, relocs)) {
							return false;
						}
						if (k + 1 > max_len) max_len = k + 1;
					}
					idx = k + 1;
				} else {
					return false;
				}
			} else {
				if (idx < cap) {
					if (!cb_encode_const_bytes(gen, elem, bt->FixedCapacityDynamicArray.elem, buf, base_off + idx * elem_sz, relocs)) {
						return false;
					}
					if (idx + 1 > max_len) max_len = idx + 1;
				}
				idx++;
			}
		}
		i64 loff = type_offset_of(bt, 1);
		gb_memmove(buf + base_off + loff, &max_len, 8);
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Array) {
		i64 elem_sz = type_size_of(bt->Array.elem);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < bt->Array.count; k++) {
						if (k >= 0 && !cb_encode_const_bytes(gen, elem->FieldValue.value, bt->Array.elem, buf, base_off + k * elem_sz, relocs)) {
							return false;
						}
					}
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(fe->tav.value());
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
	auto cb_soa_copy_rec = [&](auto &self, Type *soa_t, Type *elem_t, i32 *col, i64 elem_base, i64 idx,
	                           u8 *src_buf, Array<ClDataReloc> *src_relocs, u8 *dst_buf, Array<ClDataReloc> *dst_relocs,
	                           bool to_soa, i64 soa_base_off) -> void {
		elem_t = base_type(elem_t);
		if (elem_t->kind == Type_Struct) {
			for (isize k = 0; k < elem_t->Struct.fields.count; k++) {
				Entity *f = elem_t->Struct.fields[k];
				i64 eoff = type_offset_of(elem_t, k);
				if (is_soa_split_field(f)) {
					self(self, soa_t, f->type, col, elem_base + eoff, idx, src_buf, src_relocs, dst_buf, dst_relocs, to_soa, soa_base_off);
				} else {
					i64 fsz = type_size_of(f->type);
					i64 col_off = soa_base_off + type_offset_of(soa_t, (*col)++) + idx * fsz;
					i64 aoa_off = elem_base + eoff;
					i64 src_off = to_soa ? aoa_off : col_off;
					i64 dst_off = to_soa ? col_off : aoa_off;
					if (fsz > 0) gb_memmove(dst_buf + dst_off, src_buf + src_off, cast(size_t)fsz);
					for (ClDataReloc r : *src_relocs) {
						if (cast(i64)r.offset >= src_off && cast(i64)r.offset < src_off + fsz) {
							ClDataReloc nr = r;
							nr.offset = cast(u32)(dst_off + (cast(i64)r.offset - src_off));
							array_add(dst_relocs, nr);
						}
					}
				}
			}
		} else if (elem_t->kind == Type_Array) {
			Type *ft = elem_t->Array.elem;
			i64 fsz = type_size_of(ft);
			for (i64 k = 0; k < elem_t->Array.count; k++) {
				i64 col_off = soa_base_off + type_offset_of(soa_t, (*col)++) + idx * fsz;
				i64 aoa_off = elem_base + k * fsz;
				i64 src_off = to_soa ? aoa_off : col_off;
				i64 dst_off = to_soa ? col_off : aoa_off;
				if (fsz > 0) gb_memmove(dst_buf + dst_off, src_buf + src_off, cast(size_t)fsz);
				for (ClDataReloc r : *src_relocs) {
					if (cast(i64)r.offset >= src_off && cast(i64)r.offset < src_off + fsz) {
						ClDataReloc nr = r;
						nr.offset = cast(u32)(dst_off + (cast(i64)r.offset - src_off));
						array_add(dst_relocs, nr);
					}
				}
			}
		}
	};
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Struct && bt->Struct.soa_kind == StructSoa_Fixed) {
		Type *elem_t = base_type(bt->Struct.soa_elem);
		i64 n = bt->Struct.soa_count;
		i64 esz = gb_max(1, type_size_of(elem_t));
		u8 *ebuf = gb_alloc_array(temporary_allocator(), u8, esz);
		Array<ClDataReloc> erelocs = {};
		array_init(&erelocs, temporary_allocator());
		auto store_elem = [&](i64 idx) {
			i32 col = 0;
			cb_soa_copy_rec(cb_soa_copy_rec, bt, elem_t, &col, 0, idx, ebuf, &erelocs, buf, relocs, true, base_off);
		};
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			gb_zero_size(ebuf, esz);
			array_clear(&erelocs);
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (!cb_encode_const_bytes(gen, elem->FieldValue.value, elem_t, ebuf, 0, &erelocs)) return false;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < n; k++) store_elem(k);
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k >= 0 && k < n) store_elem(k);
					idx = k + 1;
				} else {
					return false;
				}
			} else {
				if (!cb_encode_const_bytes(gen, elem, elem_t, ebuf, 0, &erelocs)) return false;
				if (idx < n) store_elem(idx);
				idx++;
			}
		}
		return true;
	}
	if ((expr->kind == Ast_CallExpr && expr->CallExpr.args.count == 1) || expr->kind == Ast_TypeCast) {
		Ast *arg = (expr->kind == Ast_CallExpr) ? expr->CallExpr.args[0] : expr->TypeCast.expr;
		Type *st = arg->tav.type != nullptr ? base_type(arg->tav.type) : nullptr;
		// [N]T -> #soa[N]T
		if (bt->kind == Type_Struct && bt->Struct.soa_kind == StructSoa_Fixed &&
		    st != nullptr && st->kind == Type_Array && bt->Struct.soa_count == st->Array.count) {
			i64 ssz = gb_max(1, type_size_of(st));
			u8 *sbuf = gb_alloc_array(temporary_allocator(), u8, ssz);
			gb_zero_size(sbuf, ssz);
			Array<ClDataReloc> srelocs = {};
			array_init(&srelocs, temporary_allocator());
			if (!cb_encode_const_bytes(gen, arg, st, sbuf, 0, &srelocs)) return false;
			Type *elem_t = base_type(bt->Struct.soa_elem);
			i64 n = bt->Struct.soa_count;
			i64 esz = type_size_of(elem_t);
			for (i64 i = 0; i < n; i++) {
				i32 col = 0;
				cb_soa_copy_rec(cb_soa_copy_rec, bt, elem_t, &col, i * esz, i, sbuf, &srelocs, buf, relocs, true, base_off);
			}
			return true;
		}
		// #soa[N]T -> [N]T
		if (bt->kind == Type_Array &&
		    st != nullptr && st->kind == Type_Struct && st->Struct.soa_kind == StructSoa_Fixed &&
		    st->Struct.soa_count == bt->Array.count) {
			i64 ssz = gb_max(1, type_size_of(st));
			u8 *sbuf = gb_alloc_array(temporary_allocator(), u8, ssz);
			gb_zero_size(sbuf, ssz);
			Array<ClDataReloc> srelocs = {};
			array_init(&srelocs, temporary_allocator());
			if (!cb_encode_const_bytes(gen, arg, st, sbuf, 0, &srelocs)) return false;
			Type *elem_t = base_type(st->Struct.soa_elem);
			i64 n = bt->Array.count;
			i64 esz = type_size_of(elem_t);
			for (i64 i = 0; i < n; i++) {
				i32 col = 0;
				cb_soa_copy_rec(cb_soa_copy_rec, st, elem_t, &col, base_off + i * esz, i, sbuf, &srelocs, buf, relocs, false, 0);
			}
			return true;
		}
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
