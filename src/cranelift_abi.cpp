gb_internal void cb_add_foreign_library(cbGenerator *gen, Entity *lib) {
	if (lib == nullptr) return;
	if (lib->kind != Entity_LibraryName) return;
	mutex_lock(&gen->foreign_mutex);
	if (!ptr_set_update(&gen->foreign_libraries_set, lib)) {
		array_add(&gen->foreign_libraries, lib);
	}
	mutex_unlock(&gen->foreign_mutex);
}

gb_internal String cb_compute_deterministic_entity_name(Entity *e, u64 disambiguator) {
	if (e == nullptr) return str_lit("");
	if (e->kind == Entity_Procedure) {
		EntityProcedureCold const *cold = entity_procedure_cold(e);
		if (((e->flags & EntityFlag_CustomLinkName) || e->Procedure.is_foreign || e->Procedure.is_export || (e->flags & EntityFlag_CustomLinkage_Strong) || (e->flags & EntityFlag_Require)) && cold->link_name.len != 0) {
			return cold->link_name;
		}
		if (e->Procedure.is_foreign || e->Procedure.is_export) {
			return e->token.string;
		}
	} else if (e->kind == Entity_Variable) {
		EntityVariableCold const *cold = entity_variable_cold(e);
		if ((e->flags & EntityFlag_CustomLinkName) || (e->Variable.is_foreign && cold->link_name.len != 0)) {
			return cold->link_name;
		}
		if (e->Variable.is_foreign) {
			return e->token.string;
		}
		if (e->Variable.is_export) {
			return cold->link_name.len != 0 ? cold->link_name : e->token.string;
		}
	}

	Fingerprint h = {};
	fp_add(&h, e->pkg != nullptr ? e->pkg->fullpath : str_lit(""));
	fp_add(&h, e->token.string);
	fp_add(&h, cast(u64)e->kind);

	Type *full_t = (e->kind == Entity_Procedure && proc_entity_full_type(e) != nullptr) ? proc_entity_full_type(e) : e->type;
	u64 type_h = full_t != nullptr ? type_hash_canonical_type(default_type(full_t)) : 0;
	fp_add(&h, type_h);

	if (e->kind == Entity_Procedure && full_t != nullptr) {
		Type *bt = base_type(full_t);
		if (bt != nullptr && bt->kind == Type_Proc && bt->Proc.params != nullptr) {
			for (Entity *param : bt->Proc.params->Tuple.variables) {
				if (param != nullptr && param->kind == Entity_Constant) {
					fp_add(&h, param->token.string);
					fp_add(&h, cast(u64)param->Constant.value.kind);
					if (param->Constant.value.kind == ExactValue_Procedure && param->Constant.value.value_procedure != nullptr) {
						Entity *pe = strip_entity_wrapping(param->Constant.value.value_procedure);
						if (pe != nullptr) {
							fp_name(&h, pe);
						} else {
							Ast *pexpr = unparen_expr(param->Constant.value.value_procedure);
							if (pexpr != nullptr && pexpr->kind == Ast_ProcLit && pexpr->ProcLit.decl != nullptr) {
								fp_literal(&h, pexpr->ProcLit.decl);
							}
						}
					}
				}
			}
		}
	}

	bool is_file_private = (e->flags & EntityFlag_NotExported) != 0 ||
	                       (e->file != nullptr && (e->file->flags & AstFile_IsPrivateFile) != 0);
	if (is_file_private && e->file != nullptr) {
		fp_add(&h, e->file->fullpath);
	}

	if (e->scope == nullptr || (e->scope->flags & ScopeFlag_File) == 0) {
		if (e->scope != nullptr) {
			fp_add(&h, cast(u64)e->scope->index);
		}
		if (e->decl_info != nullptr) {
			DeclInfo *parent = nullptr;
			if (e->decl_info->proc != nullptr) {
				parent = enclosing_proc_decl(e->decl_info);
			} else {
				for (DeclInfo *d = e->decl_info->parent; d != nullptr; d = d->parent) {
					if (d->proc_lit != nullptr) {
						parent = d;
						break;
					}
				}
			}
			for (; parent != nullptr; parent = (parent->proc != nullptr ? enclosing_proc_decl(parent) : nullptr)) {
				Entity *pe = parent->entity.load(std::memory_order_relaxed);
				if (pe != nullptr) {
					fp_name(&h, pe);
					if (pe->scope != nullptr && (pe->scope->flags & ScopeFlag_File) != 0) {
						break;
					}
				} else if (parent->proc != nullptr) {
					fp_literal(&h, parent);
				}
			}
		}
	}

	if (disambiguator != 0) {
		fp_add(&h, disambiguator);
	}

	gbString s = gb_string_make(permanent_allocator(), "");
	if (e->pkg != nullptr && e->pkg->name.len != 0) {
		s = gb_string_append_length(s, e->pkg->name.text, e->pkg->name.len);
		s = gb_string_appendc(s, ".");
	}
	String fallback = (e->kind == Entity_Variable) ? str_lit("var") : str_lit("anon");
	String tok = e->token.string.len != 0 ? e->token.string : fallback;
	s = gb_string_append_length(s, tok.text, tok.len);
	s = gb_string_append_fmt(s, "__%016llx", cast(unsigned long long)h.hash);
	return make_string(cast(u8 *)s, gb_string_length(s));
}

