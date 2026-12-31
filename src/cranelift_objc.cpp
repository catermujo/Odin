// Darwin Objective-C runtime lowering for the Cranelift backend.

gb_internal ClFuncId cb_objc_declare_runtime_func(
	cbGenerator *gen,
	char const *name,
	u32 const *params,
	isize param_count,
	u32 ret_ty
) {
	String key = make_string_c(name);
	if (ClFuncId *found = string_map_get(&gen->objc_runtime_funcs, key)) {
		return *found;
	}
	ClSig *sig = cl_sig_new(gen->default_cc);
	for (isize i = 0; i < param_count; i++) {
		cl_sig_add_param(sig, params[i], CL_PURPOSE_NORMAL);
	}
	if (ret_ty != CL_VOID) {
		cl_sig_add_return(sig, ret_ty);
	}
	char *err = nullptr;
	ClFuncId fid = cl_declare_func(gen->mod, name, CL_LINKAGE_IMPORT, sig, &err);
	cl_sig_free(sig);
	if (fid == CL_INVALID_ID) {
		cb_report_error("cl_declare_func(objc runtime) failed", err);
		gen->had_error = true;
	}
	string_map_set(&gen->objc_runtime_funcs, key, fid);
	return fid;
}

gb_internal ClValue cb_objc_call_runtime(
	cbProcedure *p,
	char const *name,
	u32 const *param_types,
	ClValue const *args,
	isize arg_count,
	u32 ret_ty
) {
	ClFuncId fid = cb_objc_declare_runtime_func(p->gen, name, param_types, arg_count, ret_ty);
	ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
	ClValue res = 0;
	if (ret_ty != CL_VOID) {
		cl_call(p->b, fref, args, cast(size_t)arg_count, &res, 1);
		return res;
	}
	cl_call(p->b, fref, args, cast(size_t)arg_count, nullptr, 0);
	return 0;
}

gb_internal void cb_objc_record_request(cbGenerator *gen, cbObjcReqKind kind, String name) {
	cbObjcRequest req = {kind, name};
	array_add(&gen->objc_requests, req);
}

gb_internal ClDataId cb_objc_get_or_create_selector_global(cbGenerator *gen, String const &name) {
	gen->has_objc_usage = true;
	if (ClDataId *found = string_map_get(&gen->objc_selector_globals, name)) {
		return *found;
	}
	gbString gname = gb_string_make(permanent_allocator(), "__$objc_selector::");
	gname = gb_string_append_length(gname, name.text, name.len);
	char *err = nullptr;
	bool is_objc_importer = (gen->multi != nullptr && !gen->is_objc_owner);
	u32 linkage = is_objc_importer ? CL_LINKAGE_IMPORT : (gen->multi != nullptr ? CL_LINKAGE_HIDDEN : CL_LINKAGE_LOCAL);
	ClDataId did = cl_declare_data(gen->mod, gname, linkage, true, false, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("objc selector global failed", err);
		gen->had_error = true;
	} else if (!is_objc_importer && !cl_define_data(gen->mod, did, nullptr, 8, true, 8, nullptr, nullptr, 0, &err)) {
		cb_report_error("objc selector global failed", err);
		gen->had_error = true;
	}
	String pname = copy_string(permanent_allocator(), name);
	string_map_set(&gen->objc_selector_globals, pname, did);
	array_add(&gen->objc_selector_names, pname);
	if (is_objc_importer) {
		cb_objc_record_request(gen, cbObjcReq_Selector, pname);
	}
	return did;
}

gb_internal ClDataId cb_objc_get_or_create_class_global(cbGenerator *gen, String const &name, Type *class_impl_type) {
	gen->has_objc_usage = true;
	if (class_impl_type != nullptr) {
		String pname = copy_string(permanent_allocator(), name);
		string_map_set(&gen->objc_class_impl_types, pname, class_impl_type);
	}
	if (ClDataId *found = string_map_get(&gen->objc_class_globals, name)) {
		return *found;
	}
	gbString gname = gb_string_make(permanent_allocator(), "__$objc_class::");
	gname = gb_string_append_length(gname, name.text, name.len);
	char *err = nullptr;
	bool is_objc_importer = (gen->multi != nullptr && !gen->is_objc_owner);
	u32 linkage = is_objc_importer ? CL_LINKAGE_IMPORT : (gen->multi != nullptr ? CL_LINKAGE_HIDDEN : CL_LINKAGE_LOCAL);
	ClDataId did = cl_declare_data(gen->mod, gname, linkage, true, false, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("objc class global failed", err);
		gen->had_error = true;
	} else if (!is_objc_importer && !cl_define_data(gen->mod, did, nullptr, 8, true, 8, nullptr, nullptr, 0, &err)) {
		cb_report_error("objc class global failed", err);
		gen->had_error = true;
	}
	String pname = copy_string(permanent_allocator(), name);
	string_map_set(&gen->objc_class_globals, pname, did);
	array_add(&gen->objc_class_names, pname);
	if (is_objc_importer) {
		cb_objc_record_request(gen, cbObjcReq_Class, pname);
	}
	return did;
}

gb_internal ClDataId cb_objc_get_or_create_ivar_global(cbGenerator *gen, Type *self_type) {
	gen->has_objc_usage = true;
	u64 key = type_hash_canonical_type(default_type(self_type));
	if (ClDataId *found = map_get(&gen->objc_ivar_globals, key)) {
		return *found;
	}
	GB_ASSERT(self_type != nullptr && self_type->kind == Type_Named);
	String name = self_type->Named.type_name->TypeName.objc_class_name;
	gbString gname = gb_string_make(permanent_allocator(), "__$objc_ivar::");
	gname = gb_string_append_length(gname, name.text, name.len);
	char *err = nullptr;
	bool is_objc_importer = (gen->multi != nullptr && !gen->is_objc_owner);
	u32 linkage = is_objc_importer ? CL_LINKAGE_IMPORT : (gen->multi != nullptr ? CL_LINKAGE_HIDDEN : CL_LINKAGE_LOCAL);
	ClDataId did = cl_declare_data(gen->mod, gname, linkage, true, false, &err);
	if (did == CL_INVALID_ID) {
		cb_report_error("objc ivar global failed", err);
		gen->had_error = true;
	} else if (!is_objc_importer && !cl_define_data(gen->mod, did, nullptr, 8, true, 8, nullptr, nullptr, 0, &err)) {
		cb_report_error("objc ivar global failed", err);
		gen->had_error = true;
	}
	map_set(&gen->objc_ivar_globals, key, did);
	array_add(&gen->objc_ivar_types, self_type);
	if (is_objc_importer) {
		cb_objc_record_request(gen, cbObjcReq_Ivar, copy_string(permanent_allocator(), name));
	}
	return did;
}

gb_internal void cb_objc_replay_requests(cbGenerator *gen, Array<cbObjcRequest> const &reqs) {
	for (cbObjcRequest const &req : reqs) {
		switch (req.kind) {
		case cbObjcReq_Selector:
			cb_objc_get_or_create_selector_global(gen, req.name);
			break;
		case cbObjcReq_Class: {
			Type *impl_type = nullptr;
			if (Type **found = string_map_get(&gen->info->objc_class_by_name, req.name)) {
				Type *t = *found;
				if (t != nullptr && t->kind == Type_Named && t->Named.type_name != nullptr &&
				    t->Named.type_name->TypeName.objc_is_implementation) {
					impl_type = t;
				}
			}
			cb_objc_get_or_create_class_global(gen, req.name, impl_type);
			break;
		}
		case cbObjcReq_Ivar: {
			if (Type **found = string_map_get(&gen->info->objc_class_by_name, req.name)) {
				if (*found != nullptr) {
					cb_objc_get_or_create_ivar_global(gen, *found);
				}
			}
			break;
		}
		}
	}
}

