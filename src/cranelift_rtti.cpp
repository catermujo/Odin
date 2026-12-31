gb_internal Entity *cb_find_runtime_entity(cbGenerator *gen, String name) {
	if (gen->info == nullptr || gen->info->runtime_package == nullptr || gen->info->runtime_package->scope == nullptr) {
		return nullptr;
	}
	return scope_lookup_current(gen->info->runtime_package->scope, string_interner_insert(name));
}

gb_internal Entity *cb_find_runtime_proc(cbGenerator *gen, char const *name) {
	Entity *e = cb_find_runtime_entity(gen, make_string_c(name));
	if (e != nullptr && e->kind == Entity_Procedure) {
		return e;
	}
	return nullptr;
}

gb_internal ClDataId cb_intern_rodata_blob(
	cbGenerator *gen,
	void const *bytes,
	i64 len,
	i64 align,
	ClDataReloc const *relocs,
	isize reloc_count,
	char const *prefix
) {
	gbString name_buf = gb_string_make(temporary_allocator(), prefix ? prefix : ".rodata.");
	name_buf = gb_string_append_fmt(name_buf, "%llu", cast(unsigned long long)(++gen->rodata_counter));
	char *err = nullptr;
	ClDataId did = cl_declare_data(gen->mod, name_buf, CL_LINKAGE_LOCAL, false, false, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("cl_declare_data(rodata) failed", err);
		gen->had_error = true;
		return CL_INVALID_ID;
	}
	i64 actual_len = gb_max(1, len);
	u8 const *src = cast(u8 const *)bytes;
	u8 zero = 0;
	if (len <= 0 || src == nullptr) {
		src = &zero;
		actual_len = 1;
	}
	if (!cl_define_data(gen->mod, did, src, cast(size_t)actual_len, false, cast(u64)gb_max(1, align), nullptr, relocs, cast(size_t)reloc_count, &err)) {
		cb_report_error("cl_define_data(rodata) failed", err);
		gen->had_error = true;
	}
	return did;
}

gb_internal void cb_write_string_field(
	cbGenerator *gen,
	u8 *buf,
	i64 off,
	String s,
	Array<ClDataReloc> *relocs
) {
	if (s.len == 0) {
		return;
	}
	ClDataId did = cb_intern_string_literal(gen, s);
	ClDataReloc r = {cast(u32)off, CL_RELOC_DATA, did, 0};
	array_add(relocs, r);
	i64 len = s.len;
	gb_memmove(buf + off + 8, &len, 8);
}

gb_internal void cb_write_ptr_reloc(u8 *buf, i64 off, ClDataId did, i64 addend, Array<ClDataReloc> *relocs) {
	gb_unused(buf);
	if (did == CL_INVALID_ID) return;
	ClDataReloc r = {cast(u32)off, CL_RELOC_DATA, did, addend};
	array_add(relocs, r);
}

gb_internal void cb_write_func_reloc(u8 *buf, i64 off, ClFuncId fid, Array<ClDataReloc> *relocs) {
	gb_unused(buf);
	if (fid == CL_INVALID_ID) return;
	ClDataReloc r = {cast(u32)off, CL_RELOC_FUNC, fid, 0};
	array_add(relocs, r);
}

gb_internal ClDataId cb_emit_source_code_location_data(cbGenerator *gen, String proc_name, TokenPos pos) {
	String file_path = pos.file_id != 0 ? get_file_path_string(pos.file_id) : str_lit("");
	i64 sz = t_source_code_location != nullptr ? type_size_of(t_source_code_location) : 56;
	i64 al = t_source_code_location != nullptr ? gb_max(1, type_align_of(t_source_code_location)) : 8;
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, gb_max(1, sz));
	gb_zero_size(buf, gb_max(1, sz));
	Array<ClDataReloc> relocs = {};
	array_init(&relocs, temporary_allocator());

	if (t_source_code_location != nullptr) {
		Type *bt = base_type(t_source_code_location);
		if (bt->kind == Type_Struct && bt->Struct.fields.count >= 4) {
			cb_write_string_field(gen, buf, type_offset_of(bt, 0), file_path, &relocs);
			i32 line = cast(i32)pos.line;
			i32 col  = cast(i32)pos.column;
			gb_memmove(buf + type_offset_of(bt, 1), &line, 4);
			gb_memmove(buf + type_offset_of(bt, 2), &col, 4);
			cb_write_string_field(gen, buf, type_offset_of(bt, 3), proc_name, &relocs);
			if (bt->Struct.fields.count >= 5) {
				cb_write_string_field(gen, buf, type_offset_of(bt, 4), str_lit(""), &relocs);
			}
		}
	}
	return cb_intern_rodata_blob(gen, buf, sz, al, relocs.data, relocs.count, ".scl.");
}

gb_internal cbValue cb_emit_source_code_location(cbProcedure *p, String proc_name, TokenPos pos) {
	ClDataId did = cb_emit_source_code_location_data(p->gen, proc_name, pos);
	ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
	ClValue ptr = cl_symbol_value(p->b, CL_I64, gv);
	return cb_load_from_ptr(p, ptr, t_source_code_location);
}

/* -------------------------------------------------------------------------- */
/* Type-specific __$equal and __$hasher procs (for Map_Info & Type_Info)      */
/* -------------------------------------------------------------------------- */

gb_internal bool cb_rtti_default_emits_table(cbGenerator *gen) {
	return gen->multi != nullptr &&
	       !build_context.no_rtti &&
	       gen->info != nullptr &&
	       gen->info->runtime_package != nullptr &&
	       t_type_info != nullptr &&
	       t_type_info_variant != nullptr &&
	       gen->info->type_info_types_hash_map.count > 0;
}

gb_internal bool cb_rtti_default_owns_equal(cbGenerator *gen, Type *bt) {
	if (!cb_rtti_default_emits_table(gen) || bt == nullptr) return false;
	u64 key = type_hash_canonical_type(default_type(bt));
	return cb_multi_rtti_owns_equal(gen->multi, key);
}

gb_internal bool cb_rtti_default_owns_hasher(cbGenerator *gen, Type *ct) {
	if (!cb_rtti_default_emits_table(gen) || ct == nullptr) return false;
	u64 key = type_hash_canonical_type(default_type(ct));
	return cb_multi_rtti_owns_hasher(gen->multi, key);
}

gb_internal bool cb_rtti_default_owns_map_info(cbGenerator *gen, Type *bt) {
	if (!cb_rtti_default_emits_table(gen) || bt == nullptr) return false;
	if (bt->kind != Type_Map) return false;
	u64 key = type_hash_canonical_type(default_type(bt));
	return cb_multi_rtti_owns_map_info(gen->multi, key);
}

