gb_internal void cb_init_proc(cbProcedure *p, cbGenerator *gen, Entity *e, Type *type, String name, cbProcSig *sig, ClFuncId fid) {
	gb_zero_item(p);
	p->gen = gen;
	p->entity = e;
	p->type = type;
	p->name = name;
	p->sig = *sig;
	p->func_id = fid;
	p->func = cl_func_new(sig->cl_sig);
	p->b = cl_builder_new(gen->mod, p->func);

	ptr_set_init(&p->addr_taken, 64);
	map_init(&p->locals);
	array_init(&p->named_results, heap_allocator());
	array_init(&p->defers, heap_allocator());
	array_init(&p->loops, heap_allocator());
	array_init(&p->inline_frames, heap_allocator());
	array_init(&p->inline_stack, heap_allocator());
	map_init(&p->func_refs);
	map_init(&p->data_refs);
	map_init(&p->sig_refs);
	map_init(&p->selector_val_cache);
	map_init(&p->selector_addr_cache);

	p->entry_block = cl_block_new(p->b);
	cl_append_block_params_for_function_params(p->b, p->entry_block);
	cb_start_block(p, p->entry_block);
	cl_seal_block(p->b, p->entry_block);
	bool is_rt_pkg = (e != nullptr && e->pkg != nullptr && e->pkg->kind == Package_Runtime);
	p->downcast_assert = !is_rt_pkg && build_context.emit_downcast_assert;
	if (e != nullptr && gen->emit_debug_lines) {
		cb_set_srcloc(p, e->token.pos);
	}
}

gb_internal bool cb_finish_proc(cbProcedure *p) {
	cl_seal_all_blocks(p->b);
	cl_builder_finalize(p->b);

	char *err = nullptr;
	bool ok = cl_define_func(p->gen->mod, p->func_id, p->func, &err);
	if (!ok) {
		gb_printf_err("Error (cranelift): define_func('%.*s') failed: %s\n", LIT(p->name), err ? err : "(unknown)");
		if (err) cl_free_string(err);
		p->gen->had_error = true;
	}

	ptr_set_destroy(&p->addr_taken);
	map_destroy(&p->locals);
	array_free(&p->named_results);
	array_free(&p->defers);
	array_free(&p->loops);
	array_free(&p->inline_frames);
	array_free(&p->inline_stack);
	map_destroy(&p->func_refs);
	map_destroy(&p->data_refs);
	map_destroy(&p->sig_refs);
	map_destroy(&p->selector_val_cache);
	map_destroy(&p->selector_addr_cache);
	return ok;
}