gb_internal ClValue cb_objc_load_data_ptr(cbProcedure *p, ClDataId did) {
	ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
	ClValue addr = cl_symbol_value(p->b, CL_I64, gv);
	return cl_load(p->b, CL_I64, addr, 0, CL_MEM_NORMAL);
}

gb_internal void cb_objc_store_data_ptr(cbProcedure *p, ClDataId did, ClValue val) {
	ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
	ClValue addr = cl_symbol_value(p->b, CL_I64, gv);
	cl_store(p->b, val, addr, 0, CL_MEM_NORMAL);
}

gb_internal ClValue cb_objc_cstring_ptr(cbProcedure *p, String const &s) {
	ClDataId did = cb_intern_string_literal(p->gen, s);
	ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
	return cl_symbol_value(p->b, CL_I64, gv);
}

gb_internal cbValue cb_handle_objc_ivar_for_ptr(cbProcedure *p, cbValue self_val) {
	Type *self_type = type_deref(self_val.type);
	GB_ASSERT(self_type != nullptr && self_type->kind == Type_Named);
	ClDataId did = cb_objc_get_or_create_ivar_global(p->gen, self_type);
	ClValue ivar_offset = cb_objc_load_data_ptr(p, did);
	ClValue self_ptr = cb_as_scalar(p, self_val);
	ClValue out_ptr = cl_iadd(p->b, self_ptr, ivar_offset);
	Type *ivar_type = self_type->Named.type_name->TypeName.objc_ivar;
	return cb_scalar_value(out_ptr, alloc_type_pointer(ivar_type));
}

gb_internal cbValue cb_handle_objc_ivar_get(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	GB_ASSERT(ce->args.count == 1);
	cbValue self = cb_emit_expr(p, ce->args[0]);
	return cb_handle_objc_ivar_for_ptr(p, self);
}

gb_internal cbValue cb_handle_objc_find_selector(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	TypeAndValue tav = type_and_value_of_expr(ce->args[0]);
	GB_ASSERT(tav.value.kind == ExactValue_String);
	ClDataId did = cb_objc_get_or_create_selector_global(p->gen, tav.value.value_string);
	return cb_scalar_value(cb_objc_load_data_ptr(p, did), t_objc_SEL);
}

gb_internal cbValue cb_handle_objc_register_selector(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	TypeAndValue tav = type_and_value_of_expr(ce->args[0]);
	GB_ASSERT(tav.value.kind == ExactValue_String);
	String name = tav.value.value_string;
	ClDataId did = cb_objc_get_or_create_selector_global(p->gen, name);
	u32 ptypes[1] = {CL_I64};
	ClValue pargs[1] = {cb_objc_cstring_ptr(p, name)};
	ClValue sel = cb_objc_call_runtime(p, "sel_registerName", ptypes, pargs, 1, CL_I64);
	cb_objc_store_data_ptr(p, did, sel);
	return cb_scalar_value(sel, t_objc_SEL);
}

gb_internal cbValue cb_handle_objc_find_class(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	TypeAndValue tav = type_and_value_of_expr(ce->args[0]);
	GB_ASSERT(tav.value.kind == ExactValue_String);
	ClDataId did = cb_objc_get_or_create_class_global(p->gen, tav.value.value_string, nullptr);
	return cb_scalar_value(cb_objc_load_data_ptr(p, did), t_objc_Class);
}

gb_internal cbValue cb_handle_objc_register_class(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	TypeAndValue tav = type_and_value_of_expr(ce->args[0]);
	GB_ASSERT(tav.value.kind == ExactValue_String);
	String name = tav.value.value_string;
	ClDataId did = cb_objc_get_or_create_class_global(p->gen, name, nullptr);
	u32 ptypes[3] = {CL_I64, CL_I64, CL_I64};
	ClValue pargs[3] = {
		cl_iconst(p->b, CL_I64, 0),
		cb_objc_cstring_ptr(p, name),
		cl_iconst(p->b, CL_I64, 0),
	};
	ClValue cls = cb_objc_call_runtime(p, "objc_allocateClassPair", ptypes, pargs, 3, CL_I64);
	cb_objc_store_data_ptr(p, did, cls);
	return cb_scalar_value(cls, t_objc_Class);
}

gb_internal cbValue cb_handle_objc_super(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	GB_ASSERT(ce->args.count == 1);
	return cb_emit_expr(p, ce->args[0]);
}

gb_internal cbValue cb_handle_objc_id(cbProcedure *p, Ast *expr) {
	TypeAndValue const &tav = type_and_value_of_expr(expr);
	if (tav.mode == Addressing_Type) {
		Type *type = tav.type;
		GB_ASSERT(type != nullptr && type->kind == Type_Named);
		Entity *e = type->Named.type_name;
		GB_ASSERT(e != nullptr && e->kind == Entity_TypeName);
		String name = e->TypeName.objc_class_name;
		Type *class_impl_type = e->TypeName.objc_is_implementation ? type : nullptr;
		ClDataId did = cb_objc_get_or_create_class_global(p->gen, name, class_impl_type);
		return cb_scalar_value(cb_objc_load_data_ptr(p, did), t_objc_Class);
	}
	return cb_emit_expr(p, expr);
}

gb_internal ClFuncRef cb_objc_import_msgsend(cbProcedure *p, char const *name) {
	u32 dummy_params[2] = {CL_I64, CL_I64};
	ClFuncId fid = cb_objc_declare_runtime_func(p->gen, name, dummy_params, 2, CL_I64);
	return cl_import_func(p->gen->mod, p->func, fid);
}

gb_internal cbValue cb_emit_objc_msgsend_call(
	cbProcedure *p,
	ObjcMsgData const &data,
	bool is_super,
	Array<cbValue> const &arg_vals,
	Type *ret_type_override
) {
	p->gen->has_objc_usage = true;
	char const *fn_name = "objc_msgSend";
	if (!is_super) {
		switch (data.kind) {
		case ObjcMsg_normal: fn_name = "objc_msgSend"; break;
		case ObjcMsg_fpret:  fn_name = "objc_msgSend_fpret"; break;
		case ObjcMsg_fp2ret: fn_name = "objc_msgSend_fp2ret"; break;
		case ObjcMsg_stret:  fn_name = "objc_msgSend_stret"; break;
		default:             fn_name = "objc_msgSend"; break;
		}
	} else {
		fn_name = (data.kind == ObjcMsg_stret) ? "objc_msgSendSuper2_stret" : "objc_msgSendSuper2";
	}

	// On darwin_arm64, all objc_msgSend variants share the same entry point and use normal AppleAarch64 ABI.
	cbProcSig *ps = cb_compute_proc_sig(p->gen, data.proc_type, true, false, false);
	Type *bt = base_type(data.proc_type);
	TypeTuple *ptup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;

	Array<ClValue> call_args = {};
	array_init(&call_args, temporary_allocator());
	ClValue sret_ptr = 0;
	if (ps->has_sret) {
		i64 sz = gb_max(1, type_size_of(ps->ret.type));
		i64 al = gb_max(1, type_align_of(ps->ret.type));
		sret_ptr = cb_alloc_temp_ptr(p, sz, al);
		array_add(&call_args, sret_ptr);
	}

	for (isize i = 0; i < ps->params.count && i < arg_vals.count; i++) {
		cbValue av = arg_vals[i];
		if (ptup != nullptr && i < ptup->variables.count) {
			av = cb_emit_convert(p, av, ptup->variables[i]->type);
		}
		cb_pack_value_for_abi(p, av, ps->params[i], &call_args);
	}

	ClFuncRef fref = cb_objc_import_msgsend(p, fn_name);
	ClValue fn_ptr = cl_func_addr(p->b, CL_I64, fref);
	ClSigRef sig_ref = cl_import_sig(p->func, ps->cl_sig);
	ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
	size_t nres = cl_call_indirect(p->b, sig_ref, fn_ptr, call_args.data, cast(size_t)call_args.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);

	cbValue out = cb_unpack_value_from_abi(p, ps->ret, raw_res, cast(isize)nres, sret_ptr);
	if (ret_type_override != nullptr && !is_type_untyped(ret_type_override) && !cb_is_zero_sized(ret_type_override)) {
		out = cb_emit_convert(p, out, ret_type_override);
	}
	return out;
}