gb_internal ClFuncId cb_get_equal_proc_id(cbGenerator *gen, Type *type) {
	type = base_type(type);
	u64 key = type_hash_canonical_type(default_type(type));
	if (ClFuncId *found = map_get(&gen->equal_proc_ids, key)) {
		return *found;
	}
	char *err = nullptr;
	bool shared_in_default = cb_rtti_default_owns_equal(gen, type);
	gbString name_buf = nullptr;
	if (shared_in_default) {
		name_buf = gb_string_make(permanent_allocator(), "__$equal__");
		name_buf = gb_string_append_fmt(name_buf, "%016llx", cast(unsigned long long)key);
	} else {
		name_buf = gb_string_make(permanent_allocator(), "__$equal__");
		name_buf = gb_string_append_fmt(name_buf, "%llu", cast(unsigned long long)(++gen->anon_counter));
	}
	String name = make_string(cast(u8 *)name_buf, gb_string_length(name_buf));

	ClSig *csig = cl_sig_new(gen->default_cc);
	cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL); // lhs: rawptr
	cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL); // rhs: rawptr
	cl_sig_add_return(csig, CL_I8);                    // bool

	if (shared_in_default && gen->module_index != 0) {
		ClFuncId fid = cl_declare_func(gen->mod, name_buf, CL_LINKAGE_IMPORT, csig, &err);
		cl_sig_free(csig);
		if (fid == CL_INVALID_ID) {
			cb_report_error("cl_declare_func(__$equal import) failed", err);
			gen->had_error = true;
			return CL_INVALID_ID;
		}
		map_set(&gen->equal_proc_ids, key, fid);
		array_add(&gen->rtti_deps, cbRttiDep{cbRttiDep_Equal, key});
		return fid;
	}

	u32 eq_linkage = (shared_in_default && gen->module_index == 0) ? CL_LINKAGE_HIDDEN : CL_LINKAGE_LOCAL;
	ClFuncId fid = cl_declare_func(gen->mod, name_buf, eq_linkage, csig, &err);
	if (fid == CL_INVALID_ID) {
		cb_report_error("cl_declare_func(__$equal) failed", err);
		gen->had_error = true;
		cl_sig_free(csig);
		return CL_INVALID_ID;
	}
	map_set(&gen->equal_proc_ids, key, fid);

	cbProcSig ps = {};
	ps.odin_cc = ProcCC_Contextless;
	ps.cl_cc = gen->default_cc;
	ps.ret.kind = cbAbi_Direct;
	ps.ret.type = t_bool;
	ps.ret.cl_types[0] = CL_I8;
	ps.ret.cl_count = 1;
	ps.cl_sig = csig;
	array_init(&ps.params, temporary_allocator());

	cbProcedure p = {};
	cb_init_proc(&p, gen, nullptr, nullptr, name, &ps, fid);
	ClValue lhs = cl_block_param(p.b, p.entry_block, 0);
	ClValue rhs = cl_block_param(p.b, p.entry_block, 1);

	ClValue result = cl_iconst(p.b, CL_I8, 1);
	i64 sz = type_size_of(type);
	if (sz == 0) {
		result = cl_iconst(p.b, CL_I8, 1);
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_string) {
		cbValue lv = cb_load_from_ptr(&p, lhs, t_string);
		cbValue rv = cb_load_from_ptr(&p, rhs, t_string);
		result = cb_as_scalar(&p, cb_emit_binary_op(&p, Token_CmpEq, lv, rv, t_bool));
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_string16) {
		cbValue lv = cb_load_from_ptr(&p, lhs, t_string16);
		cbValue rv = cb_load_from_ptr(&p, rhs, t_string16);
		result = cb_as_scalar(&p, cb_emit_binary_op(&p, Token_CmpEq, lv, rv, t_bool));
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_cstring) {
		ClValue lp = cl_load(p.b, CL_I64, lhs, 0, CL_MEM_NORMAL);
		ClValue rp = cl_load(p.b, CL_I64, rhs, 0, CL_MEM_NORMAL);
		cbValue lv = cb_emit_convert(&p, cb_scalar_value(lp, t_cstring), t_string);
		cbValue rv = cb_emit_convert(&p, cb_scalar_value(rp, t_cstring), t_string);
		result = cb_as_scalar(&p, cb_emit_binary_op(&p, Token_CmpEq, lv, rv, t_bool));
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_cstring16) {
		ClValue lp = cl_load(p.b, CL_I64, lhs, 0, CL_MEM_NORMAL);
		ClValue rp = cl_load(p.b, CL_I64, rhs, 0, CL_MEM_NORMAL);
		if (Entity *eqp = cb_find_runtime_proc(gen, "cstring16_eq")) {
			ClFuncRef fref = cb_import_proc(&p, eqp);
			ClValue args[2] = {lp, rp};
			cl_call(p.b, fref, args, 2, &result, 1);
		} else {
			cbValue lv = cb_scalar_value(lp, t_cstring16);
			cbValue rv = cb_scalar_value(rp, t_cstring16);
			result = cb_as_scalar(&p, cb_emit_binary_op(&p, Token_CmpEq, lv, rv, t_bool));
		}
	} else if (type->kind == Type_Basic && (is_type_float(type) || is_type_complex(type) || is_type_quaternion(type))) {
		cbValue lv = cb_load_from_ptr(&p, lhs, type);
		cbValue rv = cb_load_from_ptr(&p, rhs, type);
		result = cb_as_scalar(&p, cb_emit_binary_op(&p, Token_CmpEq, lv, rv, t_bool));
	} else if (is_type_simple_compare(type) && (sz == 1 || sz == 2 || sz == 4 || sz == 8)) {
		u32 icl = cb_int_cl_type(sz);
		result = cl_icmp(p.b, CL_ICC_EQ, cl_load(p.b, icl, lhs, 0, CL_MEM_NORMAL), cl_load(p.b, icl, rhs, 0, CL_MEM_NORMAL));
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_any) {
		ClValue ld = cl_load(p.b, CL_I64, lhs, 0, CL_MEM_NORMAL);
		ClValue li = cl_load(p.b, CL_I64, lhs, 8, CL_MEM_NORMAL);
		ClValue rd = cl_load(p.b, CL_I64, rhs, 0, CL_MEM_NORMAL);
		ClValue ri = cl_load(p.b, CL_I64, rhs, 8, CL_MEM_NORMAL);
		result = cl_band(p.b, cl_icmp(p.b, CL_ICC_EQ, ld, rd), cl_icmp(p.b, CL_ICC_EQ, li, ri));
	} else if (type->kind == Type_Struct && !type->Struct.is_raw_union && !is_type_simple_compare(type)) {
		ClBlock fail_blk = cl_block_new(p.b);
		ClBlock next_blk = 0;
		for (isize i = 0; i < type->Struct.fields.count; i++) {
			Entity *f = type->Struct.fields[i];
			if (cb_is_zero_sized(f->type)) continue;
			i64 off = type_offset_of(type, i);
			ClFuncId feq_id = cb_get_equal_proc_id(gen, f->type);
			ClFuncRef feq_ref = cl_import_func(gen->mod, p.func, feq_id);
			ClValue fargs[2] = {
				off == 0 ? lhs : cl_iadd(p.b, lhs, cl_iconst(p.b, CL_I64, off)),
				off == 0 ? rhs : cl_iadd(p.b, rhs, cl_iconst(p.b, CL_I64, off)),
			};
			ClValue ok = 0;
			cl_call(p.b, feq_ref, fargs, 2, &ok, 1);
			next_blk = cl_block_new(p.b);
			cb_emit_brif(&p, cb_ensure_i1_bool(&p, ok, t_bool), next_blk, fail_blk);
			cb_start_block(&p, next_blk);
		}
		ClValue tval = cl_iconst(p.b, CL_I8, 1);
		cl_return(p.b, &tval, 1);
		p.block_terminated = true;
		cb_start_block(&p, fail_blk);
		result = cl_iconst(p.b, CL_I8, 0);
	} else if ((type->kind == Type_Array || type->kind == Type_EnumeratedArray || type->kind == Type_Matrix || type->kind == Type_SimdVector) && !is_type_simple_compare(type)) {
		Type *elem = nullptr;
		i64 count = 0;
		if (type->kind == Type_Array) {
			elem = type->Array.elem;
			count = type->Array.count;
		} else if (type->kind == Type_EnumeratedArray) {
			elem = type->EnumeratedArray.elem;
			count = type->EnumeratedArray.count;
		} else if (type->kind == Type_Matrix) {
			elem = base_array_type(type);
			count = matrix_type_total_internal_elems(type);
		} else {
			elem = base_array_type(type);
			count = type->SimdVector.count;
		}
		ClVar iv = cl_declare_var(p.b, CL_I64);
		cl_def_var(p.b, iv, cl_iconst(p.b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p.b);
		ClBlock body = cl_block_new(p.b);
		ClBlock eq_blk = cl_block_new(p.b);
		ClBlock ne_blk = cl_block_new(p.b);
		cb_emit_jump(&p, hdr);
		cb_start_block(&p, hdr);
		ClValue i = cl_use_var(p.b, iv);
		cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_SLT, i, cl_iconst(p.b, CL_I64, count)), body, eq_blk);
		cb_start_block(&p, body);
		i64 esz = type_size_of(elem);
		ClValue off = cl_imul(p.b, i, cl_iconst(p.b, CL_I64, esz));
		ClFuncId eeq_id = cb_get_equal_proc_id(gen, elem);
		ClFuncRef eeq_ref = cl_import_func(gen->mod, p.func, eeq_id);
		ClValue eargs[2] = {cl_iadd(p.b, lhs, off), cl_iadd(p.b, rhs, off)};
		ClValue ok = 0;
		cl_call(p.b, eeq_ref, eargs, 2, &ok, 1);
		cl_def_var(p.b, iv, cl_iadd(p.b, i, cl_iconst(p.b, CL_I64, 1)));
		cb_emit_brif(&p, cb_ensure_i1_bool(&p, ok, t_bool), hdr, ne_blk);
		cb_start_block(&p, eq_blk);
		ClValue tval = cl_iconst(p.b, CL_I8, 1);
		cl_return(p.b, &tval, 1);
		p.block_terminated = true;
		cb_start_block(&p, ne_blk);
		result = cl_iconst(p.b, CL_I8, 0);
	} else if (type->kind == Type_Union) {
		if (is_type_union_maybe_pointer(type) && is_type_simple_compare(type)) {
			u32 icl = cb_int_cl_type(sz);
			result = cl_icmp(p.b, CL_ICC_EQ, cl_load(p.b, icl, lhs, 0, CL_MEM_NORMAL), cl_load(p.b, icl, rhs, 0, CL_MEM_NORMAL));
		} else {
			cbValue lu = {};
			lu.kind = cbVal_Addr;
			lu.type = type;
			lu.addr = lhs;
			cbValue ru = {};
			ru.kind = cbVal_Addr;
			ru.type = type;
			ru.addr = rhs;
			ClValue ltag = cb_emit_union_tag_load(&p, lu, type);
			ClValue rtag = cb_emit_union_tag_load(&p, ru, type);
			ClBlock tags_eq_blk = cl_block_new(p.b);
			ClBlock fail_blk = cl_block_new(p.b);
			cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_EQ, ltag, rtag), tags_eq_blk, fail_blk);
			cb_start_block(&p, tags_eq_blk);
			bool no_nil = (type->Union.kind == UnionType_no_nil);
			if (!no_nil) {
				ClBlock nil_blk = cl_block_new(p.b);
				ClBlock non_nil_blk = cl_block_new(p.b);
				cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_EQ, ltag, cl_iconst(p.b, CL_I64, 0)), nil_blk, non_nil_blk);
				cb_start_block(&p, nil_blk);
				ClValue tval = cl_iconst(p.b, CL_I8, 1);
				cl_return(p.b, &tval, 1);
				p.block_terminated = true;
				cb_start_block(&p, non_nil_blk);
			}
			for (isize i = 0; i < type->Union.variants.count; i++) {
				Type *vt = type->Union.variants[i];
				i64 vtag = no_nil ? cast(i64)i : cast(i64)(i + 1);
				ClBlock match_blk = cl_block_new(p.b);
				ClBlock next_blk = cl_block_new(p.b);
				cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_EQ, ltag, cl_iconst(p.b, CL_I64, vtag)), match_blk, next_blk);
				cb_start_block(&p, match_blk);
				if (cb_is_zero_sized(vt)) {
					ClValue tval = cl_iconst(p.b, CL_I8, 1);
					cl_return(p.b, &tval, 1);
				} else {
					ClFuncId veq_id = cb_get_equal_proc_id(gen, vt);
					ClFuncRef veq_ref = cl_import_func(gen->mod, p.func, veq_id);
					ClValue vargs[2] = {lhs, rhs};
					ClValue ok = 0;
					cl_call(p.b, veq_ref, vargs, 2, &ok, 1);
					cl_return(p.b, &ok, 1);
				}
				p.block_terminated = true;
				cb_start_block(&p, next_blk);
			}
			cb_emit_jump(&p, fail_blk);
			cb_start_block(&p, fail_blk);
			result = cl_iconst(p.b, CL_I8, 0);
		}
	} else {
		// Byte-wise compare via runtime.memory_equal (or inline loop fallback)
		Entity *mem_eq = cb_find_runtime_proc(gen, "memory_equal");
		if (mem_eq != nullptr) {
			ClFuncRef fref = cb_import_proc(&p, mem_eq);
			ClValue args[3] = {lhs, rhs, cl_iconst(p.b, CL_I64, sz)};
			cl_call(p.b, fref, args, 3, &result, 1);
		} else {
			ClVar iv = cl_declare_var(p.b, CL_I64);
			cl_def_var(p.b, iv, cl_iconst(p.b, CL_I64, 0));
			ClBlock hdr = cl_block_new(p.b);
			ClBlock body = cl_block_new(p.b);
			ClBlock eq_blk = cl_block_new(p.b);
			ClBlock ne_blk = cl_block_new(p.b);
			cb_emit_jump(&p, hdr);
			cb_start_block(&p, hdr);
			ClValue i = cl_use_var(p.b, iv);
			cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_SLT, i, cl_iconst(p.b, CL_I64, sz)), body, eq_blk);
			cb_start_block(&p, body);
			ClValue lb = cl_load(p.b, CL_I8, cl_iadd(p.b, lhs, i), 0, CL_MEM_NORMAL);
			ClValue rb = cl_load(p.b, CL_I8, cl_iadd(p.b, rhs, i), 0, CL_MEM_NORMAL);
			cl_def_var(p.b, iv, cl_iadd(p.b, i, cl_iconst(p.b, CL_I64, 1)));
			cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_EQ, lb, rb), hdr, ne_blk);
			cb_start_block(&p, eq_blk);
			ClValue tval = cl_iconst(p.b, CL_I8, 1);
			cl_return(p.b, &tval, 1);
			p.block_terminated = true;
			cb_start_block(&p, ne_blk);
			result = cl_iconst(p.b, CL_I8, 0);
		}
	}

	cl_return(p.b, &result, 1);
	p.block_terminated = true;
	cb_finish_proc(&p);
	cl_sig_free(csig);
	return fid;
}

