gb_internal u32 cb_int_cl_type(i64 bytes) {
	switch (bytes) {
	case 1:  return CL_I8;
	case 2:  return CL_I16;
	case 4:  return CL_I32;
	case 8:  return CL_I64;
	case 16: return CL_I128;
	default: return CL_VOID;
	}
}

gb_internal i64 cb_cl_type_size(u32 cl_type) {
	switch (cl_type) {
	case CL_VOID:  return 0;
	case CL_I8:    return 1;
	case CL_I16:   return 2;
	case CL_I32:   return 4;
	case CL_I64:   return 8;
	case CL_I128:  return 16;
	case CL_F32:   return 4;
	case CL_F64:   return 8;
	case CL_I8X16:
	case CL_I16X8:
	case CL_I32X4:
	case CL_I64X2:
	case CL_F32X4:
	case CL_F64X2:
		return 16;
	default:
		return 0;
	}
}

gb_internal u8 cb_align_shift(i64 align) {
	if (align <= 1) return 0;
	u8 shift = 0;
	i64 a = 1;
	// Cranelift arm64 caps stack slot alignment at 16 bytes (shift 4); over-aligned slots align manually.
	while (a < align && shift < 4) {
		a <<= 1;
		shift++;
	}
	return shift;
}

gb_internal bool cb_is_zero_sized(Type *t) {
	if (t == nullptr) return true;
	if (!is_type_typed(t)) return false;
	return type_size_of(t) == 0;
}

gb_internal Type *cb_unwrap_single_tuple(Type *t) {
	while (t != nullptr) {
		Type *bt = base_type(t);
		if (bt->kind == Type_Tuple && bt->Tuple.variables.count == 1) {
			t = bt->Tuple.variables[0]->type;
		} else {
			break;
		}
	}
	return t;
}

gb_internal u32 cb_scalar_cl_type(Type *t) {
	if (t == nullptr) return CL_VOID;
	t = base_type(cb_unwrap_single_tuple(t));
	switch (t->kind) {
	case Type_Basic:
		switch (t->Basic.kind) {
		case Basic_bool:
		case Basic_b8:
		case Basic_i8:
		case Basic_u8:
		case Basic_UntypedBool:
			return CL_I8;
		case Basic_b16:
		case Basic_i16:
		case Basic_u16:
		case Basic_i16le:
		case Basic_u16le:
		case Basic_i16be:
		case Basic_u16be:
		case Basic_f16:
		case Basic_f16le:
		case Basic_f16be:
			return CL_I16;
		case Basic_b32:
		case Basic_i32:
		case Basic_u32:
		case Basic_i32le:
		case Basic_u32le:
		case Basic_i32be:
		case Basic_u32be:
		case Basic_rune:
			return CL_I32;
		case Basic_b64:
		case Basic_i64:
		case Basic_u64:
		case Basic_i64le:
		case Basic_u64le:
		case Basic_i64be:
		case Basic_u64be:
		case Basic_int:
		case Basic_uint:
		case Basic_uintptr:
		case Basic_rawptr:
		case Basic_cstring:
		case Basic_cstring16:
		case Basic_typeid:
		case Basic_UntypedRune:
		case Basic_UntypedInteger:
			return CL_I64;
		case Basic_i128:
		case Basic_u128:
		case Basic_i128le:
		case Basic_u128le:
		case Basic_i128be:
		case Basic_u128be:
			return CL_I128;
		case Basic_f32:
		case Basic_f32le:
		case Basic_f32be:
			return CL_F32;
		case Basic_f64:
		case Basic_f64le:
		case Basic_f64be:
		case Basic_UntypedFloat:
			return CL_F64;
		default:
			return CL_VOID;
		}
	case Type_Enum:
		return cb_scalar_cl_type(t->Enum.base_type);
	case Type_Pointer:
	case Type_MultiPointer:
		return CL_I64;
	case Type_Proc:
		return t->Proc.is_closure ? CL_VOID : CL_I64;
	case Type_BitSet:
		if (t->BitSet.underlying != nullptr && base_type(t->BitSet.underlying)->kind == Type_Array) return CL_VOID;
		return cb_int_cl_type(type_size_of(t));
	case Type_BitField:
		return cb_scalar_cl_type(t->BitField.backing_type);
	case Type_SimdVector: {
		i64 sz = type_size_of(t);
		if (sz != 16) return CL_VOID;
		u32 elem = cb_scalar_cl_type(t->SimdVector.elem);
		switch (elem) {
		case CL_I8:  return CL_I8X16;
		case CL_I16: return CL_I16X8;
		case CL_I32: return CL_I32X4;
		case CL_I64: return CL_I64X2;
		case CL_F32: return CL_F32X4;
		case CL_F64: return CL_F64X2;
		default:     return CL_VOID;
		}
	}
	default:
		return CL_VOID;
	}
}