gb_internal cbValue cb_handle_objc_send(cbProcedure *p, Ast *expr) {
	ast_node(ce, CallExpr, expr);
	ObjcMsgData data = map_must_get(&p->gen->info->objc_msgSend_types, expr);
	GB_ASSERT(data.proc_type != nullptr);
	GB_ASSERT(ce->args.count >= 3);

	Array<cbValue> args = {};
	array_init(&args, temporary_allocator());
	array_add(&args, cb_handle_objc_id(p, ce->args[1]));

	Ast *sel_expr = ce->args[2];
	GB_ASSERT(sel_expr->tav.value().kind == ExactValue_String);
	ClDataId sel_did = cb_objc_get_or_create_selector_global(p->gen, sel_expr->tav.value().value_string);
	array_add(&args, cb_scalar_value(cb_objc_load_data_ptr(p, sel_did), t_objc_SEL));

	for (isize i = 3; i < ce->args.count; i++) {
		array_add(&args, cb_emit_expr(p, ce->args[i]));
	}
	return cb_emit_objc_msgsend_call(p, data, false, args, expr->tav.type);
}

gb_internal cbValue cb_handle_objc_auto_send(cbProcedure *p, Ast *call_node, Entity *objc_method_ent, ObjcMsgData const &data) {
	ast_node(ce, CallExpr, call_node);
	GB_ASSERT(data.proc_type != nullptr);
	GB_ASSERT(objc_method_ent != nullptr && objc_method_ent->kind == Entity_Procedure);
	String sel_name = entity_procedure_cold(objc_method_ent)->objc_selector_name;
	GB_ASSERT(sel_name.len > 0);

	Type *objc_super_orig_type = nullptr;
	if (ce->args.count > 0) {
		Ast *arg0 = unparen_expr(ce->args[0]);
		if (arg0->kind == Ast_CallExpr) {
			objc_super_orig_type = arg0->CallExpr.objc_super_target;
		}
	}

	isize arg_offset = 1;
	cbValue id = {};
	if (!objc_method_ent->Procedure.is_objc_class_method) {
		GB_ASSERT(ce->args.count > 0);
		id = cb_emit_expr(p, ce->args[0]);
		if (objc_super_orig_type != nullptr) {
			GB_ASSERT(objc_super_orig_type->kind == Type_Named);
			auto &tn = objc_super_orig_type->Named.type_name->TypeName;
			ClDataId super_did = cb_objc_get_or_create_class_global(
				p->gen,
				tn.objc_class_name,
				tn.objc_is_implementation ? objc_super_orig_type : nullptr
			);
			ClValue supercls = cb_objc_load_data_ptr(p, super_did);
			ClValue super_ptr = cb_alloc_temp_ptr(p, 16, 8);
			cl_store(p->b, cb_as_scalar(p, id), super_ptr, 0, CL_MEM_NORMAL);
			cl_store(p->b, supercls, super_ptr, 8, CL_MEM_NORMAL);
			id = cb_scalar_value(super_ptr, alloc_type_pointer(t_objc_super));
		}
	} else {
		Entity *objc_class = entity_procedure_cold(objc_method_ent)->objc_class;
		Ast *proc_expr = unparen_expr(ce->proc);
		if (proc_expr->kind == Ast_SelectorExpr && proc_expr->SelectorExpr.expr->tav.mode == Addressing_Type) {
			ast_node(se, SelectorExpr, proc_expr);
			objc_class = entity_from_expr(se->expr);
			GB_ASSERT(objc_class != nullptr && objc_class->kind == Entity_TypeName);
			if (objc_class->TypeName.is_type_alias) {
				objc_class = objc_class->type->Named.type_name;
			}
		}
		Type *class_impl_type = objc_class->TypeName.objc_is_implementation ? objc_class->type : nullptr;
		ClDataId cls_did = cb_objc_get_or_create_class_global(p->gen, objc_class->TypeName.objc_class_name, class_impl_type);
		id = cb_scalar_value(cb_objc_load_data_ptr(p, cls_did), t_objc_Class);
		arg_offset = 0;
	}

	ClDataId sel_did = cb_objc_get_or_create_selector_global(p->gen, sel_name);
	cbValue sel = cb_scalar_value(cb_objc_load_data_ptr(p, sel_did), t_objc_SEL);

	Type *mbt = base_type(objc_method_ent->type);
	TypeTuple *mptup = (mbt != nullptr && mbt->kind == Type_Proc && mbt->Proc.params != nullptr) ? &mbt->Proc.params->Tuple : nullptr;

	Array<cbValue> args = {};
	array_init(&args, temporary_allocator());
	array_add(&args, id);
	array_add(&args, sel);
	for (isize i = arg_offset; i < ce->args.count; i++) {
		Type *pt = (mptup != nullptr && i < mptup->variables.count) ? mptup->variables[i]->type : nullptr;
		array_add(&args, cb_emit_expr(p, ce->args[i], pt));
	}

	return cb_emit_objc_msgsend_call(p, data, objc_super_orig_type != nullptr, args, call_node->tav.type);
}

gb_internal bool cb_is_object_objc_block(Type *type, Type *block_base_type) {
	if (block_base_type == nullptr || type == nullptr) return false;
	Type *base = base_type(type_deref(type));
	if (base == nullptr || base->kind != Type_Struct) return false;
	while (is_type_polymorphic_record_specialized(base)) {
		if (base->Struct.polymorphic_parent == nullptr) break;
		base = base->Struct.polymorphic_parent;
		if (base == block_base_type) return true;
		base = base_type(base);
		if (base == nullptr || base->kind != Type_Struct) break;
	}
	return false;
}

