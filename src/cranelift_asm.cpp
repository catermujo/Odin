// Outlined inline assembly (`asm(...)`) support for the Cranelift backend via libLLVM.
//
// Each distinct (template, signature, target features, compile-time immediate values) call site
// is lowered to a call to a packed-buffer wrapper:
//
//     void __$cl_asm__<16-hex-key>(void *args_buf, void *rets_buf)
//
// Runtime inputs are stored into a stack `args_buf` at deterministic Odin-aligned offsets, and
// outputs are loaded back from `rets_buf`. Modules that invoke zero inline-asm templates perform
// zero LLVM initialization and emit no extra object file. Modules that invoke inline-asm templates
// emit one auxiliary `.o` via an isolated per-module `LLVMContext` / `LLVMModule` /
// `LLVMTargetMachine` defining each deduplicated thunk with `LLVMLinkOnceODRLinkage` and
// `LLVMHiddenVisibility`.

gb_internal void cb_asm_collect_proc_operands_from_slice(Slice<Ast *> const &instrs, PtrSet<Entity *> *seen, Array<Entity *> *out_arr) {
	for (Ast *node : instrs) {
		if (node == nullptr) continue;
		if (node->kind == Ast_AsmInstruction) {
			for (Ast *op : node->AsmInstruction.operands) {
				if (op == nullptr || (op->kind != Ast_Ident && op->kind != Ast_SelectorExpr)) continue;
				Entity *e = entity_of_node(op);
				if (e == nullptr || e->kind != Entity_Procedure) continue;
				e = strip_entity_wrapping(e);
				if (e == nullptr || e->kind != Entity_Procedure) continue;
				if (seen == nullptr || !ptr_set_update(seen, e)) {
					if (out_arr != nullptr) array_add(out_arr, e);
				}
			}
		} else if (node->kind == Ast_WhenStmt) {
			AstWhenStmt *ws = &node->WhenStmt;
			if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
				cb_asm_collect_proc_operands_from_slice(ws->body->BlockStmt.stmts, seen, out_arr);
			}
			if (ws->else_stmt != nullptr) {
				if (ws->else_stmt->kind == Ast_BlockStmt) {
					cb_asm_collect_proc_operands_from_slice(ws->else_stmt->BlockStmt.stmts, seen, out_arr);
				} else if (ws->else_stmt->kind == Ast_WhenStmt) {
					Ast *one[1] = {ws->else_stmt};
					Slice<Ast *> s = {one, 1};
					cb_asm_collect_proc_operands_from_slice(s, seen, out_arr);
				}
			}
		}
	}
}

gb_internal void cb_asm_collect_proc_operands_from_template(Entity *tmpl, PtrSet<Entity *> *seen, Array<Entity *> *out_arr) {
	if (tmpl == nullptr || tmpl->kind != Entity_AsmTemplate || tmpl->AsmTemplate == nullptr) return;
	Ast *node = tmpl->AsmTemplate->node;
	if (node == nullptr || node->kind != Ast_AsmTemplate) return;
	AstAsmTemplate const &at = node->AsmTemplate;
	if (at.has_expanded) {
		cb_asm_collect_proc_operands_from_slice(at.expanded_instructions, seen, out_arr);
	}
	cb_asm_collect_proc_operands_from_slice(at.instructions, seen, out_arr);
}

gb_internal void cb_collect_asm_referenced_procs(CheckerInfo *info, PtrSet<Entity *> *out_set) {
	if (info == nullptr || out_set == nullptr) return;
	for (Entity *e : info->entities) {
		if (e == nullptr || e->kind != Entity_AsmTemplate || e->AsmTemplate == nullptr) continue;
		cb_asm_collect_proc_operands_from_template(e, out_set, nullptr);
		for (AsmPolySpecEntry *spec : e->AsmTemplate->poly_specs) {
			if (spec != nullptr && spec->entity != nullptr) {
				cb_asm_collect_proc_operands_from_template(spec->entity, out_set, nullptr);
			}
		}
	}
}

gb_internal bool cb_is_asm_referenced_proc(cbGenerator *gen, Entity *e) {
	if (gen == nullptr || e == nullptr) return false;
	if (ptr_set_exists(&gen->asm_referenced_procs, e)) return true;
	if (gen->multi != nullptr && cb_multi_has_asm_referenced_proc(gen->multi, e)) return true;
	return false;
}

gb_internal void cb_asm_hash_exact_value(Fingerprint *h, ExactValue const &ev) {
	fp_add(h, cast(u64)ev.kind);
	switch (ev.kind) {
	case ExactValue_Invalid:
		break;
	case ExactValue_Bool:
		fp_add(h, ev.value_bool);
		break;
	case ExactValue_String:
		fp_add(h, ev.value_string);
		break;
	case ExactValue_String16:
		fp_bytes(h, ev.value_string16.text, ev.value_string16.len * cast(isize)sizeof(u16));
		break;
	case ExactValue_Integer:
		fp_integer(h, ev.value_integer);
		break;
	case ExactValue_Float:
		fp_bytes(h, &ev.value_float, sizeof(ev.value_float));
		break;
	case ExactValue_Rational:
		if (ev.value_rational != nullptr) {
			fp_integer(h, ev.value_rational->num);
			fp_integer(h, ev.value_rational->den);
		}
		break;
	case ExactValue_Pointer:
		fp_add(h, ev.value_pointer);
		break;
	case ExactValue_Typeid:
		fp_add(h, ev.value_typeid != nullptr ? type_hash_canonical_type(default_type(ev.value_typeid)) : 0);
		break;
	case ExactValue_Complex:
		if (ev.value_complex != nullptr) {
			cb_asm_hash_exact_value(h, ev.value_complex->real);
			cb_asm_hash_exact_value(h, ev.value_complex->imag);
		}
		break;
	case ExactValue_Quaternion:
		if (ev.value_quaternion != nullptr) {
			cb_asm_hash_exact_value(h, ev.value_quaternion->real);
			cb_asm_hash_exact_value(h, ev.value_quaternion->imag);
			cb_asm_hash_exact_value(h, ev.value_quaternion->jmag);
			cb_asm_hash_exact_value(h, ev.value_quaternion->kmag);
		}
		break;
	case ExactValue_Procedure:
		if (ev.value_procedure != nullptr) {
			Entity *pe = strip_entity_wrapping(ev.value_procedure);
			if (pe != nullptr) {
				fp_add(h, cb_compute_deterministic_entity_name(pe, 0));
			} else {
				fp_source(h, ev.value_procedure, nullptr);
			}
		}
		break;
	case ExactValue_AsmTemplate:
		if (ev.value_asm_template != nullptr) {
			fp_source(h, ev.value_asm_template, nullptr);
		}
		break;
	case ExactValue_Compound:
		if (ev.value_compound != nullptr) {
			fp_source(h, ev.value_compound, nullptr);
		}
		break;
	case ExactValue_Variant:
		fp_add(h, ev.variant_type != nullptr ? type_hash_canonical_type(default_type(ev.variant_type)) : 0);
		if (ev.value_variant != nullptr && ev.value_variant->tav.mode == Addressing_Constant) {
			cb_asm_hash_exact_value(h, ev.value_variant->tav.value());
		}
		break;
	default:
		break;
	}
}