gb_internal bool cb_try_flatten_type_rec(Type *t, i64 base_off, cbFlatLeaf *leaves, isize *count, isize max_leaves) {
	if (t == nullptr) return true;
	if (!is_type_typed(t)) return false;
	t = base_type(t);
	if (type_size_of(t) == 0) return true;

	u32 sc = cb_scalar_cl_type(t);
	if (sc != CL_VOID) {
		if (*count >= max_leaves) return false;
		leaves[*count].byte_offset = base_off;
		leaves[*count].cl_type = sc;
		leaves[*count].leaf_type = t;
		(*count)++;
		return true;
	}

	switch (t->kind) {
	case Type_Basic:
		switch (t->Basic.kind) {
		case Basic_string:
			if (*count + 2 > max_leaves) return false;
			leaves[*count] = {base_off + 0, CL_I64, t_u8_multi_ptr}; (*count)++;
			leaves[*count] = {base_off + 8, CL_I64, t_int}; (*count)++;
			return true;
		case Basic_string16:
			if (*count + 2 > max_leaves) return false;
			leaves[*count] = {base_off + 0, CL_I64, t_rawptr}; (*count)++;
			leaves[*count] = {base_off + 8, CL_I64, t_int}; (*count)++;
			return true;
		case Basic_any:
			if (*count + 2 > max_leaves) return false;
			leaves[*count] = {base_off + 0, CL_I64, t_rawptr}; (*count)++;
			leaves[*count] = {base_off + 8, CL_I64, t_typeid}; (*count)++;
			return true;
		case Basic_complex32:
			if (*count + 2 > max_leaves) return false;
			leaves[*count] = {base_off + 0, CL_I16, t_f16}; (*count)++;
			leaves[*count] = {base_off + 2, CL_I16, t_f16}; (*count)++;
			return true;
		case Basic_complex64:
			if (*count + 2 > max_leaves) return false;
			leaves[*count] = {base_off + 0, CL_F32, t_f32}; (*count)++;
			leaves[*count] = {base_off + 4, CL_F32, t_f32}; (*count)++;
			return true;
		case Basic_complex128:
			if (*count + 2 > max_leaves) return false;
			leaves[*count] = {base_off + 0, CL_F64, t_f64}; (*count)++;
			leaves[*count] = {base_off + 8, CL_F64, t_f64}; (*count)++;
			return true;
		case Basic_quaternion64:
			if (*count + 4 > max_leaves) return false;
			for (i64 i = 0; i < 4; i++) {
				leaves[*count] = {base_off + i * 2, CL_I16, t_f16}; (*count)++;
			}
			return true;
		case Basic_quaternion128:
			if (*count + 4 > max_leaves) return false;
			for (i64 i = 0; i < 4; i++) {
				leaves[*count] = {base_off + i * 4, CL_F32, t_f32}; (*count)++;
			}
			return true;
		case Basic_quaternion256:
			if (*count + 4 > max_leaves) return false;
			for (i64 i = 0; i < 4; i++) {
				leaves[*count] = {base_off + i * 8, CL_F64, t_f64}; (*count)++;
			}
			return true;
		default:
			return false;
		}
	case Type_SoaPointer:
		if (*count + 2 > max_leaves) return false;
		leaves[*count] = {base_off + 0, CL_I64, t_rawptr}; (*count)++;
		leaves[*count] = {base_off + 8, CL_I64, t_int}; (*count)++;
		return true;
	case Type_Proc:
		if (!t->Proc.is_closure) return false;
		if (*count + 2 > max_leaves) return false;
		leaves[*count] = {base_off + 0, CL_I64, t_rawptr}; (*count)++;
		leaves[*count] = {base_off + 8, CL_I64, t_rawptr}; (*count)++;
		return true;
	case Type_Slice:
		if (*count + 2 > max_leaves) return false;
		leaves[*count] = {base_off + 0, CL_I64, alloc_type_multi_pointer(t->Slice.elem)}; (*count)++;
		leaves[*count] = {base_off + 8, CL_I64, t_int}; (*count)++;
		return true;
	case Type_Array: {
		if (t->Array.count > 4) return false;
		i64 elem_sz = type_size_of(t->Array.elem);
		for (i64 i = 0; i < t->Array.count; i++) {
			if (!cb_try_flatten_type_rec(t->Array.elem, base_off + i * elem_sz, leaves, count, max_leaves)) {
				return false;
			}
		}
		return true;
	}
	case Type_EnumeratedArray: {
		if (t->EnumeratedArray.count > 4) return false;
		i64 elem_sz = type_size_of(t->EnumeratedArray.elem);
		for (i64 i = 0; i < t->EnumeratedArray.count; i++) {
			if (!cb_try_flatten_type_rec(t->EnumeratedArray.elem, base_off + i * elem_sz, leaves, count, max_leaves)) {
				return false;
			}
		}
		return true;
	}
	case Type_Struct: {
		if (t->Struct.is_raw_union || t->Struct.soa_kind != StructSoa_None) return false;
		for (isize i = 0; i < t->Struct.fields.count; i++) {
			Entity *f = t->Struct.fields[i];
			i64 off = type_offset_of(t, i);
			if (!cb_try_flatten_type_rec(f->type, base_off + off, leaves, count, max_leaves)) {
				return false;
			}
		}
		return true;
	}
	case Type_Tuple: {
		i64 off = 0;
		for (isize i = 0; i < t->Tuple.variables.count; i++) {
			Type *ft = t->Tuple.variables[i]->type;
			i64 al = gb_max(1, type_align_of(ft));
			off = align_formula_isize(off, al);
			if (!cb_try_flatten_type_rec(ft, base_off + off, leaves, count, max_leaves)) {
				return false;
			}
			off += type_size_of(ft);
		}
		return true;
	}
	default:
		return false;
	}
}

gb_internal bool cb_try_flatten_type(Type *t, cbFlatLeaf *leaves, isize *count) {
	*count = 0;
	if (!cb_try_flatten_type_rec(t, 0, leaves, count, CB_MAX_SROA_LEAVES)) {
		*count = 0;
		return false;
	}
	return true;
}

gb_internal cbFlatType cb_flatten_type(Type *t) {
	cbFlatType ft = {};
	ft.ok = cb_try_flatten_type(t, ft.leaves, &ft.count);
	return ft;
}

gb_internal bool cb_is_hfa(Type *t, u32 *out_elem_cl, isize *out_count) {
	cbFlatLeaf leaves[4];
	isize count = 0;
	if (!cb_try_flatten_type_rec(t, 0, leaves, &count, 4)) {
		return false;
	}
	if (count < 1 || count > 4) return false;
	u32 first = leaves[0].cl_type;
	if (first != CL_F32 && first != CL_F64) return false;
	for (isize i = 1; i < count; i++) {
		if (leaves[i].cl_type != first) return false;
	}
	if (type_size_of(t) != count * cb_cl_type_size(first)) {
		return false;
	}
	if (out_elem_cl) *out_elem_cl = first;
	if (out_count) *out_count = count;
	return true;
}

gb_internal bool cb_is_signed_type(Type *t) {
	if (t == nullptr) return false;
	t = base_type(cb_unwrap_single_tuple(t));
	if (t->kind == Type_Enum) return cb_is_signed_type(t->Enum.base_type);
	if (t->kind != Type_Basic) return false;
	return is_type_integer(t) && !is_type_unsigned(t);
}

gb_internal bool cb_is_float_type(Type *t) {
	if (t == nullptr) return false;
	t = base_type(cb_unwrap_single_tuple(t));
	if (t->kind != Type_Basic) return false;
	return is_type_float(t);
}

gb_internal bool cb_is_int_type(Type *t) {
	if (t == nullptr) return false;
	t = base_type(cb_unwrap_single_tuple(t));
	if (t->kind == Type_Enum) return true;
	if (t->kind == Type_BitSet) return !(t->BitSet.underlying != nullptr && base_type(t->BitSet.underlying)->kind == Type_Array);
	if (t->kind != Type_Basic) return false;
	return is_type_integer(t) || is_type_rune(t);
}

gb_internal bool cb_is_bool_type(Type *t) {
	if (t == nullptr) return false;
	t = base_type(cb_unwrap_single_tuple(t));
	if (t->kind != Type_Basic) return false;
	return is_type_boolean(t);
}