gb_internal cbValue cb_handle_objc_block(cbProcedure *p, Ast *expr) {
	// Apple Block ABI lowering for `intrinsics.objc_block(captures..., handler)`.
	ast_node(ce, CallExpr, expr);
	GB_ASSERT(ce->args.count > 0);
	isize capture_arg_count = ce->args.count - 1;
	Ast *handler_expr = unparen_expr(ce->args[capture_arg_count]);

	Entity *callee = entity_of_node(handler_expr);
	bool is_anon = false;
	Type *proc_type = nullptr;
	if (callee != nullptr && callee->kind == Entity_Procedure) {
		proc_type = callee->type;
	} else if (handler_expr != nullptr && handler_expr->kind == Ast_ProcLit) {
		is_anon = true;
		proc_type = handler_expr->tav.type;
	} else {
		cb_errorf(p->gen, "cranelift: objc_block requires a procedure identifier or literal");
		return cb_zero_value(p, expr->tav.type);
	}
	Type *bt = proc_type != nullptr ? base_type(proc_type) : nullptr;
	if (bt == nullptr || bt->kind != Type_Proc) {
		cb_errorf(p->gen, "cranelift: objc_block handler must be a procedure");
		return cb_zero_value(p, expr->tav.type);
	}
	if (bt->Proc.param_count < capture_arg_count || bt->Proc.result_count > 1) {
		cb_errorf(p->gen, "cranelift: unsupported objc_block handler signature");
		return cb_zero_value(p, expr->tav.type);
	}
	p->gen->has_objc_usage = true;

	bool has_odin_ctx = (bt->Proc.calling_convention == ProcCC_Odin);
	bool is_global = (capture_arg_count == 0 && !has_odin_ctx);
	isize block_forward_args = bt->Proc.param_count - capture_arg_count;

	cbProcSig *csig = nullptr;
	ClFuncId target_fid = CL_INVALID_ID;
	if (is_anon) {
		target_fid = cb_declare_anon_proc(p->gen, handler_expr, proc_type);
		if (target_fid == CL_INVALID_ID) {
			return cb_zero_value(p, expr->tav.type);
		}
		csig = cb_compute_proc_sig(p->gen, proc_type, false, false, bt->Proc.c_vararg);
	} else {
		cb_declare_proc(p->gen, callee);
		csig = *map_get(&p->gen->proc_sigs, callee);
	}

	// Evaluate and convert captures to the handler's trailing parameter types.
	Array<cbValue> captured_values = {};
	array_init(&captured_values, temporary_allocator(), 0, capture_arg_count);
	Array<Type *> cap_types = {};
	array_init(&cap_types, temporary_allocator(), 0, capture_arg_count);
	Array<isize> objc_captures = {};
	array_init(&objc_captures, temporary_allocator());

	for (isize i = 0; i < capture_arg_count; i++) {
		cbValue cv = cb_emit_expr(p, ce->args[i]);
		Type *target_t = cv.type;
		if (bt->Proc.params != nullptr && block_forward_args + i < bt->Proc.params->Tuple.variables.count) {
			target_t = bt->Proc.params->Tuple.variables[block_forward_args + i]->type;
			cv = cb_emit_convert(p, cv, target_t);
		}
		array_add(&captured_values, cv);
		array_add(&cap_types, target_t);
		if (is_type_pointer(target_t) && is_type_objc_object(target_t)) {
			array_add(&objc_captures, i);
		}
	}
	bool has_objc_fields = (objc_captures.count > 0);

	// Compute Block ABI literal layout:
	//   +0  isa        (ptr)
	//   +8  flags      (i32)
	//   +12 reserved   (i32)
	//   +16 invoke     (ptr)
	//   +24 descriptor (ptr)
	//   [...] optional Odin context
	//   [...] captured args
	i64 offset = 32;
	i64 max_align = 8;
	i64 ctx_offset = 0;
	i64 ctx_size = 0;
	i64 ctx_align = 8;
	if (has_odin_ctx) {
		ctx_size = gb_max(1, type_size_of(t_context));
		ctx_align = gb_max(1, type_align_of(t_context));
		offset = align_formula(offset, ctx_align);
		ctx_offset = offset;
		offset += ctx_size;
		if (ctx_align > max_align) max_align = ctx_align;
	}
	Array<i64> capture_offsets = {};
	array_init(&capture_offsets, temporary_allocator(), 0, capture_arg_count);
	for (isize i = 0; i < capture_arg_count; i++) {
		i64 sz = gb_max(1, type_size_of(cap_types[i]));
		i64 al = gb_max(1, type_align_of(cap_types[i]));
		offset = align_formula(offset, al);
		array_add(&capture_offsets, offset);
		offset += sz;
		if (al > max_align) max_align = al;
	}
	i64 block_size = align_formula(offset, max_align);

	char *err = nullptr;
	char const *isa_sym = is_global ? "_NSConcreteGlobalBlock" : "_NSConcreteStackBlock";
	ClDataId isa_did = cl_declare_data(p->gen->mod, isa_sym, CL_LINKAGE_IMPORT, false, false, &err);
	if (isa_did == CL_INVALID_ID) {
		cb_report_error("cl_declare_data(NSConcrete*Block) failed", err);
		p->gen->had_error = true;
		return cb_zero_value(p, expr->tav.type);
	}

	// Copy and dispose helper procedures when any captured field is an ObjC object or block.
	ClFuncId copy_fid = CL_INVALID_ID;
	ClFuncId dispose_fid = CL_INVALID_ID;
	if (has_objc_fields) {
		const i32 BLOCK_FIELD_IS_OBJECT = 3;
		const i32 BLOCK_FIELD_IS_BLOCK  = 7;
		Type *block_base_type = find_core_type(p->gen->info->checker, str_lit("Objc_Block"));

		// Copy helper: (dst: rawptr, src: rawptr) -> void
		Type *copy_param_types[2] = {t_rawptr, t_rawptr};
		Type *copy_ptup = alloc_type_tuple_from_field_types(copy_param_types, 2, false, true);
		Type *copy_type = alloc_type_proc(nullptr, copy_ptup, 2, nullptr, 0, false, ProcCC_CDecl);
		cbProcSig *copy_sig = cb_compute_proc_sig(p->gen, copy_type, false, true, false);
		gbString copy_name = gb_string_make(permanent_allocator(), "__$objc_block_copy_helper_");
		copy_name = gb_string_append_fmt(copy_name, "%llu", cast(unsigned long long)(++p->gen->anon_counter));
		copy_fid = cl_declare_func(p->gen->mod, copy_name, CL_LINKAGE_LOCAL, copy_sig->cl_sig, &err);

		{
			cbProcedure cp = {};
			cb_init_proc(&cp, p->gen, nullptr, copy_type, make_string_c(copy_name), copy_sig, copy_fid);
			ClValue dst_ptr = cl_block_param(cp.b, cp.entry_block, 0);
			ClValue src_ptr = cl_block_param(cp.b, cp.entry_block, 1);
			u32 assign_ptypes[3] = {CL_I64, CL_I64, CL_I32};
			for (isize idx : objc_captures) {
				i64 off = capture_offsets[idx];
				bool is_blk = cb_is_object_objc_block(cap_types[idx], block_base_type);
				ClValue dst_field = off == 0 ? dst_ptr : cl_iadd(cp.b, dst_ptr, cl_iconst(cp.b, CL_I64, off));
				ClValue src_field = off == 0 ? src_ptr : cl_iadd(cp.b, src_ptr, cl_iconst(cp.b, CL_I64, off));
				ClValue src_val = cl_load(cp.b, CL_I64, src_field, 0, CL_MEM_NORMAL);
				ClValue assign_args[3] = {
					dst_field,
					src_val,
					cl_iconst(cp.b, CL_I32, is_blk ? BLOCK_FIELD_IS_BLOCK : BLOCK_FIELD_IS_OBJECT),
				};
				cb_objc_call_runtime(&cp, "_Block_object_assign", assign_ptypes, assign_args, 3, CL_VOID);
			}
			cl_return(cp.b, nullptr, 0);
			cp.block_terminated = true;
			cb_finish_proc(&cp);
		}

		// Dispose helper: (src: rawptr) -> void
		Type *disp_param_types[1] = {t_rawptr};
		Type *disp_ptup = alloc_type_tuple_from_field_types(disp_param_types, 1, false, true);
		Type *disp_type = alloc_type_proc(nullptr, disp_ptup, 1, nullptr, 0, false, ProcCC_CDecl);
		cbProcSig *disp_sig = cb_compute_proc_sig(p->gen, disp_type, false, true, false);
		gbString disp_name = gb_string_make(permanent_allocator(), "__$objc_block_dispose_helper_");
		disp_name = gb_string_append_fmt(disp_name, "%llu", cast(unsigned long long)(++p->gen->anon_counter));
		dispose_fid = cl_declare_func(p->gen->mod, disp_name, CL_LINKAGE_LOCAL, disp_sig->cl_sig, &err);

		{
			cbProcedure dp = {};
			cb_init_proc(&dp, p->gen, nullptr, disp_type, make_string_c(disp_name), disp_sig, dispose_fid);
			ClValue src_ptr = cl_block_param(dp.b, dp.entry_block, 0);
			u32 dispose_ptypes[2] = {CL_I64, CL_I32};
			for (isize idx : objc_captures) {
				i64 off = capture_offsets[idx];
				bool is_blk = cb_is_object_objc_block(cap_types[idx], block_base_type);
				ClValue src_field = off == 0 ? src_ptr : cl_iadd(dp.b, src_ptr, cl_iconst(dp.b, CL_I64, off));
				ClValue src_val = cl_load(dp.b, CL_I64, src_field, 0, CL_MEM_NORMAL);
				ClValue dispose_args[2] = {
					src_val,
					cl_iconst(dp.b, CL_I32, is_blk ? BLOCK_FIELD_IS_BLOCK : BLOCK_FIELD_IS_OBJECT),
				};
				cb_objc_call_runtime(&dp, "_Block_object_dispose", dispose_ptypes, dispose_args, 2, CL_VOID);
			}
			cl_return(dp.b, nullptr, 0);
			dp.block_terminated = true;
			cb_finish_proc(&dp);
		}
	}

	// Build ObjC block invoker wrapper: (block_ptr, forward_args...) -> ret
	Array<Type *> inv_params = {};
	array_init(&inv_params, temporary_allocator(), 0, block_forward_args + 1);
	array_add(&inv_params, t_rawptr);
	if (bt->Proc.params != nullptr) {
		for (isize i = 0; i < block_forward_args; i++) {
			array_add(&inv_params, bt->Proc.params->Tuple.variables[i]->type);
		}
	}
	Type *inv_ptup = alloc_type_tuple();
	slice_init(&inv_ptup->Tuple.variables, permanent_allocator(), inv_params.count);
	for (isize i = 0; i < inv_params.count; i++) {
		inv_ptup->Tuple.variables[i] = alloc_entity_param(nullptr, blank_token, inv_params[i], false, true);
	}
	Type *inv_rtup = nullptr;
	isize rcount = 0;
	if (bt->Proc.results != nullptr && bt->Proc.results->Tuple.variables.count > 0) {
		inv_rtup = alloc_type_tuple_from_field_types(&bt->Proc.results->Tuple.variables[0]->type, 1, false, true);
		rcount = 1;
	}
	Type *inv_type = alloc_type_proc(nullptr, inv_ptup, inv_params.count, inv_rtup, rcount, false, ProcCC_CDecl);
	cbProcSig *inv_sig = cb_compute_proc_sig(p->gen, inv_type, false, true, false);

	gbString inv_name = gb_string_make(permanent_allocator(), "__$objc_block_invoker_");
	inv_name = gb_string_append_fmt(inv_name, "%llu", cast(unsigned long long)(++p->gen->anon_counter));
	ClFuncId inv_fid = cl_declare_func(p->gen->mod, inv_name, CL_LINKAGE_LOCAL, inv_sig->cl_sig, &err);

	{
		cbProcedure wp = {};
		cb_init_proc(&wp, p->gen, nullptr, inv_type, make_string_c(inv_name), inv_sig, inv_fid);
		isize pidx = 0;
		if (inv_sig->has_sret) {
			wp.has_sret = true;
			wp.sret_ptr = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx++));
		}
		ClValue block_ptr = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx));
		pidx += inv_sig->params[0].cl_count;

		Array<ClValue> cargs = {};
		array_init(&cargs, temporary_allocator());
		ClValue inner_sret = 0;
		if (csig->has_sret) {
			if (wp.has_sret && are_types_identical(inv_sig->ret.type, csig->ret.type)) {
				inner_sret = wp.sret_ptr;
			} else {
				inner_sret = cb_alloc_temp_ptr(&wp, gb_max(1, type_size_of(csig->ret.type)), gb_max(1, type_align_of(csig->ret.type)));
			}
			array_add(&cargs, inner_sret);
		}
		// Forward block invocation arguments.
		for (isize i = 0; i < block_forward_args; i++) {
			cbAbiArg const &iarg = inv_sig->params[i + 1];
			ClValue raw_arg[CB_MAX_ODIN_DIRECT_LEAVES] = {};
			isize acount = 0;
			ClValue indirect_ptr = 0;
			if (iarg.kind == cbAbi_Indirect) {
				indirect_ptr = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx++));
			} else if (iarg.kind != cbAbi_Ignore) {
				for (isize j = 0; j < iarg.cl_count; j++) {
					raw_arg[acount++] = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx++));
				}
			}
			cbValue v = cb_unpack_value_from_abi(&wp, iarg, raw_arg, acount, indirect_ptr);
			cb_pack_value_for_abi(&wp, v, csig->params[i], &cargs);
		}
		// Load captured values from the block literal.
		for (isize k = 0; k < capture_arg_count; k++) {
			i64 off = capture_offsets[k];
			ClValue cptr = off == 0 ? block_ptr : cl_iadd(wp.b, block_ptr, cl_iconst(wp.b, CL_I64, off));
			cbValue cv = cb_load_from_ptr(&wp, cptr, cap_types[k]);
			cb_pack_value_for_abi(&wp, cv, csig->params[block_forward_args + k], &cargs);
		}
		if (csig->has_context) {
			ClValue ctx_ptr = 0;
			if (has_odin_ctx) {
				ctx_ptr = ctx_offset == 0 ? block_ptr : cl_iadd(wp.b, block_ptr, cl_iconst(wp.b, CL_I64, ctx_offset));
			} else {
				ctx_ptr = cb_alloc_temp_ptr(&wp, gb_max(1, type_size_of(t_context)), 8);
				cb_emit_memset_zero(&wp, ctx_ptr, type_size_of(t_context), 8);
				if (Entity *init_ctx = cb_find_runtime_proc(p->gen, "__init_context")) {
					ClFuncRef iref = cb_import_proc(&wp, init_ctx);
					cl_call(wp.b, iref, &ctx_ptr, 1, nullptr, 0);
				}
			}
			array_add(&cargs, ctx_ptr);
		}
		ClFuncRef cref = is_anon ? cl_import_func(p->gen->mod, wp.func, target_fid) : cb_import_proc(&wp, callee);
		ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
		size_t nres = cl_call(wp.b, cref, cargs.data, cast(size_t)cargs.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
		cbValue ret_val = cb_unpack_value_from_abi(&wp, csig->ret, raw_res, cast(isize)nres, inner_sret);
		cb_emit_return_values(&wp, ret_val);
		cb_finish_proc(&wp);
	}

	// Descriptor: { reserved: u64 = 0, size: u64 = block_size [, copy_helper, dispose_helper] }
	ClDataId desc_did = CL_INVALID_ID;
	if (has_objc_fields) {
		u64 desc_bytes[4] = {0, cast(u64)block_size, 0, 0};
		ClDataReloc desc_relocs[2] = {
			{16, CL_RELOC_FUNC, copy_fid, 0},
			{24, CL_RELOC_FUNC, dispose_fid, 0},
		};
		desc_did = cb_intern_rodata_blob(p->gen, desc_bytes, 32, 8, desc_relocs, 2, "__$objc_block_desc_");
	} else {
		u64 desc_bytes[2] = {0, cast(u64)block_size};
		desc_did = cb_intern_rodata_blob(p->gen, desc_bytes, 16, 8, nullptr, 0, "__$objc_block_desc_");
	}

	const i32 BLOCK_HAS_COPY_DISPOSE = (1 << 25);
	const i32 BLOCK_IS_GLOBAL        = (1 << 28);
	i32 raw_flags = is_global ? BLOCK_IS_GLOBAL : 0;
	if (has_objc_fields) {
		raw_flags |= BLOCK_HAS_COPY_DISPOSE;
	}

	if (is_global) {
		// Static global block literal { isa, flags, reserved, invoke, descriptor }
		u8 lit_bytes[32] = {};
		gb_memmove(lit_bytes + 8, &raw_flags, 4);
		ClDataReloc relocs[3] = {
			{0,  CL_RELOC_DATA, isa_did, 0},
			{16, CL_RELOC_FUNC, inv_fid, 0},
			{24, CL_RELOC_DATA, desc_did, 0},
		};
		ClDataId lit_did = cb_intern_rodata_blob(p->gen, lit_bytes, 32, 8, relocs, 3, "__$objc_block_lit_");
		ClGlobalValue lit_gv = cl_import_data(p->gen->mod, p->func, lit_did);
		return cb_scalar_value(cl_symbol_value(p->b, CL_I64, lit_gv), expr->tav.type);
	}

	// Stack block literal allocated in caller's frame.
	ClValue block_ptr = cb_alloc_temp_ptr(p, block_size, max_align);
	cb_emit_memset_zero(p, block_ptr, block_size, max_align);

	ClGlobalValue isa_gv = cl_import_data(p->gen->mod, p->func, isa_did);
	ClValue isa_val = cl_symbol_value(p->b, CL_I64, isa_gv);
	ClFuncRef inv_ref = cl_import_func(p->gen->mod, p->func, inv_fid);
	ClValue inv_ptr = cl_func_addr(p->b, CL_I64, inv_ref);
	ClGlobalValue desc_gv = cl_import_data(p->gen->mod, p->func, desc_did);
	ClValue desc_ptr = cl_symbol_value(p->b, CL_I64, desc_gv);

	cl_store(p->b, isa_val, block_ptr, 0, CL_MEM_NORMAL);
	cl_store(p->b, cl_iconst(p->b, CL_I32, raw_flags), block_ptr, 8, CL_MEM_NORMAL);
	cl_store(p->b, cl_iconst(p->b, CL_I32, 0), block_ptr, 12, CL_MEM_NORMAL);
	cl_store(p->b, inv_ptr, block_ptr, 16, CL_MEM_NORMAL);
	cl_store(p->b, desc_ptr, block_ptr, 24, CL_MEM_NORMAL);

	if (has_odin_ctx) {
		ClValue ctx_dst = cl_iadd(p->b, block_ptr, cl_iconst(p->b, CL_I64, ctx_offset));
		if (p->has_context) {
			cb_emit_memcpy(p, ctx_dst, p->context_ptr, ctx_size, ctx_align, ctx_align);
		} else if (Entity *init_ctx = cb_find_runtime_proc(p->gen, "__init_context")) {
			ClFuncRef iref = cb_import_proc(p, init_ctx);
			cl_call(p->b, iref, &ctx_dst, 1, nullptr, 0);
		}
	}

	for (isize i = 0; i < capture_arg_count; i++) {
		i64 off = capture_offsets[i];
		ClValue dst = cl_iadd(p->b, block_ptr, cl_iconst(p->b, CL_I64, off));
		cb_store_to_ptr(p, dst, captured_values[i], cap_types[i]);
	}

	return cb_scalar_value(block_ptr, expr->tav.type);
}