gb_internal ClFuncId cb_get_hasher_proc_id(cbGenerator *gen, Type *type) {
	type = core_type(type);
	u64 key = type_hash_canonical_type(default_type(type));
	if (ClFuncId *found = map_get(&gen->hasher_proc_ids, key)) {
		return *found;
	}
	char *err = nullptr;
	bool shared_in_default = cb_rtti_default_owns_hasher(gen, type);
	gbString name_buf = nullptr;
	if (shared_in_default) {
		name_buf = gb_string_make(permanent_allocator(), "__$hasher__");
		name_buf = gb_string_append_fmt(name_buf, "%016llx", cast(unsigned long long)key);
	} else {
		name_buf = gb_string_make(permanent_allocator(), "__$hasher__");
		name_buf = gb_string_append_fmt(name_buf, "%llu", cast(unsigned long long)(++gen->anon_counter));
	}
	String name = make_string(cast(u8 *)name_buf, gb_string_length(name_buf));

	ClSig *csig = cl_sig_new(gen->default_cc);
	cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL); // key: rawptr
	cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL); // seed: uintptr
	cl_sig_add_return(csig, CL_I64);                   // uintptr

	if (shared_in_default && gen->module_index != 0) {
		ClFuncId fid = cl_declare_func(gen->mod, name_buf, CL_LINKAGE_IMPORT, csig, &err);
		cl_sig_free(csig);
		if (fid == CL_INVALID_ID) {
			cb_report_error("cl_declare_func(__$hasher import) failed", err);
			gen->had_error = true;
			return CL_INVALID_ID;
		}
		map_set(&gen->hasher_proc_ids, key, fid);
		array_add(&gen->rtti_deps, cbRttiDep{cbRttiDep_Hasher, key});
		return fid;
	}

	u32 h_linkage = (shared_in_default && gen->module_index == 0) ? CL_LINKAGE_HIDDEN : CL_LINKAGE_LOCAL;
	ClFuncId fid = cl_declare_func(gen->mod, name_buf, h_linkage, csig, &err);
	if (fid == CL_INVALID_ID) {
		cb_report_error("cl_declare_func(__$hasher) failed", err);
		gen->had_error = true;
		cl_sig_free(csig);
		return CL_INVALID_ID;
	}
	map_set(&gen->hasher_proc_ids, key, fid);

	cbProcSig ps = {};
	ps.odin_cc = ProcCC_Contextless;
	ps.cl_cc = gen->default_cc;
	ps.ret.kind = cbAbi_Direct;
	ps.ret.type = t_uintptr;
	ps.ret.cl_types[0] = CL_I64;
	ps.ret.cl_count = 1;
	ps.cl_sig = csig;
	array_init(&ps.params, temporary_allocator());

	cbProcedure p = {};
	cb_init_proc(&p, gen, nullptr, nullptr, name, &ps, fid);
	ClValue key_ptr = cl_block_param(p.b, p.entry_block, 0);
	ClValue seed = cl_block_param(p.b, p.entry_block, 1);

	ClValue result = seed;
	bool handled = false;
	if (type_size_of(type) == 0) {
		result = seed;
		handled = true;
	} else if (is_type_simple_compare(type)) {
		char const *hname = runtime_default_hasher_fixed_name(gen->info);
		if (Entity *hp = cb_find_runtime_proc(gen, hname)) {
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[3] = {key_ptr, seed, cl_iconst(p.b, CL_I64, type_size_of(type))};
			cl_call(p.b, fref, args, 3, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Struct) {
		type_set_offsets(type);
		ClValue cur_seed = seed;
		for (isize i = 0; i < type->Struct.fields.count; i++) {
			Entity *field = type->Struct.fields[i];
			if (cb_is_zero_sized(field->type)) continue;
			i64 offset = type->Struct.offsets[i];
			ClFuncId fh_id = cb_get_hasher_proc_id(gen, field->type);
			ClFuncRef fh_ref = cl_import_func(gen->mod, p.func, fh_id);
			ClValue fptr = offset == 0 ? key_ptr : cl_iadd(p.b, key_ptr, cl_iconst(p.b, CL_I64, offset));
			ClValue args[2] = {fptr, cur_seed};
			cl_call(p.b, fh_ref, args, 2, &cur_seed, 1);
		}
		result = cur_seed;
		handled = true;
	} else if (type->kind == Type_Union) {
		if (is_type_union_maybe_pointer(type)) {
			ClFuncId vh_id = cb_get_hasher_proc_id(gen, type->Union.variants[0]);
			ClFuncRef vh_ref = cl_import_func(gen->mod, p.func, vh_id);
			ClValue args[2] = {key_ptr, seed};
			cl_call(p.b, vh_ref, args, 2, &result, 1);
		} else {
			cbValue uval = {};
			uval.kind = cbVal_Addr;
			uval.type = type;
			uval.addr = key_ptr;
			ClValue tag = cb_emit_union_tag_load(&p, uval, type);
			bool no_nil = (type->Union.kind == UnionType_no_nil);
			for (isize i = 0; i < type->Union.variants.count; i++) {
				Type *vt = type->Union.variants[i];
				i64 vtag = no_nil ? cast(i64)i : cast(i64)(i + 1);
				ClBlock match_blk = cl_block_new(p.b);
				ClBlock next_blk = cl_block_new(p.b);
				cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_EQ, tag, cl_iconst(p.b, CL_I64, vtag)), match_blk, next_blk);
				cb_start_block(&p, match_blk);
				if (cb_is_zero_sized(vt)) {
					cl_return(p.b, &seed, 1);
				} else {
					ClFuncId vh_id = cb_get_hasher_proc_id(gen, vt);
					ClFuncRef vh_ref = cl_import_func(gen->mod, p.func, vh_id);
					ClValue args[2] = {key_ptr, seed};
					ClValue res = seed;
					cl_call(p.b, vh_ref, args, 2, &res, 1);
					cl_return(p.b, &res, 1);
				}
				p.block_terminated = true;
				cb_start_block(&p, next_blk);
			}
			result = seed;
		}
		handled = true;
	} else if (type->kind == Type_Array || type->kind == Type_EnumeratedArray || type->kind == Type_Matrix || type->kind == Type_SimdVector) {
		Type *elem = nullptr;
		i64 count = 0;
		if (type->kind == Type_Array) {
			elem = type->Array.elem;
			count = type->Array.count;
		} else if (type->kind == Type_EnumeratedArray) {
			elem = type->EnumeratedArray.elem;
			count = type->EnumeratedArray.count;
		} else if (type->kind == Type_Matrix) {
			elem = base_array_type(type);
			count = matrix_type_total_internal_elems(type);
		} else {
			elem = base_array_type(type);
			count = type->SimdVector.count;
		}
		i64 esz = type_size_of(elem);
		if (count == 0 || esz == 0) {
			result = seed;
		} else {
			ClVar sv = cl_declare_var(p.b, CL_I64);
			ClVar iv = cl_declare_var(p.b, CL_I64);
			cl_def_var(p.b, sv, seed);
			cl_def_var(p.b, iv, cl_iconst(p.b, CL_I64, 0));
			ClBlock hdr = cl_block_new(p.b);
			ClBlock body = cl_block_new(p.b);
			ClBlock done = cl_block_new(p.b);
			cb_emit_jump(&p, hdr);
			cb_start_block(&p, hdr);
			ClValue i = cl_use_var(p.b, iv);
			cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_SLT, i, cl_iconst(p.b, CL_I64, count)), body, done);
			cb_start_block(&p, body);
			ClFuncId eh_id = cb_get_hasher_proc_id(gen, elem);
			ClFuncRef eh_ref = cl_import_func(gen->mod, p.func, eh_id);
			ClValue eptr = cl_iadd(p.b, key_ptr, cl_imul(p.b, i, cl_iconst(p.b, CL_I64, esz)));
			ClValue args[2] = {eptr, cl_use_var(p.b, sv)};
			ClValue next_seed = seed;
			cl_call(p.b, eh_ref, args, 2, &next_seed, 1);
			cl_def_var(p.b, sv, next_seed);
			cl_def_var(p.b, iv, cl_iadd(p.b, i, cl_iconst(p.b, CL_I64, 1)));
			cb_emit_jump(&p, hdr);
			cb_start_block(&p, done);
			result = cl_use_var(p.b, sv);
		}
		handled = true;
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_string) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_string")) {
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[2] = {key_ptr, seed};
			cl_call(p.b, fref, args, 2, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_string16) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_string16")) {
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[2] = {key_ptr, seed};
			cl_call(p.b, fref, args, 2, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_cstring) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_cstring")) {
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[2] = {key_ptr, seed};
			cl_call(p.b, fref, args, 2, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Basic && type->Basic.kind == Basic_cstring16) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_cstring16")) {
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[2] = {key_ptr, seed};
			cl_call(p.b, fref, args, 2, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Basic && is_type_float(type)) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_f64")) {
			ClFuncRef fref = cb_import_proc(&p, hp);
			cbValue fv = cb_emit_convert(&p, cb_load_from_ptr(&p, key_ptr, type), t_f64);
			ClValue args[2] = {cb_as_scalar(&p, fv), seed};
			cl_call(p.b, fref, args, 2, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Basic && is_type_complex(type)) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_complex128")) {
			Type *et = base_complex_elem_type(type);
			i64 esz = type_size_of(et);
			cbValue xv = cb_emit_convert(&p, cb_load_from_ptr(&p, key_ptr, et), t_f64);
			cbValue yv = cb_emit_convert(&p, cb_load_from_ptr(&p, cl_iadd(p.b, key_ptr, cl_iconst(p.b, CL_I64, esz)), et), t_f64);
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[3] = {cb_as_scalar(&p, xv), cb_as_scalar(&p, yv), seed};
			cl_call(p.b, fref, args, 3, &result, 1);
			handled = true;
		}
	} else if (type->kind == Type_Basic && is_type_quaternion(type)) {
		if (Entity *hp = cb_find_runtime_proc(gen, "default_hasher_quaternion256")) {
			Type *et = base_complex_elem_type(type);
			i64 esz = type_size_of(et);
			cbValue xv = cb_emit_convert(&p, cb_load_from_ptr(&p, key_ptr, et), t_f64);
			cbValue yv = cb_emit_convert(&p, cb_load_from_ptr(&p, cl_iadd(p.b, key_ptr, cl_iconst(p.b, CL_I64, esz)), et), t_f64);
			cbValue zv = cb_emit_convert(&p, cb_load_from_ptr(&p, cl_iadd(p.b, key_ptr, cl_iconst(p.b, CL_I64, esz * 2)), et), t_f64);
			cbValue wv = cb_emit_convert(&p, cb_load_from_ptr(&p, cl_iadd(p.b, key_ptr, cl_iconst(p.b, CL_I64, esz * 3)), et), t_f64);
			ClFuncRef fref = cb_import_proc(&p, hp);
			ClValue args[5] = {cb_as_scalar(&p, xv), cb_as_scalar(&p, yv), cb_as_scalar(&p, zv), cb_as_scalar(&p, wv), seed};
			cl_call(p.b, fref, args, 5, &result, 1);
			handled = true;
		}
	}
	if (!handled) {
		// FNV-1a byte loop fallback (works for any struct/array key)
		i64 sz = gb_max(0, type_size_of(type));
		ClVar hv = cl_declare_var(p.b, CL_I64);
		ClVar iv = cl_declare_var(p.b, CL_I64);
		cl_def_var(p.b, hv, cl_bxor(p.b, cl_iconst(p.b, CL_I64, cast(i64)0xcbf29ce484222325ull), seed));
		cl_def_var(p.b, iv, cl_iconst(p.b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p.b);
		ClBlock body = cl_block_new(p.b);
		ClBlock done = cl_block_new(p.b);
		cb_emit_jump(&p, hdr);
		cb_start_block(&p, hdr);
		ClValue i = cl_use_var(p.b, iv);
		cb_emit_brif(&p, cl_icmp(p.b, CL_ICC_SLT, i, cl_iconst(p.b, CL_I64, sz)), body, done);
		cb_start_block(&p, body);
		ClValue b = cl_uextend(p.b, CL_I64, cl_load(p.b, CL_I8, cl_iadd(p.b, key_ptr, i), 0, CL_MEM_NORMAL));
		ClValue h = cl_imul(p.b, cl_bxor(p.b, cl_use_var(p.b, hv), b), cl_iconst(p.b, CL_I64, cast(i64)0x100000001b3ull));
		cl_def_var(p.b, hv, h);
		cl_def_var(p.b, iv, cl_iadd(p.b, i, cl_iconst(p.b, CL_I64, 1)));
		cb_emit_jump(&p, hdr);
		cb_start_block(&p, done);
		result = cl_use_var(p.b, hv);
	}

	cl_return(p.b, &result, 1);
	p.block_terminated = true;
	cb_finish_proc(&p);
	cl_sig_free(csig);
	return fid;
}