gb_internal bool cb_emit_proc_body_node(cbGenerator *gen, Entity *e, Type *type, String name, cbProcSig *sig, ClFuncId fid, Ast *proc_lit) {
	if (type != nullptr && base_type(type)->kind == Type_Proc && base_type(type)->Proc.calling_convention == ProcCC_InlineAsm) {
		cb_errorf(gen, "cranelift: inline assembly is not supported in %.*s", LIT(name));
		return false;
	}
	if (proc_lit == nullptr || proc_lit->ProcLit.body == nullptr) {
		return true;
	}
	if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) {
		gb_printf_err("[cb] emit proc: %.*s\n", LIT(name));
	}

	cbProcedure p = {};
	cb_init_proc(&p, gen, e, type, name, sig, fid);
	if (proc_lit->ProcLit.tags & ProcTag_no_downcast_assert) {
		p.downcast_assert = false;
	} else if (proc_lit->ProcLit.tags & ProcTag_downcast_assert) {
		p.downcast_assert = true;
	} else if (proc_lit->file() != nullptr && proc_lit->file()->pkg != nullptr && proc_lit->file()->pkg->kind == Package_Runtime) {
		p.downcast_assert = false;
	}

	// SROA pre-pass
	cb_collect_addr_taken(&p, proc_lit->ProcLit.body);
	if (p.has_dyn_alloca) {
		p.alloca_head_slot = cl_create_stack_slot(p.b, 8, 3);
		ClValue head_ptr = cl_stack_addr(p.b, CL_I64, p.alloca_head_slot, 0);
		cl_store(p.b, cl_iconst(p.b, CL_I64, 0), head_ptr, 0, CL_MEM_NORMAL);
	}

	// Bind incoming ABI parameters
	isize param_idx = 0;
	if (sig->has_sret && !sig->sret_after_first_arg) {
		p.has_sret = true;
		p.sret_ptr = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
	}

	Type *bt = base_type(type);
	TypeTuple *param_tup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;
	if (param_tup != nullptr) {
		for (isize i = 0; i < sig->params.count; i++) {
			Entity *pe = param_tup->variables[i];
			cbAbiArg const &arg = sig->params[i];
			ClValue raw_vals[CB_MAX_ODIN_DIRECT_LEAVES] = {};
			isize rcount = 0;
			ClValue indirect_ptr = 0;
			if (arg.kind == cbAbi_Indirect) {
				indirect_ptr = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
				// Odin parameters are immutable; reference the caller-provided pointer directly
				// instead of copying large structs onto the callee's stack frame.
				cbLocal *loc = permanent_alloc_item<cbLocal>();
				loc->kind = cbLocal_Ref;
				loc->type = pe->type;
				loc->vars[0] = cl_declare_var(p.b, CL_I64);
				cl_def_var(p.b, loc->vars[0], indirect_ptr);
				map_set(&p.locals, pe, loc);
				if (i == 0 && sig->has_sret && sig->sret_after_first_arg) {
					p.has_sret = true;
					p.sret_ptr = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
				}
				continue;
			} else if (arg.kind != cbAbi_Ignore) {
				for (isize j = 0; j < arg.cl_count; j++) {
					raw_vals[rcount++] = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
				}
			}
			cbLocal *loc = cb_create_local(&p, pe, pe->type);
			cbValue pv = cb_unpack_value_from_abi(&p, arg, raw_vals, rcount, indirect_ptr);
			cb_store_addr(&p, cb_local_to_addr(&p, loc), pv);
			if (i == 0 && sig->has_sret && sig->sret_after_first_arg) {
				p.has_sret = true;
				p.sret_ptr = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
			}
		}
	}

	if (sig->is_closure) {
		p.closure_env_ptr = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
	}

	if (sig->has_context) {
		p.has_context = true;
		p.context_ptr = cl_block_param(p.b, p.entry_block, cast(size_t)(param_idx++));
		p.context_is_param = true;
		p.context_copy_defer_count = 0;
	}

	// Bind named return locals
	if (bt->Proc.results != nullptr) {
		TypeTuple *rtup = &bt->Proc.results->Tuple;
		bool can_nrvo_single = rtup->variables.count == 1 && p.has_sret && (e == nullptr || !e->Procedure.is_export) &&
		                       bt->Proc.calling_convention == ProcCC_Odin &&
		                       rtup->variables[0]->type != nullptr &&
		                       !cb_is_zero_sized(rtup->variables[0]->type) &&
		                       type_size_of(rtup->variables[0]->type) > 64 &&
		                       type_align_of(rtup->variables[0]->type) <= 16 &&
		                       (rtup->variables[0]->token.string.len == 0 || !cb_ast_has_defer(proc_lit->ProcLit.body));
		for (isize i = 0; i < rtup->variables.count; i++) {
			Entity *re = rtup->variables[i];
			cbLocal *rl = nullptr;
			if (can_nrvo_single) {
				i64 rsz = type_size_of(re->type);
				i64 ral = gb_max(1, type_align_of(re->type));
				cb_emit_memset_zero(&p, p.sret_ptr, rsz, ral);
				rl = permanent_alloc_item<cbLocal>();
				rl->kind = cbLocal_Ref;
				rl->type = re->type;
				rl->vars[0] = cl_declare_var(p.b, CL_I64);
				cl_def_var(p.b, rl->vars[0], p.sret_ptr);
				if (re->token.string.len != 0) {
					map_set(&p.locals, re, rl);
				}
			} else {
				rl = cb_create_local(&p, re->token.string.len != 0 ? re : nullptr, re->type);
			}
			ParameterValue pv = entity_variable_param_value(re);
			if (pv.kind != ParameterValue_Invalid) {
				cbValue init = cb_emit_param_value(&p, re->type, &pv, nullptr);
				cb_store_addr(&p, cb_local_to_addr(&p, rl), init);
			}
			array_add(&p.named_results, rl);
		}
	}

	cb_emit_stmt(&p, proc_lit->ProcLit.body);

	if (!cb_curr_block_terminated(&p)) {
		cb_emit_defers(&p, 0);
		if (p.named_results.count > 0 && sig->ret.kind != cbAbi_Ignore) {
			cbValue rv = cb_pack_named_results(&p, bt->Proc.results, &p.named_results);
			cb_emit_return_values(&p, rv);
		} else {
			cb_emit_return_values(&p, cb_empty_value(bt->Proc.results));
		}
	}

	return cb_finish_proc(&p);
}

gb_internal bool cb_emit_proc_body(cbGenerator *gen, Entity *e) {
	if (e->Procedure.is_foreign) return true;
	if ((e->flags & EntityFlag_Disabled) != 0) {
		// Disabled procedures skip body checking; emit a no-op stub when their value is taken.
		ClFuncId fid = cb_declare_proc(gen, e);
		cbProcSig *sig = *map_get(&gen->proc_sigs, e);
		String name = cb_entity_name(gen, e);
		cbProcedure p = {};
		cb_init_proc(&p, gen, e, e->type, name, sig, fid);
		cb_emit_return_values(&p, cb_empty_value(nullptr));
		return cb_finish_proc(&p);
	}
	DeclInfo *decl = decl_info_of_entity(e);
	if (decl == nullptr || decl->proc_lit == nullptr || decl->proc_lit->ProcLit.body == nullptr) {
		return true;
	}

	ClFuncId fid = cb_declare_proc(gen, e);
	cbProcSig *sig = *map_get(&gen->proc_sigs, e);
	String name = cb_entity_name(gen, e);
	return cb_emit_proc_body_node(gen, e, e->type, name, sig, fid, decl->proc_lit);
}

gb_internal bool cb_emit_anon_proc_body(cbGenerator *gen, cbAnonProc const &ap) {
	return cb_emit_proc_body_node(gen, nullptr, ap.type, ap.name, ap.sig, ap.func_id, ap.proc_lit);
}