gb_internal String cb_asm_merge_target_features(Type *tmpl_bt, Type *caller_type) {
	TEMPORARY_ALLOCATOR_GUARD();
	gbString merged = gb_string_make(temporary_allocator(), "");
	auto append_list = [&](String const &s) {
		if (s.len == 0) return;
		if (gb_string_length(merged) > 0) {
			merged = gb_string_appendc(merged, ",");
		}
		merged = gb_string_append_length(merged, s.text, s.len);
	};
	if (tmpl_bt != nullptr && tmpl_bt->kind == Type_Proc) {
		append_list(tmpl_bt->Proc.enable_target_feature);
		append_list(tmpl_bt->Proc.require_target_feature);
	}
	Type *cbt = caller_type != nullptr ? base_type(caller_type) : nullptr;
	if (cbt != nullptr && cbt->kind == Type_Proc) {
		append_list(cbt->Proc.enable_target_feature);
		append_list(cbt->Proc.require_target_feature);
	}
	if (gb_string_length(merged) == 0) {
		return {};
	}
	return copy_string(permanent_allocator(), make_string(cast(u8 *)merged, gb_string_length(merged)));
}

gb_internal AsmTemplateEntityDecl const *cb_asm_find_input_decl(Entity *tmpl, isize param_index, Entity *param_entity) {
	if (tmpl == nullptr || tmpl->AsmTemplate == nullptr) return nullptr;
	Array<AsmTemplateEntityDecl> const &decls = tmpl->AsmTemplate->decls;
	for (AsmTemplateEntityDecl const &ed : decls) {
		if (ed.view_of >= 0) continue;
		if (ed.param_group != AsmTemplateEntityDeclParamGroup_Input) continue;
		if (ed.param_index == param_index || (param_entity != nullptr && ed.entity == param_entity)) {
			return &ed;
		}
	}
	return nullptr;
}

gb_internal bool cb_asm_extract_const_exact_value(Ast *expr, ExactValue *out) {
	if (expr == nullptr) return false;
	if (expr->tav.mode == Addressing_Constant) {
		ExactValue ev = expr->tav.value();
		if (ev.kind != ExactValue_Invalid) {
			*out = ev;
			return true;
		}
	}
	Ast *u = unparen_expr(expr);
	if (u != nullptr && u != expr && u->tav.mode == Addressing_Constant) {
		ExactValue ev = u->tav.value();
		if (ev.kind != ExactValue_Invalid) {
			*out = ev;
			return true;
		}
	}
	if (u != nullptr) {
		if (Entity *e = entity_of_node(u)) {
			if (e->kind == Entity_Constant && e->Constant.value.kind != ExactValue_Invalid) {
				*out = e->Constant.value;
				return true;
			}
		}
	}
	return false;
}

gb_internal u64 cb_compute_asm_thunk_key(cbProcedure *p, Entity *tmpl, String target_features, Array<cbAsmThunkParam> const &params) {
	Fingerprint h = {};
	fp_add(&h, str_lit("cb-asm-thunk-v1"));

	bool is_anon = false;
	Ast *tmpl_ast = (tmpl->AsmTemplate != nullptr) ? tmpl->AsmTemplate->node : nullptr;
	if (tmpl_ast != nullptr && tmpl_ast->kind == Ast_AsmTemplate &&
	    tmpl_ast->AsmTemplate.anonymous_entity == tmpl) {
		is_anon = true;
	}

	if (is_anon) {
		fp_add(&h, cast(u64)1);
		fp_add(&h, tmpl->pkg != nullptr ? tmpl->pkg->fullpath : str_lit(""));
		fp_add(&h, tmpl->file != nullptr ? tmpl->file->fullpath : str_lit(""));
		if (p->entity != nullptr) {
			fp_add(&h, cb_compute_deterministic_entity_name(p->entity, 0));
		} else {
			fp_add(&h, p->name);
		}
		fp_add(&h, cast(u64)tmpl->token.pos.offset);
	} else {
		fp_add(&h, cast(u64)0);
		// Deterministic name without token.pos.offset so blank-line shifts never churn keys.
		fp_add(&h, cb_compute_deterministic_entity_name(tmpl, 0));
	}

	// Include template AST structure (no positions) so body edits and same-named local templates
	// cannot collide and identical cross-module templates share the same LinkOnceODR symbol.
	if (tmpl_ast != nullptr) {
		fp_source(&h, tmpl_ast, nullptr);
	}

	u64 proc_type_h = tmpl->type != nullptr ? type_hash_canonical_type(default_type(tmpl->type)) : 0;
	fp_add(&h, proc_type_h);
	fp_add(&h, target_features);

	fp_add(&h, cast(u64)params.count);
	for (isize i = 0; i < params.count; i++) {
		cbAsmThunkParam const &tp = params[i];
		fp_add(&h, cast(u64)i);
		fp_add(&h, cast(u64)tp.kind);
		fp_add(&h, tp.type != nullptr ? type_hash_canonical_type(default_type(tp.type)) : 0);
		if (tp.kind == cbAsmParam_Immediate) {
			cb_asm_hash_exact_value(&h, tp.imm_value);
		} else if (tp.kind == cbAsmParam_Runtime) {
			fp_add(&h, cast(u64)tp.buf_offset);
		}
	}
	return h.hash;
}

