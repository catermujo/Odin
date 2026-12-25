gb_internal LLVMValueRef llvm_const_cast_expr(lbModule *m, LLVMOpcode opcode, LLVMValueRef value, LLVMTypeRef type) {
	if (LLVMTypeOf(value) == type) {
		return value;
	}

	LLVMValueRef res = nullptr;
	switch (opcode) {
	case LLVMTrunc:
		res = LLVMConstTrunc(value, type);
		break;
	case LLVMZExt:
		res = LLVMBuildZExt(m->const_dummy_builder, value, type, "");
		break;
	default:
		GB_PANIC("unsupported const cast opcode: %d", cast(int)opcode);
	}

	GB_ASSERT(LLVMIsConstant(res));
	return res;
}

gb_internal LLVMValueRef llvm_const_bin_expr(lbModule *m, LLVMOpcode opcode, LLVMValueRef lhs, LLVMValueRef rhs) {
	LLVMValueRef res = nullptr;
	switch (opcode) {
	case LLVMAnd:
		res = LLVMBuildAnd(m->const_dummy_builder, lhs, rhs, "");
		break;
	case LLVMOr:
		res = LLVMBuildOr(m->const_dummy_builder, lhs, rhs, "");
		break;
	case LLVMShl:
		res = LLVMBuildShl(m->const_dummy_builder, lhs, rhs, "");
		break;
	case LLVMLShr:
		res = LLVMBuildLShr(m->const_dummy_builder, lhs, rhs, "");
		break;
	default:
		GB_PANIC("unsupported const binary opcode: %d", cast(int)opcode);
	}

	GB_ASSERT(LLVMIsConstant(res));
	return res;
}

LLVMValueRef llvm_const_pad_to_size(lbModule *m, LLVMValueRef val, LLVMTypeRef dst_ty);

gb_internal bool llvm_const_try_pack_to_integer_array_chunks(lbModule *m, LLVMValueRef val, LLVMTypeRef elem_ty, unsigned elem_bits, LLVMValueRef *elems, unsigned elem_count, uint64_t bit_offset) {
	LLVMTargetDataRef td = LLVMGetModuleDataLayout(m->mod);
	LLVMTypeRef src_ty = LLVMTypeOf(val);
	unsigned src_bits = cast(unsigned)LLVMSizeOfTypeInBits(td, src_ty);
	if (src_bits == 0) {
		return true;
	}

	switch (LLVMGetTypeKind(src_ty)) {
	case LLVMStructTypeKind: {
		unsigned field_count = LLVMCountStructElementTypes(src_ty);
		for (unsigned i = 0; i < field_count; i++) {
			LLVMTypeRef field_ty = LLVMStructGetTypeAtIndex(src_ty, i);
			unsigned field_bits = cast(unsigned)LLVMSizeOfTypeInBits(td, field_ty);
			if (field_bits == 0) {
				continue;
			}

			uint64_t field_offset_bits = 8*LLVMOffsetOfElement(td, src_ty, i);
			LLVMValueRef field = llvm_const_extract_value(m, val, i);
			if (!llvm_const_try_pack_to_integer_array_chunks(m, field, elem_ty, elem_bits, elems, elem_count, bit_offset + field_offset_bits)) {
				return false;
			}
		}
		return true;
	}
	case LLVMArrayTypeKind: {
		LLVMTypeRef src_elem_ty = LLVMGetElementType(src_ty);
		unsigned src_elem_bits = cast(unsigned)LLVMSizeOfTypeInBits(td, src_elem_ty);
		unsigned src_elem_count = LLVMGetArrayLength(src_ty);
		for (unsigned i = 0; i < src_elem_count; i++) {
			LLVMValueRef elem = llvm_const_extract_value(m, val, i);
			if (!llvm_const_try_pack_to_integer_array_chunks(m, elem, elem_ty, elem_bits, elems, elem_count, bit_offset + src_elem_bits*i)) {
				return false;
			}
		}
		return true;
	}
	default:
		break;
	}

	uint64_t start_idx = bit_offset/elem_bits;
	uint64_t end_idx = (bit_offset + src_bits - 1)/elem_bits;
	if (start_idx >= elem_count || end_idx >= elem_count || start_idx != end_idx) {
		return false;
	}

	uint64_t intra_offset = bit_offset % elem_bits;
	LLVMValueRef elem = llvm_const_pad_to_size(m, val, elem_ty);
	if (elem == nullptr) {
		return false;
	}
	if (LLVMGetTypeKind(src_ty) == LLVMPointerTypeKind) {
		if (intra_offset != 0 || src_bits != elem_bits) {
			return false;
		}
	} else {
		if (src_bits > elem_bits) {
			return false;
		}
		if (intra_offset != 0) {
			elem = llvm_const_bin_expr(m, LLVMShl, elem, LLVMConstInt(elem_ty, intra_offset, false));
		}
	}

	elems[start_idx] = llvm_const_bin_expr(m, LLVMOr, elems[start_idx], elem);
	return true;
}

gb_internal LLVMValueRef llvm_const_try_pad_to_integer_array(lbModule *m, LLVMValueRef val, LLVMTypeRef dst_ty) {
	LLVMTypeRef elem_ty = LLVMGetElementType(dst_ty);
	if (LLVMGetTypeKind(elem_ty) != LLVMIntegerTypeKind) {
		return nullptr;
	}

	unsigned elem_count = LLVMGetArrayLength(dst_ty);
	unsigned elem_bits = cast(unsigned)LLVMSizeOfTypeInBits(LLVMGetModuleDataLayout(m->mod), elem_ty);
	LLVMValueRef *elems = temporary_alloc_array<LLVMValueRef>(elem_count);
	for (unsigned i = 0; i < elem_count; i++) {
		elems[i] = LLVMConstInt(elem_ty, 0, false);
	}

	if (!llvm_const_try_pack_to_integer_array_chunks(m, val, elem_ty, elem_bits, elems, elem_count, 0)) {
		return nullptr;
	}
	return LLVMConstArray(elem_ty, elems, elem_count);
}

gb_internal LLVMValueRef lb_const_low_bits_mask(LLVMTypeRef type, u64 bit_count) {
	GB_ASSERT(bit_count <= 64);
	if (bit_count == 0) {
		return LLVMConstInt(type, 0, false);
	}
	u64 mask = bit_count == 64 ? ~0ull : (1ull<<bit_count)-1;
	return LLVMConstInt(type, mask, false);
}

gb_internal bool lb_is_const(lbValue value) {
	LLVMValueRef v = value.value;
	if (is_type_untyped_nil(value.type)) {
		// TODO(bill): Is this correct behaviour?
		return true;
	}
	if (LLVMIsConstant(v)) {
		return true;
	}
	return false;
}

gb_internal bool lb_is_const_or_global(lbValue value) {
	if (lb_is_const(value)) {
		return true;
	}
	return false;
}


gb_internal bool lb_is_elem_const(Ast *elem, Type *elem_type) {
	if (!elem_type_can_be_constant(elem_type)) {
		return false;
	}
	if (elem->kind == Ast_FieldValue) {
		elem = elem->FieldValue.value;
	}
	TypeAndValue tav = type_and_value_of_expr(elem);
	GB_ASSERT_MSG(tav.mode != Addressing_Invalid, "%s %s", expr_to_string(elem), type_to_string(tav.type));
	if (tav.type != nullptr && !are_types_identical(tav.type, elem_type) &&
	    check_is_assignable_to_using_subtype(tav.type, elem_type) > 0) {
		return false;
	}
	return tav.value.kind != ExactValue_Invalid;
}


gb_internal bool lb_is_const_nil(lbValue value) {
	LLVMValueRef v = value.value;
	if (v != nullptr && LLVMIsConstant(v)) {
		if (LLVMIsAConstantAggregateZero(v)) {
			return true;
		} else if (LLVMIsAConstantPointerNull(v)) {
			return true;
		}
	}
	return false;
}


gb_internal bool lb_is_expr_constant_zero(Ast *expr) {
	GB_ASSERT(expr != nullptr);
	auto v = exact_value_to_integer(expr->tav.value());
	if (v.kind == ExactValue_Integer) {
		return big_int_cmp_zero(&v.value_integer) == 0;
	}
	return false;
}

gb_internal Ast *lb_const_strip_union_source_expr(Ast *expr, Type *union_type) {
	expr = unparen_expr(expr);
	while (expr != nullptr) {
		Type *expr_type = type_of_expr(expr);
		if (expr_type == nullptr || !are_types_identical(expr_type, union_type)) {
			break;
		}

		if (expr->kind == Ast_AutoCast) {
			expr = unparen_expr(expr->AutoCast.expr);
			continue;
		}
		if (expr->kind == Ast_TypeCast) {
			expr = unparen_expr(expr->TypeCast.expr);
			continue;
		}
		if (expr->kind == Ast_CallExpr) {
			ast_node(ce, CallExpr, expr);
			if (ce->proc->tav.mode == Addressing_Type && ce->args.count == 1) {
				expr = unparen_expr(ce->args[0]);
				continue;
			}
		}

		Entity *e = strip_entity_wrapping(entity_from_expr(expr));
		if (e != nullptr && e->kind == Entity_Constant) {
			DeclInfo *decl = decl_info_of_entity(e);
			if (decl != nullptr && decl->init_expr != nullptr) {
				Ast *init_expr = unparen_expr(decl->init_expr);
				if (init_expr != nullptr && init_expr != expr) {
					expr = init_expr;
					continue;
				}
			}
		}
		break;
	}
	return expr;
}

gb_internal String lb_get_const_string(lbModule *m, lbValue value) {
	GB_ASSERT(lb_is_const(value));
	GB_ASSERT(LLVMIsConstant(value.value));

	Type *t = base_type(value.type);
	GB_ASSERT(are_types_identical(t, t_string));



	unsigned     ptr_indices[1] = {0};
	unsigned     len_indices[1] = {cast(unsigned)lb_convert_struct_index(m, t, 1)};
	LLVMValueRef underlying_ptr = llvm_const_extract_value(m, value.value, ptr_indices, gb_count_of(ptr_indices));
	LLVMValueRef underlying_len = llvm_const_extract_value(m, value.value, len_indices, gb_count_of(len_indices));

	if (LLVMIsNull(underlying_ptr)) {
		// NOTE: an empty string has no data
		return {};
	}
	// NOTE: LLVM folds the zero index GEP into the string's data to the global itself
	if (LLVMIsAConstantExpr(underlying_ptr)) {
		GB_ASSERT(LLVMGetConstOpcode(underlying_ptr) == LLVMGetElementPtr);
		underlying_ptr = LLVMGetOperand(underlying_ptr, 0);
	}
	GB_ASSERT(LLVMIsAGlobalVariable(underlying_ptr));
	if (LLVMIsDeclaration(underlying_ptr)) {
		for (auto const &entry : m->gen->load_modules) {
			lbModule *owner = entry.value;
			if (LLVMGetNamedGlobal(m->mod, owner->load_symbol) == underlying_ptr) {
				return owner->load_file->data;
			}
		}
		GB_PANIC("Missing #load data");
	}
	underlying_ptr = LLVMGetInitializer(underlying_ptr);

	size_t length = 0;
	char const *text = LLVMGetAsString(underlying_ptr, &length);

	isize real_length = cast(isize)LLVMConstIntGetSExtValue(underlying_len);

	return make_string(cast(u8 const *)text, real_length);
}


gb_internal LLVMValueRef llvm_const_cast(lbModule *m, LLVMValueRef val, LLVMTypeRef dst, bool *failure_) {
	LLVMTypeRef src = LLVMTypeOf(val);
	if (src == dst) {
		return val;
	}
	if (LLVMIsNull(val)) {
		return LLVMConstNull(dst);
	}

	LLVMTypeKind kind = LLVMGetTypeKind(dst);
	switch (kind) {
	case LLVMPointerTypeKind: {
		GB_ASSERT_MSG(lb_sizeof(dst) == lb_sizeof(src), "dst:%s vs src:%s (dst:%lld vs src:%lld)", LLVMPrintTypeToString(dst), LLVMPrintTypeToString(src),
		              cast(long long)lb_sizeof(dst),
		              cast(long long)lb_sizeof(src));

		return LLVMConstPointerCast(val, dst);
	}
	case LLVMStructTypeKind: {
		goto failure;
	}
	case LLVMArrayTypeKind: {
		goto failure;
	}
	}

failure:
	if (failure_) *failure_ = true;
	return val;
}


gb_internal lbValue lb_const_ptr_cast(lbModule *m, lbValue value, Type *t) {
	GB_ASSERT(is_type_internally_pointer_like(value.type));
	GB_ASSERT(is_type_internally_pointer_like(t));
	GB_ASSERT(lb_is_const(value));

	lbValue res = {};
	res.value = LLVMConstPointerCast(value.value, lb_type(m, t));
	res.type = t;
	return res;
}


gb_internal LLVMValueRef llvm_const_string_internal(lbModule *m, Type *t, LLVMValueRef data, LLVMValueRef len) {
	GB_ASSERT(!is_type_string16(t));
	if (build_context.metrics.ptr_size < build_context.metrics.int_size) {
		LLVMValueRef values[3] = {
			data,
			LLVMConstNull(lb_type(m, t_i32)),
			len,
		};
		return llvm_const_named_struct_internal(m, lb_type(m, t), values, 3);
	} else {
		LLVMValueRef values[2] = {
			data,
			len,
		};
		return llvm_const_named_struct_internal(m, lb_type(m, t), values, 2);
	}
}

gb_internal LLVMValueRef llvm_const_string16_internal(lbModule *m, Type *t, LLVMValueRef data, LLVMValueRef len) {
	GB_ASSERT(is_type_string16(t));
	if (build_context.metrics.ptr_size < build_context.metrics.int_size) {
		LLVMValueRef values[3] = {
			data,
			LLVMConstNull(lb_type(m, t_i32)),
			len,
		};
		return llvm_const_named_struct_internal(m, lb_type(m, t), values, 3);
	} else {
		LLVMValueRef values[2] = {
			data,
			len,
		};
		return llvm_const_named_struct_internal(m, lb_type(m, t), values, 2);
	}
}


gb_internal LLVMValueRef llvm_const_named_struct(lbModule *m, Type *t, LLVMValueRef *values, isize value_count_) {
	LLVMTypeRef struct_type = lb_type(m, t);
	GB_ASSERT(LLVMGetTypeKind(struct_type) == LLVMStructTypeKind);

	unsigned value_count = cast(unsigned)value_count_;
	unsigned elem_count = LLVMCountStructElementTypes(struct_type);
	if (elem_count == value_count) {
		return llvm_const_named_struct_internal(m, struct_type, values, value_count_);
	}
	Type *bt = base_type(t);
	GB_ASSERT(bt->kind == Type_Struct || bt->kind == Type_Union);
	GB_ASSERT(bt->kind != Type_Struct || value_count_ == bt->Struct.fields.count);

	auto field_remapping = lb_get_struct_remapping(m, t);
	unsigned values_with_padding_count = elem_count;

	LLVMValueRef *values_with_padding = gb_alloc_array(permanent_allocator(), LLVMValueRef, values_with_padding_count);
	for (unsigned i = 0; i < value_count; i++) {
		values_with_padding[field_remapping[i]] = values[i];
	}
	for (unsigned i = 0; i < values_with_padding_count; i++) {
		if (values_with_padding[i] == nullptr) {
			values_with_padding[i] = LLVMConstNull(LLVMStructGetTypeAtIndex(struct_type, i));
		}
	}

	return llvm_const_named_struct_internal(m, struct_type, values_with_padding, values_with_padding_count);
}