gb_internal bool cb_is_ptr_like_type(Type *t) {
	if (t == nullptr) return false;
	t = base_type(cb_unwrap_single_tuple(t));
	return t->kind == Type_Pointer ||
	       t->kind == Type_MultiPointer ||
	       (t->kind == Type_Proc && !t->Proc.is_closure) ||
	       (t->kind == Type_Basic && (t->Basic.kind == Basic_rawptr || t->Basic.kind == Basic_cstring || t->Basic.kind == Basic_cstring16 || t->Basic.kind == Basic_typeid));
}

gb_internal cbValue cb_empty_value(Type *t) {
	cbValue v = {};
	v.kind = cbVal_Empty;
	v.type = t;
	return v;
}

gb_internal cbValue cb_scalar_value(ClValue val, Type *t) {
	cbValue v = {};
	v.kind = cbVal_Scalar;
	v.type = t;
	v.scalar = val;
	return v;
}

gb_internal ClValue cb_zero_cl_value(cbProcedure *p, u32 cl_type) {
	switch (cl_type) {
	case CL_I8:
	case CL_I16:
	case CL_I32:
	case CL_I64:
		return cl_iconst(p->b, cl_type, 0);
	case CL_I128:
		return cl_iconst128(p->b, 0, 0);
	case CL_F32:
		return cl_f32const(p->b, 0.0f);
	case CL_F64:
		return cl_f64const(p->b, 0.0);
	case CL_I8X16:
	case CL_I16X8:
	case CL_I32X4:
	case CL_I64X2:
	case CL_F32X4:
	case CL_F64X2: {
		u8 z[16] = {};
		return cl_vconst(p->b, cl_type, z);
	}
	default:
		return cl_iconst(p->b, CL_I64, 0);
	}
}

gb_internal void cb_emit_memcpy(cbProcedure *p, ClValue dst, ClValue src, i64 size, i64 dst_align, i64 src_align) {
	if (size <= 0) return;
	i64 max_a = size & -size;
	i64 da_i = gb_min(gb_clamp(dst_align, 1, 16), max_a);
	i64 sa_i = gb_min(gb_clamp(src_align, 1, 16), max_a);
	u8 da = (da_i >= 1 && is_power_of_two(da_i)) ? cast(u8)da_i : 1;
	u8 sa = (sa_i >= 1 && is_power_of_two(sa_i)) ? cast(u8)sa_i : 1;
	if (size <= 64) {
		cl_emit_small_memcpy(p->b, dst, src, cast(u64)size, da, sa);
	} else {
		ClValue sz = cl_iconst(p->b, CL_I64, size);
		cl_call_memcpy(p->b, p->gen->mod, dst, src, sz, da, sa);
	}
}

gb_internal void cb_emit_memset_zero(cbProcedure *p, ClValue dst, i64 size, i64 align) {
	if (size <= 0) return;
	i64 max_a = size & -size;
	i64 a_i = gb_min(gb_clamp(align, 1, 16), max_a);
	u8 a = (a_i >= 1 && is_power_of_two(a_i)) ? cast(u8)a_i : 1;
	if (size <= 64) {
		cl_emit_small_memset(p->b, dst, 0, cast(u64)size, a);
	} else {
		ClValue z = cl_iconst(p->b, CL_I8, 0);
		ClValue sz = cl_iconst(p->b, CL_I64, size);
		cl_call_memset(p->b, p->gen->mod, dst, z, sz, a);
	}
}

gb_internal cbValue cb_zero_value(cbProcedure *p, Type *t) {
	if (t == nullptr || !is_type_typed(t) || cb_is_zero_sized(t)) {
		return cb_empty_value(t);
	}
	cbFlatType ft = cb_flatten_type(t);
	if (ft.ok) {
		if (ft.count == 1) {
			return cb_scalar_value(cb_zero_cl_value(p, ft.leaves[0].cl_type), t);
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = t;
		v.scalars.count = ft.count;
		for (isize i = 0; i < ft.count; i++) {
			v.scalars.vals[i] = cb_zero_cl_value(p, ft.leaves[i].cl_type);
		}
		return v;
	}
	i64 sz = type_size_of(t);
	i64 al = gb_max(1, type_align_of(t));
	ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
	if (!p->in_global_init) cb_emit_memset_zero(p, ptr, sz, al);
	cbValue v = {};
	v.kind = cbVal_Addr;
	v.type = t;
	v.addr = ptr;
	return v;
}

gb_internal ClValue cb_as_scalar(cbProcedure *p, cbValue v) {
	if (v.kind == cbVal_Scalar) return v.scalar;
	if (v.kind == cbVal_Scalars && v.scalars.count >= 1) return v.scalars.vals[0];
	if (v.kind == cbVal_Addr) {
		u32 cl_ty = cb_scalar_cl_type(v.type);
		if (cl_ty == CL_VOID) cl_ty = CL_I64;
		return cl_load(p->b, cl_ty, v.addr, 0, CL_MEM_NORMAL);
	}
	u32 fallback_ty = cb_scalar_cl_type(v.type);
	if (fallback_ty == CL_VOID) fallback_ty = CL_I64;
	return cb_zero_cl_value(p, fallback_ty);
}

gb_internal void cb_store_to_ptr(cbProcedure *p, ClValue ptr, cbValue v, Type *dst_type) {
	if (p->block_terminated) return;
	Type *t = dst_type != nullptr ? dst_type : v.type;
	if (t == nullptr || cb_is_zero_sized(t)) return;
	if (v.kind == cbVal_Empty) {
		cb_emit_memset_zero(p, ptr, type_size_of(t), type_align_of(t));
		return;
	}
	if (v.kind == cbVal_Scalar) {
		cl_store(p->b, v.scalar, ptr, 0, CL_MEM_NORMAL);
		return;
	}
	if (v.kind == cbVal_Scalars) {
		cbFlatType ft = cb_flatten_type(t);
		if (ft.ok && ft.count == v.scalars.count) {
			i64 leaf_bytes = 0;
			for (isize i = 0; i < ft.count; i++) leaf_bytes += cb_cl_type_size(ft.leaves[i].cl_type);
			i64 tsz = type_size_of(t);
			if (leaf_bytes < tsz) {
				cb_emit_memset_zero(p, ptr, tsz, type_align_of(t));
			}
			for (isize i = 0; i < ft.count; i++) {
				cl_store(p->b, v.scalars.vals[i], ptr, cast(i32)ft.leaves[i].byte_offset, CL_MEM_NORMAL);
			}
			return;
		}
	}
	if (v.kind == cbVal_Addr) {
		if (v.addr == ptr) return;
		i64 sz = type_size_of(t);
		i64 al = gb_max(1, type_align_of(t));
		cb_emit_memcpy(p, ptr, v.addr, sz, al, al);
		return;
	}
	gbString ts1 = v.type ? type_to_string(v.type) : gb_string_make(temporary_allocator(), "<null>");
	gbString ts2 = t ? type_to_string(t) : gb_string_make(temporary_allocator(), "<null>");
	cb_errorf(p->gen, "cranelift: cannot store value kind %d in %.*s (val_count=%td, src=%s, dst=%s)", cast(int)v.kind, LIT(p->name), v.kind == cbVal_Scalars ? v.scalars.count : -1, ts1, ts2);
	gb_string_free(ts1);
	gb_string_free(ts2);
}

gb_internal ClValue cb_alloc_temp_ptr(cbProcedure *p, i64 sz, i64 al) {
	if (sz <= 0) sz = 1;
	if (al <= 0) al = 1;
	if (p->in_global_init) {
		gbString name_buf = gb_string_make(temporary_allocator(), ".ginit.");
		name_buf = gb_string_append_fmt(name_buf, "%llu", cast(unsigned long long)(++p->gen->rodata_counter));
		char *err = nullptr;
		ClDataId did = cl_declare_data(p->gen->mod, name_buf, CL_LINKAGE_LOCAL, true, false, &err);
		if (did == CL_INVALID_ID) {
			cb_report_error("cl_declare_data(ginit) failed", err);
			p->gen->had_error = true;
			return cl_iconst(p->b, CL_I64, 0);
		}
		if (!cl_define_data(p->gen->mod, did, nullptr, cast(size_t)sz, true, cast(u64)al, nullptr, nullptr, 0, &err)) {
			cb_report_error("cl_define_data(ginit) failed", err);
			p->gen->had_error = true;
		}
		ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
		return cl_symbol_value(p->b, CL_I64, gv);
	}
	if (al > 16) {
		// Over-aligned stack allocation: pad to align and mask pointer down.
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)(sz + al - 1), 4);
		ClValue raw = cl_stack_addr(p->b, CL_I64, slot, 0);
		ClValue bumped = cl_iadd(p->b, raw, cl_iconst(p->b, CL_I64, al - 1));
		return cl_band(p->b, bumped, cl_iconst(p->b, CL_I64, ~(al - 1)));
	}
	ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
	return cl_stack_addr(p->b, CL_I64, slot, 0);
}