gb_internal String cb_entity_name(cbGenerator *gen, Entity *e) {
	if (e == nullptr) return str_lit("");
	if (String *found = map_get(&gen->entity_names, e)) {
		return *found;
	}
	if (gen->multi != nullptr) {
		String planned = cb_lookup_multi_entity_name(gen->multi, e);
		if (planned.len != 0) {
			map_set(&gen->entity_names, e, planned);
			return planned;
		}
		bool is_file_scope = (e->scope != nullptr && (e->scope->flags & ScopeFlag_File) != 0);
		bool is_cross_nested = (e->kind == Entity_Procedure && ((e->flags & EntityFlag_PolyConstArg) != 0 || cb_is_asm_referenced_proc(gen, e)));
		if (is_file_scope || is_cross_nested ||
		    (e->kind == Entity_Procedure && (e->Procedure.is_foreign || e->Procedure.is_export || (e->flags & (EntityFlag_CustomLinkName|EntityFlag_CustomLinkage_Strong|EntityFlag_Require)) != 0)) ||
		    (e->kind == Entity_Variable && (e->Variable.is_foreign || e->Variable.is_export || (e->flags & EntityFlag_CustomLinkName) != 0))) {
			String name = cb_compute_deterministic_entity_name(e, 0);
			map_set(&gen->entity_names, e, name);
			return name;
		}
	}
	String name = {};
	if (e->kind == Entity_Procedure) {
		EntityProcedureCold const *cold = entity_procedure_cold(e);
		if (((e->flags & EntityFlag_CustomLinkName) || e->Procedure.is_foreign || e->Procedure.is_export || (e->flags & EntityFlag_CustomLinkage_Strong) || (e->flags & EntityFlag_Require)) && cold->link_name.len != 0) {
			name = cold->link_name;
		} else if (e->Procedure.is_foreign) {
			name = e->token.string;
		} else if (e->Procedure.is_export) {
			name = e->token.string;
		} else {
			gbString s = gb_string_make(permanent_allocator(), "");
			if (e->pkg != nullptr && e->pkg->name.len != 0) {
				s = gb_string_append_length(s, e->pkg->name.text, e->pkg->name.len);
				s = gb_string_appendc(s, ".");
			}
			String tok = e->token.string.len != 0 ? e->token.string : str_lit("anon");
			s = gb_string_append_length(s, tok.text, tok.len);
			s = gb_string_append_fmt(s, "__%llu", cast(unsigned long long)(++gen->anon_counter));
			name = make_string(cast(u8 *)s, gb_string_length(s));
		}
	} else if (e->kind == Entity_Variable) {
		EntityVariableCold const *cold = entity_variable_cold(e);
		if ((e->flags & EntityFlag_CustomLinkName) || (e->Variable.is_foreign && cold->link_name.len != 0)) {
			name = cold->link_name;
		} else if (e->Variable.is_foreign) {
			name = e->token.string;
		} else if (e->Variable.is_export) {
			name = cold->link_name.len != 0 ? cold->link_name : e->token.string;
		} else {
			gbString s = gb_string_make(permanent_allocator(), "");
			if (e->pkg != nullptr && e->pkg->name.len != 0) {
				s = gb_string_append_length(s, e->pkg->name.text, e->pkg->name.len);
				s = gb_string_appendc(s, ".");
			}
			String tok = e->token.string.len != 0 ? e->token.string : str_lit("var");
			s = gb_string_append_length(s, tok.text, tok.len);
			s = gb_string_append_fmt(s, "__%llu", cast(unsigned long long)(++gen->anon_counter));
			name = make_string(cast(u8 *)s, gb_string_length(s));
		}
	}
	map_set(&gen->entity_names, e, name);
	return name;
}

gb_internal bool cb_is_c_calling_conv(ProcCallingConvention cc) {
	switch (cc) {
	case ProcCC_CDecl:
	case ProcCC_StdCall:
	case ProcCC_FastCall:
	case ProcCC_Win64:
	case ProcCC_SysV:
	case ProcCC_VectorCall:
	case ProcCC_COM:
		return true;
	default:
		return false;
	}
}