gb_internal LLVMValueRef llvm_const_named_struct_internal(lbModule *m, LLVMTypeRef t, LLVMValueRef *values, isize value_count_) {
	unsigned value_count = cast(unsigned)value_count_;
	unsigned elem_count = LLVMCountStructElementTypes(t);
	GB_ASSERT_MSG(value_count == elem_count, "%s %u %u", LLVMPrintTypeToString(t), value_count, elem_count);

	bool failure = false;
	for (unsigned i = 0; i < elem_count; i++) {
		LLVMTypeRef elem_type = LLVMStructGetTypeAtIndex(t, i);
		values[i] = llvm_const_cast(m, values[i], elem_type, &failure);
	}

	if (failure) {
		return LLVMConstStructInContext(m->ctx, values, value_count, LLVMIsPackedStruct(t));
	}
	return LLVMConstNamedStruct(t, values, value_count);
}

gb_internal LLVMValueRef llvm_const_array(lbModule *m, LLVMTypeRef elem_type, LLVMValueRef *values, isize value_count_) {
	unsigned value_count = cast(unsigned)value_count_;
	bool failure = false;
	for (unsigned i = 0; i < value_count; i++) {
		values[i] = llvm_const_cast(m, values[i], elem_type, &failure);
	}
	if (failure) {
		return LLVMConstStructInContext(m->ctx, values, value_count, false);
	}
	for (unsigned i = 0; i < value_count; i++) {
		if (elem_type != LLVMTypeOf(values[i])) {
			return LLVMConstStructInContext(m->ctx, values, value_count, false);
		}
	}

	return LLVMConstArray(elem_type, values, value_count);
}

gb_internal LLVMValueRef llvm_const_slice_internal(lbModule *m, LLVMValueRef data, LLVMValueRef len) {
	if (build_context.metrics.ptr_size < build_context.metrics.int_size) {
		GB_ASSERT(build_context.metrics.ptr_size == 4);
		GB_ASSERT(build_context.metrics.int_size == 8);
		LLVMValueRef vals[3] = {
			data,
			LLVMConstNull(lb_type(m, t_u32)),
			len,
		};
		return LLVMConstStructInContext(m->ctx, vals, gb_count_of(vals), false);
	} else {
		LLVMValueRef vals[2] = {
			data,
			len,
		};
		return LLVMConstStructInContext(m->ctx, vals, gb_count_of(vals), false);
	}
}
gb_internal LLVMValueRef llvm_const_slice(lbModule *m, lbValue data, lbValue len) {
	GB_ASSERT(is_type_pointer(data.type) || is_type_multi_pointer(data.type));
	GB_ASSERT(are_types_identical(len.type, t_int));

	return llvm_const_slice_internal(m, data.value, len.value);
}
gb_internal LLVMValueRef llvm_const_slice_with_type(lbModule *m, Type *t, LLVMValueRef data, LLVMValueRef len) {
	GB_ASSERT(is_type_slice(t));
	if (build_context.metrics.ptr_size < build_context.metrics.int_size) {
		LLVMValueRef values[3] = {
			data,
			LLVMConstNull(lb_type(m, t_u32)),
			len,
		};
		return llvm_const_named_struct_internal(m, lb_type(m, t), values, 3);
	} else {
		LLVMValueRef values[2] = {
			data,
			len,
		};
		return llvm_const_named_struct_internal(m, lb_type(m, t), values, 2);
	}
}



gb_internal lbValue lb_const_nil(lbModule *m, Type *type) {
	LLVMValueRef v = LLVMConstNull(lb_type(m, type));
	return lbValue{v, type};
}

gb_internal lbValue lb_const_undef(lbModule *m, Type *type) {
	LLVMValueRef v = LLVMGetUndef(lb_type(m, type));
	return lbValue{v, type};
}



gb_internal lbValue lb_const_int(lbModule *m, Type *type, u64 value) {
	lbValue res = {};
	res.value = LLVMConstInt(lb_type(m, type), cast(unsigned long long)value, !is_type_unsigned(type));
	res.type = type;
	return res;
}

gb_internal lbValue lb_const_string(lbModule *m, String const &value) {
	return lb_const_value(m, t_string, exact_value_string(value));
}

gb_internal lbValue lb_const_string(lbModule *m, String16 const &value) {
	return lb_const_value(m, t_string16, exact_value_string16(value));
}


gb_internal lbValue lb_const_bool(lbModule *m, Type *type, bool value) {
	lbValue res = {};
	res.value = LLVMConstInt(lb_type(m, type), value, false);
	res.type = type;
	return res;
}

gb_internal LLVMValueRef lb_const_f16(lbModule *m, f64 f, Type *type=t_f16) {
	GB_ASSERT(type_size_of(type) == 2);

	u16 u = f32_to_f16(f64_to_f32(f));
	if (is_type_different_to_arch_endianness(type)) {
		u = gb_endian_swap16(u);
	}
	LLVMValueRef i = LLVMConstInt(LLVMInt16TypeInContext(m->ctx), u, false);
	return LLVMConstBitCast(i, lb_type(m, type));
}

gb_internal LLVMValueRef lb_const_f32(lbModule *m, f64 f, Type *type=t_f32) {
	GB_ASSERT(type_size_of(type) == 4);
	f32 f_32 = f64_to_f32(f);
	u32 u = bit_cast<u32>(f_32);
	if (is_type_different_to_arch_endianness(type)) {
		u = gb_endian_swap32(u);
	}
	LLVMValueRef i = LLVMConstInt(LLVMInt32TypeInContext(m->ctx), u, false);
	return LLVMConstBitCast(i, lb_type(m, type));
}



gb_internal bool lb_is_expr_untyped_const(Ast *expr) {
	auto const &tv = type_and_value_of_expr(expr);
	if (is_type_untyped(tv.type)) {
		return tv.value.kind != ExactValue_Invalid;
	}
	return false;
}


gb_internal lbValue lb_expr_untyped_const_to_typed(lbModule *m, Ast *expr, Type *t) {
	GB_ASSERT(is_type_typed(t));
	auto const &tv = type_and_value_of_expr(expr);
	return lb_const_value(m, t, tv.value);
}


gb_internal lbValue lb_const_source_code_location_const(lbModule *m, String const &procedure_, TokenPos const &pos) {
	auto site = lb_source_location(pos, procedure_, m->pkg ? m->pkg->name : String{});
	LLVMValueRef fields[5] = {};
	fields[0]/*file*/      = lb_find_or_add_entity_string(m, site.file, false).value;
	fields[1]/*line*/      = lb_const_int(m, t_i32, site.line).value;
	fields[2]/*column*/    = lb_const_int(m, t_i32, site.column).value;
	fields[3]/*procedure*/ = lb_find_or_add_entity_string(m, site.procedure, false).value;
	fields[4]/*package*/   = lb_find_or_add_entity_string(m, site.package_name, false).value;

	lbValue res = {};
	res.value = llvm_const_named_struct(m, t_source_code_location, fields, gb_count_of(fields));
	res.type = t_source_code_location;
	return res;
}

gb_internal char const *lb_exact_location_name(lbModule *m, LLVMValueRef loc) {
	auto indices = lb_get_struct_remapping(m, t_source_code_location);
	String file = lb_get_const_string(m, {llvm_const_extract_value(m, loc, indices[0]), t_string});
	i64 line = LLVMConstIntGetSExtValue(llvm_const_extract_value(m, loc, indices[1]));
	i64 column = LLVMConstIntGetSExtValue(llvm_const_extract_value(m, loc, indices[2]));
	String procedure = lb_get_const_string(m, {llvm_const_extract_value(m, loc, indices[3]), t_string});
	String package_name = lb_get_const_string(m, {llvm_const_extract_value(m, loc, indices[4]), t_string});

	// Paths can contain arbitrary punctuation. Keep the symbol safe for the assembler.
	char *name = gb_alloc_array(temporary_allocator(), char, 64 + 2*(file.len + procedure.len + package_name.len));
	char *p = name + gb_snprintf(name, 64, "scl$exact$%d$%d", cast(i32)line, cast(i32)column) - 1;
	char const *hex = "0123456789abcdef";
	String strings[] = {file, procedure, package_name};
	for (String s : strings) {
		*p++ = '$';
		for (isize i = 0; i < s.len; i++) {
			*p++ = hex[s[i] >> 4];
			*p++ = hex[s[i] & 15];
		}
	}
	*p = 0;
	return name;
}

gb_internal void lb_use_exact_location_names(lbModule *m) {
	// Rename earlier definitions too, so neither emission order nor the
	// subset of procedures in an overlay determines which name survives.
	m->exact_location_names = true;
	for (LLVMValueRef g = LLVMGetFirstGlobal(m->mod); g != nullptr; g = LLVMGetNextGlobal(g)) {
		String name = lb_value_name(g);
		if (name.len != 36 || !string_starts_with(name, str_lit("scl$"))) {
			continue;
		}
		if (LLVMGetLinkage(g) != LLVMPrivateLinkage || !LLVMIsGlobalConstant(g) ||
		    LLVMGlobalGetValueType(g) != lb_type(m, t_source_code_location)) {
			continue;
		}
		TEMPORARY_ALLOCATOR_GUARD();
		char const *exact = lb_exact_location_name(m, LLVMGetInitializer(g));
		LLVMSetValueName2(g, exact, gb_strlen(exact));
	}
}

gb_internal lbValue lb_const_source_code_location_as_global_ptr(lbModule *m, String const &procedure, TokenPos const &pos) {
	TEMPORARY_ALLOCATOR_GUARD();

	auto site = lb_source_location(pos, procedure, m->pkg ? m->pkg->name : String{});
	LLVMValueRef fields[] = {
		lb_find_or_add_entity_string(m, site.file, false).value,
		lb_const_int(m, t_i32, site.line).value,
		lb_const_int(m, t_i32, site.column).value,
		lb_find_or_add_entity_string(m, site.procedure, false).value,
		lb_find_or_add_entity_string(m, site.package_name, false).value,
	};
	LLVMValueRef loc = llvm_const_named_struct(m, t_source_code_location, fields, gb_count_of(fields));

	char short_name[40];
	char const *name = short_name;
	LLVMValueRef global = nullptr;
	if (!m->exact_location_names) {
		SipHashContext sip = {};
		sip_hash128_init(&sip);
		u64 lengths[] = {cast(u64)site.file.len, cast(u64)site.procedure.len, cast(u64)site.package_name.len};
		sip_hash_update(&sip, lengths, gb_size_of(lengths));
		sip_hash_update(&sip, site.file.text, site.file.len);
		sip_hash_update(&sip, &site.line, gb_size_of(site.line));
		sip_hash_update(&sip, &site.column, gb_size_of(site.column));
		sip_hash_update(&sip, site.procedure.text, site.procedure.len);
		sip_hash_update(&sip, site.package_name.text, site.package_name.len);
		u64 hash[2];
		sip_hash128_fini(&sip, hash);
		gb_snprintf(short_name, gb_size_of(short_name), "scl$%016llx%016llx", cast(unsigned long long)hash[0], cast(unsigned long long)hash[1]);
		global = LLVMGetNamedGlobal(m->mod, name);
		if (global != nullptr) {
			bool same = LLVMGetLinkage(global) == LLVMPrivateLinkage && LLVMIsGlobalConstant(global);
			if (!same || LLVMGetInitializer(global) != loc) {
				lb_use_exact_location_names(m);
			}
		}
	}
	if (m->exact_location_names) {
		name = lb_exact_location_name(m, loc);
		global = LLVMGetNamedGlobal(m->mod, name);
	}
	if (global == nullptr) {
		global = lb_add_private_constant(m, name, loc, cast(unsigned)type_align_of(t_source_code_location));
	} else {
		GB_ASSERT(LLVMGetLinkage(global) == LLVMPrivateLinkage && LLVMIsGlobalConstant(global) && LLVMGetInitializer(global) == loc);
	}
	return lbValue{global, alloc_type_pointer(t_source_code_location)};
}

gb_internal lbValue lb_emit_source_code_location_as_global_ptr(lbProcedure *p, String const &procedure, TokenPos const &pos) {
	lb_fp_runtime_location(p, pos);
	return lb_const_source_code_location_as_global_ptr(p->module, procedure, pos);
}

gb_internal lbValue lb_emit_source_code_location_as_global_ptr(lbProcedure *p, Ast *node) {
	String name = {};
	if (p->entity != nullptr) {
		name = p->entity->token.string;
	}
	TokenPos pos = {};
	if (node != nullptr) {
		pos = ast_token(node).pos;
	}
	return lb_emit_source_code_location_as_global_ptr(p, name, pos);
}

gb_internal lbValue lb_emit_source_code_location_as_global(lbProcedure *p, String const &procedure, TokenPos const &pos) {
	return lb_emit_load(p, lb_emit_source_code_location_as_global_ptr(p, procedure, pos));
}

gb_internal lbValue lb_emit_source_code_location_as_global(lbProcedure *p, Ast *node) {
	return lb_emit_load(p, lb_emit_source_code_location_as_global_ptr(p, node));
}



// NOTE(bill): Constants which cannot be an LLVM constant were built in a local of their own
// which was copied from rather than loaded and stored as a first class aggregate
gb_internal void lb_store_local_constant(lbProcedure *p, LLVMValueRef dst, LLVMValueRef value) {
	if (!LLVMIsALoadInst(value) || !LLVMIsAAllocaInst(LLVMGetOperand(value, 0))) {
		LLVMBuildStore(p->builder, value, dst);
		return;
	}
	LLVMValueRef src  = LLVMGetOperand(value, 0);
	LLVMTypeRef  type = LLVMTypeOf(value);
	LLVMValueRef size = LLVMConstInt(lb_type(p->module, t_int), lb_sizeof(type), false);

	unsigned dst_alignment = LLVMABIAlignmentOfType(LLVMGetModuleDataLayout(p->module->mod), type);
	LLVMBuildMemCpy(p->builder, dst, dst_alignment, src, lb_try_get_alignment(src, 1), size);
}

gb_internal LLVMValueRef lb_build_constant_array_values(lbModule *m, Type *type, Type *elem_type, isize count, LLVMValueRef *values, lbConstContext cc) {
	if (cc.allow_local) {
		cc.is_rodata = false;
	}

	bool is_local = cc.allow_local && m->curr_procedure != nullptr;
	bool is_const = true;
	if (is_local) {
		for (isize i = 0; i < count; i++) {
			GB_ASSERT(values[i] != nullptr);
			if (!LLVMIsConstant(values[i])) {
				is_const = false;
				break;
			}
		}
	}

	if (!is_const) {
		LLVMTypeRef llvm_elem_type = lb_type(m, elem_type);
		lbProcedure *p = m->curr_procedure;
		GB_ASSERT(p != nullptr);
		lbAddr v = lb_add_local_generated(p, type, false);
		lbValue ptr = lb_addr_get_ptr(p, v);
		for (isize i = 0; i < count; i++) {
			lbValue elem = lb_emit_array_epi(p, ptr, i);
			// closures are non-constant aggregates and never reach here; only bare proc pointers do.
			if (is_type_proc(elem_type) && !is_type_closure(elem_type)) {
				values[i] = LLVMConstPointerCast(values[i], llvm_elem_type);
			}
			lb_store_local_constant(p, elem.value, values[i]);
		}
		return lb_addr_load(p, v).value;
	}

	return llvm_const_array(m, lb_type(m, elem_type), values, cast(unsigned int)count);
}