gb_internal ClValue cb_value_to_ptr(cbProcedure *p, cbValue v) {
	if (v.kind == cbVal_Addr) return v.addr;
	i64 sz = v.type != nullptr ? type_size_of(v.type) : 8;
	i64 al = v.type != nullptr ? gb_max(1, type_align_of(v.type)) : 8;
	if (sz <= 0) sz = 1;
	ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
	cb_store_to_ptr(p, ptr, v, v.type);
	return ptr;
}

gb_internal cbValue cb_load_from_ptr(cbProcedure *p, ClValue ptr, Type *t) {
	if (t == nullptr || cb_is_zero_sized(t)) {
		return cb_empty_value(t);
	}
	cbFlatType ft = cb_flatten_type(t);
	if (ft.ok) {
		if (ft.count == 1) {
			return cb_scalar_value(cl_load(p->b, ft.leaves[0].cl_type, ptr, cast(i32)ft.leaves[0].byte_offset, CL_MEM_NORMAL), t);
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = t;
		v.scalars.count = ft.count;
		for (isize i = 0; i < ft.count; i++) {
			v.scalars.vals[i] = cl_load(p->b, ft.leaves[i].cl_type, ptr, cast(i32)ft.leaves[i].byte_offset, CL_MEM_NORMAL);
		}
		return v;
	}
	cbValue v = {};
	v.kind = cbVal_Addr;
	v.type = t;
	v.addr = ptr;
	return v;
}

gb_internal cbValue cb_load_lvalue_from_ptr(cbProcedure *p, ClValue ptr, Type *t, bool unaligned, bool is_temp) {
	cbValue v = cb_load_from_ptr(p, ptr, t);
	if (unaligned) {
		v.is_unaligned = true;
	} else if (!is_temp) {
		v.has_src_ptr = true;
		v.src_ptr = ptr;
	}
	return v;
}

gb_internal ClValue cb_soa_col_elem_ptr(cbProcedure *p, Type *soa_t, ClValue soa_ptr, i32 col, ClValue soa_idx, Type *col_elem_t) {
	i64 soff = type_offset_of(soa_t, col);
	ClValue fbase = cb_soa_has_inline_columns(soa_t)
		? (soff == 0 ? soa_ptr : cl_iadd(p->b, soa_ptr, cl_iconst(p->b, CL_I64, soff)))
		: cl_load(p->b, CL_I64, soff == 0 ? soa_ptr : cl_iadd(p->b, soa_ptr, cl_iconst(p->b, CL_I64, soff)), 0, CL_MEM_NORMAL);
	return cl_iadd(p->b, fbase, cl_imul(p->b, soa_idx, cl_iconst(p->b, CL_I64, type_size_of(col_elem_t))));
}

gb_internal void cb_soa_load_elem_rec(cbProcedure *p, Type *soa_t, ClValue soa_ptr, ClValue soa_idx, i32 *col, ClValue dst_ptr, Type *elem_t) {
	elem_t = base_type(elem_t);
	if (elem_t->kind == Type_Struct) {
		for (isize k = 0; k < elem_t->Struct.fields.count; k++) {
			Entity *f = elem_t->Struct.fields[k];
			i64 eoff = type_offset_of(elem_t, k);
			ClValue dptr = eoff == 0 ? dst_ptr : cl_iadd(p->b, dst_ptr, cl_iconst(p->b, CL_I64, eoff));
			if (is_soa_split_field(f)) {
				cb_soa_load_elem_rec(p, soa_t, soa_ptr, soa_idx, col, dptr, f->type);
			} else {
				ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, soa_ptr, (*col)++, soa_idx, f->type);
				cb_store_to_ptr(p, dptr, cb_load_from_ptr(p, fptr, f->type), f->type);
			}
		}
	} else if (elem_t->kind == Type_Array) {
		Type *ft = elem_t->Array.elem;
		i64 fsz = type_size_of(ft);
		for (i64 k = 0; k < elem_t->Array.count; k++) {
			i64 eoff = k * fsz;
			ClValue dptr = eoff == 0 ? dst_ptr : cl_iadd(p->b, dst_ptr, cl_iconst(p->b, CL_I64, eoff));
			ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, soa_ptr, (*col)++, soa_idx, ft);
			cb_store_to_ptr(p, dptr, cb_load_from_ptr(p, fptr, ft), ft);
		}
	}
}