gb_internal bool cb_is_com_aggregate_return(Type *t) {
	if (t == nullptr || cb_is_zero_sized(t)) return false;
	Type *bt = base_type(t);
	switch (bt->kind) {
	case Type_Struct:
	case Type_Array:
	case Type_EnumeratedArray:
	case Type_SimdVector:
	case Type_Matrix:
	case Type_Union:
	case Type_Slice:
	case Type_DynamicArray:
	case Type_Tuple:
		return true;
	case Type_Basic:
		return bt->Basic.kind == Basic_string || bt->Basic.kind == Basic_string16 || bt->Basic.kind == Basic_any ||
		       is_type_complex(bt) || is_type_quaternion(bt);
	default:
		return false;
	}
}

gb_internal cbAbiArg cb_classify_c_arg(Type *t, bool is_ret) {
	cbAbiArg a = {};
	a.type = t;
	if (t == nullptr || cb_is_zero_sized(t)) {
		a.kind = cbAbi_Ignore;
		return a;
	}
	i64 sz = type_size_of(t);
	a.byte_size = sz;

	u32 sc = cb_scalar_cl_type(t);
	if (sc != CL_VOID) {
		a.kind = cbAbi_Direct;
		a.cl_types[0] = sc;
		a.cl_count = 1;
		return a;
	}

	if (cb_is_win64()) {
		if (sz == 1 || sz == 2 || sz == 4 || sz == 8) {
			a.kind = cbAbi_PackedInt;
			a.cl_types[0] = cb_int_cl_type(sz);
			a.cl_count = 1;
			return a;
		}
		a.kind = cbAbi_Indirect;
		a.cl_types[0] = CL_I64;
		a.cl_count = 1;
		a.needs_copy = !is_ret;
		return a;
	}

	u32 hfa_cl = CL_VOID;
	isize hfa_n = 0;
	if (!cb_is_sysv_x64() && cb_is_hfa(t, &hfa_cl, &hfa_n)) {
		a.kind = cbAbi_Direct;
		a.cl_count = hfa_n;
		for (isize i = 0; i < hfa_n; i++) {
			a.cl_types[i] = hfa_cl;
		}
		return a;
	}

	if (sz <= 16) {
		a.kind = cbAbi_PackedInt;
		if (sz <= 1) {
			a.cl_types[0] = CL_I8; a.cl_count = 1;
		} else if (sz <= 2) {
			a.cl_types[0] = CL_I16; a.cl_count = 1;
		} else if (sz <= 4) {
			a.cl_types[0] = CL_I32; a.cl_count = 1;
		} else if (sz <= 8) {
			a.cl_types[0] = CL_I64; a.cl_count = 1;
		} else {
			a.cl_types[0] = CL_I64;
			a.cl_types[1] = CL_I64;
			a.cl_count = 2;
		}
		return a;
	}

	a.kind = cbAbi_Indirect;
	a.cl_types[0] = CL_I64;
	a.cl_count = 1;
	a.needs_copy = !is_ret;
	return a;
}

gb_internal cbAbiArg cb_classify_odin_arg(Type *t, bool is_ret) {
	cbAbiArg a = {};
	a.type = t;
	if (t == nullptr || cb_is_zero_sized(t)) {
		a.kind = cbAbi_Ignore;
		return a;
	}
	a.byte_size = type_size_of(t);
	cbFlatLeaf leaves[CB_MAX_ODIN_DIRECT_LEAVES];
	isize count = 0;
	if (cb_try_flatten_type_rec(t, 0, leaves, &count, CB_MAX_ODIN_DIRECT_LEAVES)) {
		if (count == 0) {
			a.kind = cbAbi_Ignore;
			return a;
		}
		bool fits = true;
		if (is_ret && build_context.metrics.arch == TargetArch_amd64) {
			isize int_slots = 0;
			isize flt_slots = 0;
			for (isize i = 0; i < count; i++) {
				u32 ct = leaves[i].cl_type;
				if (ct == CL_F32 || ct == CL_F64 || ct >= CL_I8X16) {
					flt_slots += 1;
				} else if (ct == CL_I128) {
					int_slots += 2;
				} else {
					int_slots += 1;
				}
			}
			if (int_slots > 2 || flt_slots > 2) {
				fits = false;
			}
		}
		if (fits) {
			a.kind = cbAbi_Direct;
			a.cl_count = count;
			for (isize i = 0; i < count; i++) {
				a.cl_types[i] = leaves[i].cl_type;
			}
			return a;
		}
	}
	a.kind = cbAbi_Indirect;
	a.cl_types[0] = CL_I64;
	a.cl_count = 1;
	return a;
}