/* -------------------------------------------------------------------------- */
/* Map_Cell_Info & Map_Info                                                   */
/* -------------------------------------------------------------------------- */

gb_internal ClDataId cb_get_map_cell_info_data(cbGenerator *gen, Type *type) {
	u64 key = type_hash_canonical_type(default_type(type));
	if (ClDataId *found = map_get(&gen->map_cell_info_ids, key)) {
		return *found;
	}
	i64 cell_size = 0, cell_len = 0;
	map_cell_size_and_len(type, &cell_size, &cell_len);
	u64 fields[4] = {
		cast(u64)type_size_of(type),
		cast(u64)type_align_of(type),
		cast(u64)cell_size,
		cast(u64)cell_len,
	};
	ClDataId did = cb_intern_rodata_blob(gen, fields, sizeof(fields), 8, nullptr, 0, ".mci.");
	map_set(&gen->map_cell_info_ids, key, did);
	return did;
}

gb_internal ClDataId cb_get_map_info_data(cbGenerator *gen, Type *map_type) {
	map_type = base_type(map_type);
	u64 key = type_hash_canonical_type(default_type(map_type));
	if (ClDataId *found = map_get(&gen->map_info_ids, key)) {
		return *found;
	}
	bool shared_in_default = cb_rtti_default_owns_map_info(gen, map_type);
	if (shared_in_default && gen->module_index != 0) {
		gbString name_buf = gb_string_make(temporary_allocator(), "__$map_info__");
		name_buf = gb_string_append_fmt(name_buf, "%016llx", cast(unsigned long long)key);
		char *err = nullptr;
		ClDataId did = cl_declare_data(gen->mod, name_buf, CL_LINKAGE_IMPORT, false, false, &err);
		if (did == CL_INVALID_ID) {
			cb_report_error("cl_declare_data(__$map_info import) failed", err);
			gen->had_error = true;
			return CL_INVALID_ID;
		}
		map_set(&gen->map_info_ids, key, did);
		array_add(&gen->rtti_deps, cbRttiDep{cbRttiDep_MapInfo, key});
		return did;
	}
	ClDataId ks_id = cb_get_map_cell_info_data(gen, map_type->Map.key);
	ClDataId vs_id = cb_get_map_cell_info_data(gen, map_type->Map.value);
	ClFuncId hasher_id = cb_get_hasher_proc_id(gen, map_type->Map.key);
	ClFuncId equal_id  = cb_get_equal_proc_id(gen, map_type->Map.key);

	u8 buf[32] = {};
	ClDataReloc relocs[4] = {
		{0,  CL_RELOC_DATA, ks_id,     0},
		{8,  CL_RELOC_DATA, vs_id,     0},
		{16, CL_RELOC_FUNC, hasher_id, 0},
		{24, CL_RELOC_FUNC, equal_id,  0},
	};
	ClDataId did = CL_INVALID_ID;
	if (shared_in_default && gen->module_index == 0) {
		gbString name_buf = gb_string_make(temporary_allocator(), "__$map_info__");
		name_buf = gb_string_append_fmt(name_buf, "%016llx", cast(unsigned long long)key);
		char *err = nullptr;
		did = cl_declare_data(gen->mod, name_buf, CL_LINKAGE_HIDDEN, false, false, &err);
		if (did == CL_INVALID_ID || !cl_define_data(gen->mod, did, buf, sizeof(buf), false, 8, nullptr, relocs, 4, &err)) {
			cb_report_error("cl_define_data(__$map_info) failed", err);
			gen->had_error = true;
		}
	} else {
		did = cb_intern_rodata_blob(gen, buf, sizeof(buf), 8, relocs, 4, ".mi.");
	}
	map_set(&gen->map_info_ids, key, did);
	return did;
}