gb_internal void cb_soa_store_elem_rec(cbProcedure *p, Type *soa_t, ClValue soa_ptr, ClValue soa_idx, i32 *col, ClValue src_ptr, Type *elem_t) {
	elem_t = base_type(elem_t);
	if (elem_t->kind == Type_Struct) {
		for (isize k = 0; k < elem_t->Struct.fields.count; k++) {
			Entity *f = elem_t->Struct.fields[k];
			i64 eoff = type_offset_of(elem_t, k);
			ClValue sptr = eoff == 0 ? src_ptr : cl_iadd(p->b, src_ptr, cl_iconst(p->b, CL_I64, eoff));
			if (is_soa_split_field(f)) {
				cb_soa_store_elem_rec(p, soa_t, soa_ptr, soa_idx, col, sptr, f->type);
			} else {
				ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, soa_ptr, (*col)++, soa_idx, f->type);
				cb_store_to_ptr(p, fptr, cb_load_from_ptr(p, sptr, f->type), f->type);
			}
		}
	} else if (elem_t->kind == Type_Array) {
		Type *ft = elem_t->Array.elem;
		i64 fsz = type_size_of(ft);
		for (i64 k = 0; k < elem_t->Array.count; k++) {
			i64 eoff = k * fsz;
			ClValue sptr = eoff == 0 ? src_ptr : cl_iadd(p->b, src_ptr, cl_iconst(p->b, CL_I64, eoff));
			ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, soa_ptr, (*col)++, soa_idx, ft);
			cb_store_to_ptr(p, fptr, cb_load_from_ptr(p, sptr, ft), ft);
		}
	}
}