gb_internal cbProcSig *cb_compute_proc_sig(cbGenerator *gen, Type *proc_type, bool is_foreign, bool is_export, bool is_c_vararg) {
	Type *bt = base_type(proc_type);
	GB_ASSERT(bt->kind == Type_Proc);

	cbProcSig *ps = permanent_alloc_item<cbProcSig>();
	ps->odin_cc = bt->Proc.calling_convention;
	if (ps->odin_cc == ProcCC_Win64) {
		ps->cl_cc = CL_CC_WINDOWS_FASTCALL;
	} else if (ps->odin_cc == ProcCC_SysV) {
		ps->cl_cc = CL_CC_SYSTEM_V;
	} else {
		ps->cl_cc = gen->default_cc;
	}
	ps->is_foreign = is_foreign;
	ps->is_c_vararg = is_c_vararg || bt->Proc.c_vararg;
	ps->is_closure = bt->Proc.is_closure;
	// @(export) only controls symbol linkage; an exported ProcCC_Odin procedure still uses Odin's calling
	// convention and receives the implicit context parameter (matching LLVM).
	bool use_c_abi = is_foreign || cb_is_c_calling_conv(ps->odin_cc);
	ps->has_context = !use_c_abi && (ps->odin_cc == ProcCC_Odin);

	ClSig *cl_sig = cl_sig_new(ps->cl_cc);
	ps->cl_sig = cl_sig;

	// Return type classification
	Type *ret_type = cb_unwrap_single_tuple(bt->Proc.results);
	if (ret_type != nullptr && !cb_is_zero_sized(ret_type)) {
		if (build_context.metrics.os == TargetOs_windows && ps->odin_cc == ProcCC_COM &&
		    cb_is_com_aggregate_return(ret_type) && bt->Proc.params != nullptr && bt->Proc.params->Tuple.variables.count > 0) {
			// Windows COM (MSVC C++ member-function ABI): all aggregate return values (even <= 8B
			// structs like D3D12_CPU_DESCRIPTOR_HANDLE) are returned via a hidden sret pointer
			// passed in the second parameter slot (RDX on x64), immediately after `this` (RCX).
			ps->ret = cbAbiArg{cbAbi_Indirect, ret_type, {CL_I64}, 1, type_size_of(ret_type), false};
			ps->has_sret = true;
			ps->sret_after_first_arg = true;
		} else {
			ps->ret = use_c_abi ? cb_classify_c_arg(ret_type, true) : cb_classify_odin_arg(ret_type, true);
			if (ps->ret.kind == cbAbi_Indirect) {
				ps->has_sret = true;
				cl_sig_add_param(cl_sig, CL_I64, CL_PURPOSE_SRET);
			} else if (ps->ret.kind == cbAbi_Direct || ps->ret.kind == cbAbi_PackedInt) {
				for (isize i = 0; i < ps->ret.cl_count; i++) {
					cl_sig_add_return(cl_sig, ps->ret.cl_types[i]);
				}
			}
		}
	} else {
		ps->ret.kind = cbAbi_Ignore;
	}

	// Parameters
	array_init(&ps->params, permanent_allocator());
	if (bt->Proc.params != nullptr) {
		TypeTuple *tup = &bt->Proc.params->Tuple;
		for (isize i = 0; i < tup->variables.count; i++) {
			Entity *pe = tup->variables[i];
			if (ps->is_c_vararg && i + 1 == tup->variables.count) {
				// Variadic tail is handled dynamically at call sites.
				break;
			}
			bool is_by_ptr = (pe->flags & EntityFlag_ByPtr) != 0;
			cbAbiArg arg = is_by_ptr
				? cbAbiArg{cbAbi_Indirect, pe->type, {CL_I64}, 1, pe->type != nullptr ? type_size_of(pe->type) : 8, false}
				: (use_c_abi ? cb_classify_c_arg(pe->type, false) : cb_classify_odin_arg(pe->type, false));
			array_add(&ps->params, arg);
			if (arg.kind != cbAbi_Ignore) {
				for (isize j = 0; j < arg.cl_count; j++) {
					cl_sig_add_param(cl_sig, arg.cl_types[j], CL_PURPOSE_NORMAL);
				}
			}
			if (i == 0 && ps->has_sret && ps->sret_after_first_arg) {
				cl_sig_add_param(cl_sig, CL_I64, CL_PURPOSE_NORMAL);
			}
		}
	}

	if (ps->is_closure) {
		cl_sig_add_param(cl_sig, CL_I64, CL_PURPOSE_NORMAL);
	}

	if (ps->has_context) {
		cl_sig_add_param(cl_sig, CL_I64, CL_PURPOSE_NORMAL);
	}
	return ps;
}