gb_internal LLVMValueRef lb_big_int_to_llvm(lbModule *m, Type *original_type, BigInt const *a) {
	if (big_int_is_zero(a)) {
		return LLVMConstNull(lb_type(m, original_type));
	}

	// NOTE(bill): a bit_set backed by an array of integers (e.g. `bit_set[E; [4]u64]`) is represented as an LLVM array.
	// There for its constant value is the same bit mask as an integer-backed bit_set, split into element-sized
	// little-endian chunks (element `i` holds bits `[i*elem_bits, (i+1)*elem_bits)`), which matches how membership
	// and literals index into the array.
	if (is_type_bit_set(original_type)) {
		Type *backing = bit_set_to_int(original_type);
		if (is_type_array(backing)) {
			Type *elem = backing->Array.elem;
			i64 n = backing->Array.count;
			i64 elem_bits = 8*type_size_of(elem);

			BigInt v = {};
			big_int_init(&v, a);
			defer (big_int_dealloc(&v));

			BigInt shift = {};
			big_int_from_u64(&shift, cast(u64)elem_bits);
			defer (big_int_dealloc(&shift));

			BigInt mask = {}; // (1 << elem_bits) - 1
			big_int_from_u64(&mask, 1);
			big_int_shl(&mask, &mask, &shift);
			mp_decr(&mask);
			defer (big_int_dealloc(&mask));

			LLVMTypeRef elem_llvm = lb_type(m, elem);
			LLVMValueRef *elems = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)n);
			for (i64 i = 0; i < n; i++) {
				BigInt chunk = {};
				big_int_and(&chunk, &v, &mask);
				elems[i] = lb_big_int_to_llvm(m, elem, &chunk);
				big_int_dealloc(&chunk);
				big_int_shr_eq(&v, &shift);
			}
			return LLVMConstArray(elem_llvm, elems, cast(unsigned)n);
		}
	}

	BigInt val = {};
	big_int_init(&val, a);

	if (big_int_is_neg(&val)) {
		mp_incr(&val);
	}

	size_t sz = cast(size_t)type_size_of(original_type);
	u64 rop64[4] = {}; // 2 u64 is the maximum we will ever need, so doubling it will be fine :P
	u8 *rop = cast(u8 *)rop64;

	size_t max_count = 0;
	size_t written = 0;
	size_t size = 1;
	size_t nails = 0;
	mp_endian endian = MP_LITTLE_ENDIAN;

	max_count = mp_pack_count(&val, nails, size);
	if (sz < max_count) {
		debug_print_big_int(a);
		gb_printf_err("%s -> %tu\n", type_to_string(original_type), sz);
	}
	GB_ASSERT_MSG(sz >= max_count, "max_count: %tu, sz: %tu, written: %tu, type %s", max_count, sz, written, type_to_string(original_type));
	GB_ASSERT(gb_size_of(rop64) >= sz);

	mp_err err = mp_pack(rop, sz, &written,
	                     MP_LSB_FIRST,
	                     size, endian, nails,
	                     &val);
	GB_ASSERT(err == MP_OKAY);

	if (!is_type_endian_little(original_type)) {
		for (size_t i = 0; i < sz/2; i++) {
			u8 tmp = rop[i];
			rop[i] = rop[sz-1-i];
			rop[sz-1-i] = tmp;
		}
	}

	if (big_int_is_neg(a)) {
		// sizeof instead of sz for sign extend to work properly
		for (size_t i = 0; i < sizeof rop64; i++) {
			rop[i] = ~rop[i];
		}
	}

	big_int_dealloc(&val);

	GB_ASSERT(!is_type_array(original_type));

	LLVMValueRef value = LLVMConstIntOfArbitraryPrecision(lb_type(m, original_type), cast(unsigned)((sz+7)/8), cast(u64 *)rop);

	return value;
}

 LLVMValueRef llvm_const_pad_to_size(lbModule *m, LLVMValueRef val, LLVMTypeRef dst_ty) {
 	LLVMContextRef ctx = m->ctx;
 	LLVMTargetDataRef td = LLVMGetModuleDataLayout(m->mod);
 	LLVMTypeRef src_ty = LLVMTypeOf(val);
 	if (src_ty == dst_ty) {
 		return val;
 	}
 	unsigned src_bits = (unsigned)LLVMSizeOfTypeInBits(td, src_ty);
 	unsigned dst_bits = (unsigned)LLVMSizeOfTypeInBits(td, dst_ty);
	if (src_bits == 0 || dst_bits == 0) {
		return LLVMConstNull(dst_ty);
	}

	LLVMTypeKind dst_kind = LLVMGetTypeKind(dst_ty);
	if (dst_kind == LLVMArrayTypeKind) {
		if (LLVMValueRef direct = llvm_const_try_pad_to_integer_array(m, val, dst_ty)) {
			return direct;
		}
	}
 
 	if (src_bits == dst_bits) {
 		bool failure = false;
 		LLVMValueRef casted = llvm_const_cast(m, val, dst_ty, &failure);
 		if (!failure && LLVMTypeOf(casted) == dst_ty) {
 			return casted;
 		}
 	}
 
 	LLVMValueRef as_int = nullptr;
 	LLVMTypeKind src_kind = LLVMGetTypeKind(src_ty);
 
 	if (src_kind == LLVMIntegerTypeKind) {
 		as_int = val;
 	} else if (src_kind == LLVMFloatTypeKind ||
 		src_kind == LLVMHalfTypeKind ||
 		src_kind == LLVMDoubleTypeKind ||
 		src_kind == LLVMVectorTypeKind) {
 		LLVMTypeRef src_int_ty = LLVMIntTypeInContext(ctx, src_bits);
 		as_int = LLVMConstBitCast(val, src_int_ty);
 	} else if (src_kind == LLVMPointerTypeKind) {
 		LLVMTypeRef src_int_ty = LLVMIntTypeInContext(ctx, src_bits);
 		as_int = LLVMConstPtrToInt(val, src_int_ty);
 
 	} else if (src_kind == LLVMArrayTypeKind) {
 		unsigned elem_count = LLVMGetArrayLength(src_ty);
 		LLVMTypeRef elem_ty = LLVMGetElementType(src_ty);
 		unsigned elem_bits = (unsigned)LLVMSizeOfTypeInBits(td, elem_ty);
 		LLVMTypeRef src_int_ty = LLVMIntTypeInContext(ctx, src_bits);
 		as_int = LLVMConstInt(src_int_ty, 0, false);
 
 		for (unsigned i = 0; i < elem_count; i++) {
			if (elem_bits == 0) {
				continue;
			}
 			LLVMValueRef elem = llvm_const_extract_value(m, val, i);
 			LLVMTypeRef elem_int_ty = LLVMIntTypeInContext(ctx, elem_bits);
 			LLVMValueRef elem_int = llvm_const_pad_to_size(m, elem, elem_int_ty);
			if (elem_int == nullptr) {
				return nullptr;
			}
			LLVMValueRef zext = llvm_const_cast_expr(m, LLVMZExt, elem_int, src_int_ty);
			LLVMValueRef shifted = llvm_const_bin_expr(m, LLVMShl, zext, LLVMConstInt(src_int_ty, i * elem_bits, false));
			as_int = llvm_const_bin_expr(m, LLVMOr, as_int, shifted);
 		}
 	} else if (src_kind == LLVMStructTypeKind) {
 		unsigned field_count = LLVMCountStructElementTypes(src_ty);
 		LLVMTypeRef src_int_ty = LLVMIntTypeInContext(ctx, src_bits);
 		as_int = LLVMConstInt(src_int_ty, 0, false);
 
 		for (unsigned i = 0; i < field_count; i++) {
 			LLVMTypeRef field_ty = LLVMStructGetTypeAtIndex(src_ty, i);
 			unsigned field_bits = (unsigned)LLVMSizeOfTypeInBits(td, field_ty);
			if (field_bits == 0) {
				continue;
			}
 			LLVMValueRef field = llvm_const_extract_value(m, val, i);
 
 			LLVMTypeRef field_int_ty = LLVMIntTypeInContext(ctx, field_bits);
 			LLVMValueRef field_int = llvm_const_pad_to_size(m, field, field_int_ty);
			if (field_int == nullptr) {
				return nullptr;
			}
 
 			uint64_t field_offset_bytes = LLVMOffsetOfElement(td, src_ty, i);
 			uint64_t field_offset_bits = field_offset_bytes * 8;
 
			LLVMValueRef zext = llvm_const_cast_expr(m, LLVMZExt, field_int, src_int_ty);
			LLVMValueRef shifted = llvm_const_bin_expr(m, LLVMShl, zext, LLVMConstInt(src_int_ty, field_offset_bits, false));
			as_int = llvm_const_bin_expr(m, LLVMOr, as_int, shifted);
 		}
 	} else {
 		gb_printf_err("unsupported const_pad source type: %s\n", LLVMPrintTypeToString(src_ty));
 		return nullptr;
 	}
 
 	if (src_bits != dst_bits) {
 		LLVMTypeRef dst_int_ty = LLVMIntTypeInContext(ctx, dst_bits);
 		if (src_bits < dst_bits) {
			as_int = llvm_const_cast_expr(m, LLVMZExt, as_int, dst_int_ty);
 		} else {
 			as_int = LLVMConstTrunc(as_int, dst_int_ty);
 		}
 	}
 
 	if (dst_kind == LLVMIntegerTypeKind ||
 		dst_kind == LLVMFloatTypeKind ||
 		dst_kind == LLVMDoubleTypeKind ||
 		dst_kind == LLVMVectorTypeKind) {
 		if (dst_kind == LLVMIntegerTypeKind) {
 			return as_int;
 		}
 		return LLVMConstBitCast(as_int, dst_ty);
 	} else if (dst_kind == LLVMPointerTypeKind) {
 		return LLVMConstIntToPtr(as_int, dst_ty);
 
 	} else if (dst_kind == LLVMArrayTypeKind) {
 		unsigned elem_count = LLVMGetArrayLength(dst_ty);
 		LLVMTypeRef elem_ty = LLVMGetElementType(dst_ty);
 		unsigned elem_bits = (unsigned)LLVMSizeOfTypeInBits(td, elem_ty);
 
 		LLVMValueRef *elems = temporary_alloc_array<LLVMValueRef>(elem_count);
 		LLVMTypeRef as_int_ty = LLVMTypeOf(as_int);
 
 		for (unsigned i = 0; i < elem_count; i++) {
			LLVMValueRef shifted = llvm_const_bin_expr(m, LLVMLShr, as_int, LLVMConstInt(as_int_ty, i * elem_bits, false));
 			LLVMTypeRef elem_int_ty = LLVMIntTypeInContext(ctx, elem_bits);
 			LLVMValueRef trunc = LLVMConstTrunc(shifted, elem_int_ty);
 			elems[i] = llvm_const_pad_to_size(m, trunc, elem_ty);
 		}
 
 		return LLVMConstArray(elem_ty, elems, elem_count);
 	}
 
 	gb_printf_err("unsupported const_pad destination type: %s\n", LLVMPrintTypeToString(dst_ty));
 	return nullptr;
 }
 
gb_internal void lb_const_array_spread(lbModule *m, lbConstContext cc, Type *array, ExactValue value, lbValue *res, Type *value_type, Ast *value_expr) {
	GB_ASSERT(array->kind == Type_Array || array->kind == Type_EnumeratedArray);

	bool enumerated = array->kind == Type_EnumeratedArray;
	i64 count  = enumerated ? array->EnumeratedArray.count : array->Array.count;
	Type *elem = enumerated ? array->EnumeratedArray.elem  : array->Array.elem;

	lbValue single_elem = lb_const_value(m, elem, value, value_type, cc, value_expr);

	LLVMValueRef *elems = gb_alloc_array(permanent_allocator(), LLVMValueRef, cast(isize)count);
	for (i64 i = 0; i < count; i++) {
		elems[i] = single_elem.value;
	}

	res->value = llvm_const_array(m, lb_type(m, elem), elems, cast(unsigned)count);
}

gb_internal LLVMValueRef lb_fill_fixed_capacity_dynamic_array(lbModule *m, i64 elem_count, Type *original_type, LLVMValueRef *values, lbConstContext cc) {
	Type *bt = base_type(original_type);
	GB_ASSERT(bt->kind == Type_FixedCapacityDynamicArray);
	Type *elem_type = bt->FixedCapacityDynamicArray.elem;
	i64 capacity = bt->FixedCapacityDynamicArray.capacity;

	Type *array_backing_type = alloc_type_array(elem_type, capacity);
	LLVMValueRef array_backing = lb_build_constant_array_values(m, array_backing_type, elem_type, cast(isize)capacity, values, cc);
	LLVMValueRef array_len = lb_const_int(m, t_int, elem_count).value;

	isize svalue_count = 0;
	LLVMValueRef svalues[4] = {};
	svalues[svalue_count++] = array_backing;
	i64 size = type_size_of(bt);
	i64 padding = bt->FixedCapacityDynamicArray.padding_needed;
	if (padding > 0) {
		svalues[svalue_count++] = LLVMConstNull(lb_type_padding_filler(m, padding, 1));
	}
	svalues[svalue_count++] = array_len;
	i64 tail = size - type_size_of(elem_type)*capacity - padding - build_context.int_size;
	if (tail > 0) {
		svalues[svalue_count++] = LLVMConstNull(lb_type_padding_filler(m, tail, 1));
	}

	return llvm_const_named_struct(m, original_type, svalues, svalue_count);
}

// Defined in llvm_backend_expr.cpp. `U(3)` records the union as the expression's type, so a constant
// built from one has to be peeled back to the variant the checker resolved it to
gb_internal Type *lb_build_expr_original_const_type(Ast *expr);