gb_internal cbValue cb_load_addr(cbProcedure *p, cbAddr addr) {
	switch (addr.kind) {
	case cbAddr_Empty:
		return cb_empty_value(addr.type);
	case cbAddr_LocalVars: {
		if (addr.leaf_count == 0) return cb_empty_value(addr.type);
		if (addr.leaf_count == 1) {
			return cb_scalar_value(cl_use_var(p->b, addr.local->vars[addr.leaf_start]), addr.type);
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = addr.type;
		v.scalars.count = addr.leaf_count;
		for (isize i = 0; i < addr.leaf_count; i++) {
			v.scalars.vals[i] = cl_use_var(p->b, addr.local->vars[addr.leaf_start + i]);
		}
		return v;
	}
	case cbAddr_Mem:
		return cb_load_lvalue_from_ptr(p, addr.ptr, addr.type, addr.unaligned, addr.is_temp);
	case cbAddr_SoaElem: {
		Type *soa_t = base_type(addr.soa_struct_type);
		Type *elem_t = base_type(addr.type);
		i64 sz = gb_max(1, type_size_of(elem_t)), al = gb_max(1, type_align_of(elem_t));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		ClValue tmp_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
		cb_emit_memset_zero(p, tmp_ptr, sz, al);
		i32 col = addr.soa_col_offset;
		cb_soa_load_elem_rec(p, soa_t, addr.ptr, addr.soa_idx, &col, tmp_ptr, elem_t);
		return cb_load_from_ptr(p, tmp_ptr, addr.type);
	}
	case cbAddr_BitField: {
		u32 back_cl = cb_scalar_cl_type(addr.bf_backing_type);
		ClValue raw = 0;
		i64 bit_off = addr.bf_bit_offset;
		if (back_cl == CL_VOID) {
			ClValue base_ptr = cb_addr_to_ptr(p, *addr.base);
			i64 byte_off = bit_off / 8;
			bit_off = bit_off % 8;
			i64 span = (bit_off + addr.bf_bit_size + 7) / 8;
			back_cl = (span <= 1) ? CL_I8 : (span <= 2) ? CL_I16 : (span <= 4) ? CL_I32 : (span <= 8) ? CL_I64 : CL_I128;
			raw = cl_load(p->b, back_cl, base_ptr, cast(i32)byte_off, CL_MEM_NORMAL);
		} else {
			cbValue bv = cb_load_addr(p, *addr.base);
			raw = cb_as_scalar(p, bv);
		}
		if (bit_off > 0) raw = cl_ushr(p->b, raw, cl_iconst(p->b, back_cl, bit_off));
		u64 mask = (addr.bf_bit_size >= 64) ? ~0ull : ((1ull << addr.bf_bit_size) - 1ull);
		if (addr.bf_bit_size < 64) raw = cl_band(p->b, raw, cl_iconst(p->b, back_cl, cast(i64)mask));
		if (cb_is_signed_type(addr.type) && addr.bf_bit_size > 0 && addr.bf_bit_size < 64) {
			i64 sh = cb_cl_type_size(back_cl) * 8 - addr.bf_bit_size;
			if (sh > 0) raw = cl_sshr(p->b, cl_ishl(p->b, raw, cl_iconst(p->b, back_cl, sh)), cl_iconst(p->b, back_cl, sh));
		}
		u32 fcl = cb_scalar_cl_type(addr.type);
		if (fcl != CL_VOID) raw = cb_coerce_int(p, raw, back_cl, fcl, cb_is_signed_type(addr.type));
		return cb_scalar_value(raw, addr.type);
	}
	case cbAddr_Swizzle: {
		cbValue base = cb_load_addr(p, *addr.base);
		Type *rbt = addr.type != nullptr ? base_type(addr.type) : nullptr;
		Type *et = (rbt != nullptr && rbt->kind == Type_Array) ? rbt->Array.elem : addr.type;
		i64 esz = type_size_of(et);
		u32 ecl = cb_scalar_cl_type(et);
		cbFlatType rft = cb_flatten_type(addr.type);
		if (!rft.ok || addr.swizzle_count > CB_MAX_SROA_LEAVES) {
			i64 sz = gb_max(1, type_size_of(addr.type)), al = gb_max(1, type_align_of(addr.type));
			ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
			ClValue sptr = (base.kind == cbVal_Addr) ? base.addr : 0;
			for (isize i = 0; i < addr.swizzle_count; i++) {
				u8 idx = addr.swizzle_indices[i];
				ClValue lv = (base.kind == cbVal_Scalars)
					? base.scalars.vals[idx]
					: cl_load(p->b, ecl, sptr, cast(i32)(idx * esz), CL_MEM_NORMAL);
				cl_store(p->b, lv, out_ptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cbValue{cbVal_Addr, addr.type, {out_ptr}};
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = addr.type;
		v.scalars.count = addr.swizzle_count;
		for (isize i = 0; i < addr.swizzle_count; i++) {
			u8 idx = addr.swizzle_indices[i];
			if (base.kind == cbVal_Scalars) {
				v.scalars.vals[i] = base.scalars.vals[idx];
			} else if (base.kind == cbVal_Addr) {
				Type *bt = base_type(addr.base->type);
				Type *bet = bt->Array.elem;
				i64 besz = type_size_of(bet);
				u32 becl = cb_scalar_cl_type(bet);
				v.scalars.vals[i] = cl_load(p->b, becl, base.addr, cast(i32)(idx * besz), CL_MEM_NORMAL);
			}
		}
		return v;
	}
	default:
		return cb_empty_value(addr.type);
	}
}

gb_internal void cb_store_addr(cbProcedure *p, cbAddr addr, cbValue v) {
	if (p->block_terminated) return;
	switch (addr.kind) {
	case cbAddr_Empty:
		return;
	case cbAddr_LocalVars: {
		if (addr.leaf_count == 0) return;
		if (addr.leaf_count == 1) {
			u32 dst_cl = addr.local->flat.leaves[addr.leaf_start].cl_type;
			if (v.kind == cbVal_Empty) {
				cl_def_var(p->b, addr.local->vars[addr.leaf_start], cb_zero_cl_value(p, dst_cl));
				return;
			}
			u32 src_cl = cb_scalar_cl_type(v.type);
			ClValue sv = cb_as_scalar(p, v);
			if (v.kind == cbVal_Addr && src_cl == CL_VOID) {
				sv = cl_load(p->b, dst_cl, v.addr, 0, CL_MEM_NORMAL);
			} else {
				u32 actual_cl = cl_value_type(p->b, sv);
				if (actual_cl != CL_VOID && actual_cl != dst_cl) {
					bool s_int = (actual_cl >= CL_I8 && actual_cl <= CL_I128);
					bool d_int = (dst_cl >= CL_I8 && dst_cl <= CL_I128);
					if (s_int && d_int) {
						sv = cb_coerce_int(p, sv, actual_cl, dst_cl, cb_is_signed_type(v.type));
					} else if (cb_cl_type_size(actual_cl) == cb_cl_type_size(dst_cl)) {
						sv = cl_raw_bitcast(p->b, dst_cl, sv);
					} else {
						gbString ts1 = v.type ? type_to_string(v.type) : gb_string_make(temporary_allocator(), "<null>");
						gbString ts2 = addr.type ? type_to_string(addr.type) : gb_string_make(temporary_allocator(), "<null>");
						cb_errorf(p->gen, "cranelift: SROA store type mismatch in %.*s: src=%s(cl=%u) dst=%s(cl=%u)", LIT(p->name), ts1, actual_cl, ts2, dst_cl);
						gb_string_free(ts1);
						gb_string_free(ts2);
						return;
					}
				}
			}
			cl_def_var(p->b, addr.local->vars[addr.leaf_start], sv);
			return;
		}
		if (v.kind == cbVal_Scalars && v.scalars.count == addr.leaf_count) {
			for (isize i = 0; i < addr.leaf_count; i++) {
				u32 dst_cl = addr.local->flat.leaves[addr.leaf_start + i].cl_type;
				ClValue sv = v.scalars.vals[i];
				u32 actual_cl = cl_value_type(p->b, sv);
				if (actual_cl != CL_VOID && actual_cl != dst_cl) {
					bool s_int = (actual_cl >= CL_I8 && actual_cl <= CL_I128);
					bool d_int = (dst_cl >= CL_I8 && dst_cl <= CL_I128);
					if (s_int && d_int) {
						sv = cb_coerce_int(p, sv, actual_cl, dst_cl, false);
					} else if (cb_cl_type_size(actual_cl) == cb_cl_type_size(dst_cl)) {
						sv = cl_raw_bitcast(p->b, dst_cl, sv);
					} else {
						gbString ts1 = v.type ? type_to_string(v.type) : gb_string_make(temporary_allocator(), "<null>");
						gbString ts2 = addr.type ? type_to_string(addr.type) : gb_string_make(temporary_allocator(), "<null>");
						cb_errorf(p->gen, "cranelift: SROA leaf type mismatch in %.*s leaf[%td]: actual_cl=%u dst_cl=%u src=%s dst=%s", LIT(p->name), i, actual_cl, dst_cl, ts1, ts2);
						gb_string_free(ts1);
						gb_string_free(ts2);
						continue;
					}
				}
				cl_def_var(p->b, addr.local->vars[addr.leaf_start + i], sv);
			}
			return;
		}
		if (v.kind == cbVal_Addr) {
			cbFlatType ft = cb_flatten_type(addr.type);
			if (ft.ok && ft.count == addr.leaf_count) {
				for (isize i = 0; i < ft.count; i++) {
					ClValue lv = cl_load(p->b, ft.leaves[i].cl_type, v.addr, cast(i32)ft.leaves[i].byte_offset, CL_MEM_NORMAL);
					cl_def_var(p->b, addr.local->vars[addr.leaf_start + i], lv);
				}
				return;
			}
		}
		if (v.kind == cbVal_Scalar && addr.leaf_count > 1) {
			u32 actual_cl = cl_value_type(p->b, v.scalar);
			bool all_match = true;
			for (isize i = 0; i < addr.leaf_count; i++) {
				u32 dst_cl = addr.local->flat.leaves[addr.leaf_start + i].cl_type;
				if (actual_cl != dst_cl) {
					bool s_int = (actual_cl >= CL_I8 && actual_cl <= CL_I128);
					bool d_int = (dst_cl >= CL_I8 && dst_cl <= CL_I128);
					if (!(s_int && d_int) && cb_cl_type_size(actual_cl) != cb_cl_type_size(dst_cl)) {
						all_match = false;
						break;
					}
				}
			}
			if (all_match) {
				for (isize i = 0; i < addr.leaf_count; i++) {
					u32 dst_cl = addr.local->flat.leaves[addr.leaf_start + i].cl_type;
					ClValue sv = v.scalar;
					if (actual_cl != dst_cl) {
						bool s_int = (actual_cl >= CL_I8 && actual_cl <= CL_I128);
						bool d_int = (dst_cl >= CL_I8 && dst_cl <= CL_I128);
						sv = (s_int && d_int) ? cb_coerce_int(p, sv, actual_cl, dst_cl, cb_is_signed_type(v.type)) : cl_raw_bitcast(p->b, dst_cl, sv);
					}
					cl_def_var(p->b, addr.local->vars[addr.leaf_start + i], sv);
				}
				return;
			}
		}
		if (v.kind == cbVal_Empty) {
			for (isize i = 0; i < addr.leaf_count; i++) {
				cl_def_var(p->b, addr.local->vars[addr.leaf_start + i], cb_zero_cl_value(p, addr.local->flat.leaves[addr.leaf_start + i].cl_type));
			}
			return;
		}
		gbString ts1 = v.type ? type_to_string(v.type) : gb_string_make(temporary_allocator(), "<null>");
		gbString ts2 = addr.type ? type_to_string(addr.type) : gb_string_make(temporary_allocator(), "<null>");
		String inl_name = p->inline_frames.count > 0 && p->inline_frames[p->inline_frames.count - 1].callee ? p->inline_frames[p->inline_frames.count - 1].callee->token.string : str_lit("");
		cb_errorf(p->gen, "cranelift: mismatched store into SROA local in %.*s [inl=%.*s] (leaf_count=%td, val_kind=%d, val_count=%td, src=%s, dst=%s)", LIT(p->name), LIT(inl_name), addr.leaf_count, cast(int)v.kind, v.kind == cbVal_Scalars ? v.scalars.count : -1, ts1, ts2);
		gb_string_free(ts1);
		gb_string_free(ts2);
		return;
	}
	case cbAddr_Mem:
		cb_store_to_ptr(p, addr.ptr, v, addr.type);
		return;
	case cbAddr_SoaElem: {
		Type *soa_t = base_type(addr.soa_struct_type);
		Type *elem_t = base_type(addr.type);
		ClValue src_ptr = cb_value_to_ptr(p, v);
		i32 col = addr.soa_col_offset;
		cb_soa_store_elem_rec(p, soa_t, addr.ptr, addr.soa_idx, &col, src_ptr, elem_t);
		return;
	}
	case cbAddr_BitField: {
		u32 back_cl = cb_scalar_cl_type(addr.bf_backing_type);
		if (back_cl == CL_VOID) {
			ClValue base_ptr = cb_addr_to_ptr(p, *addr.base);
			i64 byte_off = addr.bf_bit_offset / 8;
			i64 bit_off = addr.bf_bit_offset % 8;
			i64 span = (bit_off + addr.bf_bit_size + 7) / 8;
			u32 wcl = (span <= 1) ? CL_I8 : (span <= 2) ? CL_I16 : (span <= 4) ? CL_I32 : (span <= 8) ? CL_I64 : CL_I128;
			ClValue old_raw = cl_load(p->b, wcl, base_ptr, cast(i32)byte_off, CL_MEM_NORMAL);
			ClValue new_val = cb_as_scalar(p, v);
			u32 fcl = cl_value_type(p->b, new_val);
			if (fcl != CL_VOID && fcl != wcl) {
				new_val = cb_coerce_int(p, new_val, fcl, wcl, false);
			}
			u64 mask = (addr.bf_bit_size >= 64) ? ~0ull : ((1ull << addr.bf_bit_size) - 1ull);
			u64 shifted_mask = mask << bit_off;
			ClValue cleared = cl_band(p->b, old_raw, cl_iconst(p->b, wcl, cast(i64)(~shifted_mask)));
			ClValue masked = (addr.bf_bit_size < 64) ? cl_band(p->b, new_val, cl_iconst(p->b, wcl, cast(i64)mask)) : new_val;
			ClValue placed = bit_off > 0 ? cl_ishl(p->b, masked, cl_iconst(p->b, wcl, bit_off)) : masked;
			cl_store(p->b, cl_bor(p->b, cleared, placed), base_ptr, cast(i32)byte_off, CL_MEM_NORMAL);
			return;
		}
		cbValue bv = cb_load_addr(p, *addr.base);
		ClValue old_raw = cb_as_scalar(p, bv);
		ClValue new_val = cb_as_scalar(p, v);
		u32 fcl = cl_value_type(p->b, new_val);
		if (fcl != CL_VOID && fcl != back_cl) {
			new_val = cb_coerce_int(p, new_val, fcl, back_cl, false);
		}
		u64 mask = (addr.bf_bit_size >= 64) ? ~0ull : ((1ull << addr.bf_bit_size) - 1ull);
		u64 shifted_mask = mask << addr.bf_bit_offset;
		ClValue cleared = cl_band(p->b, old_raw, cl_iconst(p->b, back_cl, cast(i64)(~shifted_mask)));
		ClValue masked = (addr.bf_bit_size < 64) ? cl_band(p->b, new_val, cl_iconst(p->b, back_cl, cast(i64)mask)) : new_val;
		ClValue placed = addr.bf_bit_offset > 0 ? cl_ishl(p->b, masked, cl_iconst(p->b, back_cl, addr.bf_bit_offset)) : masked;
		ClValue updated = cl_bor(p->b, cleared, placed);
		cb_store_addr(p, *addr.base, cb_scalar_value(updated, addr.bf_backing_type));
		return;
	}
	case cbAddr_Swizzle: {
		Type *bt = base_type(addr.base->type);
		Type *et = bt->kind == Type_Array ? bt->Array.elem : bt;
		i64 esz = type_size_of(et);
		u32 ecl = cb_scalar_cl_type(et);
		if (v.kind == cbVal_Addr && v.type != nullptr) {
			// Snapshot source so self-swizzle (e.g. swizzle(a, 7..0) = a) cannot clobber unread lanes.
			i64 sz = gb_max(1, type_size_of(v.type)), al = gb_max(1, type_align_of(v.type));
			ClValue tmp = cb_alloc_temp_ptr(p, sz, al);
			cb_emit_memcpy(p, tmp, v.addr, sz, al, al);
			if (addr.base->kind == cbAddr_LocalVars) {
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					ClValue lv = cl_load(p->b, ecl, tmp, cast(i32)(i * esz), CL_MEM_NORMAL);
					cl_def_var(p->b, addr.base->local->vars[addr.base->leaf_start + idx], lv);
				}
				return;
			} else if (addr.base->kind == cbAddr_Mem) {
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					ClValue lv = cl_load(p->b, ecl, tmp, cast(i32)(i * esz), CL_MEM_NORMAL);
					cl_store(p->b, lv, addr.base->ptr, cast(i32)(idx * esz), CL_MEM_NORMAL);
				}
				return;
			} else if (addr.base->kind == cbAddr_SoaElem) {
				Type *soa_t = base_type(addr.base->soa_struct_type);
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					ClValue lv = cl_load(p->b, ecl, tmp, cast(i32)(i * esz), CL_MEM_NORMAL);
					ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, addr.base->ptr, addr.base->soa_col_offset + idx, addr.base->soa_idx, et);
					cl_store(p->b, lv, fptr, 0, CL_MEM_NORMAL);
				}
				return;
			}
		}
		if (v.kind == cbVal_Scalars && v.scalars.count == addr.swizzle_count) {
			if (addr.base->kind == cbAddr_LocalVars) {
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					cl_def_var(p->b, addr.base->local->vars[addr.base->leaf_start + idx], v.scalars.vals[i]);
				}
				return;
			} else if (addr.base->kind == cbAddr_Mem) {
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					cl_store(p->b, v.scalars.vals[i], addr.base->ptr, cast(i32)(idx * esz), CL_MEM_NORMAL);
				}
				return;
			} else if (addr.base->kind == cbAddr_SoaElem) {
				Type *soa_t = base_type(addr.base->soa_struct_type);
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, addr.base->ptr, addr.base->soa_col_offset + idx, addr.base->soa_idx, et);
					cl_store(p->b, v.scalars.vals[i], fptr, 0, CL_MEM_NORMAL);
				}
				return;
			}
		}
		// Fallback for scalar-broadcast swizzle (e.g. v.xy = 0)
		if (v.kind == cbVal_Scalar) {
			if (addr.base->kind == cbAddr_LocalVars) {
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					cl_def_var(p->b, addr.base->local->vars[addr.base->leaf_start + idx], v.scalar);
				}
				return;
			} else if (addr.base->kind == cbAddr_Mem) {
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					cl_store(p->b, v.scalar, addr.base->ptr, cast(i32)(idx * esz), CL_MEM_NORMAL);
				}
				return;
			} else if (addr.base->kind == cbAddr_SoaElem) {
				Type *soa_t = base_type(addr.base->soa_struct_type);
				for (isize i = 0; i < addr.swizzle_count; i++) {
					u8 idx = addr.swizzle_indices[i];
					ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, addr.base->ptr, addr.base->soa_col_offset + idx, addr.base->soa_idx, et);
					cl_store(p->b, v.scalar, fptr, 0, CL_MEM_NORMAL);
				}
				return;
			}
		}
		cb_errorf(p->gen, "cranelift: unsupported swizzle store (base_kind=%d val_kind=%d)", cast(int)addr.base->kind, cast(int)v.kind);
		return;
	}
	default:
		cb_errorf(p->gen, "cranelift: invalid store destination");
		return;
	}
}