gb_internal cbValue cb_emit_asm_call(cbProcedure *p, Ast *call_node, Ast *proc_expr, Entity *callee, Type *bt) {
	// Resolve Entity_AsmTemplate (named, overload group, polymorphic specialization, or anonymous literal).
	Entity *tmpl = nullptr;
	if (callee != nullptr && callee->kind == Entity_AsmTemplate) {
		tmpl = callee;
	} else if (proc_expr != nullptr && proc_expr->kind == Ast_AsmTemplate &&
	           proc_expr->AsmTemplate.anonymous_entity != nullptr &&
	           proc_expr->AsmTemplate.anonymous_entity->kind == Entity_AsmTemplate) {
		tmpl = proc_expr->AsmTemplate.anonymous_entity;
	} else if (call_node->CallExpr.entity_procedure_of != nullptr &&
	           call_node->CallExpr.entity_procedure_of->kind == Entity_AsmTemplate) {
		tmpl = call_node->CallExpr.entity_procedure_of;
	}
	if (tmpl == nullptr || tmpl->AsmTemplate == nullptr) {
		cb_errorf(p->gen, "cranelift: could not resolve inline assembly template in %.*s", LIT(p->name));
		return cb_empty_value(call_node->tav.type);
	}

	// Keep the fast runtime shim for _udiv128by64_amd64 so amd64 builds with no user asm incur 0 LLVM init.
	if (tmpl->pkg != nullptr && tmpl->pkg->kind == Package_Runtime &&
	    tmpl->token.string == "_udiv128by64_amd64" && call_node->CallExpr.args.count == 3) {
		ClValue u1 = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[0], t_u64), t_u64));
		ClValue u0 = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[1], t_u64), t_u64));
		ClValue dv = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[2], t_u64), t_u64));
		ClStackSlot out_slot = cl_create_stack_slot(p->b, 16, 3);
		ClValue out_ptr = cl_stack_addr(p->b, CL_I64, out_slot, 0);
		ClSig *sig = cl_sig_new(p->gen->default_cc);
		cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(p->gen->mod, "cl_x86_udiv128by64", CL_LINKAGE_IMPORT, sig, &err);
		cl_sig_free(sig);
		if (fid != CL_INVALID_ID) {
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			ClValue cargs[4] = {u1, u0, dv, out_ptr};
			cl_call(p->b, fref, cargs, 4, nullptr, 0);
		}
		return cb_load_from_ptr(p, out_ptr, call_node->tav.type);
	}

	if (build_context.build_mode == BuildMode_Object) {
		cb_errorf(p->gen, "cranelift: inline assembly is not supported with -build-mode:obj in %.*s", LIT(p->name));
		return cb_empty_value(call_node->tav.type);
	}

	Type *tmpl_bt = base_type(tmpl->type);
	if (tmpl_bt == nullptr || tmpl_bt->kind != Type_Proc) {
		tmpl_bt = bt;
	}
	TypeProc *pt = &tmpl_bt->Proc;
	TypeTuple *param_tup = (pt->params != nullptr) ? &pt->params->Tuple : nullptr;
	isize param_count = (param_tup != nullptr) ? param_tup->variables.count : 0;

	Array<cbAsmThunkParam> thunk_params = {};
	array_init(&thunk_params, heap_allocator(), param_count);
	Array<cbValue> rt_arg_vals = {};
	array_init(&rt_arg_vals, temporary_allocator(), param_count);
	bool *arg_set = gb_alloc_array(temporary_allocator(), bool, gb_max(1, param_count));
	gb_zero_size(arg_set, cast(size_t)gb_max(1, param_count) * sizeof(bool));

	// Classify each parameter before evaluating call arguments.
	i64 args_off = 0;
	i64 args_max_align = 1;
	for (isize i = 0; i < param_count; i++) {
		Entity *pe = param_tup->variables[i];
		cbAsmThunkParam &tp = thunk_params[i];
		tp = {};
		tp.type = pe->type;
		if (pe->kind == Entity_TypeName) {
			tp.kind = cbAsmParam_TypeName;
		} else if (pe->kind == Entity_Constant) {
			tp.kind = cbAsmParam_Immediate;
			tp.imm_value = pe->Constant.value;
		} else {
			AsmTemplateEntityDecl const *ed = cb_asm_find_input_decl(tmpl, i, pe);
			if (ed != nullptr && ed->kind == AsmTemplateEntityDecl_Immediate) {
				tp.kind = cbAsmParam_Immediate;
			} else if (cb_is_zero_sized(pe->type)) {
				tp.kind = cbAsmParam_ZeroSized;
			} else {
				tp.kind = cbAsmParam_Runtime;
				i64 psz = type_size_of(pe->type);
				i64 pal = gb_max(1, type_align_of(pe->type));
				args_off = align_formula_isize(args_off, pal);
				tp.buf_offset = args_off;
				args_off += psz;
				if (pal > args_max_align) args_max_align = pal;
			}
		}
	}
	i64 args_buf_size = (args_off > 0) ? align_formula_isize(args_off, args_max_align) : 0;

	// Helper to bind a single AST argument expression to parameter index `idx`.
	auto bind_ast_arg = [&](isize idx, Ast *arg_expr, bool snapshot) {
		if (idx < 0 || idx >= param_count) return;
		Entity *pe = param_tup->variables[idx];
		cbAsmThunkParam &tp = thunk_params[idx];
		if (tp.kind == cbAsmParam_TypeName) {
			arg_set[idx] = true;
			return;
		}
		if (tp.kind == cbAsmParam_Immediate) {
			if (pe->kind == Entity_Constant) {
				tp.imm_value = pe->Constant.value;
				arg_set[idx] = true;
				return;
			}
			ExactValue ev = {};
			if (!cb_asm_extract_const_exact_value(arg_expr, &ev)) {
				cb_errorf(p->gen, "cranelift: inline asm immediate parameter '%.*s' must be a compile-time constant in %.*s",
					LIT(pe->token.string), LIT(p->name));
				return;
			}
			tp.imm_value = ev;
			arg_set[idx] = true;
			return;
		}
		cbValue av = cb_emit_convert(p, cb_emit_expr(p, arg_expr, pe->type), pe->type);
		if (snapshot) av = cb_snapshot_if_addr(p, av);
		rt_arg_vals[idx] = av;
		arg_set[idx] = true;
	};

	// Bind positional & named arguments using checker's split_args (matching llvm_backend_proc.cpp).
	AstCallExpr *ce = &call_node->CallExpr;
	if (ce->split_args != nullptr) {
		isize pos_idx = 0;
		for (isize ai = 0; ai < ce->split_args->positional.count && pos_idx < param_count; ai++) {
			Ast *arg = ce->split_args->positional[ai];
			bool later_side_effects = false;
			for (isize k = ai + 1; k < ce->split_args->positional.count; k++) {
				if (cb_expr_may_have_side_effects(ce->split_args->positional[k])) {
					later_side_effects = true;
					break;
				}
			}
			if (!later_side_effects) {
				for (Ast *na : ce->split_args->named) {
					if (cb_expr_may_have_side_effects(na->FieldValue.value)) {
						later_side_effects = true;
						break;
					}
				}
			}

			Type *arg_bt = (arg->tav.type != nullptr) ? base_type(arg->tav.type) : nullptr;
			if (arg_bt != nullptr && arg_bt->kind == Type_Tuple && arg_bt->Tuple.variables.count > 1) {
				cbValue mv = cb_emit_expr(p, arg);
				Array<cbValue> parts = {};
				array_init(&parts, temporary_allocator());
				cb_unpack_tuple_value(p, mv, &parts);
				for (isize pi = 0; pi < parts.count && pos_idx < param_count; pi++) {
					isize idx = pos_idx++;
					Entity *pe = param_tup->variables[idx];
					cbAsmThunkParam &tp = thunk_params[idx];
					if (tp.kind == cbAsmParam_Runtime || tp.kind == cbAsmParam_ZeroSized) {
						cbValue av = cb_emit_convert(p, parts[pi], pe->type);
						if (later_side_effects) av = cb_snapshot_if_addr(p, av);
						rt_arg_vals[idx] = av;
					}
					arg_set[idx] = true;
				}
				continue;
			}
			bind_ast_arg(pos_idx++, arg, later_side_effects);
		}

		for (isize ni = 0; ni < ce->split_args->named.count; ni++) {
			Ast *arg = ce->split_args->named[ni];
			ast_node(fv, FieldValue, arg);
			GB_ASSERT(fv->field->kind == Ast_Ident);
			String fname = fv->field->Ident.token.string;
			isize pidx = lookup_procedure_parameter(pt, fname);
			bool later_side_effects = false;
			for (isize k = ni + 1; k < ce->split_args->named.count; k++) {
				if (cb_expr_may_have_side_effects(ce->split_args->named[k]->FieldValue.value)) {
					later_side_effects = true;
					break;
				}
			}
			if (pidx >= 0) {
				bind_ast_arg(pidx, fv->value, later_side_effects);
			}
		}
	} else {
		isize pos_idx = 0;
		for (isize ai = 0; ai < ce->args.count; ai++) {
			Ast *arg = ce->args[ai];
			if (arg->kind == Ast_FieldValue) {
				String fname = arg->FieldValue.field->Ident.token.string;
				isize pidx = lookup_procedure_parameter(pt, fname);
				if (pidx >= 0) bind_ast_arg(pidx, arg->FieldValue.value, true);
			} else if (pos_idx < param_count) {
				bind_ast_arg(pos_idx++, arg, true);
			}
		}
	}

	// Fill default values for any omitted parameters.
	for (isize i = 0; i < param_count; i++) {
		if (arg_set[i]) continue;
		Entity *pe = param_tup->variables[i];
		cbAsmThunkParam &tp = thunk_params[i];
		if (tp.kind == cbAsmParam_TypeName) {
			arg_set[i] = true;
			continue;
		}
		if (tp.kind == cbAsmParam_Immediate) {
			if (pe->kind == Entity_Constant) {
				tp.imm_value = pe->Constant.value;
			} else {
				ParameterValue pv = entity_variable_param_value(pe);
				if (pv.kind == ParameterValue_Value && pv.value.kind != ExactValue_Invalid) {
					tp.imm_value = pv.value;
				} else if (pv.original_ast_expr != nullptr && cb_asm_extract_const_exact_value(pv.original_ast_expr, &tp.imm_value)) {
					// extracted
				} else {
					cb_errorf(p->gen, "cranelift: missing constant default for inline asm immediate parameter '%.*s' in %.*s",
						LIT(pe->token.string), LIT(p->name));
				}
			}
			arg_set[i] = true;
			continue;
		}
		ParameterValue pv = entity_variable_param_value(pe);
		rt_arg_vals[i] = cb_emit_param_value(p, pe->type, &pv, call_node);
		arg_set[i] = true;
	}

	// Collect any Odin/foreign procedures referenced directly as symbol operands in the asm body,
	// ensure they are declared/visible in Cranelift, and record them on the thunk request.
	Array<Entity *> proc_refs = {};
	array_init(&proc_refs, heap_allocator());
	{
		PtrSet<Entity *> seen_procs = {};
		ptr_set_init(&seen_procs, 8);
		defer (ptr_set_destroy(&seen_procs));
		cb_asm_collect_proc_operands_from_template(tmpl, &seen_procs, &proc_refs);
		for (cbAsmThunkParam const &tp : thunk_params) {
			if (tp.kind == cbAsmParam_Immediate && tp.imm_value.kind == ExactValue_Procedure && tp.imm_value.value_procedure != nullptr) {
				Entity *pe = strip_entity_wrapping(tp.imm_value.value_procedure);
				if (pe != nullptr && pe->kind == Entity_Procedure && !ptr_set_update(&seen_procs, pe)) {
					array_add(&proc_refs, pe);
				}
			}
		}
	}
	for (Entity *pe : proc_refs) {
		ptr_set_add(&p->gen->asm_referenced_procs, pe);
		cb_declare_proc(p->gen, pe);
	}

	// Compute deterministic specialization key & thunk symbol name.
	String target_features = cb_asm_merge_target_features(tmpl_bt, p->type);
	u64 key = cb_compute_asm_thunk_key(p, tmpl, target_features, thunk_params);
	gbString name_buf = gb_string_make(permanent_allocator(), "");
	name_buf = gb_string_append_fmt(name_buf, "__$cl_asm__%016llx", cast(unsigned long long)key);
	String thunk_name = make_string(cast(u8 *)name_buf, gb_string_length(name_buf));

	// Deduplicate thunk per module and declare CL_LINKAGE_IMPORT function `void(ptr, ptr)`.
	ClFuncId thunk_fid = CL_INVALID_ID;
	if (ClFuncId *existing = string_map_get(&p->gen->asm_thunk_funcs, thunk_name)) {
		thunk_fid = *existing;
		array_free(&thunk_params);
		array_free(&proc_refs);
	} else {
		ClSig *csig = cl_sig_new(p->gen->default_cc);
		cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
		char *err = nullptr;
		char *cname = alloc_cstring(temporary_allocator(), thunk_name);
		thunk_fid = cl_declare_func(p->gen->mod, cname, CL_LINKAGE_IMPORT, csig, &err);
		cl_sig_free(csig);
		if (thunk_fid == CL_INVALID_ID) {
			cb_report_error("cl_declare_func(asm_thunk) failed", err);
			p->gen->had_error = true;
			array_free(&thunk_params);
			array_free(&proc_refs);
			return cb_empty_value(call_node->tav.type);
		}
		string_map_set(&p->gen->asm_thunk_funcs, thunk_name, thunk_fid);

		cbAsmThunkRequest req = {};
		req.thunk_name = thunk_name;
		req.tmpl = tmpl;
		req.target_features = target_features;
		req.params = thunk_params;
		req.proc_refs = proc_refs;
		array_add(&p->gen->asm_thunks, req);
	}

	// Pack runtime arguments into stack `args_buf`.
	ClValue args_ptr = cl_iconst(p->b, CL_I64, 0);
	if (args_buf_size > 0) {
		args_ptr = cb_alloc_temp_ptr(p, args_buf_size, args_max_align);
		i64 off = 0;
		for (isize i = 0; i < param_count; i++) {
			Entity *pe = param_tup->variables[i];
			if (pe->kind != Entity_Variable) continue;
			AsmTemplateEntityDecl const *ed = cb_asm_find_input_decl(tmpl, i, pe);
			if (ed != nullptr && ed->kind == AsmTemplateEntityDecl_Immediate) continue;
			if (cb_is_zero_sized(pe->type)) continue;
			i64 psz = type_size_of(pe->type);
			i64 pal = gb_max(1, type_align_of(pe->type));
			off = align_formula_isize(off, pal);
			ClValue dst = (off == 0) ? args_ptr : cl_iadd(p->b, args_ptr, cl_iconst(p->b, CL_I64, off));
			cb_store_to_ptr(p, dst, rt_arg_vals[i], pe->type);
			off += psz;
		}
	}

	// Allocate stack `rets_buf` for declared results.
	TypeTuple *res_tup = (pt->results != nullptr) ? &pt->results->Tuple : nullptr;
	isize res_count = (res_tup != nullptr) ? res_tup->variables.count : 0;
	i64 rets_off = 0;
	i64 rets_max_align = 1;
	for (isize i = 0; i < res_count; i++) {
		Type *rt = res_tup->variables[i]->type;
		i64 rsz = type_size_of(rt);
		i64 ral = gb_max(1, type_align_of(rt));
		rets_off = align_formula_isize(rets_off, ral);
		rets_off += rsz;
		if (ral > rets_max_align) rets_max_align = ral;
	}
	i64 rets_buf_size = (rets_off > 0) ? align_formula_isize(rets_off, rets_max_align) : 0;
	ClValue rets_ptr = cl_iconst(p->b, CL_I64, 0);
	if (rets_buf_size > 0) {
		rets_ptr = cb_alloc_temp_ptr(p, rets_buf_size, rets_max_align);
	}

	// Emit call to outlined thunk `void __$cl_asm__<key>(args_ptr, rets_ptr)`.
	ClFuncRef fref = cl_import_func(p->gen->mod, p->func, thunk_fid);
	ClValue cargs[2] = {args_ptr, rets_ptr};
	cl_call(p->b, fref, cargs, 2, nullptr, 0);

	// Clear selector cache entries if needed (matching cb_emit_call).
	if (ce->args.count > 0 && ce->args[0] != nullptr) {
		Ast *a0 = ce->args[0];
		if (a0->state_flags & StateFlag_SelectorCallExpr) {
			map_remove(&p->selector_val_cache, a0);
			map_remove(&p->selector_addr_cache, a0);
		} else if (a0->kind == Ast_UnaryExpr && a0->UnaryExpr.expr != nullptr &&
		           (a0->UnaryExpr.expr->state_flags & StateFlag_SelectorCallExpr)) {
			map_remove(&p->selector_val_cache, a0->UnaryExpr.expr);
			map_remove(&p->selector_addr_cache, a0->UnaryExpr.expr);
		}
	}

	if (pt->diverging) {
		cl_trap(p->b, 5); // unreachable
		p->block_terminated = true;
		return cb_empty_value(call_node->tav.type);
	}

	if (res_count == 0 || rets_buf_size == 0) {
		return cb_empty_value(call_node->tav.type);
	}

	Type *load_type = (res_count == 1) ? res_tup->variables[0]->type : pt->results;
	cbValue ret_val = cb_load_from_ptr(p, rets_ptr, load_type);
	if (ret_val.kind == cbVal_Addr && ret_val.addr == rets_ptr) {
		ret_val.owns_slot = true;
	}
	return cb_trim_optional_return(p, ret_val, call_node->tav.type, call_node, tmpl_bt);
}