gb_internal lbValue lb_const_value_bit_field(lbModule *m, Type *type, Ast *value_compound, Type *lookup_type=nullptr, Selection const *selection_prefix=nullptr) {
	ast_node(cl, CompoundLit, value_compound);

	TEMPORARY_ALLOCATOR_GUARD();

	Type *bt = base_type(type);

	// Type *backing_type = core_type(bt->BitField.backing_type);

	struct FieldData {
		Type *field_type;
		u64 bit_offset;
		u64 bit_size;
	};
	auto values = array_make<lbValue>(temporary_allocator(), 0, cl->elems.count);
	auto fields = array_make<FieldData>(temporary_allocator(), 0, cl->elems.count);

	for (Ast *elem : cl->elems) {
		ast_node(fv, FieldValue, elem);
		InternedString interned = fv->field->Ident.interned;
		Selection sel = lookup_field(lookup_type != nullptr ? lookup_type : bt, interned, false);
		if (selection_prefix != nullptr) {
			if (!sel.is_bit_field || sel.index.count != selection_prefix->index.count+1) {
				continue;
			}
			bool matches_prefix = true;
			for_array(i, selection_prefix->index) {
				if (sel.index[i] != selection_prefix->index[i]) {
					matches_prefix = false;
					break;
				}
			}
			if (!matches_prefix) {
				continue;
			}
		}
		GB_ASSERT(sel.is_bit_field);
		GB_ASSERT(!sel.indirect);
		GB_ASSERT(selection_prefix != nullptr || sel.index.count == 1);
		GB_ASSERT(sel.entity != nullptr);

		i64 index = sel.index[sel.index.count-1];
		Entity *f = bt->BitField.fields[index];
		GB_ASSERT(f == sel.entity);
		i64 bit_offset = bt->BitField.bit_offsets[index];
		i64 bit_size   = bt->BitField.bit_sizes[index];
		GB_ASSERT(bit_size > 0);

		Type *field_type = sel.entity->type;
		if (fv->value->tav.mode != Addressing_Constant) {
			continue;
		}
		lbValue field_expr = lb_const_value(m, field_type, fv->value->tav.value(), fv->value->tav.type, LB_CONST_CONTEXT_DEFAULT, fv->value);
		array_add(&values, field_expr);
		array_add(&fields, FieldData{field_type, cast(u64)bit_offset, cast(u64)bit_size});
	}

	// NOTE(bill): inline insertion sort should be good enough, right?
	for (isize i = 1; i < values.count; i++) {
		for (isize j = i;
		     j > 0 && fields[j].bit_offset < fields[j-1].bit_offset;
		     j--) {
			auto vtmp = values[j];
			values[j] = values[j-1];
			values[j-1] = vtmp;

			auto ftmp = fields[j];
			fields[j] = fields[j-1];
			fields[j-1] = ftmp;
		}
	}

	bool any_fields_different_endian = false;
	for (auto const &f : fields) {
		if (is_type_different_to_arch_endianness(f.field_type)) {
			// NOTE(bill): Just be slow for this, to be correct
			any_fields_different_endian = true;
			break;
		}
	}
	GB_ASSERT(!any_fields_different_endian);


	Type *backing_type = core_type(bt->BitField.backing_type);
	GB_ASSERT(is_type_integer(backing_type) ||
	          (is_type_array(backing_type) && is_type_integer(backing_type->Array.elem)));

	if (is_type_integer(backing_type)) {
		// SINGLE INTEGER BACKING ONLY

		LLVMTypeRef lit = lb_type(m, backing_type);

		LLVMValueRef res = LLVMConstInt(lit, 0, false);

		for (isize i = 0; i < fields.count; i++) {
			auto const &f = fields[i];

			LLVMValueRef mask = lb_const_low_bits_mask(lit, f.bit_size);

			LLVMValueRef elem = values[i].value;
			if (lb_sizeof(lit) < lb_sizeof(LLVMTypeOf(elem))) {
				elem = llvm_const_cast_expr(m, LLVMTrunc, elem, lit);
			} else {
				elem = llvm_const_cast_expr(m, LLVMZExt, elem, lit);
			}
			elem = llvm_const_bin_expr(m, LLVMAnd, elem, mask);

			elem = llvm_const_bin_expr(m, LLVMShl, elem, LLVMConstInt(lit, f.bit_offset, false));

			res = llvm_const_bin_expr(m, LLVMOr, res, elem);
		}

		return {res, type};
	} else if (is_type_array(backing_type)) {
		// ARRAY OF INTEGER BACKING

		i64 array_count = backing_type->Array.count;
		LLVMTypeRef lit = lb_type(m, core_type(backing_type->Array.elem));

		LLVMValueRef *elems = gb_alloc_array(temporary_allocator(), LLVMValueRef, array_count);
		for (i64 i = 0; i < array_count; i++) {
			elems[i] = LLVMConstInt(lit, 0, false);
		}

		u64 elem_bit_size = cast(u64)(8*type_size_of(backing_type->Array.elem));
		u64 curr_bit_offset = 0;
		for (isize i = 0; i < fields.count; i++) {
			auto const &f = fields[i];

			LLVMValueRef val = values[i].value;
			LLVMTypeRef vt = lb_type(m, values[i].type);

			curr_bit_offset = f.bit_offset;

			for (u64 bits_to_set = f.bit_size;
			     bits_to_set > 0;
			     /**/) {
				i64 elem_idx = curr_bit_offset/elem_bit_size;
				u64 elem_bit_offset = curr_bit_offset%elem_bit_size;

				u64 mask_width = gb_min(bits_to_set, elem_bit_size-elem_bit_offset);
				GB_ASSERT(mask_width > 0);
				bits_to_set -= mask_width;

				LLVMValueRef mask = lb_const_low_bits_mask(lit, mask_width);

				LLVMValueRef to_set = LLVMBuildIntCast2(m->const_dummy_builder, val, lit, false, "");
				to_set = LLVMBuildAnd(m->const_dummy_builder, to_set, mask, "");

				if (elem_bit_offset != 0) {
					to_set = LLVMBuildShl(m->const_dummy_builder, to_set, LLVMConstInt(lit, elem_bit_offset, false), "");
				}

				if (LLVMIsNull(elems[elem_idx])) {
					elems[elem_idx] = to_set; // don't even bother doing `0 | to_set`
				} else {
					elems[elem_idx] = llvm_const_bin_expr(m, LLVMOr, elems[elem_idx], to_set);
				}

				if (mask_width != 0) {
					val = llvm_const_bin_expr(m, LLVMLShr, val, LLVMConstInt(vt, mask_width, false));
				}
				curr_bit_offset += mask_width;
			}

			GB_ASSERT_MSG(curr_bit_offset == f.bit_offset + f.bit_size, "%llu == %llu + %llu",
			              cast(unsigned long long)curr_bit_offset,
			              cast(unsigned long long)f.bit_offset,
			              cast(unsigned long long)f.bit_size
			);
		}

		LLVMValueRef res = LLVMConstArray(lit, elems, cast(unsigned)array_count);
		return {res, type};
	} else {
		// SLOW STORAGE
		GB_PANIC("TODO(bill): bit_field storage of an unknown kind");
		return {};
	}
}


// A value assigned to an array is broadcast to every element, and the checker peels every array
// level before matching it, so the literal may be for a type below the immediate element type.
gb_internal bool lb_const_value_is_broadcast(Type *elem_type, Type *lit_type) {
	if (are_types_identical(lit_type, elem_type)) {
		return true;
	}
	// `[4][8]Item = Item{...}`, one level is consumed per recursion
	if (are_types_identical(lit_type, core_broadcastable_elem_type(elem_type))) {
		return true;
	}
	// `[8]U = U(Item{...})`, a union element takes the value as one of its variants
	return type_conversion_is_variant(lit_type, elem_type);
}

gb_internal lbValue lb_const_value_using_subtype(lbModule *m, Type *dst, Type *src, ExactValue value, lbConstContext cc) {
	lbValue res = lb_const_value(m, src, value, cc);

	TEMPORARY_ALLOCATOR_GUARD();
	Selection sel = {};
	sel.index.allocator = temporary_allocator();
	bool found = lookup_subtype_polymorphic_selection(dst, src, &sel);
	GB_ASSERT_MSG(found && sel.entity != nullptr, "invalid subtype conversion %s -> %s", type_to_string(src), type_to_string(dst));

	bool can_extract = LLVMIsConstant(res.value) && !sel.indirect;
	Type *t = src;
	for (i32 index : sel.index) {
		Type *bt = base_type(t);
		if (bt->kind != Type_Struct || bt->Struct.is_raw_union) {
			can_extract = false;
			break;
		}
		t = bt->Struct.fields[index]->type;
	}

	if (can_extract) {
		t = src;
		for (i32 index : sel.index) {
			Type *bt = base_type(t);
			res.value = llvm_const_extract_value(m, res.value, cast(unsigned)lb_convert_struct_index(m, bt, index));
			t = bt->Struct.fields[index]->type;
		}
		res.type = dst;
		return res;
	}

	if (m->curr_procedure == nullptr) {
		gbString src_str = type_to_string(src);
		gbString dst_str = type_to_string(dst);
		error(value.value_compound, "Cannot convert the constant '%s' to '%s' at compile time, its 'using' field '%.*s' is reached through a pointer", src_str, dst_str, LIT(sel.entity->token.string));
		gb_string_free(dst_str);
		gb_string_free(src_str);
		return lb_const_nil(m, dst);
	}
	return lb_emit_conv(m->curr_procedure, res, dst);
}

// The global holding the elements of a constant slice literal, or of an #soa slice literal
gb_internal LLVMValueRef lb_add_const_slice_backing(lbModule *m, Type *t, ExactValue value, lbValue backing, lbConstContext const &cc) {
	gbString str = lb_global_name(m, "csba$", m->curr_procedure);
	String name = copy_string(permanent_allocator(), make_string_c(str));

	Entity *e = alloc_entity_constant(nullptr, make_token_ident(name), t, value);
	LLVMValueRef global = LLVMAddGlobal(m->mod, LLVMTypeOf(backing.value), str);
	LLVMSetInitializer(global, backing.value);

	if (cc.link_section.len > 0) {
		LLVMSetSection(global, alloc_cstring(permanent_allocator(), cc.link_section));
	}
	if (cc.is_rodata) {
		LLVMSetGlobalConstant(global, true);
	}

	lbValue g = {};
	g.value = LLVMConstPointerCast(global, LLVMPointerType(lb_type(m, t), 0));
	g.type  = t;

	lb_add_entity(m, e, g);
	lb_add_member(m, name, g);
	return g.value;
}

gb_internal void lb_fill_soa_slice(lbProcedure *p, lbAddr const &slice, lbValue array, i64 count) {
	Type *type = base_type(lb_addr_type(slice));
	i32 column_count = cast(i32)soa_field_count(type);
	for (i32 i = 0; i < column_count; i++) {
		lbValue column = lb_emit_array_epi(p, lb_emit_struct_ep(p, array, i), 0);
		lbValue field  = lb_emit_struct_ep(p, slice.addr, i);
		lb_emit_store(p, field, lb_emit_conv(p, column, type_deref(field.type)));
	}
	lb_emit_store(p, lb_emit_struct_ep(p, slice.addr, column_count), lb_const_int(p->module, t_int, count));
}

// The value of #soa column `column` in the constant element `v` of type `elem`
gb_internal LLVMValueRef lb_const_soa_column_value(lbModule *m, Type *elem, LLVMValueRef v, i32 column) {
	for (;;) {
		Type *t = base_type(elem);
		// the element constant carries llvm padding members; remap the Odin field index
		if (t->kind != Type_Struct) {
			return llvm_const_extract_value(m, v, cast(unsigned)lb_convert_struct_index(m, t, column));
		}
		i32 i = soa_split_column_field(t, &column);
		v = llvm_const_extract_value(m, v, cast(unsigned)lb_convert_struct_index(m, t, i));
		if (!is_soa_split_field(t->Struct.fields[i])) {
			return v;
		}
		elem = t->Struct.fields[i]->type;
	}
}

gb_internal lbValue lb_const_soa_slice(lbModule *m, Type *original_type, ExactValue value, lbConstContext cc, bool is_local) {
	ast_node(cl, CompoundLit, value.value_compound);
	Type *backing_type = cl->soa_backing;
	if (cl->elems.count == 0 || backing_type == nullptr) {
		return lb_const_nil(m, original_type);
	}
	lbValue backing = lb_const_value(m, backing_type, value, cc);
	i64 count = backing_type->Struct.soa_count;

	if (is_local) {
		lbProcedure *p = m->curr_procedure;
		lbAddr array = lb_add_local_generated(p, backing_type, false);
		lb_addr_store(p, array, backing);
		lbAddr slice = lb_add_local_generated(p, original_type, false);
		lb_fill_soa_slice(p, slice, array.addr, count);
		return lb_addr_load(p, slice);
	}

	LLVMValueRef global = lb_add_const_slice_backing(m, backing_type, value, backing, cc);

	Type *type = base_type(original_type);
	isize column_count = soa_field_count(type);
	LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, column_count+1);
	for (isize i = 0; i < column_count; i++) {
		LLVMValueRef indices[3] = {
			llvm_zero(m),
			LLVMConstInt(lb_type(m, t_i32), lb_convert_struct_index(m, backing_type, cast(i32)i), false),
			llvm_zero(m),
		};
		values[i] = LLVMConstInBoundsGEP2(lb_type(m, backing_type), global, indices, 3);
	}
	values[column_count] = LLVMConstInt(lb_type(m, t_int), count, true);

	lbValue res = {};
	res.type  = original_type;
	res.value = llvm_const_named_struct(m, original_type, values, column_count+1);
	return res;
}