gb_internal void cb_pack_value_for_abi(cbProcedure *p, cbValue val, cbAbiArg const &arg, Array<ClValue> *out) {
	if (arg.kind == cbAbi_Ignore) return;
	if (arg.kind == cbAbi_Indirect) {
		if (arg.needs_copy && arg.type != nullptr && !cb_is_zero_sized(arg.type)) {
			i64 sz = gb_max(1, type_size_of(arg.type));
			i64 al = gb_max(1, type_align_of(arg.type));
			ClValue tmp = cb_alloc_temp_ptr(p, sz, al);
			cb_store_to_ptr(p, tmp, val, arg.type);
			array_add(out, tmp);
			return;
		}
		array_add(out, cb_value_to_ptr(p, val));
		return;
	}
	if (arg.kind == cbAbi_Direct) {
		if (arg.cl_count == 1) {
			array_add(out, cb_as_scalar(p, val));
			return;
		}
		if (val.kind == cbVal_Scalars && val.scalars.count == arg.cl_count) {
			for (isize i = 0; i < arg.cl_count; i++) {
				array_add(out, val.scalars.vals[i]);
			}
			return;
		}
		ClValue ptr = cb_value_to_ptr(p, val);
		cbFlatType ft = cb_flatten_type(arg.type);
		for (isize i = 0; i < ft.count; i++) {
			array_add(out, cl_load(p->b, ft.leaves[i].cl_type, ptr, cast(i32)ft.leaves[i].byte_offset, CL_MEM_NORMAL));
		}
		return;
	}
	if (arg.kind == cbAbi_PackedInt) {
		ClValue ptr = cb_value_to_ptr(p, val);
		i64 sz = gb_max(1, type_size_of(arg.type));
		i64 touched = (arg.cl_count - 1) * 8 + cb_cl_type_size(arg.cl_types[arg.cl_count - 1]);
		if (sz < touched) {
			i64 slot_sz = (sz <= 8) ? 8 : 16;
			ClStackSlot tmp_slot = cl_create_stack_slot(p->b, cast(u32)slot_sz, 3);
			ClValue tmp_ptr = cl_stack_addr(p->b, CL_I64, tmp_slot, 0);
			cb_emit_memset_zero(p, tmp_ptr, slot_sz, 8);
			cb_emit_memcpy(p, tmp_ptr, ptr, sz, 1, 1);
			ptr = tmp_ptr;
		}
		for (isize i = 0; i < arg.cl_count; i++) {
			array_add(out, cl_load(p->b, arg.cl_types[i], ptr, cast(i32)(i * 8), CL_MEM_NORMAL));
		}
		return;
	}
}

gb_internal cbValue cb_unpack_value_from_abi(cbProcedure *p, cbAbiArg const &arg, ClValue const *vals, isize count, ClValue sret_ptr) {
	if (arg.kind == cbAbi_Ignore) {
		return cb_empty_value(arg.type);
	}
	if (arg.kind == cbAbi_Indirect) {
		return cb_load_from_ptr(p, sret_ptr, arg.type);
	}
	if (arg.kind == cbAbi_Direct) {
		if (count == 1) {
			return cb_scalar_value(vals[0], arg.type);
		}
		cbValue v = {};
		v.kind = cbVal_Scalars;
		v.type = arg.type;
		v.scalars.count = count;
		for (isize i = 0; i < count; i++) {
			v.scalars.vals[i] = vals[i];
		}
		return v;
	}
	if (arg.kind == cbAbi_PackedInt) {
		i64 sz = gb_max(1, type_size_of(arg.type));
		i64 al = gb_max(1, type_align_of(arg.type));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)(sz <= 8 ? 8 : 16), cb_align_shift(gb_max(al, 8)));
		ClValue ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
		for (isize i = 0; i < count; i++) {
			cl_store(p->b, vals[i], ptr, cast(i32)(i * 8), CL_MEM_NORMAL);
		}
		return cb_load_from_ptr(p, ptr, arg.type);
	}
	return cb_empty_value(arg.type);
}