/* -------------------------------------------------------------------------- */
/* Per-Module LLVM Thunk Compilation & Object Emission                        */
/* -------------------------------------------------------------------------- */

struct cbAsmLlvmTargetConfig {
	BlockingMutex       init_mutex;
	bool                initialized;
	bool                ok;
	LLVMTargetRef       target;
	char const         *triple;
	String              target_cpu;
	char const         *cpu_cstr;
	String              target_features;
	char const         *features_cstr;
	LLVMCodeGenOptLevel code_gen_level;
	LLVMRelocMode       reloc_mode;
	LLVMCodeModel       code_mode;
	char const         *data_layout;
};

gb_global cbAsmLlvmTargetConfig g_cb_asm_llvm_cfg = {};

gb_internal bool cb_asm_ensure_llvm_target_init(cbGenerator *gen) {
	mutex_lock(&g_cb_asm_llvm_cfg.init_mutex);
	defer (mutex_unlock(&g_cb_asm_llvm_cfg.init_mutex));

	if (g_cb_asm_llvm_cfg.initialized) {
		return g_cb_asm_llvm_cfg.ok;
	}
	g_cb_asm_llvm_cfg.initialized = true;

	switch (build_context.metrics.arch) {
	case TargetArch_amd64:
	case TargetArch_i386:
		LLVMInitializeX86TargetInfo();
		LLVMInitializeX86Target();
		LLVMInitializeX86TargetMC();
		LLVMInitializeX86AsmPrinter();
		LLVMInitializeX86AsmParser();
		LLVMInitializeX86Disassembler();
		break;
	case TargetArch_arm64:
		LLVMInitializeAArch64TargetInfo();
		LLVMInitializeAArch64Target();
		LLVMInitializeAArch64TargetMC();
		LLVMInitializeAArch64AsmPrinter();
		LLVMInitializeAArch64AsmParser();
		LLVMInitializeAArch64Disassembler();
		break;
	case TargetArch_riscv64:
		LLVMInitializeRISCVTargetInfo();
		LLVMInitializeRISCVTarget();
		LLVMInitializeRISCVTargetMC();
		LLVMInitializeRISCVAsmPrinter();
		LLVMInitializeRISCVAsmParser();
		LLVMInitializeRISCVDisassembler();
		break;
	case TargetArch_arm32:
		LLVMInitializeARMTargetInfo();
		LLVMInitializeARMTarget();
		LLVMInitializeARMTargetMC();
		LLVMInitializeARMAsmPrinter();
		LLVMInitializeARMAsmParser();
		LLVMInitializeARMDisassembler();
		break;
	case TargetArch_wasm32:
	case TargetArch_wasm64p32:
		LLVMInitializeWebAssemblyTargetInfo();
		LLVMInitializeWebAssemblyTarget();
		LLVMInitializeWebAssemblyTargetMC();
		LLVMInitializeWebAssemblyAsmPrinter();
		LLVMInitializeWebAssemblyAsmParser();
		LLVMInitializeWebAssemblyDisassembler();
		break;
	default:
		cb_errorf(gen, "cranelift: unsupported target architecture for inline assembly");
		g_cb_asm_llvm_cfg.ok = false;
		return false;
	}

	if (build_context.microarch == "native") {
		LLVMInitializeNativeTarget();
	}

	TEMPORARY_ALLOCATOR_GUARD();
	char const *triple = alloc_cstring(permanent_allocator(), build_context.metrics.target_triplet);
	LLVMTargetRef target = nullptr;
	char *llvm_err = nullptr;
	if (LLVMGetTargetFromTriple(triple, &target, &llvm_err) || target == nullptr) {
		cb_errorf(gen, "cranelift: LLVMGetTargetFromTriple('%s') failed: %s", triple, llvm_err ? llvm_err : "(unknown)");
		if (llvm_err != nullptr) LLVMDisposeMessage(llvm_err);
		g_cb_asm_llvm_cfg.ok = false;
		return false;
	}

	String llvm_cpu = get_final_microarchitecture();
	String cpu_perm = copy_string(permanent_allocator(), llvm_cpu);
	char const *cpu_cstr = alloc_cstring(permanent_allocator(), cpu_perm);

	gbString llvm_features = gb_string_make(temporary_allocator(), "");
	String_Iterator it = {build_context.target_features_string, 0};
	String tok = {};
	bool first = true;
	while (string_split_iterator_next(&it, ',', &tok)) {
		if (tok.len == 0) continue;
		if (!first) llvm_features = gb_string_appendc(llvm_features, ",");
		first = false;
		if (*tok.text != '+' && *tok.text != '-') {
			llvm_features = gb_string_appendc(llvm_features, "+");
		}
		llvm_features = gb_string_append_length(llvm_features, tok.text, tok.len);
	}
	if (lb_x86_features_need_evex512(build_context.target_features_string)) {
		llvm_features = gb_string_appendc(llvm_features, first ? "+evex512" : ",+evex512");
	}
	String features_perm = copy_string(permanent_allocator(), make_string_c(llvm_features));
	char const *features_cstr = alloc_cstring(permanent_allocator(), features_perm);

	LLVMCodeModel code_mode = LLVMCodeModelDefault;
	if (is_arch_x86() && build_context.metrics.os == TargetOs_freestanding) {
		code_mode = LLVMCodeModelKernel;
	}
	// Use at least LLVMCodeGenLevelLess so greedy register allocation handles large multi-operand
	// SIMD inline-asm kernels (e.g. 40+ parameter NEON transforms) cleanly even under -o:none.
	LLVMCodeGenOptLevel cg_level = LLVMCodeGenLevelLess;
	switch (build_context.optimization_level) {
	case OptimizationLevel_Speed:
	case OptimizationLevel_Size:
		cg_level = LLVMCodeGenLevelDefault;
		break;
	case OptimizationLevel_Aggressive:
		cg_level = LLVMCodeGenLevelAggressive;
		break;
	default:
		cg_level = LLVMCodeGenLevelLess;
		break;
	}
	LLVMRelocMode reloc_mode = get_reloc_mode();

	// Compute shared DataLayout string (with Odin's max_simd_align vector cap) and dispose temp TM immediately.
	LLVMTargetMachineRef layout_tm = LLVMCreateTargetMachine(
		target, triple, cpu_cstr, features_cstr, cg_level, reloc_mode, code_mode);
	if (layout_tm == nullptr) {
		cb_errorf(gen, "cranelift: LLVMCreateTargetMachine failed during inline-asm init");
		g_cb_asm_llvm_cfg.ok = false;
		return false;
	}
	LLVMTargetDataRef dl = LLVMCreateTargetDataLayout(layout_tm);
	char *dl_str = LLVMCopyStringRepOfTargetData(dl);
	LLVMDisposeTargetData(dl);
	LLVMDisposeTargetMachine(layout_tm);

	gbString layout = gb_string_make(temporary_allocator(), dl_str);
	LLVMDisposeMessage(dl_str);
	i64 cap_bits = 8 * build_context.max_simd_align;
	i64 max_bits = 8 * LB_MAX_VECTOR_SIZE;
	for (i64 bits = cap_bits + 8; bits <= max_bits; bits += 8) {
		layout = gb_string_append_fmt(layout, "-v%lld:%lld:%lld",
			cast(long long)bits, cast(long long)cap_bits, cast(long long)(8 * next_pow2(bits / 8)));
	}
	char const *data_layout = alloc_cstring(permanent_allocator(), make_string(cast(u8 *)layout, gb_string_length(layout)));

	g_cb_asm_llvm_cfg.target = target;
	g_cb_asm_llvm_cfg.triple = triple;
	g_cb_asm_llvm_cfg.target_cpu = cpu_perm;
	g_cb_asm_llvm_cfg.cpu_cstr = cpu_cstr;
	g_cb_asm_llvm_cfg.target_features = features_perm;
	g_cb_asm_llvm_cfg.features_cstr = features_cstr;
	g_cb_asm_llvm_cfg.code_gen_level = cg_level;
	g_cb_asm_llvm_cfg.reloc_mode = reloc_mode;
	g_cb_asm_llvm_cfg.code_mode = code_mode;
	g_cb_asm_llvm_cfg.data_layout = data_layout;
	g_cb_asm_llvm_cfg.ok = true;
	return true;
}