gb_internal lbValue lb_const_value(lbModule *m, Type *type, ExactValue value, Type *value_type, lbConstContext cc, Ast *value_expr) {
	if (cc.allow_local) {
		cc.is_rodata = false;
	}

	LLVMContextRef ctx = m->ctx;

	type = default_type(type);
	Type *original_type = type;

	lbValue res = {};
	res.type = original_type;
	while (value.kind == ExactValue_Variant &&
	       (value.variant_type == nullptr || are_types_identical(value.variant_type, original_type))) {
		value = value.value_variant->tav.value();
	}
	if (!is_type_bit_field(original_type)) {
		type = core_type(type);
		value = convert_exact_value_for_type(value, type);
	}

	bool is_local = cc.allow_local && m->curr_procedure != nullptr;


	// A union constant needs a payload this backend can build, and the checker pins
	// `variant_type` even for variants it cannot (`any` needs a backing global and a typeid),
	// so ask the same question the aggregate constant paths ask.
	if (is_type_union(type) && (is_type_union_constantable(type) ||
	    (value.variant_type != nullptr && elem_type_can_be_constant(value.variant_type)))) {
		Type *bt = base_type(type);
		GB_ASSERT(bt->kind == Type_Union);
		if (bt->Union.variants.count == 0) {
			return lb_const_nil(m, original_type);
		}

		if (value.variant_type != nullptr || value_type == nullptr) {
			value_type = value.variant_type;
		}
		if (value_type == nullptr &&
			value.kind == ExactValue_Integer &&
			big_int_cmp_zero(&value.value_integer) == 0) {
			return lb_const_nil(m, original_type);
		}
		Ast *variant_expr = nullptr;
		switch (value.kind) {
		case ExactValue_Invalid:
			// the zero value of a variant, e.g. a field omitted from a constant compound literal
			if (value_type == nullptr || are_types_identical(value_type, original_type)) {
				return lb_const_nil(m, original_type);
			}
			break;

		case ExactValue_Compound: {
			ast_node(cl, CompoundLit, value.value_compound);
			if (value_type == nullptr || are_types_identical(value_type, original_type)) {
				GB_ASSERT(cl->elems.count == 0);
				return lb_const_nil(m, original_type);
			}
			break;
		}
		case ExactValue_Variant:
			variant_expr = value.value_variant;
			if (value_expr == nullptr) {
				value_expr = variant_expr;
			}
			if (value_type == nullptr || are_types_identical(value_type, original_type)) {
				value_type = type_of_expr(variant_expr);
			}
			value = value.value_variant->tav.value();
			break;
		}
		GB_ASSERT_MSG(value_type != nullptr, "%s :: %s", type_to_string(original_type), exact_value_to_string(value));

		if (value_type == t_untyped_nil) {
			return lb_const_nil(m, original_type);
		}

		if (are_types_identical(value_type, original_type)) {
			Ast *source_expr = lb_const_strip_union_source_expr(value_expr, original_type);
			if (source_expr != nullptr) {
				Type *source_type = type_of_expr(source_expr);
				if (source_type != nullptr && !are_types_identical(source_type, original_type)) {
					value_type = source_type;
					value_expr = source_expr;
				}
			}
		}

		while (are_types_identical(value_type, original_type)) {
			if (value.kind == ExactValue_Variant) {
				Ast *source_expr = value.value_variant;
				Type *source_type = type_of_expr(source_expr);
				if (source_type != nullptr && !are_types_identical(source_type, original_type)) {
					value_type = source_type;
					value_expr = source_expr;
					value = source_expr->tav.value();
					break;
				}
			}
			if (value.kind == ExactValue_Compound) {
				ast_node(cl, CompoundLit, value.value_compound);
				if (cl->elems.count == 0) {
					return lb_const_nil(m, original_type);
				}
				value_type = type_of_expr(value.value_compound);
				if (!are_types_identical(value_type, original_type)) {
					break;
				}
			}
			if (value.kind == ExactValue_Invalid) {
				return lb_const_nil(m, original_type);
			}
			GB_PANIC("Constant union source type did not resolve: %s", temp_canonical_string(original_type));
		}

		if (bt->Union.variants.count == 1) {
			Type *t = bt->Union.variants[0];
			GB_ASSERT_MSG(union_variant_index_types_equal(t, value_type), "%s vs %s (kind %s value %s)",
			              temp_canonical_string(t), temp_canonical_string(value_type),
			              exact_value_kind_string[value.kind], exact_value_to_string(value));

			lbValue cv = lb_const_value(m, t, value, value_type, cc, value_expr);
			GB_ASSERT(LLVMIsConstant(cv.value));

			LLVMTypeRef llvm_type = lb_type(m, original_type);

			if (is_type_union_maybe_pointer(type)) {
				LLVMValueRef values[1] = {cv.value};
				res.value = llvm_const_named_struct_internal(m, llvm_type, values, 1);
				res.type = original_type;
				return res;
			} else {
				LLVMValueRef values[4] = {};
				isize value_count = 0;

				// Payload
				values[value_count++] = cv.value;

				unsigned tag_value = 1;
				if (bt->Union.kind == UnionType_no_nil) {
					tag_value = 0;
				}

				// Tag
				values[value_count++] = LLVMConstInt(LLVMStructGetTypeAtIndex(llvm_type, 1), tag_value, false);;

				if (LLVMCountStructElementTypes(llvm_type) > 2) {
					GB_ASSERT(LLVMCountStructElementTypes(llvm_type) == 3);
					// Padding
					values[value_count++] = LLVMConstNull(LLVMStructGetTypeAtIndex(llvm_type, 2));
				}

				res.value = llvm_const_named_struct_internal(m, llvm_type, values, value_count);
				res.type = original_type;
				return res;
			}
		} else {
			// NOTE(korvahkh): forces calculation of variant_block_size
			type_size_of(bt);
			i64 block_size = bt->Union.variant_block_size;

			lbValue cv = lb_const_value(m, value_type, value, value_type, cc, value_expr);
			Type *variant_type = cv.type;

			LLVMValueRef values[4] = {};
			unsigned value_count = 0;

			LLVMTypeRef llvm_type = lb_type(m, original_type);
			LLVMTypeRef payload_type = LLVMStructGetTypeAtIndex(llvm_type, 0);
				if (LLVMTypeOf(cv.value) != payload_type) {
					cv.value = llvm_const_pad_to_size(m, cv.value, payload_type);
			}
			values[value_count++] = cv.value;

			Type *tag_type = union_tag_type(bt);
			LLVMTypeRef llvm_tag_type = lb_type(m, tag_type);
			i64 tag_index = union_variant_index_checked(bt, variant_type);
			GB_ASSERT(tag_index >= 0);
			values[value_count++] = LLVMConstInt(llvm_tag_type, tag_index, false);
			i64 used_size = block_size + type_size_of(tag_type);
			i64 union_size = type_size_of(bt);
			i64 padding = union_size - used_size;
			if (padding > 0) {
				LLVMTypeRef padding_type = lb_type_padding_filler(m, padding, 1);
				values[value_count++] = LLVMConstNull(padding_type);
			}

			res.value = llvm_const_named_struct_internal(m, lb_type(m, original_type), values, value_count);
			return res;
		}
	}

	if (value.kind == ExactValue_Procedure) {
		lbValue res = {};
		for (;;) {
			Ast *expr = unparen_expr(value.value_procedure);
			GB_ASSERT(expr != nullptr);
			if (expr->kind == Ast_ProcLit) {
				res = lb_generate_anonymous_proc_lit(m, expr);
				break;
			}
			Entity *e = entity_from_expr(expr);
			GB_ASSERT(e != nullptr);
			if (e->kind != Entity_Constant) {
				res = lb_find_procedure_value_from_entity(m, e);
				break;
			}
			value = e->Constant.value;
			GB_ASSERT(value.kind == ExactValue_Procedure);
		}
		if (res.value == nullptr) {
			// This is an unspecialized polymorphic procedure, return nil or dummy value
			return lb_const_nil(m, original_type);
		}
		GB_ASSERT(LLVMGetValueKind(res.value) == LLVMFunctionValueKind);

		if (LLVMGetIntrinsicID(res.value) == 0) {
			// NOTE(bill): do not cast intrinsics as they are not really procedures that can be casted
			res.value = LLVMConstPointerCast(res.value, lb_type(m, res.type));
		}
		return res;
	}

	// NOTE(bill): This has to be done AFTER the union stuff
	if (value.kind == ExactValue_Invalid) {
		return lb_const_nil(m, original_type);
	}


	if (value.kind == ExactValue_Typeid) {
		return lb_typeid(m, value.value_typeid);
	}

	if (value.kind == ExactValue_Compound) {
		ast_node(cl, CompoundLit, value.value_compound);
		if (cl->elems.count == 0) {
			return lb_const_nil(m, original_type);
		}
	}


	// GB_ASSERT_MSG(is_type_typed(type), "%s", type_to_string(type));

	if (is_type_slice(type)) {
		if (value.kind == ExactValue_String) {
			GB_ASSERT(is_type_slice(type));
			res.value = lb_find_or_add_entity_string_byte_slice_with_type(m, value.value_string, original_type, cc.link_section.len > 0).value;
			return res;
		} else if (value.kind == ExactValue_String16) {
			GB_ASSERT(is_type_slice(type));
			res.value = lb_find_or_add_entity_string16_slice_with_type(m, value.value_string16, original_type, cc.link_section.len > 0).value;
			return res;
		} else {
			ast_node(cl, CompoundLit, value.value_compound);

			isize count = cl->elems.count;
			if (count == 0) {
				return lb_const_nil(m, type);
			}
			count = gb_max(cast(isize)cl->max_count, count);
			Type *elem = base_type(type)->Slice.elem;
			Type *t = alloc_type_array(elem, count);
			lbValue backing_array = lb_const_value(m, t, value, value_type, cc, value_expr);

			LLVMValueRef array_data = nullptr;


			if (is_local) {
				// NOTE(bill, 2020-06-08): This is a bit of a hack but a "constant" slice needs
				// its backing data on the stack
				lbProcedure *p = m->curr_procedure;
				LLVMTypeRef llvm_type = lb_type(m, t);

				unsigned alignment = cast(unsigned)gb_max(type_align_of(t), 16);


				bool do_local_copy = false;
				if (do_local_copy) {
					array_data = llvm_alloca(p, llvm_type, alignment);

					LLVMValueRef local_copy = llvm_alloca(p, LLVMTypeOf(backing_array.value), alignment);
					LLVMBuildStore(p->builder, backing_array.value, local_copy);

					LLVMBuildMemCpy(p->builder,
					                array_data, alignment,
					                local_copy, alignment,
					                LLVMConstInt(lb_type(m, t_int), type_size_of(t), false)
					);
				} else if (LLVMIsALoadInst(backing_array.value) && LLVMIsAAllocaInst(LLVMGetOperand(backing_array.value, 0)) &&
				           LLVMGetFirstUse(backing_array.value) == nullptr) {
					// NOTE(bill): the backing data was built in a local of its own which the slice uses rather than a copy of it
					array_data = LLVMGetOperand(backing_array.value, 0);
					LLVMSetAlignment(array_data, gb_max(LLVMGetAlignment(array_data), alignment));
					LLVMInstructionEraseFromParent(backing_array.value);
				} else {
					array_data = llvm_alloca(p, LLVMTypeOf(backing_array.value), alignment);
					lb_emit_store(p, {array_data, alloc_type_pointer(t)}, backing_array);

					array_data = LLVMBuildPointerCast(p->builder, array_data, LLVMPointerType(llvm_type, 0), "");
				}


				{
					LLVMValueRef indices[2] = {llvm_zero(m), llvm_zero(m)};
					LLVMValueRef ptr = LLVMBuildInBoundsGEP2(p->builder, llvm_type, array_data, indices, 2, "");
					LLVMValueRef len = LLVMConstInt(lb_type(m, t_int), count, true);

					lbAddr slice = lb_add_local_generated(p, original_type, false);
					map_set(&m->exact_value_compound_literal_addr_map, value.value_compound, slice);

					lb_fill_slice(p, slice, {ptr, alloc_type_pointer(elem)}, {len, t_int});
					return lb_addr_load(p, slice);
				}
			} else {
				LLVMValueRef ptr = lb_add_const_slice_backing(m, t, value, backing_array, cc);
				LLVMValueRef len = LLVMConstInt(lb_type(m, t_int), count, true);

				res.value = llvm_const_slice_with_type(m, original_type, ptr, len);
				return res;
			}


		}
	} else if (is_type_rune_array(type) && value.kind == ExactValue_String && !is_type_u8(core_array_type(type))) {
		i64 count  = type->Array.count;
		Type *elem = type->Array.elem;
		LLVMTypeRef et = lb_type(m, elem);

		Rune rune;
		isize offset = 0;
		isize width = 1;
		String s = value.value_string;

		Rune *runes = gb_alloc_array(temporary_allocator(), Rune, cast(isize)count);

		for (i64 i = 0; i < count && offset < s.len; i++) {
			width = utf8_decode(s.text+offset, s.len-offset, &rune);
			offset += width;

			runes[i] = rune;
		}
		GB_ASSERT(offset == s.len);

	#if LLVM_VERSION_MAJOR >= 21
		res.value = LLVMConstDataArray(et, cast(char const *)runes, cast(size_t)count*gb_size_of(Rune));
	#else
		LLVMValueRef *elems = gb_alloc_array(permanent_allocator(), LLVMValueRef, cast(isize)count);
		for (i64 i = 0; i < count; i++) {
			elems[i] = LLVMConstInt(et, runes[i], true);
		}
		res.value = llvm_const_array(m, et, elems, cast(unsigned)count);
	#endif
		return res;
	} else if (is_type_u16_array(type) && (value.kind == ExactValue_String || value.kind == ExactValue_String16) && !is_type_u8(core_array_type(type))) {
		i64 count  = type->Array.count;
		Type *elem = type->Array.elem;
		LLVMTypeRef et = lb_type(m, elem);

		String16 s = {};
		if (value.kind == ExactValue_String16) {
			s = value.value_string16;
		} else {
			s = string_to_string16(temporary_allocator(), value.value_string);
		}

	#if LLVM_VERSION_MAJOR >= 21
		res.value = LLVMConstDataArray(et, cast(char const *)s.text, cast(size_t)count*gb_size_of(u16));
	#else
		LLVMValueRef *elems = gb_alloc_array(permanent_allocator(), LLVMValueRef, cast(isize)count);

		for (isize i = 0; i < s.len; i++) {
			elems[i] = LLVMConstInt(et, s.text[i], false);

		}

		res.value = llvm_const_array(m, et, elems, cast(unsigned)count);
	#endif
		return res;
	} else if (is_type_u8_array(type) && value.kind == ExactValue_String) {
		GB_ASSERT(type->Array.count == value.value_string.len);
		LLVMValueRef data = LLVMConstStringInContext(ctx,
			cast(char const *)value.value_string.text,
			cast(unsigned)value.value_string.len,
			true /*DontNullTerminate*/);
		res.value = data;
		return res;
	} else if ((is_type_array(type) || is_type_enumerated_array(type)) &&
		value.kind != ExactValue_Invalid &&
		value.kind != ExactValue_Compound) {

		lb_const_array_spread(m, cc, type, value, &res, value_type, value_expr);
		return res;
	} else if (is_type_matrix(type) &&
		value.kind != ExactValue_Invalid &&
		value.kind != ExactValue_Compound) {
		i64 row = type->Matrix.row_count;
		i64 column = type->Matrix.column_count;
		GB_ASSERT(row == column);

		Type *elem = type->Matrix.elem;

		lbValue single_elem = lb_const_value(m, elem, value, value_type, cc, value_expr);
		single_elem.value = llvm_const_cast(m, single_elem.value, lb_type(m, elem), /*failure_*/nullptr);

		i64 total_elem_count = matrix_type_total_internal_elems(type);
		LLVMValueRef *elems = gb_alloc_array(permanent_allocator(), LLVMValueRef, cast(isize)total_elem_count);
		for (i64 i = 0; i < row; i++) {
			elems[matrix_indices_to_offset(type, i, i)] = single_elem.value;
		}
		for (i64 i = 0; i < total_elem_count; i++) {
			if (elems[i] == nullptr) {
				elems[i] = LLVMConstNull(lb_type(m, elem));
			}
		}

		res.value = LLVMConstArray(lb_type(m, elem), elems, cast(unsigned)total_elem_count);
		return res;
	} else if (is_type_simd_vector(type) &&
		value.kind != ExactValue_Invalid &&
		value.kind != ExactValue_Compound) {
		i64 count = type->SimdVector.count;
		Type *elem = type->SimdVector.elem;

		lbValue single_elem = lb_const_value(m, elem, value, value_type, cc, value_expr);
		single_elem.value = llvm_const_cast(m, single_elem.value, lb_type(m, elem), /*failure_*/nullptr);

		LLVMValueRef *elems = gb_alloc_array(permanent_allocator(), LLVMValueRef, count);
		for (i64 i = 0; i < count; i++) {
			elems[i] = single_elem.value;
		}

		res.value = LLVMConstVector(elems, cast(unsigned)count);
		return res;
	}

	switch (value.kind) {
	case ExactValue_Invalid:
		res.value = LLVMConstNull(lb_type(m, original_type));
		return res;
	case ExactValue_Bool:
		res.value = LLVMConstInt(lb_type(m, original_type), value.value_bool, false);
		return res;
	case ExactValue_String:
		{
			bool custom_link_section = cc.link_section.len > 0;

			LLVMValueRef ptr = nullptr;
			lbValue res = {};
			res.type = default_type(original_type);

			isize len = value.value_string.len;

			if (is_type_string16(res.type) || is_type_cstring16(res.type)) {
				String16 s16 = string_to_string16(permanent_allocator(), value.value_string);
				len = s16.len;
				ptr = lb_find_or_add_entity_string16_ptr(m, s16, custom_link_section);
			} else {
				ptr = lb_find_or_add_entity_string_ptr(m, value.value_string, custom_link_section);
			}

			if (custom_link_section) {
				LLVMSetSection(ptr, alloc_cstring(permanent_allocator(), cc.link_section));
			}

			if (is_type_cstring(res.type) || is_type_cstring16(res.type)) {
				res.value = ptr;
			} else {
				if (len == 0) {
					if (is_type_string16(res.type)) {
						ptr = LLVMConstNull(lb_type(m, t_u16_ptr));
					} else {
						ptr = LLVMConstNull(lb_type(m, t_u8_ptr));
					}
				}
				LLVMValueRef str_len = LLVMConstInt(lb_type(m, t_int), len, true);
				GB_ASSERT(is_type_string(original_type));

				if (is_type_string16(res.type)) {
					res.value = llvm_const_string16_internal(m, original_type, ptr, str_len);
				} else {
					res.value = llvm_const_string_internal(m, original_type, ptr, str_len);
				}
			}

			return res;
		}

	case ExactValue_String16:
		{
			GB_ASSERT(is_type_string16(res.type) || is_type_cstring16(res.type));

			bool custom_link_section = cc.link_section.len > 0;

			LLVMValueRef ptr = lb_find_or_add_entity_string16_ptr(m, value.value_string16, custom_link_section);
			lbValue res = {};
			res.type = default_type(original_type);

			if (custom_link_section) {
				LLVMSetSection(ptr, alloc_cstring(permanent_allocator(), cc.link_section));
			}

			if (is_type_cstring16(res.type)) {
				res.value = ptr;
			} else {
				if (value.value_string16.len == 0) {
					ptr = LLVMConstNull(lb_type(m, t_u8_ptr));
				}
				LLVMValueRef str_len = LLVMConstInt(lb_type(m, t_int), value.value_string16.len, true);
				GB_ASSERT(is_type_string(original_type));

				res.value = llvm_const_string16_internal(m, original_type, ptr, str_len);
			}

			return res;
		}


	case ExactValue_Integer:
		// a closure is a 2-word aggregate, not an integer-castable pointer; only bare procs are.
		if (is_type_pointer(type) || is_type_multi_pointer(type) || (is_type_proc(type) && !is_type_closure(type))) {
			LLVMTypeRef t = lb_type(m, original_type);
			LLVMValueRef i = lb_big_int_to_llvm(m, t_uintptr, &value.value_integer);
			res.value = LLVMConstIntToPtr(i, t);
		} else {
			res.value = lb_big_int_to_llvm(m, original_type, &value.value_integer);
		}
		return res;
	case ExactValue_Rational:
		// Round the exact rational to the target float once, then emit as a float constant.
		value = exact_value_to_float(value);
		/*fallthrough*/
	case ExactValue_Float:
		if (is_type_different_to_arch_endianness(type) || isnan(value.value_float)) {
			// a float conversion would quieten a signalling NaN, and swapped bits can be one
			switch (type->Basic.kind) {
			case Basic_f16:
			case Basic_f16le:
			case Basic_f16be:
				res.value = lb_const_f16(m, value.value_float, original_type);
				break;
			case Basic_f32:
			case Basic_f32le:
			case Basic_f32be:
				res.value = lb_const_f32(m, value.value_float, original_type);
				break;
			default: {
				u64 u = bit_cast<u64>(value.value_float);
				if (is_type_different_to_arch_endianness(type)) {
					u = gb_endian_swap64(u);
				}
				res.value = LLVMConstBitCast(LLVMConstInt(LLVMInt64TypeInContext(ctx), u, false), lb_type(m, original_type));
			} break;
			}
		} else {
			res.value = LLVMConstReal(lb_type(m, original_type), value.value_float);
		}
		return res;
	case ExactValue_Complex:
		{
			LLVMValueRef values[2] = {};
			switch (8*type_size_of(type)) {
			case 32:
				values[0] = lb_const_f16(m, exact_value_to_f64(value.value_complex->real));
				values[1] = lb_const_f16(m, exact_value_to_f64(value.value_complex->imag));
				break;
			case 64:
				values[0] = lb_const_f32(m, exact_value_to_f64(value.value_complex->real));
				values[1] = lb_const_f32(m, exact_value_to_f64(value.value_complex->imag));
				break;
			case 128:
				values[0] = LLVMConstReal(lb_type(m, t_f64), exact_value_to_f64(value.value_complex->real));
				values[1] = LLVMConstReal(lb_type(m, t_f64), exact_value_to_f64(value.value_complex->imag));
				break;
			}

			res.value = llvm_const_named_struct(m, original_type, values, 2);
			return res;
		}
		break;
	case ExactValue_Quaternion:
		{
			LLVMValueRef values[4] = {};
			switch (8*type_size_of(type)) {
			case 64:
				// @QuaternionLayout
				values[3] = lb_const_f16(m, exact_value_to_f64(value.value_quaternion->real));
				values[0] = lb_const_f16(m, exact_value_to_f64(value.value_quaternion->imag));
				values[1] = lb_const_f16(m, exact_value_to_f64(value.value_quaternion->jmag));
				values[2] = lb_const_f16(m, exact_value_to_f64(value.value_quaternion->kmag));
				break;
			case 128:
				// @QuaternionLayout
				values[3] = lb_const_f32(m, exact_value_to_f64(value.value_quaternion->real));
				values[0] = lb_const_f32(m, exact_value_to_f64(value.value_quaternion->imag));
				values[1] = lb_const_f32(m, exact_value_to_f64(value.value_quaternion->jmag));
				values[2] = lb_const_f32(m, exact_value_to_f64(value.value_quaternion->kmag));
				break;
			case 256:
				// @QuaternionLayout
				values[3] = LLVMConstReal(lb_type(m, t_f64), exact_value_to_f64(value.value_quaternion->real));
				values[0] = LLVMConstReal(lb_type(m, t_f64), exact_value_to_f64(value.value_quaternion->imag));
				values[1] = LLVMConstReal(lb_type(m, t_f64), exact_value_to_f64(value.value_quaternion->jmag));
				values[2] = LLVMConstReal(lb_type(m, t_f64), exact_value_to_f64(value.value_quaternion->kmag));
				break;
			}

			res.value = llvm_const_named_struct(m, original_type, values, 4);
			return res;
		}
		break;

	case ExactValue_Pointer:
		res.value = LLVMConstIntToPtr(LLVMConstInt(lb_type(m, t_uintptr), value.value_pointer, false), lb_type(m, original_type));
		return res;

	case ExactValue_Compound:
		if (value.value_compound != nullptr) {
			Type *literal_type = type_of_expr(value.value_compound);
			if (literal_type != nullptr && !are_types_identical(literal_type, original_type) &&
			    check_is_assignable_to_using_subtype(literal_type, original_type) > 0) {
				return lb_const_value_using_subtype(m, original_type, literal_type, value, cc);
			}
		}
		if (is_type_bit_field(original_type)) {
			return lb_const_value_bit_field(m, original_type, value.value_compound);
		} else if (is_type_slice(type)) {
			return lb_const_value(m, type, value, value_type, cc, value_expr);
		} else if (is_type_soa_struct(type)) {
			GB_ASSERT(type->kind == Type_Struct);
			if (type->Struct.soa_kind == StructSoa_Slice) {
				return lb_const_soa_slice(m, original_type, value, cc, is_local);
			}
			GB_ASSERT(type->Struct.soa_kind == StructSoa_Fixed);
			ast_node(cl, CompoundLit, value.value_compound);
			Type *elem_type = type->Struct.soa_elem;
			isize elem_count = cl->elems.count;
			if (elem_count == 0 || !elem_type_can_be_constant(elem_type)) {
				return lb_const_nil(m, original_type);
			}
			if (cl->elems[0]->kind == Ast_FieldValue) {
				TEMPORARY_ALLOCATOR_GUARD();

				// TODO(bill): This is O(N*M) and will be quite slow; it should probably be sorted before hand

				isize elem_count = cast(isize)type->Struct.soa_count;

				LLVMValueRef *aos_values = gb_alloc_array(temporary_allocator(), LLVMValueRef, elem_count);

				isize value_index = 0;
				for (i64 i = 0; i < elem_count; i++) {
					bool found = false;

					for (isize j = 0; j < cl->elems.count; j++) {
						Ast *elem = cl->elems[j];
						ast_node(fv, FieldValue, elem);
						if (is_ast_range(fv->field)) {
							ast_node(ie, BinaryExpr, fv->field);
							TypeAndValue lo_tav = type_and_value_of_expr(ie->left);
							TypeAndValue hi_tav = type_and_value_of_expr(ie->right);
							GB_ASSERT(lo_tav.mode == Addressing_Constant);
							GB_ASSERT(hi_tav.mode == Addressing_Constant);

							TokenKind op = ie->op.kind;
							i64 lo = exact_value_to_i64(lo_tav.value);
							i64 hi = exact_value_to_i64(hi_tav.value);
							if (op != Token_RangeHalf) {
								hi += 1;
							}
							if (lo == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								for (i64 k = lo; k < hi; k++) {
									aos_values[value_index++] = val;
								}

								found = true;
								i += (hi-lo-1);
								break;
							}
						} else {
							TypeAndValue index_tav = type_and_value_of_expr(fv->field);
							GB_ASSERT(index_tav.mode == Addressing_Constant);
							i64 index = exact_value_to_i64(index_tav.value);
							if (index == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								aos_values[value_index++] = val;
								found = true;
								break;
							}
						}
					}

					if (!found) {
						aos_values[value_index++] = nullptr;
					}
				}


				isize field_count = type->Struct.fields.count;
				LLVMValueRef *soa_values = gb_alloc_array(temporary_allocator(), LLVMValueRef, field_count);

				for (isize i = 0; i < field_count; i++) {
					TEMPORARY_ALLOCATOR_GUARD();

					LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, elem_count);

					Entity *f = type->Struct.fields[i];
					Type *array_type = f->type;
					GB_ASSERT(array_type->kind == Type_Array);
					Type *field_type = array_type->Array.elem;

					for (isize j = 0; j < elem_count; j++) {
						LLVMValueRef v = aos_values[j];
						if (v != nullptr) {
							values[j] = lb_const_soa_column_value(m, elem_type, v, cast(i32)i);
						} else {
							values[j] = LLVMConstNull(lb_type(m, field_type));
						}
					}

					soa_values[i] = lb_build_constant_array_values(m, array_type, field_type, elem_count, values, cc);
				}

				res.value = llvm_const_named_struct(m, type, soa_values, field_count);
				return res;
			} else {
				GB_ASSERT_MSG(elem_count == type->Struct.soa_count, "%td != %td", elem_count, type->Struct.soa_count);

				TEMPORARY_ALLOCATOR_GUARD();

				isize elem_count = cast(isize)type->Struct.soa_count;

				LLVMValueRef *aos_values = gb_alloc_array(temporary_allocator(), LLVMValueRef, elem_count);

				for (isize i = 0; i < elem_count; i++) {
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);
					GB_ASSERT(tav.mode != Addressing_Invalid);
					aos_values[i] = lb_const_value(m, elem_type, tav.value, tav.type, cc, cl->elems[i]).value;
				}
				for (isize i = elem_count; i < type->Struct.soa_count; i++) {
					aos_values[i] = nullptr;
				}

				isize field_count = type->Struct.fields.count;
				LLVMValueRef *soa_values = gb_alloc_array(temporary_allocator(), LLVMValueRef, field_count);

				for (isize i = 0; i < field_count; i++) {
					TEMPORARY_ALLOCATOR_GUARD();

					LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, elem_count);

					Entity *f = type->Struct.fields[i];
					Type *array_type = f->type;
					GB_ASSERT(array_type->kind == Type_Array);
					Type *field_type = array_type->Array.elem;

					for (isize j = 0; j < elem_count; j++) {
						LLVMValueRef v = aos_values[j];
						if (v != nullptr) {
							values[j] = lb_const_soa_column_value(m, elem_type, v, cast(i32)i);
						} else {
							values[j] = LLVMConstNull(lb_type(m, field_type));
						}
					}

					soa_values[i] = lb_build_constant_array_values(m, array_type, field_type, elem_count, values, cc);
				}

				res.value = llvm_const_named_struct(m, type, soa_values, field_count);
				return res;
			}
		} else if (is_type_array(type)) {
			ast_node(cl, CompoundLit, value.value_compound);
			Type *elem_type = type->Array.elem;
			isize elem_count = cl->elems.count;
			if (elem_count == 0 || !elem_type_can_be_constant(elem_type)) {
				return lb_const_nil(m, original_type);
			}
			if (lb_const_value_is_broadcast(elem_type, value.value_compound->tav.type)) {
				// Compound is of array item type; expand its value to all items in array.
				LLVMValueRef* values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)type->Array.count);

				for (isize i = 0; i < type->Array.count; i++) {
					values[i] = lb_const_value(m, elem_type, value, value.value_compound->tav.type, cc, value.value_compound).value;
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)type->Array.count, values, cc);
				return res;
			} else if (cl->elems[0]->kind == Ast_FieldValue) {
				// TODO(bill): This is O(N*M) and will be quite slow; it should probably be sorted before hand
				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)type->Array.count);

				isize value_index = 0;
				for (i64 i = 0; i < type->Array.count; i++) {
					bool found = false;

					for (isize j = 0; j < elem_count; j++) {
						Ast *elem = cl->elems[j];
						ast_node(fv, FieldValue, elem);
						if (is_ast_range(fv->field)) {
							ast_node(ie, BinaryExpr, fv->field);
							TypeAndValue lo_tav = type_and_value_of_expr(ie->left);
							TypeAndValue hi_tav = type_and_value_of_expr(ie->right);
							GB_ASSERT(lo_tav.mode == Addressing_Constant);
							GB_ASSERT(hi_tav.mode == Addressing_Constant);

							TokenKind op = ie->op.kind;
							i64 lo = exact_value_to_i64(lo_tav.value);
							i64 hi = exact_value_to_i64(hi_tav.value);
							if (op != Token_RangeHalf) {
								hi += 1;
							}
							if (lo == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								for (i64 k = lo; k < hi; k++) {
									values[value_index++] = val;
								}

								found = true;
								i += (hi-lo-1);
								break;
							}
						} else {
							TypeAndValue index_tav = type_and_value_of_expr(fv->field);
							GB_ASSERT(index_tav.mode == Addressing_Constant);
							i64 index = exact_value_to_i64(index_tav.value);
							if (index == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								values[value_index++] = val;
								found = true;
								break;
							}
						}
					}

					if (!found) {
						values[value_index++] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)type->Array.count, values, cc);
				return res;
			} else {
				// Assume that compound value is an array literal
				GB_ASSERT_MSG(elem_count <= type->Array.count, "%td <= %td", elem_count, type->Array.count);

				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)type->Array.count);

				isize elem_index = 0;
				for (isize i = 0; i < elem_count; i++) {
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);
					GB_ASSERT(tav.mode != Addressing_Invalid);
					if (is_type_tuple(tav.type)) {
						elem_index += tav.type->Tuple.variables.count;
					} else {
						values[elem_index++] = lb_const_value(m, elem_type, tav.value, tav.type, cc, cl->elems[i]).value;
					}
				}
				for (isize i = 0; i < type->Array.count; i++) {
					if (values[i] == nullptr) {
						values[i] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)type->Array.count, values, cc);
				return res;
			}
		} else if (is_type_enumerated_array(type)) {
			ast_node(cl, CompoundLit, value.value_compound);
			Type *elem_type = type->EnumeratedArray.elem;
			isize elem_count = cl->elems.count;
			if (elem_count == 0 || !elem_type_can_be_constant(elem_type)) {
				return lb_const_nil(m, original_type);
			}
			if (cl->elems[0]->kind == Ast_FieldValue) {
				// TODO(bill): This is O(N*M) and will be quite slow; it should probably be sorted before hand
				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)type->EnumeratedArray.count);

				isize value_index = 0;

				i64 total_lo = exact_value_to_i64(*type->EnumeratedArray.min_value);
				i64 total_hi = exact_value_to_i64(*type->EnumeratedArray.max_value);

				for (i64 i = total_lo; i <= total_hi; i++) {
					bool found = false;

					for (isize j = 0; j < elem_count; j++) {
						Ast *elem = cl->elems[j];
						ast_node(fv, FieldValue, elem);
						if (is_ast_range(fv->field)) {
							ast_node(ie, BinaryExpr, fv->field);
							TypeAndValue lo_tav = type_and_value_of_expr(ie->left);
							TypeAndValue hi_tav = type_and_value_of_expr(ie->right);
							GB_ASSERT(lo_tav.mode == Addressing_Constant);
							GB_ASSERT(hi_tav.mode == Addressing_Constant);

							TokenKind op = ie->op.kind;
							i64 lo = exact_value_to_i64(lo_tav.value);
							i64 hi = exact_value_to_i64(hi_tav.value);
							if (op != Token_RangeHalf) {
								hi += 1;
							}
							if (lo == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								for (i64 k = lo; k < hi; k++) {
									values[value_index++] = val;
								}

								found = true;
								i += (hi-lo-1);
								break;
							}
						} else {
							TypeAndValue index_tav = type_and_value_of_expr(fv->field);
							GB_ASSERT(index_tav.mode == Addressing_Constant);
							i64 index = exact_value_to_i64(index_tav.value);
							if (index == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								values[value_index++] = val;
								found = true;
								break;
							}
						}
					}

					if (!found) {
						values[value_index++] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)type->EnumeratedArray.count, values, cc);
				return res;
			} else {
				// Assume that compound value is an array literal
				GB_ASSERT_MSG(elem_count <= type->EnumeratedArray.count, "%td <= %td", elem_count, type->EnumeratedArray.count);

				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)type->EnumeratedArray.count);

				isize elem_index = 0;
				for (isize i = 0; i < elem_count; i++) {
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);
					GB_ASSERT(tav.mode != Addressing_Invalid);
					if (is_type_tuple(tav.type)) {
						elem_index += tav.type->Tuple.variables.count;
					} else {
						values[elem_index++] = lb_const_value(m, elem_type, tav.value, tav.type, cc, cl->elems[i]).value;
					}
				}
				for (isize i = 0; i < type->EnumeratedArray.count; i++) {
					if (values[i] == nullptr) {
						values[i] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)type->EnumeratedArray.count, values, cc);
				return res;
			}
		} else if (is_type_fixed_capacity_dynamic_array(type)) {
			ast_node(cl, CompoundLit, value.value_compound);
			Type *elem_type = type->FixedCapacityDynamicArray.elem;
			i64 capacity = type->FixedCapacityDynamicArray.capacity;
			isize elem_count = cl->elems.count;
			if (elem_count == 0 || !elem_type_can_be_constant(elem_type)) {
				return lb_const_nil(m, original_type);
			}
			if (cl->elems[0]->kind == Ast_FieldValue) {
				// TODO(bill): This is O(N*M) and will be quite slow; it should probably be sorted before hand
				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)capacity);

				i64 max_index = -1;
				isize value_index = 0;
				for (i64 i = 0; i < capacity; i++) {
					bool found = false;

					for (isize j = 0; j < elem_count; j++) {
						Ast *elem = cl->elems[j];
						ast_node(fv, FieldValue, elem);
						if (is_ast_range(fv->field)) {
							ast_node(ie, BinaryExpr, fv->field);
							TypeAndValue lo_tav = type_and_value_of_expr(ie->left);
							TypeAndValue hi_tav = type_and_value_of_expr(ie->right);
							GB_ASSERT(lo_tav.mode == Addressing_Constant);
							GB_ASSERT(hi_tav.mode == Addressing_Constant);

							TokenKind op = ie->op.kind;
							i64 lo = exact_value_to_i64(lo_tav.value);
							i64 hi = exact_value_to_i64(hi_tav.value);
							if (op != Token_RangeHalf) {
								hi += 1;
							}
							max_index = gb_max(max_index, hi-1);

							if (lo == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								for (i64 k = lo; k < hi; k++) {
									values[value_index++] = val;
								}

								found = true;
								i += (hi-lo-1);
								break;
							}
						} else {
							TypeAndValue index_tav = type_and_value_of_expr(fv->field);
							GB_ASSERT(index_tav.mode == Addressing_Constant);
							i64 index = exact_value_to_i64(index_tav.value);

							max_index = gb_max(max_index, index);

							if (index == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								values[value_index++] = val;
								found = true;
								break;
							}
						}
					}

					if (!found) {
						values[value_index++] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				i64 count = max_index+1;
				GB_ASSERT(0 < count);
				GB_ASSERT(count <= capacity);

				res.value = lb_fill_fixed_capacity_dynamic_array(m, count, original_type, values, cc);
				return res;
			} else if (are_types_identical(value.value_compound->tav.type, elem_type)) {
				// Compound is of array item type; expand its value to all items in array.
				LLVMValueRef* values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)capacity);

				for (isize i = 0; i < capacity; i++) {
					values[i] = lb_const_value(m, elem_type, value, value.value_compound->tav.type, cc, value.value_compound).value;
				}

				res.value = lb_fill_fixed_capacity_dynamic_array(m, capacity, original_type, values, cc);
				return res;
			} else {
				// Assume that compound value is an array literal
				GB_ASSERT_MSG(elem_count <= capacity, "%td <= %td", elem_count, capacity);

				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)capacity);

				isize elem_index = 0;
				for (isize i = 0; i < elem_count; i++) {
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);
					GB_ASSERT(tav.mode != Addressing_Invalid);
					if (is_type_tuple(tav.type)) {
						elem_index += tav.type->Tuple.variables.count;
					} else {
						values[elem_index++] = lb_const_value(m, elem_type, tav.value, tav.type, cc, cl->elems[i]).value;
					}
				}
				for (isize i = 0; i < capacity; i++) {
					if (values[i] == nullptr) {
						values[i] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_fill_fixed_capacity_dynamic_array(m, elem_index, original_type, values, cc);
				return res;
			}
		} else if (is_type_simd_vector(type)) {
			ast_node(cl, CompoundLit, value.value_compound);

			Type *elem_type = type->SimdVector.elem;
			isize elem_count = cl->elems.count;
			if (elem_count == 0) {
				return lb_const_nil(m, original_type);
			}
			GB_ASSERT(elem_type_can_be_constant(elem_type));
			isize total_elem_count = cast(isize)type->SimdVector.count;
			LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, total_elem_count);

			if (cl->elems[0]->kind == Ast_FieldValue) {
				// TODO(bill): This is O(N*M) and will be quite slow; it should probably be sorted before hand
				isize value_index = 0;
				for (i64 i = 0; i < total_elem_count; i++) {
					bool found = false;

					for (isize j = 0; j < elem_count; j++) {
						Ast *elem = cl->elems[j];
						ast_node(fv, FieldValue, elem);
						if (is_ast_range(fv->field)) {
							ast_node(ie, BinaryExpr, fv->field);
							TypeAndValue lo_tav = type_and_value_of_expr(ie->left);
							TypeAndValue hi_tav = type_and_value_of_expr(ie->right);
							GB_ASSERT(lo_tav.mode == Addressing_Constant);
							GB_ASSERT(hi_tav.mode == Addressing_Constant);

							TokenKind op = ie->op.kind;
							i64 lo = exact_value_to_i64(lo_tav.value);
							i64 hi = exact_value_to_i64(hi_tav.value);
							if (op != Token_RangeHalf) {
								hi += 1;
							}
							if (lo == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								for (i64 k = lo; k < hi; k++) {
									values[value_index++] = val;
								}

								found = true;
								i += (hi-lo-1);
								break;
							}
						} else {
							TypeAndValue index_tav = type_and_value_of_expr(fv->field);
							GB_ASSERT(index_tav.mode == Addressing_Constant);
							i64 index = exact_value_to_i64(index_tav.value);
							if (index == i) {
								TypeAndValue tav = type_and_value_of_expr(fv->value);
								LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
								values[value_index++] = val;
								found = true;
								break;
							}
						}
					}

					if (!found) {
						values[value_index++] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = LLVMConstVector(values, cast(unsigned)total_elem_count);
				return res;
			} else {
				isize elem_index = 0;
				for (isize i = 0; i < elem_count; i++) {
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);
					GB_ASSERT(tav.mode != Addressing_Invalid);
					if (is_type_tuple(tav.type)) {
						elem_index += tav.type->Tuple.variables.count;
					} else {
						values[elem_index++] = lb_const_value(m, elem_type, tav.value, tav.type, cc, cl->elems[i]).value;
					}
				}
				LLVMTypeRef et = lb_type(m, elem_type);

				for (isize i = 0; i < total_elem_count; i++) {
					if (values[i] == nullptr) {
						values[i] = LLVMConstNull(et);
					}
				}
				for (isize i = 0; i < total_elem_count; i++) {
					values[i] = llvm_const_cast(m, values[i], et, /*failure_*/nullptr);
				}

				res.value = LLVMConstVector(values, cast(unsigned)total_elem_count);
				return res;
			}
		} else if (is_type_struct(type)) {
			ast_node(cl, CompoundLit, value.value_compound);

			if (cl->elems.count == 0) {
				return lb_const_nil(m, original_type);
			}

			if (is_type_raw_union(type)) {
				if (is_type_raw_union_constantable(type)) {
					GB_ASSERT(cl->elems.count == 1);
					GB_ASSERT(cl->elems[0]->kind == Ast_FieldValue);
					ast_node(fv, FieldValue, cl->elems[0]);
					Entity *f = entity_of_node(fv->field);

					TypeAndValue tav = type_and_value_of_expr(fv->value);
					if (tav.value.kind != ExactValue_Invalid) {
						lbValue value = lb_const_value(m, f->type, tav.value, tav.type, cc, fv->value);

						LLVMValueRef values[2];
						unsigned value_count = 0;

						values[value_count++] = value.value;

						i64 union_alignment = type_align_of(type);
						i64 value_alignment = type_align_of(f->type);
						i64 alignment = gb_max(gb_min(value_alignment, union_alignment), 1);

						i64 union_size = type_size_of(type);
						i64 value_size = lb_sizeof(LLVMTypeOf(value.value));
						i64 padding = union_size-value_size;
						if (padding > 0) {
							LLVMTypeRef padding_type = lb_type_padding_filler(m, padding, alignment);
							values[value_count++] = LLVMConstNull(padding_type);
						}

						LLVMValueRef res = LLVMConstStructInContext(m->ctx, values, value_count, /*packed*/padding > 0);

						return {res, original_type};
					}

				}
				return lb_const_nil(m, original_type);
			}

			LLVMTypeRef struct_type = lb_type(m, original_type);

			auto field_remapping = lb_get_struct_remapping(m, type);
			unsigned value_count = LLVMCountStructElementTypes(struct_type);

			LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, value_count);
			bool *visited = gb_alloc_array(temporary_allocator(), bool, value_count);

			if (cl->elems[0]->kind == Ast_FieldValue) {
				for (Ast *elem : cl->elems) {
					ast_node(fv, FieldValue, elem);
					TypeAndValue tav = type_and_value_of_expr(fv->value);
					GB_ASSERT(tav.mode != Addressing_Invalid);

					Selection sel = lookup_field_value(type, fv->field, false);
					GB_ASSERT(!sel.indirect);
					GB_ASSERT(sel.index.count == 1);

					Entity *f = type->Struct.fields[sel.index[0]];
					i32 index = field_remapping[f->Variable.field_index];
					if (elem_type_can_be_constant(f->type)) {
						lbValue value = lb_const_value(m, f->type, tav.value, tav.type, cc, fv->value);
						LLVMTypeRef value_type = LLVMTypeOf(value.value);
						GB_ASSERT_MSG(lb_sizeof(value_type) == type_size_of(f->type), "%s vs %s", LLVMPrintTypeToString(value_type), type_to_string(f->type));
						values[index]  = value.value;
						visited[index] = true;
					}
				}
			} else {
				isize multiple_return_offset = 0;
				for_array(i, cl->elems) {
					Entity *f = type->Struct.fields[i+multiple_return_offset];
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);

					if (is_type_tuple(tav.type)){
						multiple_return_offset += tav.type->Tuple.variables.count-1;
					}

					i32 index = field_remapping[f->Variable.field_index];


					if (elem_type_can_be_constant(f->type)) {
						lbValue value = lb_const_value(m, f->type, tav.value, tav.type, cc, cl->elems[i]);
						LLVMTypeRef value_type = LLVMTypeOf(value.value);
						isize lb_sizeof_value_type = lb_sizeof(value_type);
						isize type_size_of_f_type =  type_size_of(f->type);
						GB_ASSERT_MSG(lb_sizeof_value_type ==type_size_of_f_type, "%s vs %s", LLVMPrintTypeToString(value_type), type_to_string(f->type));
						values[index]  = value.value;
						visited[index] = true;
					}
				}
			}

			for (isize i = 0; i < value_count; i++) {
				if (!visited[i]) {
					GB_ASSERT(values[i] == nullptr);
					LLVMTypeRef type = LLVMStructGetTypeAtIndex(struct_type, cast(unsigned)i);
					values[i] = LLVMConstNull(type);
				}
			}

			bool is_constant = true;

			for (isize i = 0; i < value_count; i++) {
				LLVMValueRef val = values[i];
				if (!LLVMIsConstant(val)) {
					GB_ASSERT(is_local);
					GB_ASSERT(LLVMIsALoadInst(val));
					is_constant = false;
				}
			}

			if (is_constant) {
				res.value = llvm_const_named_struct_internal(m, struct_type, values, cast(unsigned)value_count);
				LLVMTypeRef res_type = LLVMTypeOf(res.value);
				GB_ASSERT(lb_sizeof(res_type) == lb_sizeof(struct_type));
				return res;
			} else {
				// TODO(bill): THIS IS HACK BUT IT WORKS FOR WHAT I NEED
				LLVMValueRef *old_values = values;
				LLVMValueRef *new_values = gb_alloc_array(temporary_allocator(), LLVMValueRef, value_count);
				for (isize i = 0; i < value_count; i++) {
					LLVMValueRef old_value = old_values[i];
					if (LLVMIsConstant(old_value)) {
						new_values[i] = old_value;
					} else {
						new_values[i] = LLVMConstNull(LLVMTypeOf(old_value));
					}
				}
				LLVMValueRef constant_value = llvm_const_named_struct_internal(m, struct_type, new_values, cast(unsigned)value_count);

				GB_ASSERT(is_local);
				lbProcedure *p = m->curr_procedure;
				lbAddr v = lb_add_local_generated(p, res.type, true);
				map_set(&m->exact_value_compound_literal_addr_map, value.value_compound, v);

				LLVMBuildStore(p->builder, constant_value, v.addr.value);
				for (isize i = 0; i < value_count; i++) {
					LLVMValueRef val = old_values[i];
					if (!LLVMIsConstant(val)) {
						LLVMValueRef dst = LLVMBuildStructGEP2(p->builder, llvm_addr_type(p->module, v.addr), v.addr.value, cast(unsigned)i, "");
						lb_store_local_constant(p, dst, val);
					}
				}
				return lb_addr_load(p, v);
			}
		} else if (is_type_bit_set(type)) {
			ast_node(cl, CompoundLit, value.value_compound);
			if (cl->elems.count == 0) {
				return lb_const_nil(m, original_type);
			}

			i64 sz = type_size_of(type);
			if (sz == 0) {
				return lb_const_nil(m, original_type);
			}

			BigInt bits = {};
			BigInt one = {};
			big_int_from_u64(&one, 1);

			for_array(i, cl->elems) {
				Ast *e = cl->elems[i];
				GB_ASSERT(e->kind != Ast_FieldValue);

				TypeAndValue tav = type_and_value_of_expr(e);
				if (tav.mode != Addressing_Constant) {
					continue;
				}
				GB_ASSERT(tav.value.kind == ExactValue_Integer);
				i64 v = big_int_to_i64(&tav.value.value_integer);
				i64 lower = type->BitSet.lower;
				u64 index = cast(u64)(v-lower);
				BigInt bit = {};
				big_int_from_u64(&bit, index);
				big_int_shl(&bit, &one, &bit);
				big_int_or(&bits, &bits, &bit);
			}
			res.value = lb_big_int_to_llvm(m, original_type, &bits);
			return res;
		} else if (is_type_matrix(type)) {
			ast_node(cl, CompoundLit, value.value_compound);
			Type *elem_type = type->Matrix.elem;
			isize elem_count = cl->elems.count;
			if (elem_count == 0 || !elem_type_can_be_constant(elem_type)) {
				return lb_const_nil(m, original_type);
			}

			i64 max_count = type->Matrix.row_count*type->Matrix.column_count;
			i64 total_count = matrix_type_total_internal_elems(type);
			i64 matrix_vector_elem_count = type->Matrix.is_row_major ? type->Matrix.column_count : type->Matrix.row_count;
			Type *matrix_vector_type = alloc_type_array(elem_type, matrix_vector_elem_count);

			LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)total_count);
			if (cl->elems[0]->kind == Ast_FieldValue) {
				for_array(j, cl->elems) {
					Ast *elem = cl->elems[j];
					ast_node(fv, FieldValue, elem);
					if (is_ast_range(fv->field)) {
						ast_node(ie, BinaryExpr, fv->field);
						TypeAndValue lo_tav = type_and_value_of_expr(ie->left);
						TypeAndValue hi_tav = type_and_value_of_expr(ie->right);
						GB_ASSERT(lo_tav.mode == Addressing_Constant);
						GB_ASSERT(hi_tav.mode == Addressing_Constant);

						TokenKind op = ie->op.kind;
						i64 lo = exact_value_to_i64(lo_tav.value);
						i64 hi = exact_value_to_i64(hi_tav.value);
						if (op != Token_RangeHalf) {
							hi += 1;
						}
						GB_ASSERT(0 <= lo && lo <= max_count);
						GB_ASSERT(0 <= hi && hi <= max_count);
						GB_ASSERT(lo <= hi);


						TypeAndValue tav = type_and_value_of_expr(fv->value);
						LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
						for (i64 k = lo; k < hi; k++) {
							i64 offset = matrix_row_major_index_to_offset(type, k);
							GB_ASSERT(values[offset] == nullptr);
							values[offset] = val;
						}
					} else {
						TypeAndValue index_tav = type_and_value_of_expr(fv->field);
						GB_ASSERT(index_tav.mode == Addressing_Constant);
						i64 index = exact_value_to_i64(index_tav.value);
						GB_ASSERT(index < max_count);
						TypeAndValue tav = type_and_value_of_expr(fv->value);
						LLVMValueRef val = lb_const_value(m, elem_type, tav.value, tav.type, cc, fv->value).value;
						i64 offset = matrix_row_major_index_to_offset(type, index);
						GB_ASSERT(values[offset] == nullptr);
						values[offset] = val;
					}
				}

				for (i64 i = 0; i < total_count; i++) {
					if (values[i] == nullptr) {
						values[i] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)total_count, values, cc);
				return res;
			} else {
				GB_ASSERT_MSG(elem_count <= max_count, "%td > %td", elem_count, max_count);
				i64 matrix_vector_component_index = 0;
				i64 matrix_elem_index = 0;

				LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, cast(isize)total_count);
				for_array(i, cl->elems) {
					TypeAndValue tav = type_and_value_of_expr(cl->elems[i]);
					GB_ASSERT(tav.mode != Addressing_Invalid);
					if (is_type_tuple(tav.type)) {
						matrix_elem_index += tav.type->Tuple.variables.count;
						continue;
					}
					Type *tav_base = base_type(type_deref(tav.type));
					if (tav_base != nullptr && tav_base->kind == Type_Array && tav_base->Array.count == matrix_vector_elem_count) {
						LLVMValueRef vector_value = lb_const_value(m, matrix_vector_type, tav.value, cc).value;
						for (i64 j = 0; j < matrix_vector_elem_count; j++) {
							LLVMValueRef vector_elem = llvm_const_extract_value(m, vector_value, cast(unsigned)j);
							i64 row = type->Matrix.is_row_major ? matrix_vector_component_index : j;
							i64 col = type->Matrix.is_row_major ? j : matrix_vector_component_index;
							i64 linear_index = row*type->Matrix.column_count + col;
							i64 offset = matrix_row_major_index_to_offset(type, linear_index);
							GB_ASSERT(values[offset] == nullptr);
							values[offset] = vector_elem;
						}
						matrix_vector_component_index += 1;
						matrix_elem_index += matrix_vector_elem_count;
					} else {
						i64 offset = matrix_row_major_index_to_offset(type, matrix_elem_index);
						GB_ASSERT(values[offset] == nullptr);
						values[offset] = lb_const_value(m, elem_type, tav.value, tav.type, cc, cl->elems[i]).value;
						matrix_elem_index += 1;
					}
				}
				for (isize i = 0; i < total_count; i++) {
					if (values[i] == nullptr) {
						values[i] = LLVMConstNull(lb_type(m, elem_type));
					}
				}

				res.value = lb_build_constant_array_values(m, type, elem_type, cast(isize)total_count, values, cc);
				return res;
			}
		} else {
			return lb_const_nil(m, original_type);
		}
		break;
	case ExactValue_Procedure:
		GB_PANIC("handled earlier");
		break;
	case ExactValue_Typeid:
		return lb_typeid(m, value.value_typeid);
	}

	return lb_const_nil(m, original_type);
}