gb_internal String cb_get_objc_type_encoding(Type *t, isize pointer_depth = 0) {
	if (t == nullptr) return str_lit("v");
	switch (t->kind) {
	case Type_Basic:
		switch (t->Basic.kind) {
		case Basic_bool: case Basic_b8: case Basic_llvm_bool: return str_lit("B");
		case Basic_b16: case Basic_u16: case Basic_u16le: case Basic_u16be: return str_lit("S");
		case Basic_b32: case Basic_u32: case Basic_u32le: case Basic_u32be: case Basic_rune: return str_lit("I");
		case Basic_b64: case Basic_i64: case Basic_i64le: case Basic_i64be: return str_lit("q");
		case Basic_i8: return str_lit("c");
		case Basic_u8: return str_lit("C");
		case Basic_i16: case Basic_i16le: case Basic_i16be: case Basic_f16: case Basic_f16le: case Basic_f16be: return str_lit("s");
		case Basic_i32: case Basic_i32le: case Basic_i32be: return str_lit("i");
		case Basic_u64: case Basic_u64le: case Basic_u64be: return str_lit("Q");
		case Basic_i128: case Basic_i128le: case Basic_i128be: return str_lit("t");
		case Basic_u128: case Basic_u128le: case Basic_u128be: return str_lit("T");
		case Basic_f32: case Basic_f32le: case Basic_f32be: return str_lit("f");
		case Basic_f64: case Basic_f64le: case Basic_f64be: return str_lit("d");
		case Basic_int: return build_context.metrics.int_size == 4 ? str_lit("i") : str_lit("q");
		case Basic_uint: case Basic_uintptr: return build_context.metrics.int_size == 4 ? str_lit("I") : str_lit("Q");
		case Basic_rawptr: return str_lit("^v");
		case Basic_cstring: return str_lit("*");
		default: return str_lit("?");
		}
	case Type_Named:
		if (has_type_got_objc_class_attribute(t) && pointer_depth == 0) {
			return str_lit("@");
		}
		return cb_get_objc_type_encoding(base_type(t), pointer_depth);
	case Type_Pointer:
		if (is_type_objc_object(t->Pointer.elem)) {
			return str_lit("@");
		}
		if (t->Pointer.elem != nullptr && internal_check_is_assignable_to(t, t_objc_SEL)) {
			return str_lit(":");
		}
		if (t->Pointer.elem != nullptr && internal_check_is_assignable_to(t, t_objc_Class)) {
			return str_lit("#");
		}
		return concatenate_strings(temporary_allocator(), str_lit("^"), cb_get_objc_type_encoding(t->Pointer.elem, pointer_depth + 1));
	case Type_Struct: {
		if (is_type_objc_object(t)) return str_lit("@");
		gbString s = gb_string_make(temporary_allocator(), "{?=");
		for (Entity *f : t->Struct.fields) {
			String fe = cb_get_objc_type_encoding(f->type, pointer_depth);
			s = gb_string_append_length(s, fe.text, fe.len);
		}
		s = gb_string_appendc(s, "}");
		return make_string(cast(u8 *)s, gb_string_length(s));
	}
	case Type_Enum:
		return cb_get_objc_type_encoding(t->Enum.base_type, pointer_depth);
	case Type_Proc:
		return str_lit("^?");
	case Type_Array: {
		String ee = cb_get_objc_type_encoding(t->Array.elem, pointer_depth);
		gbString s = gb_string_make(temporary_allocator(), "[");
		s = gb_string_append_fmt(s, "%lld", cast(long long)t->Array.count);
		s = gb_string_append_length(s, ee.text, ee.len);
		s = gb_string_appendc(s, "]");
		return make_string(cast(u8 *)s, gb_string_length(s));
	}
	case Type_BitSet:
		return cb_get_objc_type_encoding(bit_set_to_int(t), pointer_depth);
	case Type_BitField:
		return cb_get_objc_type_encoding(t->BitField.backing_type, pointer_depth);
	default:
		return str_lit("?");
	}
}