gb_internal ClFuncId cb_declare_proc(cbGenerator *gen, Entity *e) {
	if (ClFuncId *found = map_get(&gen->func_ids, e)) {
		return *found;
	}
	GB_ASSERT(e->kind == Entity_Procedure);
	bool is_foreign = e->Procedure.is_foreign;
	bool is_export  = e->Procedure.is_export;
	Type *bt = base_type(e->type);
	bool is_c_vararg = bt->Proc.c_vararg;
	if (is_foreign) {
		cb_add_foreign_library(gen, entity_procedure_cold(e)->foreign_library);
	}
	String name = cb_entity_name(gen, e);
	if (is_foreign && string_starts_with(name, str_lit("llvm."))) {
		static struct { char const *llvm; char const *libm; } const math_map[] = {
			{"llvm.sin.f32", "sinf"}, {"llvm.sin.f64", "sin"},
			{"llvm.cos.f32", "cosf"}, {"llvm.cos.f64", "cos"},
			{"llvm.tan.f32", "tanf"}, {"llvm.tan.f64", "tan"},
			{"llvm.asin.f32", "asinf"}, {"llvm.asin.f64", "asin"},
			{"llvm.acos.f32", "acosf"}, {"llvm.acos.f64", "acos"},
			{"llvm.atan.f32", "atanf"}, {"llvm.atan.f64", "atan"},
			{"llvm.atan2.f32", "atan2f"}, {"llvm.atan2.f64", "atan2"},
			{"llvm.exp.f32", "expf"}, {"llvm.exp.f64", "exp"},
			{"llvm.exp2.f32", "exp2f"}, {"llvm.exp2.f64", "exp2"},
			{"llvm.log.f32", "logf"}, {"llvm.log.f64", "log"},
			{"llvm.log2.f32", "log2f"}, {"llvm.log2.f64", "log2"},
			{"llvm.log10.f32", "log10f"}, {"llvm.log10.f64", "log10"},
			{"llvm.pow.f32", "powf"}, {"llvm.pow.f64", "pow"},
			{"llvm.sqrt.f32", "sqrtf"}, {"llvm.sqrt.f64", "sqrt"},
			{"llvm.fabs.f32", "fabsf"}, {"llvm.fabs.f64", "fabs"},
			{"llvm.floor.f32", "floorf"}, {"llvm.floor.f64", "floor"},
			{"llvm.ceil.f32", "ceilf"}, {"llvm.ceil.f64", "ceil"},
			{"llvm.trunc.f32", "truncf"}, {"llvm.trunc.f64", "trunc"},
			{"llvm.round.f32", "roundf"}, {"llvm.round.f64", "round"},
			{"llvm.rint.f32", "rintf"}, {"llvm.rint.f64", "rint"},
			{"llvm.nearbyint.f32", "nearbyintf"}, {"llvm.nearbyint.f64", "nearbyint"},
			{"llvm.fma.f32", "fmaf"}, {"llvm.fma.f64", "fma"},
			{"llvm.fmuladd.f32", "fmaf"}, {"llvm.fmuladd.f64", "fma"},
			{"llvm.minnum.f32", "fminf"}, {"llvm.minnum.f64", "fmin"},
			{"llvm.maxnum.f32", "fmaxf"}, {"llvm.maxnum.f64", "fmax"},
			{"llvm.x86.pclmulqdq", "cl_llvm_x86_pclmulqdq"},
			{"llvm.x86.pclmulqdq.256", "cl_llvm_x86_pclmulqdq_256"},
			{"llvm.x86.ssse3.pshuf.b.128", "cl_llvm_x86_ssse3_pshuf_b_128"},
			{"llvm.x86.avx2.psad.bw", "cl_llvm_x86_avx2_psad_bw"},
			{"llvm.x86.avx2.pmadd.wd", "cl_llvm_x86_avx2_pmadd_wd"},
			{"llvm.x86.avx2.pmadd.ub.sw", "cl_llvm_x86_avx2_pmadd_ub_sw"},
			{"llvm.x86.sha256msg1", "cl_llvm_x86_sha256msg1"},
			{"llvm.x86.sha256msg2", "cl_llvm_x86_sha256msg2"},
			{"llvm.x86.sha256rnds2", "cl_llvm_x86_sha256rnds2"},
			{"llvm.x86.vsha512msg1", "cl_llvm_x86_vsha512msg1"},
			{"llvm.x86.vsha512msg2", "cl_llvm_x86_vsha512msg2"},
			{"llvm.x86.vsha512rnds2", "cl_llvm_x86_vsha512rnds2"},
			{"llvm.x86.sha1msg1", "cl_llvm_x86_sha1msg1"},
			{"llvm.x86.sha1msg2", "cl_llvm_x86_sha1msg2"},
			{"llvm.x86.sha1nexte", "cl_llvm_x86_sha1nexte"},
			{"llvm.x86.sha1rnds4", "cl_llvm_x86_sha1rnds4"},
			{"llvm.x86.aesni.aesenc", "cl_llvm_x86_aesenc"},
			{"llvm.x86.aesni.aesenclast", "cl_llvm_x86_aesenclast"},
			{"llvm.x86.aesni.aesdec", "cl_llvm_x86_aesdec"},
			{"llvm.x86.aesni.aesdeclast", "cl_llvm_x86_aesdeclast"},
			{"llvm.x86.aesni.aesimc", "cl_llvm_x86_aesimc"},
			{"llvm.x86.aesni.aeskeygenassist", "cl_llvm_x86_aeskeygenassist"},
			{"llvm.x86.aesni.aesenc.256", "cl_llvm_x86_aesenc_256"},
			{"llvm.x86.aesni.aesenclast.256", "cl_llvm_x86_aesenclast_256"},
			{"llvm.x86.aesni.aesdec.256", "cl_llvm_x86_aesdec_256"},
			{"llvm.x86.aesni.aesdeclast.256", "cl_llvm_x86_aesdeclast_256"},
		};
		for (isize i = 0; i < cast(isize)gb_count_of(math_map); i++) {
			if (name == make_string_c(math_map[i].llvm)) {
				name = make_string_c(math_map[i].libm);
				break;
			}
		}
	}
	if (name == "__$startup_runtime" || name == "__$cleanup_runtime") {
		cbProcSig *sig = cb_compute_proc_sig(gen, e->type, false, false, false);
		map_set(&gen->proc_sigs, e, sig);
		if (name == "__$startup_runtime" && gen->startup_id != CL_INVALID_ID) {
			map_set(&gen->func_ids, e, gen->startup_id);
			return gen->startup_id;
		}
		if (name == "__$cleanup_runtime" && gen->cleanup_id != CL_INVALID_ID) {
			map_set(&gen->func_ids, e, gen->cleanup_id);
			return gen->cleanup_id;
		}
		char *cname = alloc_cstring(temporary_allocator(), name);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(gen->mod, cname, CL_LINKAGE_IMPORT, sig->cl_sig, &err);
		if (fid == CL_INVALID_ID) {
			cb_report_error("cl_declare_func(startup/cleanup) failed", err);
			gen->had_error = true;
		}
		map_set(&gen->func_ids, e, fid);
		return fid;
	}
	cbProcSig *sig = cb_compute_proc_sig(gen, e->type, is_foreign, is_export, is_c_vararg);
	map_set(&gen->proc_sigs, e, sig);

	bool is_strong = (e->flags & EntityFlag_CustomLinkage_Strong) != 0;
	bool is_req_exported = (e->flags & EntityFlag_Require) != 0 && !is_foreign && entity_procedure_cold(e)->link_name.len != 0;
	bool is_internal = (e->flags & EntityFlag_CustomLinkage_Internal) != 0;
	bool is_asm_ref = cb_is_asm_referenced_proc(gen, e);
	u32 linkage = CL_LINKAGE_LOCAL;
	bool should_queue = !is_foreign;
	if (is_foreign) {
		linkage = CL_LINKAGE_IMPORT;
	} else if (gen->multi != nullptr) {
		i32 owner = cb_entity_owner_index(gen, e);
		if (owner >= 0) {
			if (owner == gen->module_index) {
				if (is_export || is_strong || is_req_exported) {
					linkage = CL_LINKAGE_EXPORT;
				} else if (is_internal && !is_asm_ref) {
					linkage = CL_LINKAGE_LOCAL;
				} else {
					linkage = CL_LINKAGE_HIDDEN;
				}
			} else {
				linkage = CL_LINKAGE_IMPORT;
				should_queue = false;
			}
		} else {
			if (is_export || is_strong || is_req_exported) {
				linkage = CL_LINKAGE_EXPORT;
			} else if (is_asm_ref) {
				linkage = CL_LINKAGE_HIDDEN;
			} else {
				linkage = CL_LINKAGE_LOCAL;
			}
		}
	} else if (is_export || is_strong || is_req_exported) {
		linkage = CL_LINKAGE_EXPORT;
	} else if (is_asm_ref || build_context.build_mode != BuildMode_Object) {
		// In single-module non-obj builds, keep internal procs linkable from auxiliary outlined asm `.o`s.
		linkage = CL_LINKAGE_HIDDEN;
	}
	char *cname = alloc_cstring(temporary_allocator(), name);
	char *err = nullptr;
	ClFuncId fid = cl_declare_func(gen->mod, cname, linkage, sig->cl_sig, &err);
	if (fid == CL_INVALID_ID) {
		cb_report_error("cl_declare_func failed", err);
		gen->had_error = true;
	}
	if (should_queue && is_export && !is_foreign && build_context.metrics.os == TargetOs_windows &&
	    build_context.build_mode == BuildMode_DynamicLibrary) {
		cl_module_add_dllexport(gen->mod, cname, false);
	}
	map_set(&gen->func_ids, e, fid);
	if (should_queue) {
		cb_queue_proc(gen, e);
	}
	return fid;
}