gb_internal u64 cb_asm_hash_obj_bytes(void const *data, isize len) {
	u64 h = wyhash(data, len, 0x434c4153ull);
	return h == 0 ? 1ull : h;
}

gb_internal bool cb_emit_asm_thunks_object(cbGenerator *gen, String mod_stem, bool write_to_cache, String cache_dir, String *out_path, u64 *out_hash) {
	if (out_path != nullptr) *out_path = {};
	if (out_hash != nullptr) *out_hash = 0;
	if (gen->asm_thunks.count == 0) {
		return true;
	}

	if (!cb_asm_ensure_llvm_target_init(gen)) {
		return false;
	}

	TEMPORARY_ALLOCATOR_GUARD();

	// Sort thunk indices by thunk_name for deterministic object output.
	Array<isize> order = {};
	array_init(&order, temporary_allocator(), gen->asm_thunks.count);
	for (isize i = 0; i < gen->asm_thunks.count; i++) order[i] = i;
	if (order.count > 1) {
		// Insertion sort (usually small count; avoids capturing comparator).
		for (isize i = 1; i < order.count; i++) {
			isize key_idx = order[i];
			String key_name = gen->asm_thunks[key_idx].thunk_name;
			isize j = i - 1;
			while (j >= 0 && string_compare(gen->asm_thunks[order[j]].thunk_name, key_name) > 0) {
				order[j + 1] = order[j];
				j--;
			}
			order[j + 1] = key_idx;
		}
	}

	lbGenerator lb_gen = {};
	lb_gen.info                 = gen->info;
	lb_gen.target               = g_cb_asm_llvm_cfg.target;
	lb_gen.target_triple        = g_cb_asm_llvm_cfg.triple;
	lb_gen.target_cpu           = g_cb_asm_llvm_cfg.target_cpu;
	lb_gen.target_cpu_cstr      = g_cb_asm_llvm_cfg.cpu_cstr;
	lb_gen.target_features      = g_cb_asm_llvm_cfg.target_features;
	lb_gen.target_features_cstr = g_cb_asm_llvm_cfg.features_cstr;
	lb_gen.code_gen_level       = g_cb_asm_llvm_cfg.code_gen_level;
	lb_gen.reloc_mode           = g_cb_asm_llvm_cfg.reloc_mode;
	lb_gen.code_mode            = g_cb_asm_llvm_cfg.code_mode;
	lb_gen.data_layout_string   = g_cb_asm_llvm_cfg.data_layout;

	gbString mod_name_buf = gb_string_make(temporary_allocator(), "");
	mod_name_buf = gb_string_append_fmt(mod_name_buf, "%.*s_cl_asm", LIT(mod_stem));

	lbModule lb_mod = {};
	lb_mod.gen = &lb_gen;
	lb_mod.info = gen->info;
	lb_mod.module_name = mod_name_buf;
	lb_mod.ctx = LLVMContextCreate();
	lb_mod.mod = LLVMModuleCreateWithNameInContext(lb_mod.module_name, lb_mod.ctx);
	LLVMSetTarget(lb_mod.mod, lb_gen.target_triple);
	LLVMSetDataLayout(lb_mod.mod, lb_gen.data_layout_string);
	LLVMAddModuleFlag(lb_mod.mod,
		LLVMModuleFlagBehaviorWarning,
		"PIC Level", 9,
		LLVMValueAsMetadata(LLVMConstInt(LLVMInt32TypeInContext(lb_mod.ctx), lb_gen.reloc_mode, true)));

	map_init(&lb_mod.types);
	map_init(&lb_mod.func_raw_types);
	map_init(&lb_mod.struct_field_remapping);
	map_init(&lb_mod.values);
	map_init(&lb_mod.soa_values);
	string_map_init(&lb_mod.members);
	string_map_init(&lb_mod.procedures);
	map_init(&lb_mod.procedure_values);
	string_map_init(&lb_mod.const_strings);
	string16_map_init(&lb_mod.const_string16s);
	map_init(&lb_mod.function_type_map);
	string_map_init(&lb_mod.gen_procs);
	array_init(&lb_mod.pad_types, heap_allocator());
	lb_mod.const_dummy_builder = LLVMCreateBuilderInContext(lb_mod.ctx);

	// CRITICAL: Dispose target_machine FIRST, then mod, then ctx (prevents LLVM 22 AArch64InstructionSelector UAF).
	defer ({
		map_destroy(&lb_mod.types);
		map_destroy(&lb_mod.func_raw_types);
		map_destroy(&lb_mod.struct_field_remapping);
		map_destroy(&lb_mod.values);
		map_destroy(&lb_mod.soa_values);
		string_map_destroy(&lb_mod.members);
		string_map_destroy(&lb_mod.procedures);
		map_destroy(&lb_mod.procedure_values);
		string_map_destroy(&lb_mod.const_strings);
		string16_map_destroy(&lb_mod.const_string16s);
		map_destroy(&lb_mod.function_type_map);
		string_map_destroy(&lb_mod.gen_procs);
		array_free(&lb_mod.pad_types);
		if (lb_mod.const_dummy_builder != nullptr) {
			LLVMDisposeBuilder(lb_mod.const_dummy_builder);
			lb_mod.const_dummy_builder = nullptr;
		}
		if (lb_mod.target_machine != nullptr) {
			LLVMDisposeTargetMachine(lb_mod.target_machine);
			lb_mod.target_machine = nullptr;
		}
		if (lb_mod.mod != nullptr) {
			LLVMDisposeModule(lb_mod.mod);
			lb_mod.mod = nullptr;
		}
		if (lb_mod.ctx != nullptr) {
			LLVMContextDispose(lb_mod.ctx);
			lb_mod.ctx = nullptr;
		}
	});

	LLVMContextRef ctx = lb_mod.ctx;
	LLVMTypeRef i8_ty = LLVMInt8TypeInContext(ctx);
	LLVMTypeRef i64_ty = LLVMInt64TypeInContext(ctx);
	LLVMTypeRef ptr_ty = LLVMPointerTypeInContext(ctx, 0);
	LLVMTypeRef void_ty = LLVMVoidTypeInContext(ctx);
	LLVMTypeRef dummy_ext_fn_ty = LLVMFunctionType(void_ty, nullptr, 0, false);
	LLVMTypeRef thunk_param_types[2] = {ptr_ty, ptr_ty};
	LLVMTypeRef thunk_fn_ty = LLVMFunctionType(void_ty, thunk_param_types, 2, false);

	// Pre-declare every Odin/foreign procedure referenced as a symbol operand in lb_mod.values.
	for (isize oi = 0; oi < order.count; oi++) {
		cbAsmThunkRequest const &req = gen->asm_thunks[order[oi]];
		for (Entity *pe : req.proc_refs) {
			if (pe == nullptr) continue;
			Entity *se = strip_entity_wrapping(pe);
			if (se == nullptr || se->kind != Entity_Procedure) continue;
			if (map_get(&lb_mod.values, se) != nullptr) continue;
			String sym = cb_entity_name(gen, se);
			char *sym_c = alloc_cstring(temporary_allocator(), sym);
			LLVMValueRef ext_fn = LLVMGetNamedFunction(lb_mod.mod, sym_c);
			if (ext_fn == nullptr) {
				ext_fn = LLVMAddFunction(lb_mod.mod, sym_c, dummy_ext_fn_ty);
				LLVMSetLinkage(ext_fn, LLVMExternalLinkage);
			}
			map_set(&lb_mod.values, se, lbValue{ext_fn, se->type});
		}
	}

	// Emit each deduplicated thunk function.
	for (isize oi = 0; oi < order.count; oi++) {
		cbAsmThunkRequest const &req = gen->asm_thunks[order[oi]];
		char *thunk_name_c = alloc_cstring(temporary_allocator(), req.thunk_name);

		LLVMValueRef fn = LLVMAddFunction(lb_mod.mod, thunk_name_c, thunk_fn_ty);
		LLVMSetLinkage(fn, LLVMLinkOnceODRLinkage);
		LLVMSetVisibility(fn, LLVMHiddenVisibility);
		if (build_context.metrics.os == TargetOs_windows) {
			LLVMComdatRef comdat = LLVMGetOrInsertComdat(lb_mod.mod, thunk_name_c);
			LLVMSetComdatSelectionKind(comdat, LLVMAnyComdatSelectionKind);
			LLVMSetComdat(fn, comdat);
		}
		if (lb_gen.target_cpu.len != 0) {
			lb_add_attribute_to_proc_with_string(&lb_mod, fn, str_lit("target-cpu"), lb_gen.target_cpu);
		}
		if (req.target_features.len != 0) {
			lb_add_target_features_to_proc(&lb_mod, fn, req.target_features);
		} else if (lb_gen.target_features.len != 0) {
			lb_add_attribute_to_proc_with_string(&lb_mod, fn, str_lit("target-features"), lb_gen.target_features);
		}

		LLVMBasicBlockRef entry = LLVMAppendBasicBlockInContext(ctx, fn, "entry");
		LLVMBuilderRef builder = LLVMCreateBuilderInContext(ctx);
		defer (LLVMDisposeBuilder(builder));
		LLVMPositionBuilderAtEnd(builder, entry);

		lbProcedure lb_p = {};
		lb_p.module = &lb_mod;
		lb_p.builder = builder;
		lb_p.value = fn;
		lb_p.type = req.tmpl->type;

		LLVMValueRef args_buf = LLVMGetParam(fn, 0);
		LLVMValueRef rets_buf = LLVMGetParam(fn, 1);

		Type *bt = base_type(req.tmpl->type);
		TypeProc *pt = &bt->Proc;
		TypeTuple *param_tup = (pt->params != nullptr) ? &pt->params->Tuple : nullptr;
		isize param_count = (param_tup != nullptr) ? param_tup->variables.count : 0;

		Array<lbValue> lb_args = {};
		array_init(&lb_args, temporary_allocator(), param_count);
		for (isize i = 0; i < param_count; i++) {
			Entity *pe = param_tup->variables[i];
			cbAsmThunkParam const &tp = req.params[i];
			switch (tp.kind) {
			case cbAsmParam_TypeName:
			case cbAsmParam_ZeroSized:
				lb_args[i] = lb_const_nil(&lb_mod, pe->type);
				break;
			case cbAsmParam_Immediate:
				lb_args[i] = lb_const_value(&lb_mod, pe->type, tp.imm_value);
				break;
			case cbAsmParam_Runtime: {
				LLVMValueRef slot_ptr = args_buf;
				if (tp.buf_offset != 0) {
					LLVMValueRef off_v = LLVMConstInt(i64_ty, cast(u64)tp.buf_offset, false);
					slot_ptr = LLVMBuildGEP2(builder, i8_ty, args_buf, &off_v, 1, "");
				}
				LLVMTypeRef llvm_ty = lb_type(&lb_mod, pe->type);
				unsigned align = cast(unsigned)gb_max(1, type_align_of(pe->type));
				LLVMValueRef loaded = nullptr;
				if (LLVMGetTypeKind(llvm_ty) == LLVMIntegerTypeKind && LLVMGetIntTypeWidth(llvm_ty) == 1) {
					LLVMValueRef b8 = LLVMBuildLoad2(builder, i8_ty, slot_ptr, "");
					LLVMSetAlignment(b8, 1);
					loaded = LLVMBuildICmp(builder, LLVMIntNE, b8, LLVMConstInt(i8_ty, 0, false), "");
				} else {
					loaded = LLVMBuildLoad2(builder, llvm_ty, slot_ptr, "");
					LLVMSetAlignment(loaded, align);
				}
				lb_args[i] = lbValue{loaded, pe->type};
				break;
			}
			}
		}

		lbValue res = lb_emit_asm_template_call(&lb_p, req.tmpl, lb_args);

		// lb_emit_asm_template_call already emits `unreachable` for diverging templates.
		if (!pt->diverging) {
			TypeTuple *res_tup = (pt->results != nullptr) ? &pt->results->Tuple : nullptr;
			isize res_count = (res_tup != nullptr) ? res_tup->variables.count : 0;
			i64 off = 0;
			for (isize i = 0; i < res_count; i++) {
				Type *rt = res_tup->variables[i]->type;
				i64 rsz = type_size_of(rt);
				i64 ral = gb_max(1, type_align_of(rt));
				off = align_formula_isize(off, ral);
				if (rsz > 0) {
					LLVMValueRef rv = (res_count == 1) ? res.value : LLVMBuildExtractValue(builder, res.value, cast(unsigned)i, "");
					LLVMTypeRef rv_ty = LLVMTypeOf(rv);
					if (LLVMGetTypeKind(rv_ty) == LLVMIntegerTypeKind && LLVMGetIntTypeWidth(rv_ty) == 1) {
						rv = LLVMBuildZExt(builder, rv, i8_ty, "");
					}
					LLVMValueRef dst_ptr = rets_buf;
					if (off != 0) {
						LLVMValueRef off_v = LLVMConstInt(i64_ty, cast(u64)off, false);
						dst_ptr = LLVMBuildGEP2(builder, i8_ty, rets_buf, &off_v, 1, "");
					}
					LLVMValueRef st = LLVMBuildStore(builder, rv, dst_ptr);
					LLVMSetAlignment(st, cast(unsigned)ral);
				}
				off += rsz;
			}
			LLVMBuildRetVoid(builder);
		}
	}

	lb_mod.target_machine = LLVMCreateTargetMachine(
		lb_gen.target,
		lb_gen.target_triple,
		lb_gen.target_cpu_cstr,
		lb_gen.target_features_cstr,
		lb_gen.code_gen_level,
		lb_gen.reloc_mode,
		lb_gen.code_mode);
	if (lb_mod.target_machine == nullptr) {
		cb_errorf(gen, "cranelift: LLVMCreateTargetMachine failed for inline-asm module '%.*s'", LIT(mod_stem));
		return false;
	}

	// Lightweight IR cleanup + verification (preserves all inline-asm side effects and clobbers).
	{
		LLVMPassBuilderOptionsRef pb_opts = LLVMCreatePassBuilderOptions();
		defer (LLVMDisposePassBuilderOptions(pb_opts));
		LLVMErrorRef pass_err = LLVMRunPasses(lb_mod.mod, "function(instcombine,simplifycfg),verify", lb_mod.target_machine, pb_opts);
		if (pass_err != nullptr) {
			char *msg = LLVMGetErrorMessage(pass_err);
			cb_errorf(gen, "cranelift: LLVM inline-asm pass error in '%.*s': %s", LIT(mod_stem), msg ? msg : "(unknown)");
			if (msg != nullptr) LLVMDisposeErrorMessage(msg);
			return false;
		}
	}

	LLVMMemoryBufferRef mem_buf = nullptr;
	char *emit_err = nullptr;
	if (LLVMTargetMachineEmitToMemoryBuffer(lb_mod.target_machine, lb_mod.mod, LLVMObjectFile, &emit_err, &mem_buf)) {
		cb_errorf(gen, "cranelift: LLVM inline-asm emit failed for '%.*s': %s", LIT(mod_stem), emit_err ? emit_err : "(unknown)");
		if (emit_err != nullptr) LLVMDisposeMessage(emit_err);
		return false;
	}
	defer (LLVMDisposeMemoryBuffer(mem_buf));

	char const *buf_start = LLVMGetBufferStart(mem_buf);
	size_t buf_len = LLVMGetBufferSize(mem_buf);
	u64 obj_hash = cb_asm_hash_obj_bytes(buf_start, cast(isize)buf_len);

	String obj_path = {};
	if (write_to_cache && cache_dir.len > 0) {
		String fname = cb_cached_asm_obj_filename(temporary_allocator(), mod_stem, obj_hash);
		obj_path = concatenate3_strings(permanent_allocator(), cache_dir, str_lit("/"), fname);
		String part = make_string(cast(u8 *)buf_start, cast(isize)buf_len);
		if (!file_write_atomic(obj_path, &part, 1)) {
			cb_errorf(gen, "cranelift: failed to write cached inline-asm object '%.*s'", LIT(obj_path));
			return false;
		}
	} else {
		char const *ext = (build_context.metrics.os == TargetOs_windows) ? "obj" : "o";
		gbString tname = gb_string_make(temporary_allocator(), "");
		tname = gb_string_append_fmt(tname, "cranelift_%.*s_asm.%s", LIT(mod_stem), ext);
		obj_path = build_temp_file(make_string(cast(u8 *)tname, gb_string_length(tname)));
		String part = make_string(cast(u8 *)buf_start, cast(isize)buf_len);
		if (!file_write_atomic(obj_path, &part, 1)) {
			cb_errorf(gen, "cranelift: failed to write temp inline-asm object '%.*s'", LIT(obj_path));
			return false;
		}
	}

	if (out_path != nullptr) *out_path = obj_path;
	if (out_hash != nullptr) *out_hash = obj_hash;
	return true;
}