/* -------------------------------------------------------------------------- */
/* Type_Info table (__$ti-N, __$type_info_data, runtime.type_table)           */
/* -------------------------------------------------------------------------- */

gb_internal Type *cb_type_info_record_type(Type *t) {
	if (t == nullptr) return nullptr;
	switch (t->kind) {
	case Type_Named: return t_type_info_named;
	case Type_Basic:
		switch (t->Basic.kind) {
		case Basic_bool: case Basic_b8: case Basic_b16: case Basic_b32: case Basic_b64:
			return t_type_info_boolean;
		case Basic_i8: case Basic_u8: case Basic_i16: case Basic_u16:
		case Basic_i32: case Basic_u32: case Basic_i64: case Basic_u64:
		case Basic_i128: case Basic_u128:
		case Basic_i16le: case Basic_u16le: case Basic_i32le: case Basic_u32le:
		case Basic_i64le: case Basic_u64le: case Basic_i128le: case Basic_u128le:
		case Basic_i16be: case Basic_u16be: case Basic_i32be: case Basic_u32be:
		case Basic_i64be: case Basic_u64be: case Basic_i128be: case Basic_u128be:
		case Basic_int: case Basic_uint: case Basic_uintptr:
			return t_type_info_integer;
		case Basic_rune:
			return t_type_info_rune;
		case Basic_f16: case Basic_f32: case Basic_f64:
		case Basic_f16le: case Basic_f32le: case Basic_f64le:
		case Basic_f16be: case Basic_f32be: case Basic_f64be:
			return t_type_info_float;
		case Basic_complex32: case Basic_complex64: case Basic_complex128:
			return t_type_info_complex;
		case Basic_quaternion64: case Basic_quaternion128: case Basic_quaternion256:
			return t_type_info_quaternion;
		case Basic_rawptr:
			return t_type_info_pointer;
		case Basic_string: case Basic_cstring: case Basic_string16: case Basic_cstring16:
			return t_type_info_string;
		case Basic_any:
			return t_type_info_any;
		case Basic_typeid:
			return t_type_info_typeid;
		}
		return nullptr;
	case Type_Pointer:                   return t_type_info_pointer;
	case Type_MultiPointer:              return t_type_info_multi_pointer;
	case Type_SoaPointer:                return t_type_info_soa_pointer;
	case Type_Array:                     return t_type_info_array;
	case Type_EnumeratedArray:           return t_type_info_enumerated_array;
	case Type_DynamicArray:              return t_type_info_dynamic_array;
	case Type_FixedCapacityDynamicArray: return t_type_info_fixed_capacity_dynamic_array;
	case Type_Slice:                     return t_type_info_slice;
	case Type_Proc:                      return t_type_info_procedure;
	case Type_Tuple:                     return t_type_info_parameters;
	case Type_Enum:                      return t_type_info_enum;
	case Type_Union:                     return t_type_info_union;
	case Type_Struct:                    return t_type_info_struct;
	case Type_Map:                       return t_type_info_map;
	case Type_BitSet:                    return t_type_info_bit_set;
	case Type_SimdVector:                return t_type_info_simd_vector;
	case Type_Matrix:                    return t_type_info_matrix;
	case Type_BitField:                  return t_type_info_bit_field;
	}
	return nullptr;
}

gb_internal ClDataId cb_ti_ptr_for_type(cbGenerator *gen, Type *t) {
	if (t == nullptr) return CL_INVALID_ID;
	t = default_type(t);
	if (t == t_llvm_bool) t = t_bool;
	if (gen->type_info_slot_by_hash.count > 0) {
		u64 h = type_hash_canonical_type(t);
		if (isize *slot = map_get(&gen->type_info_slot_by_hash, h)) {
			if (*slot > 0 && *slot < gen->type_info_count) {
				return gen->type_info_ids[*slot];
			}
		}
	}
	isize idx = type_info_index(gen->info, t, false);
	if (idx <= 0 || idx >= gen->type_info_count) return CL_INVALID_ID;
	return gen->type_info_ids[idx];
}

gb_internal u8 cb_struct_field_flags(Entity *f) {
	u8 flags = 0;
	if (f->flags & EntityFlag_Using) flags |= 1 << 0;
	if (f->flags & EntityFlag_Subtype) flags |= 1 << 1;
	if (f->flags & EntityFlag_SoaSplit) flags |= 1 << 2;
	return flags;
}

gb_internal void cb_write_type_info_slice_of_ptrs(cbGenerator *gen, u8 *buf, i64 off, ClDataId const *ptrs, isize count, Array<ClDataReloc> *relocs) {
	if (count <= 0) return;
	i64 arr_sz = count * 8;
	u8 *abuf = gb_alloc_array(temporary_allocator(), u8, arr_sz);
	gb_zero_size(abuf, arr_sz);
	Array<ClDataReloc> arelocs = {};
	array_init(&arelocs, temporary_allocator());
	for (isize i = 0; i < count; i++) {
		cb_write_ptr_reloc(abuf, i * 8, ptrs[i], 0, &arelocs);
	}
	ClDataId arr_id = cb_intern_rodata_blob(gen, abuf, arr_sz, 8, arelocs.data, arelocs.count, ".tip.");
	cb_write_ptr_reloc(buf, off, arr_id, 0, relocs);
	i64 c = count;
	gb_memmove(buf + off + 8, &c, 8);
}