gb_internal ClDataId cb_declare_global(cbGenerator *gen, Entity *e) {
	if (ClDataId *found = map_get(&gen->data_ids, e)) {
		return *found;
	}
	GB_ASSERT(e->kind == Entity_Variable);
	EntityVariableCold const *cold = entity_variable_cold(e);
	if (e->Variable.is_foreign) {
		cb_add_foreign_library(gen, cold->foreign_library);
	}
	String name = cb_entity_name(gen, e);
	bool writable = !(e->flags & EntityFlag_Value) && !e->Variable.is_rodata;
	bool tls = cold->thread_local_model.len != 0;
	bool is_internal = (e->flags & EntityFlag_CustomLinkage_Internal) != 0;
	u32 linkage = CL_LINKAGE_LOCAL;
	bool owned_here = !e->Variable.is_foreign;
	if (e->Variable.is_foreign) {
		linkage = CL_LINKAGE_IMPORT;
	} else if (gen->multi != nullptr) {
		i32 owner = cb_entity_owner_index(gen, e);
		if (owner >= 0) {
			if (owner == gen->module_index) {
				if (e->Variable.is_export) {
					linkage = CL_LINKAGE_EXPORT;
				} else if (is_internal) {
					linkage = CL_LINKAGE_LOCAL;
				} else {
					linkage = CL_LINKAGE_HIDDEN;
				}
			} else {
				linkage = CL_LINKAGE_IMPORT;
				owned_here = false;
			}
		} else {
			linkage = e->Variable.is_export ? CL_LINKAGE_EXPORT : CL_LINKAGE_LOCAL;
		}
	} else {
		linkage = e->Variable.is_export ? CL_LINKAGE_EXPORT : CL_LINKAGE_LOCAL;
	}
	char *cname = alloc_cstring(temporary_allocator(), name);
	char *err = nullptr;
	ClDataId did = cl_declare_data(gen->mod, cname, linkage, writable, tls, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("cl_declare_data failed", err);
		gen->had_error = true;
	}
	if (owned_here && e->Variable.is_export && !e->Variable.is_foreign && build_context.metrics.os == TargetOs_windows &&
	    build_context.build_mode == BuildMode_DynamicLibrary) {
		cl_module_add_dllexport(gen->mod, cname, true);
	}
	map_set(&gen->data_ids, e, did);
	return did;
}