gb_internal void cb_objc_register_class_recursive(
	cbProcedure *p,
	StringSet *handled,
	String const &name,
	Array<String> *class_impls
) {
	if (string_set_update(handled, name)) {
		return;
	}
	Type **impl_ptr = string_map_get(&p->gen->objc_class_impl_types, name);
	Type *impl_type = impl_ptr != nullptr ? *impl_ptr : nullptr;
	if (impl_type != nullptr) {
		Type *superclass = impl_type->Named.type_name->TypeName.objc_superclass;
		if (superclass != nullptr) {
			String super_name = superclass->Named.type_name->TypeName.objc_class_name;
			cb_objc_get_or_create_class_global(p->gen, super_name, superclass->Named.type_name->TypeName.objc_is_implementation ? superclass : nullptr);
			cb_objc_register_class_recursive(p, handled, super_name, class_impls);
		}
		array_add(class_impls, name);
	} else {
		ClDataId did = cb_objc_get_or_create_class_global(p->gen, name, nullptr);
		u32 ptypes[1] = {CL_I64};
		ClValue pargs[1] = {cb_objc_cstring_ptr(p, name)};
		ClValue cls = cb_objc_call_runtime(p, "objc_lookUpClass", ptypes, pargs, 1, CL_I64);
		cb_objc_store_data_ptr(p, did, cls);
	}
}