gb_internal void cb_write_type_info_slice_of_strings(cbGenerator *gen, u8 *buf, i64 off, String const *strs, isize count, Array<ClDataReloc> *relocs) {
	if (count <= 0) return;
	i64 arr_sz = count * 16;
	u8 *abuf = gb_alloc_array(temporary_allocator(), u8, arr_sz);
	gb_zero_size(abuf, arr_sz);
	Array<ClDataReloc> arelocs = {};
	array_init(&arelocs, temporary_allocator());
	for (isize i = 0; i < count; i++) {
		cb_write_string_field(gen, abuf, i * 16, strs[i], &arelocs);
	}
	ClDataId arr_id = cb_intern_rodata_blob(gen, abuf, arr_sz, 8, arelocs.data, arelocs.count, ".tis.");
	cb_write_ptr_reloc(buf, off, arr_id, 0, relocs);
	i64 c = count;
	gb_memmove(buf + off + 8, &c, 8);
}

gb_internal void cb_emit_type_info_data(cbGenerator *gen) {
	if (build_context.no_rtti) return;
	if (gen->info == nullptr || gen->info->runtime_package == nullptr) return;
	if (t_type_info == nullptr || t_type_info_variant == nullptr) return;

	isize count = gen->info->type_info_types_hash_map.count;
	if (count <= 0) return;

	gen->type_info_count = count;
	gen->type_info_ids = gb_alloc_array(heap_allocator(), ClDataId, count);
	for (isize i = 0; i < count; i++) gen->type_info_ids[i] = CL_INVALID_ID;

	char *err = nullptr;

	// Pre-declare every occupied slot so self-referential/cyclic types can emit relocs immediately.
	{
		ClDataId z0 = cl_declare_data(gen->mod, "__$ti-0", CL_LINKAGE_LOCAL, false, false, &err);
		gen->type_info_ids[0] = z0;
		i64 sz0 = gb_max(1, type_size_of(t_type_info));
		i64 al0 = gb_max(1, type_align_of(t_type_info));
		cl_define_data(gen->mod, z0, nullptr, cast(size_t)sz0, true, cast(u64)al0, nullptr, nullptr, 0, &err);
	}

	// Re-hash occupied type_info entries in deterministic canonical hash order so
	// type_table slots and __$ti-* symbols do not depend on parallel checker scheduling.
	struct cbTiEntry {
		Type *type;
		u64   hash;
	};
	Array<cbTiEntry> entries = {};
	array_init(&entries, temporary_allocator());
	for (isize i = 0; i < count; i++) {
		auto const &tt = gen->info->type_info_types_hash_map[i];
		if (tt.type == nullptr || tt.type == t_invalid || tt.hash == 0) continue;
		cbTiEntry e = {tt.type, tt.hash};
		array_add(&entries, e);
	}
	auto cb_ti_entry_cmp = [](void const *ap, void const *bp) -> i32 {
		cbTiEntry const *a = cast(cbTiEntry const *)ap;
		cbTiEntry const *b = cast(cbTiEntry const *)bp;
		if (a->hash != b->hash) return a->hash < b->hash ? -1 : 1;
		return 0;
	};
	if (entries.count > 1) {
		gb_sort_array(entries.data, entries.count, cb_ti_entry_cmp);
	}

	Type **slot_types = gb_alloc_array(temporary_allocator(), Type *, count);
	gb_zero_size(slot_types, count * sizeof(Type *));
	map_init(&gen->type_info_slot_by_hash, gb_max(16, entries.count));

	for (isize ei = 0; ei < entries.count; ei++) {
		cbTiEntry const &e = entries[ei];
		if (map_get(&gen->type_info_slot_by_hash, e.hash) != nullptr) continue;
		isize slot = type_info_table_home_index(e.hash, count);
		for (;;) {
			if (slot == 0 || slot_types[slot] != nullptr) {
				slot = (slot + 1) % count;
				continue;
			}
			break;
		}
		slot_types[slot] = e.type;
		map_set(&gen->type_info_slot_by_hash, e.hash, slot);
	}

	// Pre-declare every occupied slot in deterministic ascending slot order.
	for (isize idx = 1; idx < count; idx++) {
		if (slot_types[idx] == nullptr) continue;
		char name[64] = {};
		gb_snprintf(name, 63, "__$ti-%lld", cast(long long)idx);
		gen->type_info_ids[idx] = cl_declare_data(gen->mod, name, CL_LINKAGE_LOCAL, false, false, &err);
	}

	i64 ti_align = gb_max(1, type_align_of(t_type_info));
	Type *ti_bt = base_type(t_type_info);
	i64 off_size  = type_offset_of(ti_bt, 0);
	i64 off_align = type_offset_of(ti_bt, 1);
	i64 off_flags = type_offset_of(ti_bt, 2);
	i64 off_id    = type_offset_of(ti_bt, 3);
	i64 off_var   = type_offset_of(ti_bt, 4);
	i64 var_tag_off = align_formula(t_type_info_variant->Union.variant_block_size, union_tag_size(t_type_info_variant));
	i64 var_tag_sz  = union_tag_size(t_type_info_variant);

	for (isize idx = 1; idx < count; idx++) {
		Type *t = slot_types[idx];
		if (t == nullptr) continue;

		Type *rec = cb_type_info_record_type(t);
		Type *rec_bt = rec != nullptr ? base_type(rec) : ti_bt;
		i64 rsz = gb_max(1, type_size_of(rec_bt));
		u8 *buf = gb_alloc_array(temporary_allocator(), u8, rsz);
		gb_zero_size(buf, rsz);
		Array<ClDataReloc> relocs = {};
		array_init(&relocs, temporary_allocator());

		// Header: Type_Info
		i64 t_sz = type_size_of(t);
		i64 t_al = type_align_of(t);
		u32 t_fl = type_info_flags_of_type(t);
		u64 t_id = type_hash_canonical_type(default_type(t));
		gb_memmove(buf + off_size,  &t_sz, 8);
		gb_memmove(buf + off_align, &t_al, 8);
		gb_memmove(buf + off_flags, &t_fl, 4);
		gb_memmove(buf + off_id,    &t_id, 8);

		if (rec != nullptr) {
			i64 tag_index = union_variant_index_checked(t_type_info_variant, alloc_type_pointer(rec));
			cb_write_ptr_reloc(buf, off_var, gen->type_info_ids[idx], 0, &relocs);
			if (var_tag_sz > 0 && var_tag_sz <= 8) {
				gb_memmove(buf + off_var + var_tag_off, &tag_index, var_tag_sz);
			}
		}

		// Record body fields (field 0 is `using _: Type_Info`)
		auto foff = [&](isize field_idx) -> i64 {
			if (rec_bt == nullptr || rec_bt->kind != Type_Struct || field_idx < 0 || field_idx >= rec_bt->Struct.fields.count) {
				gb_printf_err("[cb-rtti] bad foff(%td) on kind=%d t_kind=%d fields=%td\n",
					field_idx, rec_bt ? cast(int)rec_bt->kind : -1, cast(int)t->kind,
					(rec_bt && rec_bt->kind == Type_Struct) ? rec_bt->Struct.fields.count : -1);
				return 0;
			}
			return type_offset_of(rec_bt, field_idx);
		};

		switch (t->kind) {
		case Type_Named: {
			String pkg_name = t->Named.type_name->pkg ? t->Named.type_name->pkg->name : str_lit("");
			String proc_name = {};
			if (DeclInfo *pd = t->Named.type_name->parent_proc_decl.load()) {
				Entity *pe = pd->entity.load();
				if (pe && pe->kind == Entity_Procedure) proc_name = pe->token.string;
			}
			ClDataId loc_id = cb_emit_source_code_location_data(gen, proc_name, t->Named.type_name->token.pos);
			cb_write_string_field(gen, buf, foff(1), t->Named.type_name->token.string, &relocs);
			cb_write_ptr_reloc(buf, foff(2), cb_ti_ptr_for_type(gen, t->Named.base), 0, &relocs);
			cb_write_string_field(gen, buf, foff(3), pkg_name, &relocs);
			cb_write_ptr_reloc(buf, foff(4), loc_id, 0, &relocs);
			break;
		}
		case Type_Basic: {
			u8 endian = 0;
			if (t->Basic.flags & BasicFlag_EndianLittle) endian = 1;
			else if (t->Basic.flags & BasicFlag_EndianBig) endian = 2;
			if (rec == t_type_info_integer) {
				u8 is_signed = (t->Basic.flags & BasicFlag_Unsigned) == 0 ? 1 : 0;
				buf[foff(1)] = is_signed;
				buf[foff(2)] = endian;
			} else if (rec == t_type_info_float) {
				buf[foff(1)] = endian;
			} else if (rec == t_type_info_string) {
				u8 is_c = (t->Basic.kind == Basic_cstring || t->Basic.kind == Basic_cstring16) ? 1 : 0;
				u8 enc  = (t->Basic.kind == Basic_string16 || t->Basic.kind == Basic_cstring16) ? 1 : 0;
				buf[foff(1)] = is_c;
				buf[foff(2)] = enc;
			}
			break;
		}
		case Type_Pointer:
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Pointer.elem), 0, &relocs);
			break;
		case Type_MultiPointer:
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->MultiPointer.elem), 0, &relocs);
			break;
		case Type_SoaPointer:
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->SoaPointer.elem), 0, &relocs);
			break;
		case Type_Array: {
			i64 ez = type_size_of(t->Array.elem);
			i64 cnt = t->Array.count;
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Array.elem), 0, &relocs);
			gb_memmove(buf + foff(2), &ez, 8);
			gb_memmove(buf + foff(3), &cnt, 8);
			break;
		}
		case Type_EnumeratedArray: {
			i64 ez = type_size_of(t->EnumeratedArray.elem);
			i64 cnt = t->EnumeratedArray.count;
			i64 minv = exact_value_to_i64(*t->EnumeratedArray.min_value);
			i64 maxv = exact_value_to_i64(*t->EnumeratedArray.max_value);
			u8 sp = t->EnumeratedArray.is_sparse ? 1 : 0;
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->EnumeratedArray.elem), 0, &relocs);
			cb_write_ptr_reloc(buf, foff(2), cb_ti_ptr_for_type(gen, t->EnumeratedArray.index), 0, &relocs);
			gb_memmove(buf + foff(3), &ez, 8);
			gb_memmove(buf + foff(4), &cnt, 8);
			gb_memmove(buf + foff(5), &minv, 8);
			gb_memmove(buf + foff(6), &maxv, 8);
			buf[foff(7)] = sp;
			break;
		}
		case Type_DynamicArray: {
			i64 ez = type_size_of(t->DynamicArray.elem);
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->DynamicArray.elem), 0, &relocs);
			gb_memmove(buf + foff(2), &ez, 8);
			break;
		}
		case Type_FixedCapacityDynamicArray: {
			i64 ez = type_size_of(t->FixedCapacityDynamicArray.elem);
			i64 cap = t->FixedCapacityDynamicArray.capacity;
			i64 loff = type_offset_of(t, 1);
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->FixedCapacityDynamicArray.elem), 0, &relocs);
			gb_memmove(buf + foff(2), &ez, 8);
			gb_memmove(buf + foff(3), &cap, 8);
			gb_memmove(buf + foff(4), &loff, 8);
			break;
		}
		case Type_Slice: {
			i64 ez = type_size_of(t->Slice.elem);
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Slice.elem), 0, &relocs);
			gb_memmove(buf + foff(2), &ez, 8);
			break;
		}
		case Type_Proc: {
			if (t->Proc.params) cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Proc.params), 0, &relocs);
			if (t->Proc.results) cb_write_ptr_reloc(buf, foff(2), cb_ti_ptr_for_type(gen, t->Proc.results), 0, &relocs);
			buf[foff(3)] = t->Proc.variadic ? 1 : 0;
			buf[foff(4)] = cast(u8)t->Proc.calling_convention;
			break;
		}
		case Type_Tuple: {
			isize n = t->Tuple.variables.count;
			if (n > 0) {
				ClDataId *ptrs = gb_alloc_array(temporary_allocator(), ClDataId, n);
				String *names = gb_alloc_array(temporary_allocator(), String, n);
				for (isize k = 0; k < n; k++) {
					Entity *f = t->Tuple.variables[k];
					ptrs[k] = cb_ti_ptr_for_type(gen, f->type);
					names[k] = f->token.string;
				}
				cb_write_type_info_slice_of_ptrs(gen, buf, foff(1), ptrs, n, &relocs);
				cb_write_type_info_slice_of_strings(gen, buf, foff(2), names, n, &relocs);
			}
			break;
		}
		case Type_Enum: {
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Enum.base_type), 0, &relocs);
			isize n = t->Enum.fields.count;
			if (n > 0) {
				String *names = gb_alloc_array(temporary_allocator(), String, n);
				i64 *vals = gb_alloc_array(temporary_allocator(), i64, n);
				for (isize k = 0; k < n; k++) {
					names[k] = t->Enum.fields[k]->token.string;
					vals[k] = exact_value_to_i64(t->Enum.fields[k]->Constant.value);
				}
				cb_write_type_info_slice_of_strings(gen, buf, foff(2), names, n, &relocs);
				ClDataId val_id = cb_intern_rodata_blob(gen, vals, n * 8, 8, nullptr, 0, ".tiev.");
				cb_write_ptr_reloc(buf, foff(3), val_id, 0, &relocs);
				i64 nc = n;
				gb_memmove(buf + foff(3) + 8, &nc, 8);
			}
			break;
		}
		case Type_Union: {
			isize n = t->Union.variants.count;
			if (n > 0) {
				ClDataId *ptrs = gb_alloc_array(temporary_allocator(), ClDataId, n);
				for (isize k = 0; k < n; k++) ptrs[k] = cb_ti_ptr_for_type(gen, t->Union.variants[k]);
				cb_write_type_info_slice_of_ptrs(gen, buf, foff(1), ptrs, n, &relocs);
			}
			i64 ts = union_tag_size(t);
			if (ts > 0) {
				i64 toff = align_formula(t->Union.variant_block_size, ts);
				gb_memmove(buf + foff(2), &toff, 8);
				cb_write_ptr_reloc(buf, foff(3), cb_ti_ptr_for_type(gen, union_tag_type(t)), 0, &relocs);
			}
			if (is_type_comparable(t) && !is_type_simple_compare(t)) {
				cb_write_func_reloc(buf, foff(4), cb_get_equal_proc_id(gen, t), &relocs);
			}
			buf[foff(5)] = t->Union.custom_align != 0 ? 1 : 0;
			buf[foff(6)] = t->Union.kind == UnionType_no_nil ? 1 : 0;
			buf[foff(7)] = t->Union.kind == UnionType_shared_nil ? 1 : 0;
			break;
		}
		case Type_Struct: {
			u8 flags = 0;
			if (t->Struct.is_packed)      flags |= 1 << 0;
			if (t->Struct.is_raw_union)   flags |= 1 << 1;
			if (t->Struct.is_all_or_none) flags |= 1 << 2;
			if (t->Struct.custom_align)   flags |= 1 << 3;
			if (t->Struct.is_simple)      flags |= 1 << 4;
			if (t->Struct.is_no_copy)     flags |= 1 << 5;
			buf[foff(7)] = flags;
			if (t->Struct.soa_kind != StructSoa_None) {
				u8 sk = cast(u8)t->Struct.soa_kind;
				i32 sc = cast(i32)t->Struct.soa_count;
				buf[foff(8)] = sk;
				gb_memmove(buf + foff(9), &sc, 4);
				cb_write_ptr_reloc(buf, foff(10), cb_ti_ptr_for_type(gen, t->Struct.soa_elem), 0, &relocs);
			}
			if (is_type_comparable(t) && !is_type_simple_compare(t)) {
				cb_write_func_reloc(buf, foff(11), cb_get_equal_proc_id(gen, t), &relocs);
			}
			isize n = t->Struct.fields.count;
			if (n > 0) {
				type_set_offsets(t);
				ClDataId *ptrs = gb_alloc_array(temporary_allocator(), ClDataId, n);
				String *names  = gb_alloc_array(temporary_allocator(), String, n);
				u64 *offsets   = gb_alloc_array(temporary_allocator(), u64, n);
				u8 *fflags     = gb_alloc_array(temporary_allocator(), u8, n);
				String *tags   = gb_alloc_array(temporary_allocator(), String, n);
				for (isize k = 0; k < n; k++) {
					Entity *f = t->Struct.fields[k];
					ptrs[k] = cb_ti_ptr_for_type(gen, f->type);
					names[k] = f->token.string;
					offsets[k] = t->Struct.is_raw_union ? 0 : cast(u64)t->Struct.offsets[k];
					fflags[k] = cb_struct_field_flags(f);
					tags[k] = t->Struct.tags != nullptr ? t->Struct.tags[k] : str_lit("");
				}
				u8 *pbuf = gb_alloc_array(temporary_allocator(), u8, n * 8);
				gb_zero_size(pbuf, n * 8);
				Array<ClDataReloc> prelocs = {};
				array_init(&prelocs, temporary_allocator());
				for (isize k = 0; k < n; k++) cb_write_ptr_reloc(pbuf, k * 8, ptrs[k], 0, &prelocs);
				ClDataId types_id = cb_intern_rodata_blob(gen, pbuf, n * 8, 8, prelocs.data, prelocs.count, ".tist.");

				u8 *nbuf = gb_alloc_array(temporary_allocator(), u8, n * 16);
				gb_zero_size(nbuf, n * 16);
				Array<ClDataReloc> nrelocs = {};
				array_init(&nrelocs, temporary_allocator());
				for (isize k = 0; k < n; k++) cb_write_string_field(gen, nbuf, k * 16, names[k], &nrelocs);
				ClDataId names_id = cb_intern_rodata_blob(gen, nbuf, n * 16, 8, nrelocs.data, nrelocs.count, ".tisn.");

				ClDataId offs_id = cb_intern_rodata_blob(gen, offsets, n * 8, 8, nullptr, 0, ".tiso.");
				ClDataId fl_id   = cb_intern_rodata_blob(gen, fflags, n, 1, nullptr, 0, ".tisf.");

				u8 *tbuf = gb_alloc_array(temporary_allocator(), u8, n * 16);
				gb_zero_size(tbuf, n * 16);
				Array<ClDataReloc> trelocs = {};
				array_init(&trelocs, temporary_allocator());
				for (isize k = 0; k < n; k++) cb_write_string_field(gen, tbuf, k * 16, tags[k], &trelocs);
				ClDataId tags_id = cb_intern_rodata_blob(gen, tbuf, n * 16, 8, trelocs.data, trelocs.count, ".tistg.");

				i32 nc = cast(i32)n;
				cb_write_ptr_reloc(buf, foff(1), types_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(2), names_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(3), offs_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(4), fl_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(5), tags_id, 0, &relocs);
				gb_memmove(buf + foff(6), &nc, 4);
			}
			break;
		}
		case Type_Map: {
			init_map_internal_debug_types(t);
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Map.key), 0, &relocs);
			cb_write_ptr_reloc(buf, foff(2), cb_ti_ptr_for_type(gen, t->Map.value), 0, &relocs);
			cb_write_ptr_reloc(buf, foff(3), cb_get_map_info_data(gen, t), 0, &relocs);
			break;
		}
		case Type_BitSet: {
			Type *underlying = t->BitSet.underlying != nullptr ? t->BitSet.underlying : bit_set_to_int(t);
			u8 is_exp = t->BitSet.underlying != nullptr ? 1 : 0;
			i64 lo = t->BitSet.lower;
			i64 hi = t->BitSet.upper;
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->BitSet.elem), 0, &relocs);
			cb_write_ptr_reloc(buf, foff(2), cb_ti_ptr_for_type(gen, underlying), 0, &relocs);
			buf[foff(3)] = is_exp;
			gb_memmove(buf + foff(4), &lo, 8);
			gb_memmove(buf + foff(5), &hi, 8);
			break;
		}
		case Type_SimdVector: {
			i64 ez = type_size_of(t->SimdVector.elem);
			i64 cnt = t->SimdVector.count;
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->SimdVector.elem), 0, &relocs);
			gb_memmove(buf + foff(2), &ez, 8);
			gb_memmove(buf + foff(3), &cnt, 8);
			break;
		}
		case Type_Matrix: {
			i64 ez = type_size_of(t->Matrix.elem);
			i64 stride = matrix_type_stride_in_elems(t);
			i64 rows = t->Matrix.row_count;
			i64 cols = t->Matrix.column_count;
			u8 rm = t->Matrix.is_row_major ? 1 : 0;
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->Matrix.elem), 0, &relocs);
			gb_memmove(buf + foff(2), &ez, 8);
			gb_memmove(buf + foff(3), &stride, 8);
			gb_memmove(buf + foff(4), &rows, 8);
			gb_memmove(buf + foff(5), &cols, 8);
			buf[foff(6)] = rm;
			break;
		}
		case Type_BitField: {
			cb_write_ptr_reloc(buf, foff(1), cb_ti_ptr_for_type(gen, t->BitField.backing_type), 0, &relocs);
			isize n = t->BitField.fields.count;
			if (n > 0) {
				String *names = gb_alloc_array(temporary_allocator(), String, n);
				ClDataId *ptrs = gb_alloc_array(temporary_allocator(), ClDataId, n);
				u64 *bsizes = gb_alloc_array(temporary_allocator(), u64, n);
				u64 *boffs  = gb_alloc_array(temporary_allocator(), u64, n);
				String *tags = gb_alloc_array(temporary_allocator(), String, n);
				u64 boff = 0;
				for (isize k = 0; k < n; k++) {
					Entity *f = t->BitField.fields[k];
					names[k] = f->token.string;
					ptrs[k] = cb_ti_ptr_for_type(gen, f->type);
					bsizes[k] = cast(u64)t->BitField.bit_sizes[k];
					boffs[k] = boff;
					boff += bsizes[k];
					tags[k] = t->BitField.tags != nullptr ? t->BitField.tags[k] : str_lit("");
				}
				u8 *nbuf = gb_alloc_array(temporary_allocator(), u8, n * 16);
				gb_zero_size(nbuf, n * 16);
				Array<ClDataReloc> nrelocs = {};
				array_init(&nrelocs, temporary_allocator());
				for (isize k = 0; k < n; k++) cb_write_string_field(gen, nbuf, k * 16, names[k], &nrelocs);
				ClDataId names_id = cb_intern_rodata_blob(gen, nbuf, n * 16, 8, nrelocs.data, nrelocs.count, ".tibn.");

				u8 *pbuf = gb_alloc_array(temporary_allocator(), u8, n * 8);
				gb_zero_size(pbuf, n * 8);
				Array<ClDataReloc> prelocs = {};
				array_init(&prelocs, temporary_allocator());
				for (isize k = 0; k < n; k++) cb_write_ptr_reloc(pbuf, k * 8, ptrs[k], 0, &prelocs);
				ClDataId types_id = cb_intern_rodata_blob(gen, pbuf, n * 8, 8, prelocs.data, prelocs.count, ".tibt.");

				ClDataId bsz_id  = cb_intern_rodata_blob(gen, bsizes, n * 8, 8, nullptr, 0, ".tibs.");
				ClDataId boff_id = cb_intern_rodata_blob(gen, boffs,  n * 8, 8, nullptr, 0, ".tibo.");

				u8 *tbuf = gb_alloc_array(temporary_allocator(), u8, n * 16);
				gb_zero_size(tbuf, n * 16);
				Array<ClDataReloc> trelocs = {};
				array_init(&trelocs, temporary_allocator());
				for (isize k = 0; k < n; k++) cb_write_string_field(gen, tbuf, k * 16, tags[k], &trelocs);
				ClDataId tags_id = cb_intern_rodata_blob(gen, tbuf, n * 16, 8, trelocs.data, trelocs.count, ".tibtg.");

				i64 nc = n;
				cb_write_ptr_reloc(buf, foff(2), names_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(3), types_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(4), bsz_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(5), boff_id, 0, &relocs);
				cb_write_ptr_reloc(buf, foff(6), tags_id, 0, &relocs);
				gb_memmove(buf + foff(7), &nc, 8);
			}
			break;
		}
		}

		if (!cl_define_data(gen->mod, gen->type_info_ids[idx], buf, cast(size_t)rsz, false, cast(u64)ti_align, nullptr, relocs.data, cast(size_t)relocs.count, &err)) {
			cb_report_error("cl_define_data(__$ti) failed", err);
			gen->had_error = true;
		}
	}

	// Emit __$type_info_data pointer table
	i64 tbl_sz = count * 8;
	u8 *tbl_buf = gb_alloc_array(temporary_allocator(), u8, tbl_sz);
	gb_zero_size(tbl_buf, tbl_sz);
	Array<ClDataReloc> tbl_relocs = {};
	array_init(&tbl_relocs, temporary_allocator());
	for (isize i = 0; i < count; i++) {
		if (gen->type_info_ids[i] != CL_INVALID_ID) {
			cb_write_ptr_reloc(tbl_buf, i * 8, gen->type_info_ids[i], 0, &tbl_relocs);
		}
	}
	ClDataId tbl_id = cl_declare_data(gen->mod, "__$type_info_data", CL_LINKAGE_LOCAL, false, false, &err);
	if (!cl_define_data(gen->mod, tbl_id, tbl_buf, cast(size_t)tbl_sz, false, 8, nullptr, tbl_relocs.data, cast(size_t)tbl_relocs.count, &err)) {
		cb_report_error("cl_define_data(__$type_info_data) failed", err);
		gen->had_error = true;
	}
	gen->type_table_id = tbl_id;
	gen->has_type_table = true;

	// Define runtime.type_table slice {__$type_info_data, count}
	if (gen->type_table_entity != nullptr) {
		ClDataId tt_did = cb_declare_global(gen, gen->type_table_entity);
		u8 slice_buf[16] = {};
		i64 len = count;
		gb_memmove(slice_buf + 8, &len, 8);
		ClDataReloc sreloc = {0, CL_RELOC_DATA, tbl_id, 0};
		if (!cl_define_data(gen->mod, tt_did, slice_buf, 16, false, 8, nullptr, &sreloc, 1, &err)) {
			cb_report_error("cl_define_data(runtime.type_table) failed", err);
			gen->had_error = true;
		}
	}
}