gb_internal void cb_zero_addr(cbProcedure *p, cbAddr addr) {
	if (p->block_terminated) return;
	switch (addr.kind) {
	case cbAddr_Invalid:
	case cbAddr_Empty:
		return;
	case cbAddr_LocalVars:
		for (isize i = 0; i < addr.leaf_count; i++) {
			cl_def_var(p->b, addr.local->vars[addr.leaf_start + i], cb_zero_cl_value(p, addr.local->flat.leaves[addr.leaf_start + i].cl_type));
		}
		return;
	case cbAddr_Mem:
		if (addr.type != nullptr && !cb_is_zero_sized(addr.type)) {
			cb_emit_memset_zero(p, addr.ptr, type_size_of(addr.type), gb_max(1, type_align_of(addr.type)));
		}
		return;
	default:
		cb_store_addr(p, addr, cb_zero_value(p, addr.type));
		return;
	}
}

gb_internal ClValue cb_addr_to_ptr(cbProcedure *p, cbAddr addr) {
	if (addr.kind == cbAddr_Mem) return addr.ptr;
	if (addr.kind == cbAddr_LocalVars) {
		gbString ts = addr.type ? type_to_string(addr.type) : gb_string_make(temporary_allocator(), "<null>");
		String inl_name = p->inline_frames.count > 0 && p->inline_frames[p->inline_frames.count - 1].callee ? p->inline_frames[p->inline_frames.count - 1].callee->token.string : str_lit("");
		cb_errorf(p->gen, "cranelift: internal error: took address of non-address-taken SROA local in %.*s [inl=%.*s] type=%s", LIT(p->name), LIT(inl_name), ts);
		gb_string_free(ts);
		return cl_iconst(p->b, CL_I64, 0);
	}
	return cb_value_to_ptr(p, cb_load_addr(p, addr));
}