gb_internal ClFuncRef cb_import_proc(cbProcedure *p, Entity *e) {
	if (ClFuncRef *found = map_get(&p->func_refs, e)) {
		return *found;
	}
	ClFuncId fid = cb_declare_proc(p->gen, e);
	ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
	map_set(&p->func_refs, e, fref);
	return fref;
}

gb_internal ClGlobalValue cb_import_global(cbProcedure *p, Entity *e) {
	if (ClGlobalValue *found = map_get(&p->data_refs, e)) {
		return *found;
	}
	ClDataId did = cb_declare_global(p->gen, e);
	ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
	map_set(&p->data_refs, e, gv);
	return gv;
}

gb_internal void cb_queue_proc(cbGenerator *gen, Entity *e) {
	if (e == nullptr || e->kind != Entity_Procedure) return;
	if (e->Procedure.is_foreign) return;
	if (ptr_set_update(&gen->queued_procs, e)) return;
	array_add(&gen->proc_queue, e);
}

gb_internal ClFuncId cb_declare_anon_proc(cbGenerator *gen, Ast *proc_lit, Type *proc_type) {
	if (proc_lit == nullptr) return CL_INVALID_ID;
	if (ClFuncId *found = map_get(&gen->anon_proc_ids, proc_lit)) {
		return *found;
	}
	Type *pt = proc_lit->tav.type != nullptr ? proc_lit->tav.type : proc_type;
	Type *bt = pt != nullptr ? base_type(pt) : nullptr;
	if (bt == nullptr || bt->kind != Type_Proc) {
		cb_errorf(gen, "cranelift: nested proc literal has non-proc type");
		return CL_INVALID_ID;
	}
	gbString s = gb_string_make(permanent_allocator(), "anon_proc__");
	s = gb_string_append_fmt(s, "%llu", cast(unsigned long long)(++gen->anon_counter));
	String name = make_string(cast(u8 *)s, gb_string_length(s));
	cbProcSig *sig = cb_compute_proc_sig(gen, pt, false, false, bt->Proc.c_vararg);
	char *cname = alloc_cstring(temporary_allocator(), name);
	char *err = nullptr;
	ClFuncId fid = cl_declare_func(gen->mod, cname, CL_LINKAGE_LOCAL, sig->cl_sig, &err);
	if (fid == CL_INVALID_ID) {
		cb_report_error("cl_declare_func(anon) failed", err);
		gen->had_error = true;
		return CL_INVALID_ID;
	}
	map_set(&gen->anon_proc_ids, proc_lit, fid);
	cbAnonProc ap = {fid, pt, name, sig, proc_lit};
	array_add(&gen->anon_procs, ap);
	return fid;
}