gb_internal lbValue lb_const_value(lbModule *m, Type *type, ExactValue value, lbConstContext cc) {
	return lb_const_value(m, type, value, nullptr, cc, nullptr);
}

gb_internal bool lb_try_const_global_addr(lbModule *m, Ast *expr, LLVMValueRef *out_ptr, Type **out_type) {
	expr = unparen_expr(expr);
	if (expr == nullptr) {
		return false;
	}

	switch (expr->kind) {
	case Ast_Ident:
	case Ast_SelectorExpr: {
		if (expr->kind == Ast_SelectorExpr) {
			ast_node(se, SelectorExpr, expr);
			// Module-qualified global vs struct field access.
			Entity *e = entity_of_node(expr);
			if (e != nullptr && e->kind == Entity_Variable &&
			    e->scope != nullptr && (e->scope->flags & (ScopeFlag_Global|ScopeFlag_File|ScopeFlag_Pkg)) != 0 &&
			    (e->flags & EntityFlag_Using) == 0 && entity_variable_cold(e)->thread_local_model.len == 0) {
				lbValue gv = lb_find_value_from_entity(m, e);
				if (gv.value == nullptr || !LLVMIsConstant(gv.value)) {
					return false;
				}
				*out_ptr = gv.value;
				*out_type = type_deref(gv.type);
				return true;
			}
			LLVMValueRef base_ptr = nullptr;
			Type *base_type_val = nullptr;
			if (!lb_try_const_global_addr(m, se->expr, &base_ptr, &base_type_val)) {
				return false;
			}
			Type *bt = base_type(base_type_val);
			if (bt->kind != Type_Struct || bt->Struct.is_raw_union || bt->Struct.soa_kind != StructSoa_None) {
				return false;
			}
			Selection sel = lookup_field(bt, se->selector->Ident.interned, false);
			if (sel.index.count == 0 || sel.indirect) {
				return false;
			}
			LLVMValueRef ptr = base_ptr;
			Type *cur_type = base_type_val;
			for (isize i = 0; i < sel.index.count; i++) {
				Type *cur_bt = base_type(cur_type);
				if (cur_bt->kind != Type_Struct || cur_bt->Struct.is_raw_union) {
					return false;
				}
				i32 llvm_idx = lb_convert_struct_index(m, cur_bt, cast(i32)sel.index[i]);
				LLVMValueRef indices[2] = {
					llvm_zero(m),
					LLVMConstInt(lb_type(m, t_i32), llvm_idx, false),
				};
				ptr = LLVMConstInBoundsGEP2(lb_type(m, cur_bt), ptr, indices, 2);
				cur_type = cur_bt->Struct.fields[sel.index[i]]->type;
			}
			*out_ptr = ptr;
			*out_type = cur_type;
			return true;
		}
		Entity *e = entity_of_node(expr);
		if (e == nullptr || e->kind != Entity_Variable) {
			return false;
		}
		if (e->scope == nullptr || (e->scope->flags & (ScopeFlag_Global|ScopeFlag_File|ScopeFlag_Pkg)) == 0) {
			return false;
		}
		if ((e->flags & EntityFlag_Using) != 0 || entity_variable_cold(e)->thread_local_model.len != 0) {
			return false;
		}
		lbValue gv = lb_find_value_from_entity(m, e);
		if (gv.value == nullptr || !LLVMIsConstant(gv.value)) {
			return false;
		}
		*out_ptr = gv.value;
		*out_type = type_deref(gv.type);
		return true;
	}
	case Ast_IndexExpr: {
		ast_node(ie, IndexExpr, expr);
		if (ie->index == nullptr || ie->index->tav.mode != Addressing_Constant) {
			return false;
		}
		LLVMValueRef base_ptr = nullptr;
		Type *base_type_val = nullptr;
		if (!lb_try_const_global_addr(m, ie->expr, &base_ptr, &base_type_val)) {
			return false;
		}
		Type *bt = base_type(base_type_val);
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
		LLVMValueRef indices[2] = {
			llvm_zero(m),
			LLVMConstInt(lb_type(m, t_int), idx, true),
		};
		*out_ptr = LLVMConstInBoundsGEP2(lb_type(m, base_type_val), base_ptr, indices, 2);
		*out_type = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
		return true;
	}
	}
	return false;
}