gb_internal ClFuncId cb_objc_emit_method_wrapper(
	cbGenerator *gen,
	String const &class_name,
	Type *class_type,
	ObjcMethodData const &md,
	Entity *context_provider,
	bool is_ctx_provider_ivar
) {
	Type *method_type = md.proc_entity->type;
	Type *class_ptr_type = alloc_type_pointer(class_type);

	Array<Type *> wparams = {};
	array_init(&wparams, temporary_allocator());
	array_add(&wparams, md.ac.objc_is_class_method ? t_objc_Class : class_ptr_type);
	array_add(&wparams, t_objc_SEL);

	isize method_param_count = method_type->Proc.param_count;
	isize method_param_offset = 0;
	if (!md.ac.objc_is_class_method) {
		GB_ASSERT(method_param_count >= 1);
		method_param_count -= 1;
		method_param_offset = 1;
	}
	for (isize i = 0; i < method_param_count; i++) {
		array_add(&wparams, method_type->Proc.params->Tuple.variables[method_param_offset + i]->type);
	}
	Type *wtup = alloc_type_tuple();
	slice_init(&wtup->Tuple.variables, permanent_allocator(), wparams.count);
	for (isize i = 0; i < wparams.count; i++) {
		wtup->Tuple.variables[i] = alloc_entity_param(nullptr, blank_token, wparams[i], false, true);
	}
	Type *wrtup = nullptr;
	isize wrcount = 0;
	if (method_type->Proc.result_count > 0) {
		wrtup = alloc_type_tuple_from_field_types(&method_type->Proc.results->Tuple.variables[0]->type, 1, false, true);
		wrcount = 1;
	}
	Type *wtype = alloc_type_proc(nullptr, wtup, wparams.count, wrtup, wrcount, false, ProcCC_CDecl);
	cbProcSig *wsig = cb_compute_proc_sig(gen, wtype, false, true, false);

	gbString wname = gb_string_make(permanent_allocator(), "__$objc_method::");
	wname = gb_string_append_length(wname, class_name.text, class_name.len);
	wname = gb_string_appendc(wname, "::");
	wname = gb_string_append_length(wname, md.ac.objc_name.text, md.ac.objc_name.len);

	char *err = nullptr;
	ClFuncId wfid = cl_declare_func(gen->mod, wname, CL_LINKAGE_EXPORT, wsig->cl_sig, &err);

	cbProcedure wp = {};
	cb_init_proc(&wp, gen, nullptr, wtype, make_string_c(wname), wsig, wfid);

	isize pidx = 0;
	if (wsig->has_sret) {
		wp.has_sret = true;
		wp.sret_ptr = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx++));
	}
	Array<cbValue> wpvals = {};
	array_init(&wpvals, temporary_allocator());
	for (isize i = 0; i < wsig->params.count; i++) {
		cbAbiArg const &arg = wsig->params[i];
		ClValue rvals[CB_MAX_ODIN_DIRECT_LEAVES] = {};
		isize rc = 0;
		ClValue ind = 0;
		if (arg.kind == cbAbi_Indirect) {
			ind = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx++));
		} else if (arg.kind != cbAbi_Ignore) {
			for (isize j = 0; j < arg.cl_count; j++) {
				rvals[rc++] = cl_block_param(wp.b, wp.entry_block, cast(size_t)(pidx++));
			}
		}
		array_add(&wpvals, cb_unpack_value_from_abi(&wp, arg, rvals, rc, ind));
	}

	cb_declare_proc(gen, md.proc_entity);
	cbProcSig *msig = *map_get(&gen->proc_sigs, md.proc_entity);
	Array<ClValue> cargs = {};
	array_init(&cargs, temporary_allocator());
	ClValue msret = 0;
	if (msig->has_sret) {
		msret = wp.has_sret ? wp.sret_ptr : cb_alloc_temp_ptr(&wp, type_size_of(msig->ret.type), type_align_of(msig->ret.type));
		array_add(&cargs, msret);
	}
	isize m_arg_i = 0;
	if (!md.ac.objc_is_class_method) {
		cb_pack_value_for_abi(&wp, wpvals[0], msig->params[m_arg_i++], &cargs);
	}
	for (isize i = 0; i < method_param_count; i++) {
		cb_pack_value_for_abi(&wp, wpvals[i + 2], msig->params[m_arg_i++], &cargs);
	}
	if (msig->has_context) {
		ClValue ctx_ptr = cb_alloc_temp_ptr(&wp, gb_max(1, type_size_of(t_context)), 8);
		if (context_provider != nullptr) {
			cbValue cp_self = wpvals[0];
			if (is_ctx_provider_ivar) {
				cp_self = cb_handle_objc_ivar_for_ptr(&wp, cp_self);
			}
			cb_declare_proc(gen, context_provider);
			cbProcSig *cpsig = *map_get(&gen->proc_sigs, context_provider);
			Array<ClValue> cpargs = {};
			array_init(&cpargs, temporary_allocator());
			if (cpsig->has_sret) array_add(&cpargs, ctx_ptr);
			cb_pack_value_for_abi(&wp, cp_self, cpsig->params[0], &cpargs);
			ClFuncRef cpref = cb_import_proc(&wp, context_provider);
			ClValue cpres[CB_MAX_ODIN_DIRECT_LEAVES] = {};
			size_t cpn = cl_call(wp.b, cpref, cpargs.data, cast(size_t)cpargs.count, cpres, CB_MAX_ODIN_DIRECT_LEAVES);
			if (!cpsig->has_sret) {
				cbValue cv = cb_unpack_value_from_abi(&wp, cpsig->ret, cpres, cast(isize)cpn, 0);
				cb_store_to_ptr(&wp, ctx_ptr, cv, t_context);
			}
		} else {
			cb_emit_memset_zero(&wp, ctx_ptr, type_size_of(t_context), 8);
			if (Entity *init_ctx = cb_find_runtime_proc(gen, "__init_context")) {
				ClFuncRef iref = cb_import_proc(&wp, init_ctx);
				cl_call(wp.b, iref, &ctx_ptr, 1, nullptr, 0);
			}
		}
		array_add(&cargs, ctx_ptr);
	}

	ClFuncRef mref = cb_import_proc(&wp, md.proc_entity);
	ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
	size_t nres = cl_call(wp.b, mref, cargs.data, cast(size_t)cargs.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
	if (wsig->has_sret) {
		if (!msig->has_sret) {
			cbValue rv = cb_unpack_value_from_abi(&wp, msig->ret, raw_res, cast(isize)nres, 0);
			cb_store_to_ptr(&wp, wp.sret_ptr, rv, wsig->ret.type);
		}
		cl_return(wp.b, nullptr, 0);
	} else if (wsig->ret.kind != cbAbi_Ignore) {
		cbValue rv = cb_unpack_value_from_abi(&wp, msig->ret, raw_res, cast(isize)nres, msret);
		Array<ClValue> rvals = {};
		array_init(&rvals, temporary_allocator());
		cb_pack_value_for_abi(&wp, rv, wsig->ret, &rvals);
		cl_return(wp.b, rvals.data, cast(size_t)rvals.count);
	} else {
		cl_return(wp.b, nullptr, 0);
	}
	wp.block_terminated = true;
	cb_finish_proc(&wp);
	return wfid;
}