gb_internal ClValue cb_coerce_int(cbProcedure *p, ClValue v, u32 src_cl, u32 dst_cl, bool is_signed) {
	if (src_cl == dst_cl) return v;
	bool s_int = (src_cl >= CL_I8 && src_cl <= CL_I128);
	bool d_int = (dst_cl >= CL_I8 && dst_cl <= CL_I128);
	if (!s_int || !d_int) {
		if (cb_cl_type_size(src_cl) == cb_cl_type_size(dst_cl)) {
			return cl_raw_bitcast(p->b, dst_cl, v);
		}
		cb_errorf(p->gen, "cranelift: invalid int coerce src_cl=%u dst_cl=%u in %.*s", src_cl, dst_cl, LIT(p->name));
		return v;
	}
	i64 ssz = cb_cl_type_size(src_cl);
	i64 dsz = cb_cl_type_size(dst_cl);
	if (dsz > ssz) {
		return is_signed ? cl_sextend(p->b, dst_cl, v) : cl_uextend(p->b, dst_cl, v);
	}
	return cl_ireduce(p->b, dst_cl, v);
}

gb_internal ClValue cb_value_to_i64(cbProcedure *p, cbValue v) {
	ClValue sv = cb_as_scalar(p, v);
	u32 scl = cl_value_type(p->b, sv);
	if (scl == CL_VOID) scl = cb_scalar_cl_type(v.type);
	if (scl == CL_VOID) return cl_iconst(p->b, CL_I64, 0);
	if (v.type != nullptr && is_type_different_to_arch_endianness(core_type(v.type)) && cb_cl_type_size(scl) >= 2) {
		sv = cl_bswap(p->b, sv);
	}
	return cb_coerce_int(p, sv, scl, CL_I64, cb_is_signed_type(v.type));
}

gb_internal ClValue cb_ensure_i1_bool(cbProcedure *p, ClValue v, Type *t) {
	u32 cl = cl_value_type(p->b, v);
	if (cl == CL_VOID) cl = cb_scalar_cl_type(t);
	if (cl == CL_VOID) cl = CL_I8;
	ClValue z = (cl == CL_I128) ? cl_iconst128(p->b, 0, 0) : cl_iconst(p->b, cl, 0);
	return cl_icmp(p->b, CL_ICC_NE, v, z);
}

gb_internal ClValue cb_bool_to_type(cbProcedure *p, ClValue bval, Type *dst_type) {
	u32 dst_cl = (cb_is_int_type(dst_type) || cb_is_bool_type(dst_type)) ? cb_scalar_cl_type(dst_type) : CL_I8;
	if (dst_cl == CL_VOID) dst_cl = CL_I8;
	if (dst_cl == CL_I8) return bval;
	return cl_uextend(p->b, dst_cl, bval);
}