gb_internal bool lb_try_build_const_global_expr(lbModule *m, Type *target_type, Ast *expr, lbConstContext cc, lbValue *out) {
	expr = unparen_expr(expr);
	if (expr == nullptr || target_type == nullptr) {
		return false;
	}
	if (is_type_any(target_type)) {
		return false;
	}
	if (is_type_untyped_nil(expr->tav.type)) {
		*out = lb_const_nil(m, target_type);
		return out->value != nullptr && LLVMIsConstant(out->value);
	}
	if (expr->tav.mode == Addressing_Constant && expr->tav.value().kind != ExactValue_Invalid) {
		lbValue val = lb_const_value(m, target_type, expr->tav.value(), expr->tav.type, cc, expr);
		if (val.value != nullptr && LLVMIsConstant(val.value)) {
			*out = val;
			return true;
		}
		return false;
	}

	if (expr->kind == Ast_SliceExpr && is_type_slice(target_type)) {
		ast_node(se, SliceExpr, expr);
		LLVMValueRef base_ptr = nullptr;
		Type *base_type_val = nullptr;
		if (!lb_try_const_global_addr(m, se->expr, &base_ptr, &base_type_val)) {
			return false;
		}
		Type *bt = base_type(base_type_val);
		if (bt->kind != Type_Array && bt->kind != Type_EnumeratedArray) {
			return false;
		}
		i64 count = bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count;
		i64 lo = 0;
		i64 hi = count;
		if (se->low != nullptr) {
			if (se->low->tav.mode != Addressing_Constant) {
				return false;
			}
			lo = exact_value_to_i64(se->low->tav.value());
		}
		if (se->high != nullptr) {
			if (se->high->tav.mode != Addressing_Constant) {
				return false;
			}
			hi = exact_value_to_i64(se->high->tav.value());
		}
		if (lo < 0 || lo > hi || hi > count) {
			return false;
		}
		LLVMValueRef indices[2] = {
			llvm_zero(m),
			LLVMConstInt(lb_type(m, t_int), lo, true),
		};
		LLVMValueRef elem_ptr = LLVMConstInBoundsGEP2(lb_type(m, base_type_val), base_ptr, indices, 2);
		LLVMValueRef len_val = LLVMConstInt(lb_type(m, t_int), hi - lo, true);
		*out = {};
		out->type = target_type;
		out->value = llvm_const_slice_with_type(m, target_type, elem_ptr, len_val);
		return out->value != nullptr && LLVMIsConstant(out->value);
	}

	if (expr->kind == Ast_UnaryExpr && expr->UnaryExpr.op.kind == Token_And && is_type_pointer(target_type)) {
		LLVMValueRef ptr = nullptr;
		Type *addr_type = nullptr;
		if (lb_try_const_global_addr(m, expr->UnaryExpr.expr, &ptr, &addr_type) && ptr != nullptr && LLVMIsConstant(ptr)) {
			*out = {};
			out->type = target_type;
			out->value = ptr;
			return true;
		}
		return false;
	}

	if (expr->kind == Ast_CompoundLit) {
		ast_node(cl, CompoundLit, expr);
		Type *bt = base_type(target_type);
		if (cl->elems.count == 0) {
			*out = lb_const_nil(m, target_type);
			return out->value != nullptr && LLVMIsConstant(out->value);
		}
		if (bt->kind == Type_Array || bt->kind == Type_EnumeratedArray) {
			Type *elem_type = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
			isize count = cast(isize)(bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count);
			if (is_type_any(elem_type)) {
				return false;
			}
			LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, count);
			gb_zero_size(values, count * gb_size_of(LLVMValueRef));
			if (cl->elems[0]->kind == Ast_FieldValue) {
				for (isize i = 0; i < cl->elems.count; i++) {
					ast_node(fv, FieldValue, cl->elems[i]);
					lbValue elem_val = {};
					if (!lb_try_build_const_global_expr(m, elem_type, fv->value, cc, &elem_val)) {
						return false;
					}
					if (is_ast_range(fv->field)) {
						ast_node(re, BinaryExpr, fv->field);
						if (re->left->tav.mode != Addressing_Constant || re->right->tav.mode != Addressing_Constant) {
							return false;
						}
						i64 lo = exact_value_to_i64(re->left->tav.value());
						i64 hi = exact_value_to_i64(re->right->tav.value());
						if (re->op.kind != Token_RangeHalf) {
							hi += 1;
						}
						if (bt->kind == Type_EnumeratedArray) {
							i64 min_v = exact_value_to_i64(*bt->EnumeratedArray.min_value);
							lo -= min_v;
							hi -= min_v;
						}
						if (lo < 0 || hi > count) {
							return false;
						}
						for (i64 k = lo; k < hi; k++) {
							values[k] = elem_val.value;
						}
					} else {
						if (fv->field->tav.mode != Addressing_Constant) {
							return false;
						}
						i64 idx = exact_value_to_i64(fv->field->tav.value());
						if (bt->kind == Type_EnumeratedArray) {
							idx -= exact_value_to_i64(*bt->EnumeratedArray.min_value);
						}
						if (idx < 0 || idx >= count) {
							return false;
						}
						values[idx] = elem_val.value;
					}
				}
			} else {
				if (cl->elems.count > count) {
					return false;
				}
				for (isize i = 0; i < cl->elems.count; i++) {
					lbValue elem_val = {};
					if (!lb_try_build_const_global_expr(m, elem_type, cl->elems[i], cc, &elem_val)) {
						return false;
					}
					values[i] = elem_val.value;
				}
			}
			LLVMTypeRef elem_llvm_type = lb_type(m, elem_type);
			for (isize i = 0; i < count; i++) {
				if (values[i] == nullptr) {
					values[i] = LLVMConstNull(elem_llvm_type);
				}
			}
			*out = {};
			out->type = target_type;
			out->value = lb_build_constant_array_values(m, target_type, elem_type, count, values, cc);
			return out->value != nullptr && LLVMIsConstant(out->value);
		}
		if (bt->kind == Type_Struct && !bt->Struct.is_raw_union && bt->Struct.soa_kind == StructSoa_None) {
			TypeStruct *st = &bt->Struct;
			isize field_count = st->fields.count;
			LLVMTypeRef llvm_type = lb_type(m, target_type);
			if (LLVMGetTypeKind(llvm_type) != LLVMStructTypeKind ||
			    cast(isize)LLVMCountStructElementTypes(llvm_type) != field_count) {
				return false;
			}
			LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, field_count);
			gb_zero_size(values, field_count * gb_size_of(LLVMValueRef));
			if (cl->elems[0]->kind == Ast_FieldValue) {
				for (isize i = 0; i < cl->elems.count; i++) {
					ast_node(fv, FieldValue, cl->elems[i]);
					Selection sel = lookup_field_value(bt, fv->field, false);
					if (sel.indirect || sel.index.count != 1) {
						return false;
					}
					isize idx = sel.index[0];
					lbValue fv_val = {};
					if (!lb_try_build_const_global_expr(m, st->fields[idx]->type, fv->value, cc, &fv_val)) {
						return false;
					}
					i32 llvm_idx = lb_convert_struct_index(m, bt, cast(i32)idx);
					if (llvm_idx < 0 || cast(isize)llvm_idx >= field_count) {
						return false;
					}
					values[llvm_idx] = fv_val.value;
				}
			} else {
				if (cl->elems.count > field_count) {
					return false;
				}
				for (isize i = 0; i < cl->elems.count; i++) {
					lbValue fv_val = {};
					if (!lb_try_build_const_global_expr(m, st->fields[i]->type, cl->elems[i], cc, &fv_val)) {
						return false;
					}
					i32 llvm_idx = lb_convert_struct_index(m, bt, cast(i32)i);
					if (llvm_idx < 0 || cast(isize)llvm_idx >= field_count) {
						return false;
					}
					values[llvm_idx] = fv_val.value;
				}
			}
			for (isize i = 0; i < field_count; i++) {
				LLVMTypeRef expected = LLVMStructGetTypeAtIndex(llvm_type, cast(unsigned)i);
				if (values[i] == nullptr) {
					values[i] = LLVMConstNull(expected);
				} else if (LLVMTypeOf(values[i]) != expected) {
					return false;
				}
			}
			*out = {};
			out->type = target_type;
			out->value = LLVMIsLiteralStruct(llvm_type)
				? LLVMConstStructInContext(m->ctx, values, cast(unsigned)field_count, LLVMIsPackedStruct(llvm_type))
				: LLVMConstNamedStruct(llvm_type, values, cast(unsigned)field_count);
			return out->value != nullptr && LLVMIsConstant(out->value);
		}
	}

	return false;
}