gb_internal void cb_finalize_objc_names(cbGenerator *gen) {
	// Drain all @(objc_implement) class implementations unconditionally.
	for (Entity *e : gen->info->objc_class_implementations) {
		GB_ASSERT(e->kind == Entity_TypeName && e->TypeName.objc_is_implementation);
		cb_objc_get_or_create_class_global(gen, e->TypeName.objc_class_name, e->type);
	}

	ClSig *void_sig = cl_sig_new(gen->default_cc);
	cbProcSig ps = {};
	ps.cl_cc = gen->default_cc;
	ps.cl_sig = void_sig;
	ps.ret.kind = cbAbi_Ignore;
	array_init(&ps.params, temporary_allocator());

	cbProcedure p = {};
	cb_init_proc(&p, gen, nullptr, nullptr, str_lit("__$init_objc_names"), &ps, gen->objc_init_id);

	if (gen->has_objc_usage) {
		StringSet handled = {};
		string_set_init(&handled);
		defer (string_set_destroy(&handled));

		Array<String> class_impls = {};
		array_init(&class_impls, temporary_allocator());

		// Snapshot initial class list (superclasses may append during recursion).
		isize initial_classes = gen->objc_class_names.count;
		for (isize i = 0; i < initial_classes; i++) {
			cb_objc_register_class_recursive(&p, &handled, gen->objc_class_names[i], &class_impls);
		}

		// Ensure selectors for implemented methods are registered.
		for (String const &cname : class_impls) {
			Type **tp = string_map_get(&gen->objc_class_impl_types, cname);
			if (tp == nullptr) continue;
			Array<ObjcMethodData> *methods = map_get(&gen->info->objc_method_implementations, *tp);
			if (methods == nullptr) continue;
			for (ObjcMethodData const &md : *methods) {
				cb_objc_get_or_create_selector_global(gen, md.ac.objc_selector);
			}
		}

		// Register all referenced selectors.
		for (isize i = 0; i < gen->objc_selector_names.count; i++) {
			String const &sname = gen->objc_selector_names[i];
			ClDataId did = cb_objc_get_or_create_selector_global(gen, sname);
			u32 ptypes[1] = {CL_I64};
			ClValue pargs[1] = {cb_objc_cstring_ptr(&p, sname)};
			ClValue sel = cb_objc_call_runtime(&p, "sel_registerName", ptypes, pargs, 1, CL_I64);
			cb_objc_store_data_ptr(&p, did, sel);
		}

		// Register class pairs, methods, and ivars.
		for (String const &cname : class_impls) {
			Type **tp = string_map_get(&gen->objc_class_impl_types, cname);
			if (tp == nullptr || *tp == nullptr) continue;
			Type *class_type = *tp;
			Entity *te = class_type->Named.type_name;
			Type *superclass = te->TypeName.objc_superclass;
			ClValue super_ptr = cl_iconst(p.b, CL_I64, 0);
			if (superclass != nullptr) {
				ClDataId sdid = cb_objc_get_or_create_class_global(gen, superclass->Named.type_name->TypeName.objc_class_name, nullptr);
				super_ptr = cb_objc_load_data_ptr(&p, sdid);
			}
			u32 alloc_ptypes[3] = {CL_I64, CL_I64, CL_I64};
			ClValue alloc_args[3] = {super_ptr, cb_objc_cstring_ptr(&p, cname), cl_iconst(p.b, CL_I64, 0)};
			ClValue cls_val = cb_objc_call_runtime(&p, "objc_allocateClassPair", alloc_ptypes, alloc_args, 3, CL_I64);
			ClDataId cls_did = cb_objc_get_or_create_class_global(gen, cname, nullptr);
			cb_objc_store_data_ptr(&p, cls_did, cls_val);

			u32 getcls_ptypes[1] = {CL_I64};
			ClValue meta_val = cb_objc_call_runtime(&p, "object_getClass", getcls_ptypes, &cls_val, 1, CL_I64);

			Type *ivar_type = te->TypeName.objc_ivar;
			Entity *ctx_provider = te->TypeName.objc_context_provider;
			bool is_cp_ivar = false;
			if (ctx_provider != nullptr && ivar_type != nullptr && ctx_provider->type != nullptr && ctx_provider->type->kind == Type_Proc) {
				Type *p0 = ctx_provider->type->Proc.params->Tuple.variables[0]->type;
				is_cp_ivar = are_types_identical(p0, alloc_type_pointer(ivar_type));
			}

			Array<ObjcMethodData> *methods = map_get(&gen->info->objc_method_implementations, class_type);
			if (methods != nullptr) {
				for (ObjcMethodData const &md : *methods) {
					ClFuncId wfid = cb_objc_emit_method_wrapper(gen, cname, class_type, md, ctx_provider, is_cp_ivar);
					ClFuncRef wref = cl_import_func(gen->mod, p.func, wfid);
					ClValue wptr = cl_func_addr(p.b, CL_I64, wref);

					Type *mt = md.proc_entity->type;
					String enc = mt->Proc.result_count > 0
						? cb_get_objc_type_encoding(mt->Proc.results->Tuple.variables[0]->type)
						: str_lit("v");
					enc = concatenate_strings(temporary_allocator(), enc, md.ac.objc_is_class_method ? str_lit("#:") : str_lit("@:"));
					isize moff = md.ac.objc_is_class_method ? 0 : 1;
					for (isize i = moff; i < mt->Proc.param_count; i++) {
						enc = concatenate_strings(temporary_allocator(), enc, cb_get_objc_type_encoding(mt->Proc.params->Tuple.variables[i]->type));
					}

					ClDataId sel_did = cb_objc_get_or_create_selector_global(gen, md.ac.objc_selector);
					ClValue sel_val = cb_objc_load_data_ptr(&p, sel_did);
					u32 am_ptypes[4] = {CL_I64, CL_I64, CL_I64, CL_I64};
					ClValue am_args[4] = {
						md.ac.objc_is_class_method ? meta_val : cls_val,
						sel_val,
						wptr,
						cb_objc_cstring_ptr(&p, enc),
					};
					cb_objc_call_runtime(&p, "class_addMethod", am_ptypes, am_args, 4, CL_I8);
				}
			}

			if (ivar_type != nullptr) {
				Type *ivar_base = ivar_type->Named.base;
				i64 size = type_size_of(ivar_base);
				i64 align_log2 = cast(i64)floor_log2(cast(u64)gb_max(1, type_align_of(ivar_base)));
				u32 ai_ptypes[5] = {CL_I64, CL_I64, CL_I64, CL_I8, CL_I64};
				ClValue ai_args[5] = {
					cls_val,
					cb_objc_cstring_ptr(&p, str_lit("__$ivar")),
					cl_iconst(p.b, CL_I64, size),
					cl_iconst(p.b, CL_I8, align_log2),
					cb_objc_cstring_ptr(&p, str_lit("{= }")),
				};
				cb_objc_call_runtime(&p, "class_addIvar", ai_ptypes, ai_args, 5, CL_I8);
			}

			u32 reg_ptypes[1] = {CL_I64};
			cb_objc_call_runtime(&p, "objc_registerClassPair", reg_ptypes, &cls_val, 1, CL_VOID);
		}

		// Populate ivar offsets for any `objc_ivar_get` references.
		for (Type *st : gen->objc_ivar_types) {
			ClDataId ivar_did = *map_get(&gen->objc_ivar_globals, type_hash_canonical_type(default_type(st)));
			String cname = st->Named.type_name->TypeName.objc_class_name;
			ClDataId cls_did = cb_objc_get_or_create_class_global(gen, cname, nullptr);
			ClValue cls_val = cb_objc_load_data_ptr(&p, cls_did);
			u32 gi_ptypes[2] = {CL_I64, CL_I64};
			ClValue gi_args[2] = {cls_val, cb_objc_cstring_ptr(&p, str_lit("__$ivar"))};
			ClValue ivar = cb_objc_call_runtime(&p, "class_getInstanceVariable", gi_ptypes, gi_args, 2, CL_I64);
			u32 go_ptypes[1] = {CL_I64};
			ClValue offset = cb_objc_call_runtime(&p, "ivar_getOffset", go_ptypes, &ivar, 1, CL_I64);
			cb_objc_store_data_ptr(&p, ivar_did, offset);
		}
	}

	cl_return(p.b, nullptr, 0);
	p.block_terminated = true;
	cb_finish_proc(&p);
	cl_sig_free(void_sig);
}
