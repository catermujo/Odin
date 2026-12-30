gb_internal bool cb_curr_block_terminated(cbProcedure *p) {
	return p->block_terminated;
}

gb_internal void cb_start_block(cbProcedure *p, ClBlock blk) {
	cl_switch_to_block(p->b, blk);
	p->current_block = blk;
	p->block_terminated = false;
}

gb_internal void cb_emit_jump(cbProcedure *p, ClBlock target) {
	if (p->block_terminated) return;
	cl_jump(p->b, target, nullptr, 0);
	p->block_terminated = true;
}

gb_internal void cb_emit_brif(cbProcedure *p, ClValue cond, ClBlock then_blk, ClBlock else_blk) {
	if (p->block_terminated) return;
	cl_brif(p->b, cond, then_blk, nullptr, 0, else_blk, nullptr, 0);
	p->block_terminated = true;
}

gb_internal void cb_ensure_writable_context(cbProcedure *p) {
	if (!p->has_context || p->context_is_param || p->context_copy_defer_count < p->defers.count) {
		i64 ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
		ClStackSlot ctx_slot = cl_create_stack_slot(p->b, cast(u32)ctx_sz, 3);
		ClValue local_ctx = cl_stack_addr(p->b, CL_I64, ctx_slot, 0);
		if (p->has_context) cb_emit_memcpy(p, local_ctx, p->context_ptr, ctx_sz, 8, 8);
		else cb_emit_memset_zero(p, local_ctx, ctx_sz, 8);
		p->has_context = true;
		p->context_ptr = local_ctx;
		p->context_is_param = false;
		p->context_copy_defer_count = p->defers.count;
	}
}

struct cbContextScopeGuard {
	cbProcedure *p;
	bool has_prev_ctx;
	ClValue prev_ctx;
	bool prev_ctx_is_param;
	isize prev_ctx_defer_count;
	cbContextScopeGuard(cbProcedure *proc)
		: p(proc)
		, has_prev_ctx(proc->has_context)
		, prev_ctx(proc->context_ptr)
		, prev_ctx_is_param(proc->context_is_param)
		, prev_ctx_defer_count(proc->context_copy_defer_count) {
		proc->context_is_param = true;
	}
	~cbContextScopeGuard() {
		p->has_context = has_prev_ctx;
		p->context_ptr = prev_ctx;
		p->context_is_param = prev_ctx_is_param;
		p->context_copy_defer_count = prev_ctx_defer_count;
	}
};

gb_internal void cb_emit_defer_item(cbProcedure *p, cbDefer const &d) {
	bool prev_has_ctx = p->has_context;
	ClValue prev_ctx = p->context_ptr;
	bool prev_is_param = p->context_is_param;
	isize prev_defer_cnt = p->context_copy_defer_count;
	p->has_context = d.saved_has_context;
	p->context_ptr = d.saved_context_ptr;
	p->context_is_param = true;

	if (d.deferred_proc != nullptr) {
		ClFuncRef dref = cb_import_proc(p, d.deferred_proc);
		cbProcSig *dsig = *map_get(&p->gen->proc_sigs, d.deferred_proc);
		Array<ClValue> args = {};
		array_init(&args, temporary_allocator());
		for (isize k = 0; k < d.deferred_arg_count; k++) {
			array_add(&args, cl_use_var(p->b, d.deferred_arg_vars[k]));
		}
		if (dsig->has_context) {
			array_add(&args, p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0));
		}
		ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
		cl_call(p->b, dref, args.data, cast(size_t)args.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
	} else if (d.stmt != nullptr) {
		cb_emit_stmt(p, d.stmt);
	}

	p->has_context = prev_has_ctx;
	p->context_ptr = prev_ctx;
	p->context_is_param = prev_is_param;
	p->context_copy_defer_count = prev_defer_cnt;
}

gb_internal void cb_emit_defers(cbProcedure *p, isize to_defer_depth, TokenPos branch_pos) {
	TokenPos prev_branch_pos = p->branch_location_pos;
	if (branch_pos.line > 0) {
		p->branch_location_pos = branch_pos;
	}
	isize saved_count = p->defers.count;
	for (isize i = saved_count - 1; i >= to_defer_depth; i--) {
		cbDefer d = p->defers[i];
		cb_emit_defer_item(p, d);
	}
	p->branch_location_pos = prev_branch_pos;
}

gb_internal void cb_pop_defers_to_scope(cbProcedure *p, isize scope_depth) {
	while (p->defers.count > 0 && p->defers[p->defers.count - 1].scope_depth >= scope_depth) {
		cbDefer d = array_pop(&p->defers);
		if (!p->block_terminated) {
			cb_emit_defer_item(p, d);
		}
	}
}

gb_internal cbValue cb_pack_named_results(cbProcedure *p, Type *ret_type, Array<cbLocal *> const *nres, ClValue *direct_dst) {
	if (nres->count == 0 || ret_type == nullptr || cb_is_zero_sized(ret_type)) {
		return cb_empty_value(ret_type);
	}
	if (nres->count == 1) {
		return cb_load_addr(p, cb_local_to_addr(p, (*nres)[0]));
	}
	cbFlatType ft = cb_flatten_type(ret_type);
	if (ft.ok) {
		cbValue rv = {};
		rv.kind = cbVal_Scalars;
		rv.type = ret_type;
		rv.scalars.count = ft.count;
		isize li = 0;
		for (cbLocal *nl : *nres) {
			cbValue lv = cb_load_addr(p, cb_local_to_addr(p, nl));
			if (lv.kind == cbVal_Scalar) {
				rv.scalars.vals[li++] = lv.scalar;
			} else if (lv.kind == cbVal_Scalars) {
				for (isize j = 0; j < lv.scalars.count; j++) rv.scalars.vals[li++] = lv.scalars.vals[j];
			} else if (lv.kind == cbVal_Addr) {
				cbFlatType nft = cb_flatten_type(nl->type);
				for (isize j = 0; j < nft.count; j++) {
					rv.scalars.vals[li++] = cl_load(p->b, nft.leaves[j].cl_type, lv.addr, cast(i32)nft.leaves[j].byte_offset, CL_MEM_NORMAL);
				}
			}
		}
		return rv;
	}
	// Stack-backed (non-flattened) tuple return, e.g. `(n: i64, err: os.Error)`
	Type *bt = base_type(ret_type);
	i64 sz = gb_max(1, type_size_of(ret_type));
	i64 al = gb_max(1, type_align_of(ret_type));
	ClValue ptr = 0;
	if (direct_dst != nullptr) {
		ptr = *direct_dst;
	} else {
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
	}
	cb_emit_memset_zero(p, ptr, sz, al);
	if (bt != nullptr && bt->kind == Type_Tuple) {
		i64 off = 0;
		for (isize i = 0; i < nres->count && i < bt->Tuple.variables.count; i++) {
			Type *vt = bt->Tuple.variables[i]->type;
			i64 va = gb_max(1, type_align_of(vt));
			off = align_formula_isize(off, va);
			cbValue lv = cb_load_addr(p, cb_local_to_addr(p, (*nres)[i]));
			cb_store_to_ptr(p, off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off)), lv, vt);
			off += type_size_of(vt);
		}
	}
	cbValue out = {};
	out.kind = cbVal_Addr;
	out.type = ret_type;
	out.addr = ptr;
	return out;
}

gb_internal void cb_emit_alloca_cleanup(cbProcedure *p) {
	if (!p->has_dyn_alloca || p->block_terminated) return;
	ClValue zero64 = cl_iconst(p->b, CL_I64, 0);
	ClValue head_ptr = cl_stack_addr(p->b, CL_I64, p->alloca_head_slot, 0);
	ClValue cur_init = cl_load(p->b, CL_I64, head_ptr, 0, CL_MEM_NORMAL);
	cl_store(p->b, zero64, head_ptr, 0, CL_MEM_NORMAL);

	ClVar cur_var = cl_declare_var(p->b, CL_I64);
	cl_def_var(p->b, cur_var, cur_init);

	ClBlock hdr = cl_block_new(p->b);
	ClBlock body = cl_block_new(p->b);
	ClBlock done = cl_block_new(p->b);
	cb_emit_jump(p, hdr);

	cb_start_block(p, hdr);
	ClValue cur = cl_use_var(p->b, cur_var);
	cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, cur, zero64), body, done);

	cb_start_block(p, body);
	ClValue next = cl_load(p->b, CL_I64, cur, 0, CL_MEM_NORMAL);
	u32 free_params[1] = {CL_I64};
	cb_objc_call_runtime(p, "free", free_params, &cur, 1, CL_VOID);
	cl_def_var(p->b, cur_var, next);
	cb_emit_jump(p, hdr);

	cb_start_block(p, done);
}

gb_internal void cb_emit_return_values(cbProcedure *p, cbValue val) {
	if (p->block_terminated) return;
	if (p->sig.ret.kind == cbAbi_Ignore) {
		cb_emit_alloca_cleanup(p);
		cl_return(p->b, nullptr, 0);
		p->block_terminated = true;
		return;
	}
	if (p->sig.has_sret) {
		cb_store_to_ptr(p, p->sret_ptr, val, p->sig.ret.type);
		cb_emit_alloca_cleanup(p);
		cl_return(p->b, nullptr, 0);
		p->block_terminated = true;
		return;
	}
	Array<ClValue> rvals = {};
	array_init(&rvals, temporary_allocator());
	cb_pack_value_for_abi(p, val, p->sig.ret, &rvals);
	cb_emit_alloca_cleanup(p);
	cl_return(p->b, rvals.data, cast(size_t)rvals.count);
	p->block_terminated = true;
}

gb_internal bool cb_is_empty_comp_lit_for_type(Ast *e, Type *dst_type) {
	while (e != nullptr && e->kind == Ast_ParenExpr) e = e->ParenExpr.expr;
	if (e == nullptr || e->kind != Ast_CompoundLit || e->CompoundLit.elems.count != 0) return false;
	if (dst_type == nullptr) return false;
	Type *rt = e->tav.type;
	if (rt == nullptr) return true;
	return are_types_identical(base_type(dst_type), base_type(rt));
}

gb_internal bool cb_is_map_index_lhs(Ast *l) {
	if (l == nullptr || l->kind != Ast_IndexExpr) return false;
	Ast *base_expr = l->IndexExpr.expr;
	Type *bt = (base_expr != nullptr && base_expr->tav.type != nullptr) ? base_type(base_expr->tav.type) : nullptr;
	if (bt != nullptr && bt->kind == Type_Pointer) {
		bt = base_type(bt->Pointer.elem);
	}
	return bt != nullptr && bt->kind == Type_Map;
}

gb_internal Entity *cb_root_ident_entity(Ast *e) {
	while (e != nullptr) {
		if (e->kind == Ast_ParenExpr) {
			e = e->ParenExpr.expr;
		} else if (e->kind == Ast_SelectorExpr) {
			e = e->SelectorExpr.expr;
		} else if (e->kind == Ast_IndexExpr) {
			e = e->IndexExpr.expr;
		} else if (e->kind == Ast_SliceExpr) {
			e = e->SliceExpr.expr;
		} else {
			break;
		}
	}
	if (e != nullptr && e->kind == Ast_Ident) return entity_of_node(e);
	return nullptr;
}

gb_internal bool cb_expr_is_disjoint_local_from_lhs(cbProcedure *p, Ast *vexpr, Ast *lhs) {
	Ast *e = vexpr;
	while (e != nullptr && e->kind == Ast_ParenExpr) e = e->ParenExpr.expr;
	if (e == nullptr || e->kind != Ast_Ident) return false;
	Entity *ve = entity_of_node(e);
	if (ve == nullptr || ve->kind != Entity_Variable) return false;
	if (ptr_set_exists(&p->addr_taken, ve)) return false;
	cbLocal **lp = map_get(&p->locals, ve);
	if (lp == nullptr || *lp == nullptr || (*lp)->kind != cbLocal_Slot) return false;
	Entity *le = cb_root_ident_entity(lhs);
	return le != ve;
}

gb_internal cbValue cb_build_tuple_value(cbProcedure *p, Slice<Ast *> exprs, Type *ret_type, ClValue *dst_ptr = nullptr) {
	Type *bt = ret_type != nullptr ? base_type(ret_type) : nullptr;
	if (exprs.count == 1) {
		if (dst_ptr != nullptr && ret_type != nullptr && !cb_is_zero_sized(ret_type) && cb_is_empty_comp_lit_for_type(exprs[0], ret_type)) {
			cb_emit_memset_zero(p, *dst_ptr, type_size_of(ret_type), gb_max(1, type_align_of(ret_type)));
			cbValue out = {};
			out.kind = cbVal_Addr;
			out.type = ret_type;
			out.addr = *dst_ptr;
			return out;
		}
		return cb_emit_convert(p, cb_emit_expr(p, exprs[0], ret_type), ret_type);
	}
	cbFlatType ft = cb_flatten_type(ret_type);
	if (ft.ok && bt != nullptr && bt->kind == Type_Tuple) {
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = ret_type;
		out.scalars.count = ft.count;
		isize li = 0;
		for (isize i = 0; i < exprs.count && i < bt->Tuple.variables.count; i++) {
			Type *vt = bt->Tuple.variables[i]->type;
			cbValue v = cb_emit_convert(p, cb_emit_expr(p, exprs[i], vt), vt);
			cbFlatType vft = cb_flatten_type(vt);
			if (vft.count == 0) {
				continue;
			}
			if (vft.count == 1) {
				out.scalars.vals[li++] = cb_as_scalar(p, v);
			} else if (v.kind == cbVal_Scalars) {
				for (isize j = 0; j < vft.count; j++) out.scalars.vals[li++] = v.scalars.vals[j];
			} else if (v.kind == cbVal_Addr) {
				for (isize j = 0; j < vft.count; j++) {
					out.scalars.vals[li++] = cl_load(p->b, vft.leaves[j].cl_type, v.addr, cast(i32)vft.leaves[j].byte_offset, CL_MEM_NORMAL);
				}
			}
		}
		if (ft.count == 1 && li == 1) {
			return cb_scalar_value(out.scalars.vals[0], ret_type);
		}
		return out;
	}
	// Stack-backed tuple return: write directly into caller's sret buffer when provided.
	i64 sz = gb_max(1, type_size_of(ret_type));
	i64 al = gb_max(1, type_align_of(ret_type));
	ClValue ptr = 0;
	if (dst_ptr != nullptr) {
		ptr = *dst_ptr;
	} else {
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
	}
	cb_emit_memset_zero(p, ptr, sz, al);
	i64 off = 0;
	for (isize i = 0; i < exprs.count && i < bt->Tuple.variables.count; i++) {
		Type *vt = bt->Tuple.variables[i]->type;
		i64 va = gb_max(1, type_align_of(vt));
		off = align_formula_isize(off, va);
		if (cb_is_empty_comp_lit_for_type(exprs[i], vt)) {
			off += type_size_of(vt);
			continue;
		}
		cbValue v = cb_emit_convert(p, cb_emit_expr(p, exprs[i], vt), vt);
		cb_store_to_ptr(p, off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off)), v, vt);
		off += type_size_of(vt);
	}
	cbValue out = {};
	out.kind = cbVal_Addr;
	out.type = ret_type;
	out.addr = ptr;
	return out;
}

gb_internal void cb_unpack_multi_assign_rhs(cbProcedure *p, Slice<Ast *> rhs, Array<cbValue> *out, isize lhs_count, Type **lhs_types) {
	if (rhs.count == 1 && lhs_count > 1) {
		cbValue mv = cb_emit_expr(p, rhs[0]);
		Type *rt = mv.type != nullptr ? base_type(mv.type) : nullptr;
		if (rt != nullptr && rt->kind == Type_Tuple) {
			if (mv.kind == cbVal_Scalar) {
				bool used = false;
				for (isize i = 0; i < rt->Tuple.variables.count; i++) {
					Type *et = rt->Tuple.variables[i]->type;
					cbFlatType eft = cb_flatten_type(et);
					if (eft.count == 0) {
						array_add(out, cb_empty_value(et));
					} else if (!used) {
						array_add(out, cb_scalar_value(mv.scalar, et));
						used = true;
					} else {
						array_add(out, cb_zero_value(p, et));
					}
				}
				return;
			}
			if (mv.kind == cbVal_Scalars) {
				isize li = 0;
				for (isize i = 0; i < rt->Tuple.variables.count; i++) {
					Type *et = rt->Tuple.variables[i]->type;
					cbFlatType eft = cb_flatten_type(et);
					if (eft.count == 0) {
						array_add(out, cb_empty_value(et));
					} else if (eft.count == 1) {
						array_add(out, cb_scalar_value(mv.scalars.vals[li++], et));
					} else {
						cbValue sv = {};
						sv.kind = cbVal_Scalars;
						sv.type = et;
						sv.scalars.count = eft.count;
						for (isize j = 0; j < eft.count; j++) sv.scalars.vals[j] = mv.scalars.vals[li++];
						array_add(out, sv);
					}
				}
				return;
			}
			if (mv.kind == cbVal_Addr) {
				i64 off = 0;
				for (isize i = 0; i < rt->Tuple.variables.count; i++) {
					Type *et = rt->Tuple.variables[i]->type;
					i64 ea = gb_max(1, type_align_of(et));
					off = align_formula_isize(off, ea);
					array_add(out, cb_load_from_ptr(p, off == 0 ? mv.addr : cl_iadd(p->b, mv.addr, cl_iconst(p->b, CL_I64, off)), et));
					off += type_size_of(et);
				}
				return;
			}
		}
	}
	for (isize i = 0; i < rhs.count; i++) {
		Type *hint = (lhs_types != nullptr && i < lhs_count) ? lhs_types[i] : nullptr;
		cbValue rv = cb_emit_expr(p, rhs[i], hint);
		// Eagerly snapshot address-backed RHS values only when a later RHS expression can mutate them.
		bool later_may_mutate = false;
		for (isize k = i + 1; k < rhs.count; k++) {
			if (cb_expr_may_have_side_effects(rhs[k])) {
				later_may_mutate = true;
				break;
			}
		}
		if (later_may_mutate && rv.kind == cbVal_Addr && rv.type != nullptr) {
			i64 sz = type_size_of(rv.type);
			i64 al = gb_max(1, type_align_of(rv.type));
			if (sz > 0) {
				ClStackSlot tmp = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
				ClValue tmp_ptr = cl_stack_addr(p->b, CL_I64, tmp, 0);
				cb_emit_memcpy(p, tmp_ptr, rv.addr, sz, al, al);
				rv.addr = tmp_ptr;
			}
		}
		array_add(out, rv);
	}
}

gb_internal Ast *cb_strip_simple_lhs_expr(Ast *expr) {
	while (expr != nullptr && expr->kind == Ast_ParenExpr) {
		expr = expr->ParenExpr.expr;
	}
	return expr;
}

gb_internal bool cb_is_same_simple_lhs_expr(Ast *lhs, Ast *rhs) {
	lhs = cb_strip_simple_lhs_expr(lhs);
	rhs = cb_strip_simple_lhs_expr(rhs);
	if (lhs == rhs) return lhs != nullptr;
	if (lhs == nullptr || rhs == nullptr || lhs->kind != rhs->kind) return false;
	switch (lhs->kind) {
	case Ast_Ident: {
		if (is_blank_ident(lhs) || is_blank_ident(rhs)) return false;
		Entity *le = lhs->Ident.entity.load();
		Entity *re = rhs->Ident.entity.load();
		if (le != nullptr || re != nullptr) return le == re;
		return lhs->Ident.hash == rhs->Ident.hash && lhs->Ident.token.string == rhs->Ident.token.string;
	}
	case Ast_DerefExpr:
		return cb_is_same_simple_lhs_expr(lhs->DerefExpr.expr, rhs->DerefExpr.expr);
	case Ast_SelectorExpr:
		return cb_is_same_simple_lhs_expr(lhs->SelectorExpr.expr, rhs->SelectorExpr.expr) &&
		       cb_is_same_simple_lhs_expr(lhs->SelectorExpr.selector, rhs->SelectorExpr.selector);
	default:
		return false;
	}
}

gb_internal bool cb_try_emit_fixed_array_assign_loop(cbProcedure *p, TokenKind bin_op, cbAddr dst, Ast *rhs_expr, bool rhs_on_left = false) {
	if (dst.kind != cbAddr_Mem || dst.type == nullptr) return false;
	Type *arr_bt = base_type(dst.type);
	if (arr_bt == nullptr || (arr_bt->kind != Type_Array && arr_bt->kind != Type_EnumeratedArray)) return false;
	Type *elem_t = (arr_bt->kind == Type_Array) ? arr_bt->Array.elem : arr_bt->EnumeratedArray.elem;
	i64 n = (arr_bt->kind == Type_Array) ? arr_bt->Array.count : arr_bt->EnumeratedArray.count;
	if (n <= 16 && type_size_of(arr_bt) <= build_context.max_simd_align) return false;
	if (rhs_expr == nullptr) return false;
	Type *rhs_orig_t = rhs_expr->tav.type;
	Type *rhs_bt = rhs_orig_t != nullptr ? base_type(type_deref(rhs_orig_t)) : nullptr;
	if (bin_op == Token_Mul && rhs_bt != nullptr && rhs_bt->kind == Type_Matrix) return false;
	bool rhs_is_arr_like = rhs_bt != nullptr && (rhs_bt->kind == Type_Array || rhs_bt->kind == Type_EnumeratedArray);
	ExactValue rhs_ev = rhs_expr->tav.value();
	bool rhs_is_broadcast_const = rhs_is_arr_like &&
	                              rhs_expr->tav.mode == Addressing_Constant &&
	                              rhs_ev.kind != ExactValue_Invalid &&
	                              rhs_ev.kind != ExactValue_Compound;

	ClValue x_ptr = dst.ptr;
	i64 elem_sz = type_size_of(elem_t);
	bool rhs_is_arr_runtime = false;
	ClValue y_ptr = 0;
	Type *y_elem_t = elem_t;
	i64 y_elem_sz = elem_sz;
	cbValue elem_rhs = {};

	if (rhs_is_arr_like && !rhs_is_broadcast_const) {
		cbValue rv = cb_emit_expr(p, rhs_expr, dst.type);
		y_ptr = cb_value_to_ptr(p, rv);
		Type *y_bt = rv.type != nullptr ? base_type(rv.type) : rhs_bt;
		y_elem_t = (y_bt->kind == Type_Array) ? y_bt->Array.elem : y_bt->EnumeratedArray.elem;
		y_elem_sz = type_size_of(y_elem_t);
		rhs_is_arr_runtime = true;
	} else if (rhs_is_broadcast_const) {
		elem_rhs = cb_emit_const_value(p, rhs_ev, elem_t);
	} else {
		cbValue rv = cb_emit_expr(p, rhs_expr);
		bool is_shift = (bin_op == Token_Shl || bin_op == Token_Shr);
		bool is_untyped = rhs_expr->tav.type != nullptr && is_type_untyped(rhs_expr->tav.type);
		elem_rhs = (!is_shift || is_untyped) ? cb_emit_convert(p, rv, elem_t) : rv;
	}

	ClVar idx_v = cl_declare_var(p->b, CL_I64);
	cl_def_var(p->b, idx_v, cl_iconst(p->b, CL_I64, 0));
	ClBlock hdr = cl_block_new(p->b);
	ClBlock body = cl_block_new(p->b);
	ClBlock done = cl_block_new(p->b);
	cb_emit_jump(p, hdr);
	cb_start_block(p, hdr);
	ClValue idx = cl_use_var(p->b, idx_v);
	cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, idx, cl_iconst(p->b, CL_I64, n)), body, done);
	cb_start_block(p, body);
	ClValue xp = cl_iadd(p->b, x_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz)));
	cbValue lv = cb_load_from_ptr(p, xp, elem_t);
	cbValue rv = rhs_is_arr_runtime
	    ? cb_load_from_ptr(p, cl_iadd(p->b, y_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, y_elem_sz))), y_elem_t)
	    : elem_rhs;
	cbValue res = rhs_on_left
	    ? cb_emit_binary_op(p, bin_op, rv, lv, elem_t)
	    : cb_emit_binary_op(p, bin_op, lv, rv, elem_t);
	cb_store_to_ptr(p, xp, cb_emit_convert(p, res, elem_t), elem_t);
	cl_def_var(p->b, idx_v, cl_iadd(p->b, idx, cl_iconst(p->b, CL_I64, 1)));
	cb_emit_jump(p, hdr);
	cb_start_block(p, done);
	return true;
}

gb_internal bool cb_try_emit_runtime_array_assign_loop(cbProcedure *p, TokenKind bin_op, cbAddr dst, Ast *rhs_expr, Ast *stmt) {
	if (dst.type == nullptr || rhs_expr == nullptr) return false;
	Type *lbt = base_type(dst.type);
	if (lbt == nullptr || (lbt->kind != Type_Slice && lbt->kind != Type_DynamicArray && lbt->kind != Type_FixedCapacityDynamicArray)) {
		return false;
	}
	Type *elem_t = nullptr;
	ClValue x_ptr = 0;
	ClValue x_len = 0;
	if (lbt->kind == Type_Slice) {
		elem_t = lbt->Slice.elem;
		cbValue lv = cb_load_addr(p, dst);
		x_ptr = lv.scalars.vals[0];
		x_len = lv.scalars.vals[1];
	} else if (lbt->kind == Type_DynamicArray) {
		elem_t = lbt->DynamicArray.elem;
		if (dst.kind == cbAddr_Mem) {
			x_ptr = cl_load(p->b, CL_I64, dst.ptr, 0, CL_MEM_NORMAL);
			x_len = cl_load(p->b, CL_I64, dst.ptr, 8, CL_MEM_NORMAL);
		} else {
			cbValue lv = cb_load_addr(p, dst);
			x_ptr = lv.scalars.vals[0];
			x_len = lv.scalars.vals[1];
		}
	} else {
		if (dst.kind != cbAddr_Mem) return false;
		elem_t = lbt->FixedCapacityDynamicArray.elem;
		x_ptr = dst.ptr;
		x_len = cl_load(p->b, CL_I64, dst.ptr, cast(i32)type_offset_of(lbt, 1), CL_MEM_NORMAL);
	}

	Type *rhs_orig_t = rhs_expr->tav.type;
	Type *rhs_bt = rhs_orig_t != nullptr ? base_type(type_deref(rhs_orig_t)) : nullptr;
	bool rhs_is_container = rhs_bt != nullptr &&
	    (rhs_bt->kind == Type_Array || rhs_bt->kind == Type_EnumeratedArray ||
	     rhs_bt->kind == Type_Slice || rhs_bt->kind == Type_DynamicArray ||
	     rhs_bt->kind == Type_FixedCapacityDynamicArray);
	ExactValue rhs_ev = rhs_expr->tav.value();
	bool rhs_is_broadcast_const = rhs_is_container &&
	                              rhs_expr->tav.mode == Addressing_Constant &&
	                              rhs_ev.kind != ExactValue_Invalid &&
	                              rhs_ev.kind != ExactValue_Compound;

	bool rhs_is_container_runtime = false;
	ClValue y_ptr = 0;
	ClValue y_len = 0;
	Type *y_elem_t = elem_t;
	cbValue elem_rhs = {};

	if (rhs_is_container && !rhs_is_broadcast_const) {
		cbValue rv = cb_emit_expr(p, rhs_expr);
		Type *rbt = rv.type != nullptr ? base_type(rv.type) : rhs_bt;
		if (rbt->kind == Type_Slice) {
			y_ptr = rv.scalars.vals[0];
			y_len = rv.scalars.vals[1];
			y_elem_t = rbt->Slice.elem;
		} else if (rbt->kind == Type_DynamicArray) {
			if (rv.kind == cbVal_Scalars) {
				y_ptr = rv.scalars.vals[0];
				y_len = rv.scalars.vals[1];
			} else {
				ClValue ap = cb_value_to_ptr(p, rv);
				y_ptr = cl_load(p->b, CL_I64, ap, 0, CL_MEM_NORMAL);
				y_len = cl_load(p->b, CL_I64, ap, 8, CL_MEM_NORMAL);
			}
			y_elem_t = rbt->DynamicArray.elem;
		} else if (rbt->kind == Type_FixedCapacityDynamicArray) {
			ClValue ap = cb_value_to_ptr(p, rv);
			y_ptr = ap;
			y_len = cl_load(p->b, CL_I64, ap, cast(i32)type_offset_of(rbt, 1), CL_MEM_NORMAL);
			y_elem_t = rbt->FixedCapacityDynamicArray.elem;
		} else if (rbt->kind == Type_Array) {
			y_ptr = cb_value_to_ptr(p, rv);
			y_len = cl_iconst(p->b, CL_I64, rbt->Array.count);
			y_elem_t = rbt->Array.elem;
		} else if (rbt->kind == Type_EnumeratedArray) {
			y_ptr = cb_value_to_ptr(p, rv);
			y_len = cl_iconst(p->b, CL_I64, rbt->EnumeratedArray.count);
			y_elem_t = rbt->EnumeratedArray.elem;
		} else {
			return false;
		}
		rhs_is_container_runtime = true;

		if (!build_context.no_bounds_check && p->no_bounds_check_depth == 0) {
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock err_blk = cl_block_new(p->b);
			cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, x_len, y_len), ok_blk, err_blk);
			cb_start_block(p, err_blk);
			if (Entity *err_fn = cb_find_runtime_proc(p->gen, "array_len_mismatch_error")) {
				TokenPos pos = ast_token(rhs_expr != nullptr ? rhs_expr : stmt).pos;
				String fpath = get_file_path_string(pos.file_id);
				ClDataId fdid = cb_intern_string_literal(p->gen, fpath);
				ClGlobalValue fgv = cl_import_data(p->gen->mod, p->func, fdid);
				ClFuncRef eref = cb_import_proc(p, err_fn);
				ClValue eargs[6] = {
					cl_symbol_value(p->b, CL_I64, fgv),
					cl_iconst(p->b, CL_I64, fpath.len),
					cl_iconst(p->b, CL_I32, pos.line),
					cl_iconst(p->b, CL_I32, pos.column),
					x_len,
					y_len,
				};
				cl_call(p->b, eref, eargs, 6, nullptr, 0);
			}
			cl_trap(p->b, 2);
			p->block_terminated = true;
			cb_start_block(p, ok_blk);
		}
	} else if (rhs_is_broadcast_const) {
		elem_rhs = cb_emit_const_value(p, rhs_ev, elem_t);
	} else {
		cbValue rv = cb_emit_expr(p, rhs_expr);
		bool is_shift = (bin_op == Token_Shl || bin_op == Token_Shr);
		bool is_untyped = rhs_expr->tav.type != nullptr && is_type_untyped(rhs_expr->tav.type);
		elem_rhs = (!is_shift || is_untyped) ? cb_emit_convert(p, rv, elem_t) : rv;
	}

	i64 elem_sz = type_size_of(elem_t);
	i64 y_elem_sz = type_size_of(y_elem_t);
	ClVar idx_v = cl_declare_var(p->b, CL_I64);
	cl_def_var(p->b, idx_v, cl_iconst(p->b, CL_I64, 0));
	ClBlock hdr = cl_block_new(p->b);
	ClBlock body = cl_block_new(p->b);
	ClBlock done = cl_block_new(p->b);
	cb_emit_jump(p, hdr);
	cb_start_block(p, hdr);
	ClValue idx = cl_use_var(p->b, idx_v);
	cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, idx, x_len), body, done);
	cb_start_block(p, body);
	ClValue xp = cl_iadd(p->b, x_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz)));
	cbValue lv = cb_load_from_ptr(p, xp, elem_t);
	cbValue rv = rhs_is_container_runtime
	    ? cb_load_from_ptr(p, cl_iadd(p->b, y_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, y_elem_sz))), y_elem_t)
	    : elem_rhs;
	cbValue res = cb_emit_binary_op(p, bin_op, lv, rv, elem_t);
	cb_store_to_ptr(p, xp, cb_emit_convert(p, res, elem_t), elem_t);
	cl_def_var(p->b, idx_v, cl_iadd(p->b, idx, cl_iconst(p->b, CL_I64, 1)));
	cb_emit_jump(p, hdr);
	cb_start_block(p, done);
	return true;
}

gb_internal cbLoopTarget *cb_find_loop_target(cbProcedure *p, Ast *label, bool is_continue) {
	isize min_idx = p->inline_frames.count > 0 ? p->inline_frames[p->inline_frames.count - 1].loop_depth : 0;
	if (label == nullptr) {
		for (isize i = p->loops.count - 1; i >= min_idx; i--) {
			if (p->loops[i].label_only) continue;
			if (is_continue && p->loops[i].continue_block == 0) continue;
			return &p->loops[i];
		}
		return nullptr;
	}
	String lname = label->Ident.token.string;
	for (isize i = p->loops.count - 1; i >= min_idx; i--) {
		if (p->loops[i].label_name == lname) {
			return &p->loops[i];
		}
	}
	return nullptr;
}

gb_internal void cb_emit_stmt(cbProcedure *p, Ast *stmt) {
	if (stmt == nullptr || p->block_terminated) return;
	bool push_nbc = (stmt->state_flags & StateFlag_no_bounds_check) != 0;
	if (push_nbc) p->no_bounds_check_depth++;
	bool prev_dca = p->downcast_assert;
	TokenPos prev_pos = p->curr_pos;
	if (stmt->state_flags & StateFlag_no_downcast_assert) p->downcast_assert = false;
	else if (stmt->state_flags & StateFlag_downcast_assert) p->downcast_assert = true;
	TokenPos spos = ast_token(stmt).pos;
	if (spos.line > 0) p->curr_pos = spos;
	struct StmtGuard {
		i32 *nbc; bool nbc_active;
		bool *dca; bool prev_dca;
		TokenPos *pos; TokenPos prev_pos;
		~StmtGuard() {
			if (nbc_active) (*nbc)--;
			*dca = prev_dca;
			*pos = prev_pos;
		}
	} _stmt_guard{&p->no_bounds_check_depth, push_nbc, &p->downcast_assert, prev_dca, &p->curr_pos, prev_pos};
	if (p->gen->emit_debug_lines) {
		cb_set_srcloc(p, ast_token(stmt).pos);
	}

	switch (stmt->kind) {
	case Ast_EmptyStmt:
	case Ast_ImportDecl:
	case Ast_ForeignImportDecl:
	case Ast_ForeignBlockDecl:
		break;

	case Ast_WhenStmt:
		if (stmt->WhenStmt.is_cond_determined) {
			Ast *branch = stmt->WhenStmt.determined_cond ? stmt->WhenStmt.body : stmt->WhenStmt.else_stmt;
			// `when` does not introduce a lexical scope; defers inside it belong to the enclosing scope.
			if (branch != nullptr && branch->kind == Ast_BlockStmt && branch->BlockStmt.label == nullptr) {
				for (Ast *s : branch->BlockStmt.stmts) {
					cb_emit_stmt(p, s);
					if (p->block_terminated) break;
				}
			} else if (branch != nullptr) {
				cb_emit_stmt(p, branch);
			}
		}
		break;

	case Ast_BlockStmt: {
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		bool has_prev_ctx = p->has_context;
		ClValue prev_ctx = p->context_ptr;
		bool prev_ctx_is_param = p->context_is_param;
		isize prev_ctx_defer_count = p->context_copy_defer_count;
		p->context_is_param = true;
		bool has_label = (stmt->BlockStmt.label != nullptr);
		ClBlock label_exit = 0;
		if (has_label) {
			label_exit = cl_block_new(p->b);
			cbLoopTarget lt = {};
			lt.label_node = stmt->BlockStmt.label;
			lt.label_name = stmt->BlockStmt.label->Ident.token.string;
			lt.break_block = label_exit;
			lt.defer_depth = p->defers.count;
			lt.inline_depth = p->inline_frames.count;
			lt.label_only = true;
			array_add(&p->loops, lt);
		}
		for (Ast *s : stmt->BlockStmt.stmts) {
			cb_emit_stmt(p, s);
			if (p->block_terminated) break;
		}
		cb_pop_defers_to_scope(p, my_depth);
		if (has_label) {
			if (!p->block_terminated) cb_emit_jump(p, label_exit);
			cb_start_block(p, label_exit);
			array_pop(&p->loops);
		}
		p->scope_depth--;
		p->has_context = has_prev_ctx;
		p->context_ptr = prev_ctx;
		p->context_is_param = prev_ctx_is_param;
		p->context_copy_defer_count = prev_ctx_defer_count;
		break;
	}

	case Ast_ExprStmt:
		(void)cb_emit_expr(p, stmt->ExprStmt.expr);
		break;

	case Ast_DeferStmt: {
		cbDefer d = {stmt->DeferStmt.stmt, p->scope_depth, p->inline_frames.count, nullptr, {}, 0, p->has_context, p->context_ptr};
		array_add(&p->defers, d);
		break;
	}

	case Ast_ValueDecl: {
		if (!stmt->ValueDecl.is_mutable) break;
		Slice<Ast *> names = stmt->ValueDecl.names;
		Slice<Ast *> vals = stmt->ValueDecl.values;
		bool is_static_decl = false;
		for (isize i = 0; i < names.count; i++) {
			Entity *e = entity_of_node(names[i]);
			if (e != nullptr && e->kind == Entity_Variable && (e->flags & EntityFlag_Static) != 0) {
				is_static_decl = true;
				break;
			}
		}
		if (is_static_decl) {
			for (isize i = 0; i < names.count; i++) {
				Ast *nm = names[i];
				if (nm->kind == Ast_Ident && nm->Ident.token.string == "_") continue;
				Entity *e = entity_of_node(nm);
				if (e == nullptr || e->kind != Entity_Variable) continue;
				if (map_get(&p->gen->data_ids, e) == nullptr) {
					Ast *v = (i < vals.count) ? vals[i] : nullptr;
					if (v == nullptr || !cb_try_define_static_global(p->gen, e, v)) {
						cb_define_zero_global(p->gen, e);
					}
				}
			}
			break;
		}
		Type **lhs_types = gb_alloc_array(temporary_allocator(), Type *, gb_max(1, names.count));
		for (isize i = 0; i < names.count; i++) {
			Entity *e = entity_of_node(names[i]);
			lhs_types[i] = e != nullptr ? e->type : nullptr;
		}
		if (vals.count == 0) {
			for (isize i = 0; i < names.count; i++) {
				Entity *e = entity_of_node(names[i]);
				if (e == nullptr || e->kind != Entity_Variable) continue;
				cb_create_local(p, e, e->type);
			}
			break;
		}
		if (names.count == 1 && vals.count == 1 && vals[0] != nullptr &&
		    vals[0]->kind == Ast_CompoundLit && vals[0]->CompoundLit.elems.count == 0) {
			Ast *nm = names[0];
			if (!(nm->kind == Ast_Ident && nm->Ident.token.string == "_")) {
				Entity *e = entity_of_node(nm);
				if (e != nullptr && e->kind == Entity_Variable && cb_is_empty_comp_lit_for_type(vals[0], e->type)) {
					cb_create_local(p, e, e->type, false, true);
					break;
				}
			} else {
				break;
			}
		}
		Array<cbValue> rhs_vals = {};
		array_init(&rhs_vals, temporary_allocator());
		cb_unpack_multi_assign_rhs(p, vals, &rhs_vals, names.count, lhs_types);
		for (isize i = 0; i < names.count; i++) {
			Ast *nm = names[i];
			if (nm->kind == Ast_Ident && nm->Ident.token.string == "_") continue;
			Entity *e = entity_of_node(nm);
			if (e == nullptr || e->kind != Entity_Variable) continue;
			bool is_uninit = (i < vals.count && vals[i] != nullptr && vals[i]->kind == Ast_Uninit);
			// Reuse freshly materialized stack slots from large compound literals or sret calls instead of duplicating them.
			bool can_reuse_slot = (vals[0] != nullptr && vals[0]->kind == Ast_CompoundLit && vals[0]->CompoundLit.elems.count > 0) ||
			                      rhs_vals[i].owns_slot;
			if (!is_uninit && names.count == 1 && vals.count == 1 && i < rhs_vals.count &&
			    entity_variable_cold(e)->custom_align == 0 &&
			    type_align_of(e->type) <= 16 &&
			    can_reuse_slot &&
			    rhs_vals[i].kind == cbVal_Addr && rhs_vals[i].type != nullptr &&
			    are_types_identical(base_type(e->type), base_type(rhs_vals[i].type)) &&
			    type_size_of(e->type) > 64) {
				cbLocal *loc = permanent_alloc_item<cbLocal>();
				loc->kind = cbLocal_Ref;
				loc->type = e->type;
				loc->vars[0] = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, loc->vars[0], rhs_vals[i].addr);
				map_set(&p->locals, e, loc);
				continue;
			}
			auto cb_has_padding = [](auto &self, Type *pt) -> bool {
				if (pt == nullptr) return false;
				pt = base_type(pt);
				if (pt->kind == Type_Struct) {
					i64 off = 0;
					for (isize fi = 0; fi < pt->Struct.fields.count; fi++) {
						Type *ft = pt->Struct.fields[fi]->type;
						i64 fa = gb_max(1, type_align_of(ft));
						i64 aligned = align_formula_isize(off, fa);
						if (aligned > off) return true;
						if (self(self, ft)) return true;
						off = aligned + type_size_of(ft);
					}
					return type_size_of(pt) > off;
				}
				if (pt->kind == Type_Array) return self(self, pt->Array.elem);
				if (pt->kind == Type_Union) return true;
				return false;
			};
			bool zero_init = !is_uninit || cb_has_padding(cb_has_padding, e->type);
			cbLocal *loc = cb_create_local(p, e, e->type, false, zero_init);
			if (i < rhs_vals.count && !is_uninit) {
				cbValue rv = cb_emit_convert(p, rhs_vals[i], e->type);
				cb_store_addr(p, cb_local_to_addr(p, loc), rv);
			}
		}
		break;
	}

	case Ast_AssignStmt: {
		TokenKind op = stmt->AssignStmt.op.kind;
		Slice<Ast *> lhs = stmt->AssignStmt.lhs;
		Slice<Ast *> rhs = stmt->AssignStmt.rhs;

		for (Ast *l : lhs) {
			if (cb_is_context_root(l)) {
				cb_ensure_writable_context(p);
				break;
			}
		}

		// Special case: map element assignment `m[k] = v` and compound assignment `m[k] += v` (with ^map auto-deref)
		if (lhs.count == 1 && lhs[0]->kind == Ast_IndexExpr) {
			Ast *base_expr = lhs[0]->IndexExpr.expr;
			Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
			bool map_is_ptr = false;
			if (bt != nullptr && bt->kind == Type_Pointer) {
				Type *pe = base_type(bt->Pointer.elem);
				if (pe != nullptr && pe->kind == Type_Map) {
					bt = pe;
					map_is_ptr = true;
				}
			}
			if (bt != nullptr && bt->kind == Type_Map) {
				ClValue mptr = map_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, base_expr)) : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
				cbValue key = cb_emit_expr(p, lhs[0]->IndexExpr.index, bt->Map.key);
				if (op == Token_Eq) {
					cbValue val = cb_emit_expr(p, rhs[0], bt->Map.value);
					cb_emit_map_set(p, mptr, bt, key, val, lhs[0]);
				} else if (op == Token_CmpAndEq || op == Token_CmpOrEq) {
					ClValue val_ptr = cb_emit_map_get_ptr(p, mptr, bt, key);
					ClValue present = cl_icmp(p->b, CL_ICC_NE, val_ptr, cl_iconst(p->b, CL_I64, 0));
					ClVar cur_var = cl_declare_var(p->b, CL_I8);
					cl_def_var(p->b, cur_var, cl_iconst(p->b, CL_I8, 0));
					ClBlock pres_blk = cl_block_new(p->b);
					ClBlock after_load = cl_block_new(p->b);
					cb_emit_brif(p, present, pres_blk, after_load);
					cb_start_block(p, pres_blk);
					cl_def_var(p->b, cur_var, cb_ensure_i1_bool(p, cb_as_scalar(p, cb_load_from_ptr(p, val_ptr, bt->Map.value)), bt->Map.value));
					cb_emit_jump(p, after_load);
					cb_start_block(p, after_load);
					ClValue lv = cl_use_var(p->b, cur_var);
					ClBlock eval_blk = cl_block_new(p->b);
					ClBlock done_blk = cl_block_new(p->b);
					if (op == Token_CmpAndEq) cb_emit_brif(p, lv, eval_blk, done_blk);
					else cb_emit_brif(p, lv, done_blk, eval_blk);
					cb_start_block(p, eval_blk);
					cbValue rv = cb_emit_convert(p, cb_emit_expr(p, rhs[0], bt->Map.value), bt->Map.value);
					cb_emit_map_set(p, mptr, bt, key, rv, lhs[0]);
					cb_emit_jump(p, done_blk);
					cb_start_block(p, done_blk);
				} else {
					cbValue rhs_v = cb_emit_expr(p, rhs[0]);
					ClValue val_ptr = cb_emit_map_get_ptr(p, mptr, bt, key);
					ClValue present = cl_icmp(p->b, CL_ICC_NE, val_ptr, cl_iconst(p->b, CL_I64, 0));
					ClBlock pres_blk = cl_block_new(p->b);
					ClBlock miss_blk = cl_block_new(p->b);
					ClBlock done_blk = cl_block_new(p->b);
					cb_emit_brif(p, present, pres_blk, miss_blk);
					cb_start_block(p, pres_blk);
					cbValue old_v = cb_load_from_ptr(p, val_ptr, bt->Map.value);
					cbValue new_v = cb_emit_convert(p, cb_emit_binary_op(p, op, old_v, rhs_v, bt->Map.value), bt->Map.value);
					cb_store_to_ptr(p, val_ptr, new_v, bt->Map.value);
					cb_emit_jump(p, done_blk);
					cb_start_block(p, miss_blk);
					cbValue zero_v = cb_zero_value(p, bt->Map.value);
					cbValue ins_v = cb_emit_convert(p, cb_emit_binary_op(p, op, zero_v, rhs_v, bt->Map.value), bt->Map.value);
					cb_emit_map_set(p, mptr, bt, key, ins_v, lhs[0]);
					cb_emit_jump(p, done_blk);
					cb_start_block(p, done_blk);
				}
				break;
			}
		}

		if (op == Token_Eq) {
			// In-place zeroing for single `lhs = {}` so large aggregates never materialize a stack temp.
			if (lhs.count == 1 && rhs.count == 1 && !is_blank_ident(lhs[0]) && !cb_is_map_index_lhs(lhs[0]) && cb_is_empty_comp_lit_for_type(rhs[0], lhs[0]->tav.type)) {
				cbAddr dst = cb_emit_addr(p, lhs[0]);
				cb_zero_addr(p, dst);
				break;
			}

			// In-place initialization for large non-empty struct/array compound literals `lhs = T{...}`.
			if (lhs.count == 1 && rhs.count == 1 && !is_blank_ident(lhs[0]) && !cb_is_map_index_lhs(lhs[0])) {
				Ast *rhs_e = cb_strip_simple_lhs_expr(rhs[0]);
				if (rhs_e != nullptr && rhs_e->kind == Ast_CompoundLit && rhs_e->CompoundLit.elems.count > 0) {
					Type *lt = lhs[0]->tav.type;
					Type *rt = rhs_e->tav.type != nullptr ? rhs_e->tav.type : lt;
					Type *bt = lt != nullptr ? base_type(lt) : nullptr;
					bool eligible = bt != nullptr && rt != nullptr &&
						are_types_identical(bt, base_type(rt)) &&
						type_size_of(lt) > 64 &&
						((bt->kind == Type_Struct && !bt->Struct.is_raw_union && bt->Struct.soa_kind == StructSoa_None) || bt->kind == Type_Array);
					if (eligible && bt->kind == Type_Struct) {
						for (Ast *elem : rhs_e->CompoundLit.elems) {
							if (elem->kind == Ast_FieldValue) {
								if (elem->FieldValue.field->kind != Ast_Ident) {
									eligible = false;
									break;
								}
								Selection sel = lookup_field(bt, string_interner_insert(elem->FieldValue.field->Ident.token.string), false, true);
								if (sel.entity == nullptr) {
									eligible = false;
									break;
								}
							}
						}
					}
					if (eligible) {
						cbAddr dst = cb_emit_addr(p, lhs[0]);
						if (dst.kind != cbAddr_Mem) {
							cbValue rv = cb_emit_convert(p, cb_emit_expr(p, rhs[0], dst.type), dst.type);
							cb_store_addr(p, dst, rv);
							break;
						}
						struct cbInplaceField {
							i64     off;
							i64     range_lo;
							i64     range_hi;
							bool    is_range;
							Type   *ftype;
							cbValue val;
						};
						Array<cbInplaceField> fields = {};
						array_init(&fields, temporary_allocator());
						if (bt->kind == Type_Array) {
							i64 esz = type_size_of(bt->Array.elem);
							i64 idx = 0;
							for (Ast *elem : rhs_e->CompoundLit.elems) {
								cbInplaceField f = {};
								f.ftype = bt->Array.elem;
								Ast *vexpr = elem;
								if (elem->kind == Ast_FieldValue) {
									Ast *fe = elem->FieldValue.field;
									vexpr = elem->FieldValue.value;
									if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
										f.is_range = true;
										f.range_lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
										f.range_hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
										if (fe->BinaryExpr.op.kind == Token_RangeHalf) f.range_hi -= 1;
										idx = f.range_hi + 1;
									} else {
										i64 k = exact_value_to_i64(fe->tav.value());
										f.off = k * esz;
										idx = k + 1;
									}
								} else {
									f.off = idx * esz;
									idx++;
								}
								cbValue ev = cb_emit_convert(p, cb_emit_expr(p, vexpr, f.ftype), f.ftype);
								if (ev.kind == cbVal_Addr && ev.type != nullptr && !cb_expr_is_disjoint_local_from_lhs(p, vexpr, lhs[0])) {
									i64 fsz = gb_max(1, type_size_of(f.ftype));
									i64 fal = gb_max(1, type_align_of(f.ftype));
									ClValue snap = cb_alloc_temp_ptr(p, fsz, fal);
									cb_emit_memcpy(p, snap, ev.addr, fsz, fal, fal);
									ev.addr = snap;
								}
								f.val = ev;
								array_add(&fields, f);
							}
						} else {
							for (isize i = 0; i < rhs_e->CompoundLit.elems.count; i++) {
								Ast *elem = rhs_e->CompoundLit.elems[i];
								cbInplaceField f = {};
								Ast *vexpr = nullptr;
								if (elem->kind == Ast_FieldValue) {
									Selection sel = lookup_field(bt, string_interner_insert(elem->FieldValue.field->Ident.token.string), false, true);
									f.off = type_offset_of_from_selection(bt, sel);
									f.ftype = sel.entity->type;
									vexpr = elem->FieldValue.value;
								} else if (i < bt->Struct.fields.count) {
									f.off = type_offset_of(bt, i);
									f.ftype = bt->Struct.fields[i]->type;
									vexpr = elem;
								}
								if (f.ftype == nullptr) continue;
								cbValue fv = cb_emit_convert(p, cb_emit_expr(p, vexpr, f.ftype), f.ftype);
								if (fv.kind == cbVal_Addr && fv.type != nullptr && !cb_expr_is_disjoint_local_from_lhs(p, vexpr, lhs[0])) {
									i64 fsz = gb_max(1, type_size_of(f.ftype));
									i64 fal = gb_max(1, type_align_of(f.ftype));
									ClValue snap = cb_alloc_temp_ptr(p, fsz, fal);
									cb_emit_memcpy(p, snap, fv.addr, fsz, fal, fal);
									fv.addr = snap;
								}
								f.val = fv;
								array_add(&fields, f);
							}
						}
						cb_emit_memset_zero(p, dst.ptr, type_size_of(lt), gb_max(1, type_align_of(lt)));
						if (bt->kind == Type_Array) {
							i64 esz = type_size_of(bt->Array.elem);
							for (cbInplaceField const &f : fields) {
								if (f.is_range) {
									for (i64 k = f.range_lo; k <= f.range_hi && k < bt->Array.count; k++) {
										ClValue ep = k == 0 ? dst.ptr : cl_iadd(p->b, dst.ptr, cl_iconst(p->b, CL_I64, k * esz));
										cb_store_to_ptr(p, ep, f.val, f.ftype);
									}
								} else {
									ClValue ep = f.off == 0 ? dst.ptr : cl_iadd(p->b, dst.ptr, cl_iconst(p->b, CL_I64, f.off));
									cb_store_to_ptr(p, ep, f.val, f.ftype);
								}
							}
						} else {
							for (cbInplaceField const &f : fields) {
								ClValue fp = f.off == 0 ? dst.ptr : cl_iadd(p->b, dst.ptr, cl_iconst(p->b, CL_I64, f.off));
								cb_store_to_ptr(p, fp, f.val, f.ftype);
							}
						}
						break;
					}
				}
			}

			// In-place loop for large fixed/enumerated array assignments (`a^ = a^ + rhs` or `a^ = rhs + a^`)
			// so we never materialize multi-megabyte stack temporaries.
			if (lhs.count == 1 && rhs.count == 1 && !is_blank_ident(lhs[0])) {
				Ast *lhs_expr = cb_strip_simple_lhs_expr(lhs[0]);
				Ast *rhs_expr = cb_strip_simple_lhs_expr(rhs[0]);
				Type *lbt = lhs_expr->tav.type != nullptr ? base_type(lhs_expr->tav.type) : nullptr;
				if (lbt != nullptr && (lbt->kind == Type_Array || lbt->kind == Type_EnumeratedArray) &&
				    rhs_expr != nullptr && rhs_expr->kind == Ast_BinaryExpr) {
					TokenKind bop = rhs_expr->BinaryExpr.op.kind;
					if (!token_is_comparison(bop) && bop != Token_CmpAnd && bop != Token_CmpOr) {
						bool same_left = cb_is_same_simple_lhs_expr(lhs_expr, rhs_expr->BinaryExpr.left);
						bool same_right = !same_left && cb_is_same_simple_lhs_expr(lhs_expr, rhs_expr->BinaryExpr.right);
						if (same_left || same_right) {
							cbAddr dst = cb_emit_addr(p, lhs[0]);
							Ast *other = same_left ? rhs_expr->BinaryExpr.right : rhs_expr->BinaryExpr.left;
							if (cb_try_emit_fixed_array_assign_loop(p, bop, dst, other, same_right)) {
								break;
							}
						}
					}
				}
			}

			// Evaluate ALL RHS values before writing any LHS (handles swaps: a, b = b, a!).
			Type **lhs_types = gb_alloc_array(temporary_allocator(), Type *, gb_max(1, lhs.count));
			bool *empty_rhs = gb_alloc_array(temporary_allocator(), bool, gb_max(1, lhs.count));
			for (isize i = 0; i < lhs.count; i++) {
				lhs_types[i] = lhs[i]->tav.type;
				empty_rhs[i] = false;
			}
			Array<cbValue> rhs_vals = {};
			array_init(&rhs_vals, temporary_allocator());
			if (lhs.count == rhs.count && lhs.count > 1) {
				for (isize i = 0; i < rhs.count; i++) {
					if (!is_blank_ident(lhs[i]) && !cb_is_map_index_lhs(lhs[i]) && cb_is_empty_comp_lit_for_type(rhs[i], lhs_types[i])) {
						empty_rhs[i] = true;
						array_add(&rhs_vals, cb_empty_value(lhs_types[i]));
						continue;
					}
					cbValue rv = cb_emit_expr(p, rhs[i], lhs_types[i]);
					bool later_may_mutate = false;
					for (isize k = i + 1; k < rhs.count; k++) {
						if (cb_expr_may_have_side_effects(rhs[k])) {
							later_may_mutate = true;
							break;
						}
					}
					if (later_may_mutate && rv.kind == cbVal_Addr && rv.type != nullptr) {
						i64 sz = type_size_of(rv.type);
						i64 al = gb_max(1, type_align_of(rv.type));
						if (sz > 0) {
							ClStackSlot tmp = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
							ClValue tmp_ptr = cl_stack_addr(p->b, CL_I64, tmp, 0);
							cb_emit_memcpy(p, tmp_ptr, rv.addr, sz, al, al);
							rv.addr = tmp_ptr;
						}
					}
					array_add(&rhs_vals, rv);
				}
			} else {
				cb_unpack_multi_assign_rhs(p, rhs, &rhs_vals, lhs.count, lhs_types);
			}

			// Snapshot any address-backed RHS values when assigning multiple destinations
			// so earlier stores cannot clobber a later RHS (e.g. a.digit, b.digit = b.digit, a.digit).
			// Skip for a single multi-return call: its sret slot is freshly allocated and disjoint.
			if (lhs.count > 1 && !(rhs.count == 1 && cb_strip_simple_lhs_expr(rhs[0])->kind == Ast_CallExpr)) {
				for (isize i = 0; i < rhs_vals.count; i++) {
					rhs_vals[i].has_src_ptr = false;
					if (!empty_rhs[i] && rhs_vals[i].kind == cbVal_Addr && rhs_vals[i].type != nullptr) {
						i64 sz = type_size_of(rhs_vals[i].type);
						i64 al = gb_max(1, type_align_of(rhs_vals[i].type));
						if (sz > 0) {
							ClStackSlot tmp = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
							ClValue tmp_ptr = cl_stack_addr(p->b, CL_I64, tmp, 0);
							cb_emit_memcpy(p, tmp_ptr, rhs_vals[i].addr, sz, al, al);
							rhs_vals[i].addr = tmp_ptr;
						}
					}
				}
			}

			// Compute all non-blank LHS addresses (or map target info) before storing so aliasing doesn't interfere.
			struct cbMapTarget {
				bool    is_map;
				ClValue map_ptr;
				Type   *map_type;
				cbValue key;
				Ast    *node;
			};
			Array<cbAddr> lhs_addrs = {};
			Array<cbMapTarget> map_targets = {};
			array_init(&lhs_addrs, temporary_allocator());
			array_init(&map_targets, temporary_allocator());
			for (isize i = 0; i < lhs.count; i++) {
				cbMapTarget mt = {};
				if (lhs[i]->kind == Ast_Ident && lhs[i]->Ident.token.string == "_") {
					cbAddr blank = {};
					array_add(&lhs_addrs, blank);
					array_add(&map_targets, mt);
					continue;
				}
				if (lhs[i]->kind == Ast_IndexExpr) {
					Ast *base_expr = lhs[i]->IndexExpr.expr;
					Type *mbt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
					bool map_is_ptr = false;
					if (mbt != nullptr && mbt->kind == Type_Pointer) {
						Type *pe = base_type(mbt->Pointer.elem);
						if (pe != nullptr && pe->kind == Type_Map) {
							mbt = pe;
							map_is_ptr = true;
						}
					}
					if (mbt != nullptr && mbt->kind == Type_Map) {
						mt.is_map = true;
						mt.map_ptr = map_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, base_expr)) : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
						mt.map_type = mbt;
						mt.key = cb_emit_expr(p, lhs[i]->IndexExpr.index, mbt->Map.key);
						mt.node = lhs[i];
						cbAddr blank = {};
						array_add(&lhs_addrs, blank);
						array_add(&map_targets, mt);
						continue;
					}
				}
				array_add(&lhs_addrs, cb_emit_addr(p, lhs[i]));
				array_add(&map_targets, mt);
			}
			for (isize i = 0; i < lhs.count && i < rhs_vals.count; i++) {
				if (map_targets[i].is_map) {
					cb_emit_map_set(p, map_targets[i].map_ptr, map_targets[i].map_type, map_targets[i].key, rhs_vals[i], map_targets[i].node);
					continue;
				}
				if (lhs_addrs[i].kind == cbAddr_Invalid) continue;
				if (empty_rhs[i]) {
					cb_zero_addr(p, lhs_addrs[i]);
					continue;
				}
				cbValue rv = cb_emit_convert(p, rhs_vals[i], lhs_addrs[i].type);
				cb_store_addr(p, lhs_addrs[i], rv);
			}
		} else if (op == Token_CmpAndEq || op == Token_CmpOrEq) {
			// Short-circuiting compound boolean assignment.
			cbAddr dst = cb_emit_addr(p, lhs[0]);
			ClValue lv = cb_ensure_i1_bool(p, cb_as_scalar(p, cb_load_addr(p, dst)), dst.type);
			ClBlock eval_blk = cl_block_new(p->b);
			ClBlock done_blk = cl_block_new(p->b);
			if (op == Token_CmpAndEq) {
				cb_emit_brif(p, lv, eval_blk, done_blk);
			} else {
				cb_emit_brif(p, lv, done_blk, eval_blk);
			}
			cb_start_block(p, eval_blk);
			cbValue rv = cb_emit_convert(p, cb_emit_expr(p, rhs[0], dst.type), dst.type);
			cb_store_addr(p, dst, rv);
			cb_emit_jump(p, done_blk);
			cb_start_block(p, done_blk);
		} else {
			// Compound assignment: +=, -=, *=, /=, etc.
			cbAddr dst = cb_emit_addr(p, lhs[0]);
			TokenKind bin_op = cast(TokenKind)(cast(i32)op + (Token_Add - Token_AddEq));
			if (cb_try_emit_runtime_array_assign_loop(p, bin_op, dst, rhs[0], stmt)) {
				break;
			}
			if (cb_try_emit_fixed_array_assign_loop(p, bin_op, dst, rhs[0])) {
				break;
			}
			cbValue lv = cb_load_addr(p, dst);
			cbValue rv = cb_emit_expr(p, rhs[0]);
			cbValue res = cb_emit_binary_op(p, op, lv, rv, dst.type);
			cb_store_addr(p, dst, cb_emit_convert(p, res, dst.type));
		}
		break;
	}

	case Ast_IfStmt: {
		cbContextScopeGuard _if_ctx(p);
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		if (stmt->IfStmt.init != nullptr) cb_emit_stmt(p, stmt->IfStmt.init);
		cbValue cv = cb_emit_expr(p, stmt->IfStmt.cond);
		ClValue cond = cb_ensure_i1_bool(p, cb_as_scalar(p, cv), cv.type);
		ClBlock then_blk = cl_block_new(p->b);
		ClBlock else_blk = stmt->IfStmt.else_stmt != nullptr ? cl_block_new(p->b) : 0;
		ClBlock end_blk = cl_block_new(p->b);
		bool has_label = (stmt->IfStmt.label != nullptr);
		if (has_label) {
			cbLoopTarget lt = {};
			lt.label_node = stmt->IfStmt.label;
			lt.label_name = stmt->IfStmt.label->Ident.token.string;
			lt.break_block = end_blk;
			lt.defer_depth = p->defers.count;
			lt.inline_depth = p->inline_frames.count;
			lt.label_only = true;
			array_add(&p->loops, lt);
		}
		cb_emit_brif(p, cond, then_blk, stmt->IfStmt.else_stmt != nullptr ? else_blk : end_blk);
		cb_start_block(p, then_blk);
		{
			cbContextScopeGuard _then_ctx(p);
			cb_emit_stmt(p, stmt->IfStmt.body);
		}
		if (!p->block_terminated) cb_emit_jump(p, end_blk);
		if (stmt->IfStmt.else_stmt != nullptr) {
			cb_start_block(p, else_blk);
			{
				cbContextScopeGuard _else_ctx(p);
				cb_emit_stmt(p, stmt->IfStmt.else_stmt);
			}
			if (!p->block_terminated) cb_emit_jump(p, end_blk);
		}
		cb_start_block(p, end_blk);
		if (has_label) array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_ForStmt: {
		cbContextScopeGuard _for_ctx(p);
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		if (stmt->ForStmt.init != nullptr) cb_emit_stmt(p, stmt->ForStmt.init);
		ClBlock cond_blk = cl_block_new(p->b);
		ClBlock body_blk = cl_block_new(p->b);
		ClBlock post_blk = cl_block_new(p->b);
		ClBlock exit_blk = cl_block_new(p->b);
		cbLoopTarget lt = {};
		lt.label_node = stmt->ForStmt.label;
		lt.label_name = stmt->ForStmt.label != nullptr ? stmt->ForStmt.label->Ident.token.string : str_lit("");
		lt.break_block = exit_blk;
		lt.continue_block = post_blk;
		lt.defer_depth = p->defers.count;
		lt.inline_depth = p->inline_frames.count;
		array_add(&p->loops, lt);

		cb_emit_jump(p, cond_blk);
		cb_start_block(p, cond_blk);
		if (stmt->ForStmt.cond != nullptr) {
			cbValue cv = cb_emit_expr(p, stmt->ForStmt.cond);
			cb_emit_brif(p, cb_ensure_i1_bool(p, cb_as_scalar(p, cv), cv.type), body_blk, exit_blk);
		} else {
			cb_emit_jump(p, body_blk);
		}
		cb_start_block(p, body_blk);
		{
			cbContextScopeGuard _body_ctx(p);
			cb_emit_stmt(p, stmt->ForStmt.body);
		}
		if (!p->block_terminated) cb_emit_jump(p, post_blk);
		cb_start_block(p, post_blk);
		if (stmt->ForStmt.post != nullptr) {
			cbContextScopeGuard _post_ctx(p);
			cb_emit_stmt(p, stmt->ForStmt.post);
		}
		if (!p->block_terminated) cb_emit_jump(p, cond_blk);
		cb_start_block(p, exit_blk);
		array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_RangeStmt: {
		cbContextScopeGuard _range_ctx(p);
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		if (stmt->RangeStmt.init != nullptr) cb_emit_stmt(p, stmt->RangeStmt.init);
		Ast *rexpr = unparen_expr(stmt->RangeStmt.expr);
		bool reverse = stmt->RangeStmt.reverse;
		Slice<Ast *> vals = stmt->RangeStmt.vals;
		Ast *val0 = vals.count >= 1 ? vals[0] : nullptr;
		Ast *val1 = vals.count >= 2 ? vals[1] : nullptr;
		Ast *val2 = vals.count >= 3 ? vals[2] : nullptr;
		i64 unroll_n = 1;
		OdinUnrollTail unroll_tail = OdinUnrollTail_Loop;
		if (stmt->RangeStmt.unroll_args.count > 0) {
			unroll_n = gb_max(1, exact_value_to_i64(stmt->RangeStmt.unroll_args[0]->tav.value()));
			if (stmt->RangeStmt.unroll_args.count > 1 && stmt->RangeStmt.unroll_args[1]->kind == Ast_FieldValue) {
				unroll_tail = cast(OdinUnrollTail)exact_value_to_i64(stmt->RangeStmt.unroll_args[1]->FieldValue.value->tav.value());
			}
		}
		Entity *v2_ent = (val2 != nullptr && !(val2->kind == Ast_Ident && val2->Ident.token.string == "_")) ? entity_of_node(val2) : nullptr;
		cbLocal *v2_loc = v2_ent != nullptr ? cb_create_local(p, v2_ent, v2_ent->type) : nullptr;
		auto emit_store_lane = [&](ClValue iter_idx) {
			if (v2_loc == nullptr) return;
			ClValue lane_v = (unroll_n > 1)
				? cl_urem(p->b, iter_idx, cl_iconst(p->b, CL_I64, unroll_n))
				: cl_iconst(p->b, CL_I64, 0);
			cb_store_addr(p, cb_local_to_addr(p, v2_loc), cb_emit_convert(p, cb_scalar_value(lane_v, t_int), v2_loc->type));
		};
		auto emit_unroll_tail_check = [&](ClValue total_count) {
			if (stmt->RangeStmt.unroll_args.count == 0 || unroll_n <= 1 || unroll_tail != OdinUnrollTail_None) return;
			if (build_context.no_bounds_check || p->no_bounds_check_depth > 0) return;
			ClValue rem = cl_urem(p->b, total_count, cl_iconst(p->b, CL_I64, unroll_n));
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock err_blk = cl_block_new(p->b);
			cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, rem, cl_iconst(p->b, CL_I64, 0)), ok_blk, err_blk);
			cb_start_block(p, err_blk);
			Entity *err_fn = cb_find_runtime_proc(p->gen, p->has_context ? "unroll_tail_error_with_context" : "unroll_tail_error_contextless");
			if (err_fn != nullptr) {
				TokenPos pos = ast_token(stmt).pos;
				String fpath = get_file_path_string(pos.file_id);
				ClDataId fdid = cb_intern_string_literal(p->gen, fpath);
				ClGlobalValue fgv = cl_import_data(p->gen->mod, p->func, fdid);
				ClFuncRef eref = cb_import_proc(p, err_fn);
				cbProcSig *esig = *map_get(&p->gen->proc_sigs, err_fn);
				Array<ClValue> eargs = {};
				array_init(&eargs, temporary_allocator());
				array_add(&eargs, cl_symbol_value(p->b, CL_I64, fgv));
				array_add(&eargs, cl_iconst(p->b, CL_I64, fpath.len));
				array_add(&eargs, cl_iconst(p->b, CL_I32, pos.line));
				array_add(&eargs, cl_iconst(p->b, CL_I32, pos.column));
				array_add(&eargs, rem);
				array_add(&eargs, cl_iconst(p->b, CL_I64, unroll_n));
				if (esig->has_context) array_add(&eargs, p->context_ptr);
				cl_call(p->b, eref, eargs.data, cast(size_t)eargs.count, nullptr, 0);
			}
			cl_trap(p->b, 2);
			p->block_terminated = true;
			cb_start_block(p, ok_blk);
		};

		ClBlock cond_blk = cl_block_new(p->b);
		ClBlock body_blk = cl_block_new(p->b);
		ClBlock step_blk = cl_block_new(p->b);
		ClBlock exit_blk = cl_block_new(p->b);
		cbLoopTarget lt = {};
		lt.label_node = stmt->RangeStmt.label;
		lt.label_name = stmt->RangeStmt.label != nullptr ? stmt->RangeStmt.label->Ident.token.string : str_lit("");
		lt.break_block = exit_blk;
		lt.continue_block = step_blk;
		lt.defer_depth = p->defers.count;
		lt.inline_depth = p->inline_frames.count;
		array_add(&p->loops, lt);

		if (rexpr->kind == Ast_BinaryExpr &&
		    (rexpr->BinaryExpr.op.kind == Token_RangeHalf || rexpr->BinaryExpr.op.kind == Token_RangeFull)) {
			bool inclusive = (rexpr->BinaryExpr.op.kind == Token_RangeFull);
			Type *vt = val0 != nullptr && entity_of_node(val0) != nullptr ? entity_of_node(val0)->type : t_int;
			u32 vcl = cb_scalar_cl_type(vt);
			if (vcl == CL_VOID) vcl = CL_I64;
			bool is_sig = cb_is_signed_type(vt);
			bool reread_hi = (!reverse && rexpr->BinaryExpr.right->tav.mode != Addressing_Constant);
			bool has_tail_check = (stmt->RangeStmt.unroll_args.count > 0 && unroll_n > 1 && unroll_tail == OdinUnrollTail_None);
			ClValue lo = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, rexpr->BinaryExpr.left, vt), vt));
			ClValue hi = 0;
			bool hi_prefetched = (!reread_hi || has_tail_check);
			if (hi_prefetched) {
				hi = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, rexpr->BinaryExpr.right, vt), vt));
			}
			if (has_tail_check) {
				ClValue lo64 = cb_coerce_int(p, lo, vcl, CL_I64, is_sig);
				ClValue hi64 = cb_coerce_int(p, hi, vcl, CL_I64, is_sig);
				ClValue diff = cl_isub(p->b, hi64, lo64);
				ClValue total = inclusive ? cl_iadd(p->b, diff, cl_iconst(p->b, CL_I64, 1)) : diff;
				ClValue non_empty = inclusive
					? cl_icmp(p->b, is_sig ? CL_ICC_SLE : CL_ICC_ULE, lo, hi)
					: cl_icmp(p->b, is_sig ? CL_ICC_SLT : CL_ICC_ULT, lo, hi);
				total = cl_select(p->b, non_empty, total, cl_iconst(p->b, CL_I64, 0));
				emit_unroll_tail_check(total);
			}
			ClVar iv = cl_declare_var(p->b, vcl);
			cl_def_var(p->b, iv, reverse ? (inclusive ? hi : cl_isub(p->b, hi, cl_iconst(p->b, vcl, 1))) : lo);
			ClVar done_v = cl_declare_var(p->b, CL_I8);
			cl_def_var(p->b, done_v, cl_iconst(p->b, CL_I8, 0));
			ClVar bound_v = cl_declare_var(p->b, vcl);
			cl_def_var(p->b, bound_v, hi_prefetched ? hi : cl_iconst(p->b, vcl, 0));
			if (inclusive && !reread_hi) {
				// Guard empty inclusive range (lo > hi) while allowing full-width wraparound (e.g. u8(0)..=255).
				ClValue empty_inc = cl_icmp(p->b, is_sig ? CL_ICC_SGT : CL_ICC_UGT, lo, hi);
				cl_def_var(p->b, done_v, empty_inc);
			}

			cbLocal *v0_loc = (val0 != nullptr && entity_of_node(val0) != nullptr) ? cb_create_local(p, entity_of_node(val0), vt) : nullptr;
			cbLocal *v1_loc = (val1 != nullptr && entity_of_node(val1) != nullptr) ? cb_create_local(p, entity_of_node(val1), entity_of_node(val1)->type) : nullptr;
			ClVar cnt = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, cnt, cl_iconst(p->b, CL_I64, 0));

			cb_emit_jump(p, cond_blk);
			cb_start_block(p, cond_blk);
			ClValue cur = cl_use_var(p->b, iv);
			ClValue cmp = 0;
			if (reread_hi) {
				ClValue bound = 0;
				if (has_tail_check) {
					// Reuse the prefetched initial bound on iteration 0 so side-effecting bounds match plain loops.
					ClBlock fetch_blk = cl_block_new(p->b);
					ClBlock have_blk = cl_block_new(p->b);
					ClValue is_first = cl_icmp(p->b, CL_ICC_EQ, cl_use_var(p->b, cnt), cl_iconst(p->b, CL_I64, 0));
					cb_emit_brif(p, is_first, have_blk, fetch_blk);
					cb_start_block(p, fetch_blk);
					ClValue nb = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, rexpr->BinaryExpr.right, vt), vt));
					cl_def_var(p->b, bound_v, nb);
					cb_emit_jump(p, have_blk);
					cb_start_block(p, have_blk);
					bound = cl_use_var(p->b, bound_v);
				} else {
					bound = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, rexpr->BinaryExpr.right, vt), vt));
					cl_def_var(p->b, bound_v, bound);
				}
				if (inclusive) {
					ClValue not_done = cl_icmp(p->b, CL_ICC_EQ, cl_use_var(p->b, done_v), cl_iconst(p->b, CL_I8, 0));
					ClValue in_range = cl_icmp(p->b, is_sig ? CL_ICC_SLE : CL_ICC_ULE, cur, bound);
					cmp = cl_band(p->b, not_done, in_range);
				} else {
					cmp = cl_icmp(p->b, is_sig ? CL_ICC_SLT : CL_ICC_ULT, cur, bound);
				}
			} else if (inclusive) {
				cmp = cl_icmp(p->b, CL_ICC_EQ, cl_use_var(p->b, done_v), cl_iconst(p->b, CL_I8, 0));
			} else {
				u32 cc = reverse ? (is_sig ? CL_ICC_SGE : CL_ICC_UGE) : (is_sig ? CL_ICC_SLT : CL_ICC_ULT);
				cmp = cl_icmp(p->b, cc, cur, reverse ? lo : hi);
			}
			cb_emit_brif(p, cmp, body_blk, exit_blk);

			cb_start_block(p, body_blk);
			if (v0_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_scalar_value(cur, vt));
			if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cl_use_var(p->b, cnt), t_int));
			emit_store_lane(cl_use_var(p->b, cnt));
			{
				cbContextScopeGuard _body_ctx(p);
				cb_emit_stmt(p, stmt->RangeStmt.body);
			}
			if (!p->block_terminated) cb_emit_jump(p, step_blk);

			cb_start_block(p, step_blk);
			if (inclusive) {
				ClValue end_v = reread_hi ? cl_use_var(p->b, bound_v) : (reverse ? lo : hi);
				ClValue at_end = cl_icmp(p->b, CL_ICC_EQ, cur, end_v);
				cl_def_var(p->b, done_v, at_end);
			}
			ClValue next_i = reverse ? cl_isub(p->b, cur, cl_iconst(p->b, vcl, 1)) : cl_iadd(p->b, cur, cl_iconst(p->b, vcl, 1));
			cl_def_var(p->b, iv, next_i);
			cl_def_var(p->b, cnt, cl_iadd(p->b, cl_use_var(p->b, cnt), cl_iconst(p->b, CL_I64, 1)));
			cb_emit_jump(p, cond_blk);
		} else if (rexpr->tav.mode == Addressing_Type && is_type_enum(type_deref(rexpr->tav.type))) {
			Type *et = type_deref(rexpr->tav.type);
			Type *bet = base_type(et);
			Entity *v0_ent = (val0 != nullptr && !(val0->kind == Ast_Ident && val0->Ident.token.string == "_")) ? entity_of_node(val0) : nullptr;
			Entity *v1_ent = (val1 != nullptr && !(val1->kind == Ast_Ident && val1->Ident.token.string == "_")) ? entity_of_node(val1) : nullptr;
			cbLocal *v0_loc = v0_ent != nullptr ? cb_create_local(p, v0_ent, et) : nullptr;
			cbLocal *v1_loc = v1_ent != nullptr ? cb_create_local(p, v1_ent, t_int) : nullptr;
			isize nfields = bet->Enum.fields.count;
			if (nfields == 0) {
				cb_emit_jump(p, exit_blk);
			} else {
				u32 ecl = cb_scalar_cl_type(et);
				i64 esz = type_size_of(et);
				bool contiguous = (ecl != CL_VOID && esz > 0 && esz <= 8);
				u64 start_u64 = 0;
				if (contiguous) {
					ExactValue ev0 = exact_value_to_integer(bet->Enum.fields[0]->Constant.value);
					if (ev0.value_integer.sign != 0 || !big_int_can_be_represented_in_64_bits(&ev0.value_integer)) {
						contiguous = false;
					} else {
						start_u64 = big_int_to_u64(&ev0.value_integer);
						for (isize i = 1; i < nfields; i++) {
							ExactValue evi = exact_value_to_integer(bet->Enum.fields[i]->Constant.value);
							if (evi.value_integer.sign != 0 || !big_int_can_be_represented_in_64_bits(&evi.value_integer)) {
								contiguous = false;
								break;
							}
							u64 cur_u64 = big_int_to_u64(&evi.value_integer);
							u64 expected = start_u64 + cast(u64)i;
							if (expected < start_u64 || cur_u64 != expected) {
								contiguous = false;
								break;
							}
						}
					}
				}
				ClValue table_ptr = 0;
				if (!contiguous && v0_loc != nullptr && esz > 0) {
					i64 total_sz = nfields * esz;
					u8 *buf = gb_alloc_array(temporary_allocator(), u8, total_sz);
					gb_zero_size(buf, total_sz);
					for (isize i = 0; i < nfields; i++) {
						cb_exact_int_to_bytes(bet->Enum.fields[i]->Constant.value, buf + i * esz, esz);
					}
					ClDataId did = cb_intern_rodata_blob(p->gen, buf, total_sz, gb_max(1, type_align_of(et)), nullptr, 0, ".enum_vals.");
					ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
					table_ptr = cl_symbol_value(p->b, CL_I64, gv);
				}
				ClVar iv = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, iv, cl_iconst(p->b, CL_I64, 0));
				cb_emit_jump(p, cond_blk);
				cb_start_block(p, cond_blk);
				ClValue i_val = cl_use_var(p->b, iv);
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, i_val, cl_iconst(p->b, CL_I64, nfields)), body_blk, exit_blk);
				cb_start_block(p, body_blk);
				ClValue fi_val = reverse ? cl_isub(p->b, cl_iconst(p->b, CL_I64, nfields - 1), i_val) : i_val;
				if (v0_loc != nullptr) {
					if (contiguous) {
						ClValue v64 = cl_iadd(p->b, cl_iconst(p->b, CL_I64, cast(i64)start_u64), fi_val);
						ClValue ev = cb_coerce_int(p, v64, CL_I64, ecl, cb_is_signed_type(et));
						cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_scalar_value(ev, et));
					} else if (esz > 0) {
						ClValue ep = cl_iadd(p->b, table_ptr, cl_imul(p->b, fi_val, cl_iconst(p->b, CL_I64, esz)));
						cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_load_from_ptr(p, ep, et));
					}
				}
				if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(fi_val, t_int));
				emit_store_lane(i_val);
				{
					cbContextScopeGuard _body_ctx(p);
					cb_emit_stmt(p, stmt->RangeStmt.body);
				}
				if (!p->block_terminated) cb_emit_jump(p, step_blk);
				cb_start_block(p, step_blk);
				cl_def_var(p->b, iv, cl_iadd(p->b, i_val, cl_iconst(p->b, CL_I64, 1)));
				cb_emit_jump(p, cond_blk);
			}
		} else {
			// Array, slice, dynamic array, fixed-cap dynamic array, bit_set, map, or UTF-8 string iteration
			Type *bt = base_type(rexpr->tav.type);
			bool rexpr_is_ptr = (bt != nullptr && bt->kind == Type_Pointer);
			if (rexpr_is_ptr) {
				bt = base_type(bt->Pointer.elem);
			}
			if (bt != nullptr && bt->kind == Type_Map) {
				auto map_cell_ptr = [&](ClValue base, Type *elem_t, ClValue idx) -> ClValue {
					i64 cell_sz = 0, cell_len = 0;
					i64 elem_sz = type_size_of(elem_t);
					map_cell_size_and_len(elem_t, &cell_sz, &cell_len);
					if (cell_sz == cell_len * elem_sz) {
						return cl_iadd(p->b, base, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz)));
					}
					ClValue ci = 0, di = 0;
					if (is_power_of_two(cell_len)) {
						u64 log2_len = floor_log2(cast(u64)cell_len);
						ci = log2_len == 0 ? idx : cl_ushr(p->b, idx, cl_iconst(p->b, CL_I32, cast(i64)log2_len));
						di = cl_band(p->b, idx, cl_iconst(p->b, CL_I64, cell_len - 1));
					} else {
						ci = cl_udiv(p->b, idx, cl_iconst(p->b, CL_I64, cell_len));
						di = cl_urem(p->b, idx, cl_iconst(p->b, CL_I64, cell_len));
					}
					ClValue off = cl_iadd(p->b, cl_imul(p->b, ci, cl_iconst(p->b, CL_I64, cell_sz)),
					                            cl_imul(p->b, di, cl_iconst(p->b, CL_I64, elem_sz)));
					return cl_iadd(p->b, base, off);
				};
				ClValue mptr = rexpr_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, rexpr)) : cb_addr_to_ptr(p, cb_emit_addr(p, rexpr));
				ClVar iv = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, iv, cl_iconst(p->b, CL_I64, 0));
				bool v1_by_ref = false;
				Entity *k_ent = (val0 != nullptr && !(val0->kind == Ast_Ident && val0->Ident.token.string == "_")) ? entity_of_node(val0) : nullptr;
				Entity *v_ent = nullptr;
				if (val1 != nullptr) {
					if (val1->kind == Ast_UnaryExpr && val1->UnaryExpr.op.kind == Token_And) {
						v1_by_ref = true;
						v_ent = entity_of_node(val1->UnaryExpr.expr);
					} else if (!(val1->kind == Ast_Ident && val1->Ident.token.string == "_")) {
						v_ent = entity_of_node(val1);
					}
				}
				cbLocal *k_loc = k_ent != nullptr ? cb_create_local(p, k_ent, k_ent->type) : nullptr;
				cbLocal *v_loc = nullptr;
				if (v_ent != nullptr) {
					if (v1_by_ref) {
						v_loc = permanent_alloc_item<cbLocal>();
						v_loc->kind = cbLocal_Ref;
						v_loc->type = v_ent->type;
						v_loc->vars[0] = cl_declare_var(p->b, CL_I64);
						cl_def_var(p->b, v_loc->vars[0], cl_iconst(p->b, CL_I64, 0));
						map_set(&p->locals, v_ent, v_loc);
					} else {
						v_loc = cb_create_local(p, v_ent, v_ent->type);
					}
				}
				ClBlock non_nil_blk = cl_block_new(p->b);
				ClBlock hash_blk = cl_block_new(p->b);
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, mptr, cl_iconst(p->b, CL_I64, 0)), exit_blk, non_nil_blk);
				cb_start_block(p, non_nil_blk);
				cb_emit_jump(p, cond_blk);
				cb_start_block(p, cond_blk);
				ClValue cur = cl_use_var(p->b, iv);
				ClValue raw_data = cl_load(p->b, CL_I64, mptr, 0, CL_MEM_NORMAL);
				ClValue nz = cl_icmp(p->b, CL_ICC_NE, raw_data, cl_iconst(p->b, CL_I64, 0));
				ClValue log2_cap = cl_band(p->b, raw_data, cl_iconst(p->b, CL_I64, 63));
				ClValue cap_val = cl_select(p->b, nz, cl_ishl(p->b, cl_iconst(p->b, CL_I64, 1), log2_cap), cl_iconst(p->b, CL_I64, 0));
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, cur, cap_val), hash_blk, exit_blk);

				cb_start_block(p, hash_blk);
				ClValue ks = cl_band(p->b, raw_data, cl_iconst(p->b, CL_I64, ~63LL));
				ClValue vs = map_cell_ptr(ks, bt->Map.key, cap_val);
				ClValue hs = map_cell_ptr(vs, bt->Map.value, cap_val);
				ClValue h = cl_load(p->b, CL_I64, cl_iadd(p->b, hs, cl_imul(p->b, cur, cl_iconst(p->b, CL_I64, 8))), 0, CL_MEM_NORMAL);
				// map_hash_is_valid: non-zero and MSB (TOMBSTONE_MASK) clear <=> signed h > 0
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SGT, h, cl_iconst(p->b, CL_I64, 0)), body_blk, step_blk);

				cb_start_block(p, body_blk);
				if (k_loc != nullptr) {
					ClValue kp = map_cell_ptr(ks, bt->Map.key, cur);
					cb_store_addr(p, cb_local_to_addr(p, k_loc), cb_load_from_ptr(p, kp, bt->Map.key));
				}
				if (v_loc != nullptr) {
					ClValue vp = map_cell_ptr(vs, bt->Map.value, cur);
					if (v1_by_ref) cl_def_var(p->b, v_loc->vars[0], vp);
					else cb_store_addr(p, cb_local_to_addr(p, v_loc), cb_load_from_ptr(p, vp, bt->Map.value));
				}
				{
					cbContextScopeGuard _body_ctx(p);
					cb_emit_stmt(p, stmt->RangeStmt.body);
				}
				if (!p->block_terminated) cb_emit_jump(p, step_blk);

				cb_start_block(p, step_blk);
				cl_def_var(p->b, iv, cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, 1)));
				cb_emit_jump(p, cond_blk);
			} else if (bt != nullptr && (bt->kind == Type_BitSet || (bt->kind == Type_Pointer && base_type(bt->Pointer.elem)->kind == Type_BitSet))) {
				bool is_ptr = rexpr_is_ptr || (bt->kind == Type_Pointer);
				Type *bs = (bt->kind == Type_Pointer) ? base_type(bt->Pointer.elem) : bt;
				Type *elem_t = bs->BitSet.elem;
				u32 ecl = cb_scalar_cl_type(elem_t);
				cbLocal *v0_loc = (val0 != nullptr && entity_of_node(val0) != nullptr) ? cb_create_local(p, entity_of_node(val0), elem_t) : nullptr;
				cbLocal *v1_loc = (val1 != nullptr && entity_of_node(val1) != nullptr) ? cb_create_local(p, entity_of_node(val1), entity_of_node(val1)->type) : nullptr;
				ClVar cnt = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, cnt, cl_iconst(p->b, CL_I64, 0));
				i64 total_bits = bs->BitSet.upper - bs->BitSet.lower + 1;
				u32 bcl = cb_scalar_cl_type(bs);
				if (bcl != CL_VOID) {
					cbValue rv = cb_emit_expr(p, rexpr);
					ClValue sv = is_ptr ? cl_load(p->b, bcl, cb_as_scalar(p, rv), 0, CL_MEM_NORMAL) : cb_as_scalar(p, rv);
					u32 sv_cl = cl_value_type(p->b, sv);
					if (sv_cl != CL_VOID && sv_cl != bcl) sv = cb_coerce_int(p, sv, sv_cl, bcl, false);
					i64 wbits = cb_cl_type_size(bcl) * 8;
					if (total_bits > 0 && total_bits < wbits) {
						u64 lo_m = (total_bits >= 64) ? ~0ull : ((1ull << total_bits) - 1ull);
						u64 hi_m = (total_bits <= 64) ? 0ull : ((total_bits >= 128) ? ~0ull : ((1ull << (total_bits - 64)) - 1ull));
						ClValue mask = (bcl == CL_I128) ? cl_iconst128(p->b, lo_m, hi_m) : cl_iconst(p->b, bcl, cast(i64)lo_m);
						sv = cl_band(p->b, sv, mask);
					}
					ClVar bv = cl_declare_var(p->b, bcl);
					cl_def_var(p->b, bv, sv);
					cb_emit_jump(p, cond_blk);
					cb_start_block(p, cond_blk);
					ClValue cur = cl_use_var(p->b, bv);
					cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, cur, cl_iconst(p->b, bcl, 0)), body_blk, exit_blk);
					cb_start_block(p, body_blk);
					ClValue bit64 = 0;
					ClValue next_cur = 0;
					if (reverse) {
						ClValue lz = cl_clz(p->b, cur);
						ClValue lz64 = cb_coerce_int(p, lz, cl_value_type(p->b, lz), CL_I64, false);
						bit64 = cl_isub(p->b, cl_iconst(p->b, CL_I64, wbits - 1), lz64);
						ClValue sh = cl_ireduce(p->b, bcl == CL_I8 ? CL_I8 : CL_I32, bit64);
						next_cur = cl_band(p->b, cur, cl_bnot(p->b, cl_ishl(p->b, cl_iconst(p->b, bcl, 1), sh)));
					} else {
						ClValue bit = cl_ctz(p->b, cur);
						bit64 = cb_coerce_int(p, bit, cl_value_type(p->b, bit), CL_I64, false);
						next_cur = cl_band(p->b, cur, cl_isub(p->b, cur, cl_iconst(p->b, bcl, 1)));
					}
					ClValue elem_v = cl_iadd(p->b, bit64, cl_iconst(p->b, CL_I64, bs->BitSet.lower));
					if (v0_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_scalar_value(cb_coerce_int(p, elem_v, CL_I64, ecl, cb_is_signed_type(elem_t)), elem_t));
					if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cl_use_var(p->b, cnt), t_int));
					{
						cbContextScopeGuard _body_ctx(p);
						cb_emit_stmt(p, stmt->RangeStmt.body);
					}
					if (!p->block_terminated) cb_emit_jump(p, step_blk);
					cb_start_block(p, step_blk);
					cl_def_var(p->b, bv, next_cur);
					cl_def_var(p->b, cnt, cl_iadd(p->b, cl_use_var(p->b, cnt), cl_iconst(p->b, CL_I64, 1)));
					cb_emit_jump(p, cond_blk);
				} else {
					// Array-backed bit_set iteration (forward and #reverse)
					Type *ut = base_type(bs->BitSet.underlying);
					i64 wcount = ut->Array.count;
					Type *wt = ut->Array.elem;
					u32 wcl = cb_scalar_cl_type(wt);
					i64 wsz = type_size_of(wt);
					i64 wbits = wsz * 8;
					cbValue rv = cb_emit_expr(p, rexpr);
					ClValue base_ptr = is_ptr ? cb_as_scalar(p, rv) : cb_value_to_ptr(p, rv);
					ClVar wi_var = cl_declare_var(p->b, CL_I64);
					ClVar wb_var = cl_declare_var(p->b, wcl);
					cl_def_var(p->b, wi_var, cl_iconst(p->b, CL_I64, reverse ? wcount - 1 : 0));
					cl_def_var(p->b, wb_var, cl_iconst(p->b, wcl, 0));
					ClBlock word_hdr = cl_block_new(p->b);
					ClBlock word_load = cl_block_new(p->b);
					ClBlock word_next = cl_block_new(p->b);
					// Jump to word_hdr first to load word 0 (or last word)
					cb_emit_jump(p, word_hdr);
					cb_start_block(p, word_hdr);
					ClValue wi = cl_use_var(p->b, wi_var);
					ClValue w_ok = reverse
						? cl_icmp(p->b, CL_ICC_SGE, wi, cl_iconst(p->b, CL_I64, 0))
						: cl_icmp(p->b, CL_ICC_SLT, wi, cl_iconst(p->b, CL_I64, wcount));
					cb_emit_brif(p, w_ok, word_load, exit_blk);
					cb_start_block(p, word_load);
					ClValue wptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, wi, cl_iconst(p->b, CL_I64, wsz)));
					ClValue wval = cl_load(p->b, wcl, wptr, 0, CL_MEM_NORMAL);
					i64 rem_bits = total_bits - (wcount - 1) * wbits;
					if (rem_bits > 0 && rem_bits < wbits) {
						ClValue is_last = cl_icmp(p->b, CL_ICC_EQ, wi, cl_iconst(p->b, CL_I64, wcount - 1));
						u64 lo_m = (rem_bits >= 64) ? ~0ull : ((1ull << rem_bits) - 1ull);
						u64 hi_m = (rem_bits <= 64) ? 0ull : ((rem_bits >= 128) ? ~0ull : ((1ull << (rem_bits - 64)) - 1ull));
						ClValue mask = (wcl == CL_I128) ? cl_iconst128(p->b, lo_m, hi_m) : cl_iconst(p->b, wcl, cast(i64)lo_m);
						wval = cl_select(p->b, is_last, cl_band(p->b, wval, mask), wval);
					}
					cl_def_var(p->b, wb_var, wval);
					cb_emit_jump(p, cond_blk);
					cb_start_block(p, cond_blk);
					ClValue cur = cl_use_var(p->b, wb_var);
					cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, cur, cl_iconst(p->b, wcl, 0)), body_blk, word_next);
					cb_start_block(p, word_next);
					cl_def_var(p->b, wi_var, reverse ? cl_isub(p->b, wi, cl_iconst(p->b, CL_I64, 1)) : cl_iadd(p->b, wi, cl_iconst(p->b, CL_I64, 1)));
					cb_emit_jump(p, word_hdr);
					cb_start_block(p, body_blk);
					ClValue bit64 = 0;
					ClValue next_cur = 0;
					if (reverse) {
						ClValue lz = cl_clz(p->b, cur);
						ClValue lz64 = cb_coerce_int(p, lz, cl_value_type(p->b, lz), CL_I64, false);
						bit64 = cl_isub(p->b, cl_iconst(p->b, CL_I64, wbits - 1), lz64);
						ClValue sh = cl_ireduce(p->b, wcl == CL_I8 ? CL_I8 : CL_I32, bit64);
						next_cur = cl_band(p->b, cur, cl_bnot(p->b, cl_ishl(p->b, cl_iconst(p->b, wcl, 1), sh)));
					} else {
						ClValue bit = cl_ctz(p->b, cur);
						bit64 = cb_coerce_int(p, bit, cl_value_type(p->b, bit), CL_I64, false);
						next_cur = cl_band(p->b, cur, cl_isub(p->b, cur, cl_iconst(p->b, wcl, 1)));
					}
					ClValue elem_v = cl_iadd(p->b, cl_iadd(p->b, bit64, cl_imul(p->b, wi, cl_iconst(p->b, CL_I64, wbits))), cl_iconst(p->b, CL_I64, bs->BitSet.lower));
					if (v0_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_scalar_value(cb_coerce_int(p, elem_v, CL_I64, ecl, cb_is_signed_type(elem_t)), elem_t));
					if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cl_use_var(p->b, cnt), t_int));
					{
						cbContextScopeGuard _body_ctx(p);
						cb_emit_stmt(p, stmt->RangeStmt.body);
					}
					if (!p->block_terminated) cb_emit_jump(p, step_blk);
					cb_start_block(p, step_blk);
					cl_def_var(p->b, wb_var, next_cur);
					cl_def_var(p->b, cnt, cl_iadd(p->b, cl_use_var(p->b, cnt), cl_iconst(p->b, CL_I64, 1)));
					cb_emit_jump(p, cond_blk);
				}
			} else if (rexpr->kind == Ast_CallExpr && rexpr->tav.type != nullptr &&
			           base_type(rexpr->tav.type)->kind == Type_Tuple &&
			           base_type(rexpr->tav.type)->Tuple.variables.count >= 2 &&
			           cb_is_bool_type(base_type(rexpr->tav.type)->Tuple.variables[base_type(rexpr->tav.type)->Tuple.variables.count - 1]->type)) {
				// Iterator `for a, b in iter_call(...)` where iter_call returns (a, b, ..., ok: bool)
				Type *tt = base_type(rexpr->tav.type);
				isize nout = tt->Tuple.variables.count - 1;
				Array<cbLocal *> out_locs = {};
				array_init(&out_locs, temporary_allocator());
				for (isize i = 0; i < nout && i < vals.count; i++) {
					Ast *vnode = vals[i];
					Entity *ve = (vnode != nullptr && !(vnode->kind == Ast_Ident && vnode->Ident.token.string == "_")) ? entity_of_node(vnode) : nullptr;
					array_add(&out_locs, ve != nullptr ? cb_create_local(p, ve, ve->type) : cast(cbLocal *)nullptr);
				}
				// step_blk loops straight back to cond_blk so iter_call is invoked each iteration
				lt.continue_block = cond_blk;
				p->loops[p->loops.count - 1].continue_block = cond_blk;
				cb_emit_jump(p, cond_blk);
				cb_start_block(p, cond_blk);
				cbValue rv = cb_emit_expr(p, rexpr);
				Array<cbValue> parts = {};
				array_init(&parts, temporary_allocator());
				if (rv.kind == cbVal_Scalars) {
					isize li = 0;
					for (isize i = 0; i < tt->Tuple.variables.count; i++) {
						Type *et = tt->Tuple.variables[i]->type;
						cbFlatType eft = cb_flatten_type(et);
						if (eft.count == 0) array_add(&parts, cb_empty_value(et));
						else if (eft.count == 1) array_add(&parts, cb_scalar_value(rv.scalars.vals[li++], et));
						else {
							cbValue sv = {};
							sv.kind = cbVal_Scalars;
							sv.type = et;
							sv.scalars.count = eft.count;
							for (isize j = 0; j < eft.count; j++) sv.scalars.vals[j] = rv.scalars.vals[li++];
							array_add(&parts, sv);
						}
					}
				} else if (rv.kind == cbVal_Addr) {
					i64 off = 0;
					for (isize i = 0; i < tt->Tuple.variables.count; i++) {
						Type *et = tt->Tuple.variables[i]->type;
						i64 ea = gb_max(1, type_align_of(et));
						off = align_formula_isize(off, ea);
						array_add(&parts, cb_load_from_ptr(p, off == 0 ? rv.addr : cl_iadd(p->b, rv.addr, cl_iconst(p->b, CL_I64, off)), et));
						off += type_size_of(et);
					}
				}
				ClValue ok_flag = parts.count > nout ? cb_ensure_i1_bool(p, cb_as_scalar(p, parts[nout]), t_bool) : cl_iconst(p->b, CL_I8, 0);
				cb_emit_brif(p, ok_flag, body_blk, exit_blk);
				cb_start_block(p, body_blk);
				for (isize i = 0; i < out_locs.count && i < parts.count; i++) {
					if (out_locs[i] != nullptr) cb_store_addr(p, cb_local_to_addr(p, out_locs[i]), parts[i]);
				}
				{
					cbContextScopeGuard _body_ctx(p);
					cb_emit_stmt(p, stmt->RangeStmt.body);
				}
				if (!p->block_terminated) cb_emit_jump(p, cond_blk);
			} else if (bt != nullptr && bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
				isize nf = soa_field_count(bt);
				ClValue sp = rexpr_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, rexpr)) : cb_addr_to_ptr(p, cb_emit_addr(p, rexpr));
				ClValue count_val = (bt->Struct.soa_kind == StructSoa_Fixed)
					? cl_iconst(p->b, CL_I64, bt->Struct.soa_count)
					: cl_load(p->b, CL_I64, cl_iadd(p->b, sp, cl_iconst(p->b, CL_I64, type_offset_of(bt, nf))), 0, CL_MEM_NORMAL);
				ClVar iv = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, iv, reverse ? cl_isub(p->b, count_val, cl_iconst(p->b, CL_I64, 1)) : cl_iconst(p->b, CL_I64, 0));
				bool v0_by_ref = false;
				Entity *v0_ent = nullptr;
				if (val0 != nullptr) {
					if (val0->kind == Ast_UnaryExpr && val0->UnaryExpr.op.kind == Token_And) {
						v0_by_ref = true;
						v0_ent = entity_of_node(val0->UnaryExpr.expr);
					} else if (!(val0->kind == Ast_Ident && val0->Ident.token.string == "_")) {
						v0_ent = entity_of_node(val0);
					}
				}
				Entity *v1_ent = (val1 != nullptr && !(val1->kind == Ast_Ident && val1->Ident.token.string == "_")) ? entity_of_node(val1) : nullptr;
				cbLocal *v0_loc = nullptr;
				if (v0_ent != nullptr) {
					if (v0_by_ref && base_type(v0_ent->type)->kind != Type_SoaPointer) {
						v0_loc = permanent_alloc_item<cbLocal>();
						v0_loc->kind = cbLocal_SoaRef;
						v0_loc->type = bt->Struct.soa_elem;
						v0_loc->soa_struct_type = bt;
						v0_loc->vars[0] = cl_declare_var(p->b, CL_I64);
						v0_loc->vars[1] = cl_declare_var(p->b, CL_I64);
						cl_def_var(p->b, v0_loc->vars[0], cl_iconst(p->b, CL_I64, 0));
						cl_def_var(p->b, v0_loc->vars[1], cl_iconst(p->b, CL_I64, 0));
						map_set(&p->locals, v0_ent, v0_loc);
					} else {
						v0_loc = cb_create_local(p, v0_ent, v0_ent->type);
					}
				}
				cbLocal *v1_loc = v1_ent != nullptr ? cb_create_local(p, v1_ent, t_int) : nullptr;
				cb_emit_jump(p, cond_blk);
				cb_start_block(p, cond_blk);
				ClValue cur = cl_use_var(p->b, iv);
				ClValue cmp = reverse ? cl_icmp(p->b, CL_ICC_SGE, cur, cl_iconst(p->b, CL_I64, 0)) : cl_icmp(p->b, CL_ICC_SLT, cur, count_val);
				cb_emit_brif(p, cmp, body_blk, exit_blk);
				cb_start_block(p, body_blk);
				if (v0_loc != nullptr) {
					if (v0_loc->kind == cbLocal_SoaRef) {
						cl_def_var(p->b, v0_loc->vars[0], sp);
						cl_def_var(p->b, v0_loc->vars[1], cur);
					} else if (v0_by_ref) {
						cbValue spv = {};
						spv.kind = cbVal_Scalars;
						spv.type = v0_ent->type;
						spv.scalars.count = 2;
						spv.scalars.vals[0] = sp;
						spv.scalars.vals[1] = cur;
						cb_store_addr(p, cb_local_to_addr(p, v0_loc), spv);
					} else {
						cbAddr ea = {};
						ea.kind = cbAddr_SoaElem;
						ea.type = bt->Struct.soa_elem;
						ea.ptr = sp;
						ea.soa_idx = cur;
						ea.soa_struct_type = bt;
						cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_load_addr(p, ea));
					}
				}
				if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cur, t_int));
				emit_store_lane(cur);
				{
					cbContextScopeGuard _body_ctx(p);
					cb_emit_stmt(p, stmt->RangeStmt.body);
				}
				if (!p->block_terminated) cb_emit_jump(p, step_blk);
				cb_start_block(p, step_blk);
				cl_def_var(p->b, iv, reverse ? cl_isub(p->b, cur, cl_iconst(p->b, CL_I64, 1)) : cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, 1)));
				cb_emit_jump(p, cond_blk);
			} else if (bt != nullptr && bt->kind == Type_Basic && is_type_string(bt) && !is_type_cstring(bt) && !is_type_cstring16(bt)) {
				bool is16 = (bt->Basic.kind == Basic_string16);
				cbValue sv = cb_emit_expr(p, rexpr);
				if (rexpr_is_ptr) {
					ClValue sp = cb_as_scalar(p, sv);
					ClBlock non_nil_str = cl_block_new(p->b);
					cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, sp, cl_iconst(p->b, CL_I64, 0)), exit_blk, non_nil_str);
					cb_start_block(p, non_nil_str);
					sv = cb_load_from_ptr(p, sp, default_type(bt));
				} else if (sv.kind == cbVal_Addr) {
					sv = cb_load_from_ptr(p, sv.addr, default_type(bt));
				}
				ClValue sptr = sv.scalars.vals[0];
				ClValue slen = sv.scalars.vals[1];
				ClVar offv = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, offv, reverse ? slen : cl_iconst(p->b, CL_I64, 0));
				cbLocal *v0_loc = (val0 != nullptr && entity_of_node(val0) != nullptr) ? cb_create_local(p, entity_of_node(val0), t_rune) : nullptr;
				cbLocal *v1_loc = (val1 != nullptr && entity_of_node(val1) != nullptr) ? cb_create_local(p, entity_of_node(val1), entity_of_node(val1)->type) : nullptr;
				Entity *dec_proc = cb_find_runtime_proc(p->gen,
					is16 ? (reverse ? "string16_decode_last_rune" : "string16_decode_rune")
					     : (reverse ? "string_decode_last_rune" : "string_decode_rune"));
				ClVar next_off = cl_declare_var(p->b, CL_I64);
				cl_def_var(p->b, next_off, cl_iconst(p->b, CL_I64, 0));
				cb_emit_jump(p, cond_blk);
				cb_start_block(p, cond_blk);
				ClValue off = cl_use_var(p->b, offv);
				ClValue has_more = reverse ? cl_icmp(p->b, CL_ICC_SGT, off, cl_iconst(p->b, CL_I64, 0)) : cl_icmp(p->b, CL_ICC_SLT, off, slen);
				cb_emit_brif(p, has_more, body_blk, exit_blk);
				cb_start_block(p, body_blk);
				ClValue r_val = cl_iconst(p->b, CL_I32, 0);
				ClValue w_val = cl_iconst(p->b, CL_I64, 1);
				if (dec_proc != nullptr) {
					ClFuncRef dref = cb_import_proc(p, dec_proc);
					ClValue byte_off = is16 ? cl_imul(p->b, off, cl_iconst(p->b, CL_I64, 2)) : off;
					ClValue sub_ptr = reverse ? sptr : cl_iadd(p->b, sptr, byte_off);
					ClValue sub_len = reverse ? off : cl_isub(p->b, slen, off);
					ClValue dargs[2] = {sub_ptr, sub_len};
					ClValue dres[2] = {};
					cl_call(p->b, dref, dargs, 2, dres, 2);
					r_val = dres[0];
					w_val = dres[1];
				}
				ClValue cur_idx = reverse ? cl_isub(p->b, off, w_val) : off;
				cl_def_var(p->b, next_off, reverse ? cur_idx : cl_iadd(p->b, off, w_val));
				if (v0_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_scalar_value(r_val, t_rune));
				if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cur_idx, t_int));
				{
					cbContextScopeGuard _body_ctx(p);
					cb_emit_stmt(p, stmt->RangeStmt.body);
				}
				if (!p->block_terminated) cb_emit_jump(p, step_blk);
				cb_start_block(p, step_blk);
				cl_def_var(p->b, offv, cl_use_var(p->b, next_off));
				cb_emit_jump(p, cond_blk);
			} else if (bt != nullptr && bt->kind == Type_Tuple) {
				// Iterator-call range loop: `for v0[, v1] in iter()` where last tuple element is bool `ok`.
				isize n_fields = bt->Tuple.variables.count;
				if (n_fields < 1) {
					cb_errorf(p->gen, "cranelift: empty tuple in range iterator");
				} else {
					Type *t0 = n_fields >= 2 ? bt->Tuple.variables[0]->type : nullptr;
					Type *t1 = n_fields >= 3 ? bt->Tuple.variables[1]->type : nullptr;
					Type *ok_t = bt->Tuple.variables[n_fields - 1]->type;
					Entity *v0_ent = val0 != nullptr ? entity_of_node(val0) : nullptr;
					Entity *v1_ent = val1 != nullptr ? entity_of_node(val1) : nullptr;
					cbLocal *v0_loc = (v0_ent != nullptr && t0 != nullptr) ? cb_create_local(p, v0_ent, v0_ent->type) : nullptr;
					cbLocal *v1_loc = (v1_ent != nullptr && t1 != nullptr) ? cb_create_local(p, v1_ent, v1_ent->type) : nullptr;

					cb_emit_jump(p, cond_blk);
					cb_start_block(p, cond_blk);
					cbValue tv = cb_emit_expr(p, rexpr);
					cbValue field_vals[CB_MAX_SROA_LEAVES] = {};
					if (tv.kind == cbVal_Scalars) {
						isize li = 0;
						for (isize i = 0; i < n_fields && i < CB_MAX_SROA_LEAVES; i++) {
							Type *ft = bt->Tuple.variables[i]->type;
							cbFlatType fft = cb_flatten_type(ft);
							if (fft.count == 0) {
								field_vals[i] = cb_empty_value(ft);
							} else if (fft.count == 1) {
								field_vals[i] = cb_scalar_value(tv.scalars.vals[li++], ft);
							} else {
								field_vals[i].kind = cbVal_Scalars;
								field_vals[i].type = ft;
								field_vals[i].scalars.count = fft.count;
								for (isize j = 0; j < fft.count; j++) {
									field_vals[i].scalars.vals[j] = tv.scalars.vals[li++];
								}
							}
						}
					} else {
						ClValue tptr = cb_value_to_ptr(p, tv);
						for (isize i = 0; i < n_fields && i < CB_MAX_SROA_LEAVES; i++) {
							Type *ft = bt->Tuple.variables[i]->type;
							i64 foff = type_offset_of(bt, i);
							ClValue fp = foff == 0 ? tptr : cl_iadd(p->b, tptr, cl_iconst(p->b, CL_I64, foff));
							field_vals[i] = cb_load_from_ptr(p, fp, ft);
						}
					}
					ClValue ok_b = cb_ensure_i1_bool(p, cb_as_scalar(p, field_vals[n_fields - 1]), ok_t);
					cb_emit_brif(p, ok_b, body_blk, exit_blk);

					cb_start_block(p, body_blk);
					if (v0_loc != nullptr && n_fields >= 2) {
						cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_emit_convert(p, field_vals[0], v0_ent->type));
					}
					if (v1_loc != nullptr && n_fields >= 3) {
						cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_emit_convert(p, field_vals[1], v1_ent->type));
					}
					{
						cbContextScopeGuard _body_ctx(p);
						cb_emit_stmt(p, stmt->RangeStmt.body);
					}
					if (!p->block_terminated) cb_emit_jump(p, step_blk);

					cb_start_block(p, step_blk);
					cb_emit_jump(p, cond_blk);
				}
			} else {
			ClValue data_ptr = cl_iconst(p->b, CL_I64, 0);
			ClValue count_val = cl_iconst(p->b, CL_I64, 0);
			Type *elem_t = t_u8;
			i64 enum_idx_offset = 0;
			cbAddr soa_arr_addr = {};
			bool is_soa_split_arr = false;
			bool array_may_be_nil = false;
			ClValue dyn_arr_ptr = 0;
			i64 dyn_len_off = 0;
			bool is_live_dyn_len = false;
			bool is_live_dyn_data = false;
			if (bt != nullptr && bt->kind == Type_Array) {
				elem_t = bt->Array.elem;
				count_val = cl_iconst(p->b, CL_I64, bt->Array.count);
				if (!rexpr_is_ptr) {
					cbAddr ra = cb_emit_addr(p, rexpr);
					if (ra.kind == cbAddr_SoaElem) {
						soa_arr_addr = ra;
						is_soa_split_arr = true;
					} else {
						data_ptr = cb_addr_to_ptr(p, ra);
						array_may_be_nil = true;
					}
				} else {
					data_ptr = cb_as_scalar(p, cb_emit_expr(p, rexpr));
					array_may_be_nil = true;
				}
			} else if (bt != nullptr && bt->kind == Type_EnumeratedArray) {
				elem_t = bt->EnumeratedArray.elem;
				data_ptr = rexpr_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, rexpr)) : cb_addr_to_ptr(p, cb_emit_addr(p, rexpr));
				count_val = cl_iconst(p->b, CL_I64, bt->EnumeratedArray.count);
				if (bt->EnumeratedArray.min_value != nullptr) {
					enum_idx_offset = exact_value_to_i64(*bt->EnumeratedArray.min_value);
				}
				array_may_be_nil = true;
			} else if (bt != nullptr && bt->kind == Type_Slice) {
				elem_t = bt->Slice.elem;
				cbValue sv = cb_emit_expr(p, rexpr);
				if (rexpr_is_ptr) {
					ClValue sp = cb_as_scalar(p, sv);
					ClBlock non_nil_sl = cl_block_new(p->b);
					cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, sp, cl_iconst(p->b, CL_I64, 0)), exit_blk, non_nil_sl);
					cb_start_block(p, non_nil_sl);
					sv = cb_load_from_ptr(p, sp, bt);
				} else if (sv.kind == cbVal_Addr) {
					sv = cb_load_from_ptr(p, sv.addr, bt);
				}
				data_ptr = sv.scalars.vals[0];
				count_val = sv.scalars.vals[1];
			} else if (bt != nullptr && bt->kind == Type_DynamicArray) {
				elem_t = bt->DynamicArray.elem;
				ClValue ap = rexpr_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, rexpr)) : cb_addr_to_ptr(p, cb_emit_addr(p, rexpr));
				ClBlock non_nil_da = cl_block_new(p->b);
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, ap, cl_iconst(p->b, CL_I64, 0)), exit_blk, non_nil_da);
				cb_start_block(p, non_nil_da);
				dyn_arr_ptr = ap;
				dyn_len_off = 8;
				is_live_dyn_len = true;
				is_live_dyn_data = true;
				count_val = cl_load(p->b, CL_I64, ap, 8, CL_MEM_NORMAL);
			} else if (bt != nullptr && bt->kind == Type_FixedCapacityDynamicArray) {
				elem_t = bt->FixedCapacityDynamicArray.elem;
				ClValue ap = rexpr_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, rexpr)) : cb_addr_to_ptr(p, cb_emit_addr(p, rexpr));
				ClBlock non_nil_fc = cl_block_new(p->b);
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, ap, cl_iconst(p->b, CL_I64, 0)), exit_blk, non_nil_fc);
				cb_start_block(p, non_nil_fc);
				dyn_arr_ptr = ap;
				dyn_len_off = type_offset_of(bt, 1);
				is_live_dyn_len = true;
				is_live_dyn_data = false;
				data_ptr = ap;
				count_val = cl_load(p->b, CL_I64, ap, cast(i32)dyn_len_off, CL_MEM_NORMAL);
			} else {
				cb_errorf(p->gen, "cranelift: unsupported range expression type kind %d", bt != nullptr ? cast(int)bt->kind : -1);
			}
			i64 esz = type_size_of(elem_t);
			bool has_unroll_tail_trunc = (stmt->RangeStmt.unroll_args.count > 0 && unroll_n > 1 && unroll_tail == OdinUnrollTail_None);
			if (has_unroll_tail_trunc) {
				if (build_context.no_bounds_check || p->no_bounds_check_depth > 0) {
					ClValue rem = cl_urem(p->b, count_val, cl_iconst(p->b, CL_I64, unroll_n));
					count_val = cl_isub(p->b, count_val, rem);
				} else {
					emit_unroll_tail_check(count_val);
				}
			}
			ClVar iv = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, iv, reverse ? cl_isub(p->b, count_val, cl_iconst(p->b, CL_I64, 1)) : cl_iconst(p->b, CL_I64, 0));

			bool by_ref = false;
			Entity *v0_ent = nullptr;
			if (val0 != nullptr) {
				if (val0->kind == Ast_UnaryExpr && val0->UnaryExpr.op.kind == Token_And) {
					by_ref = true;
					v0_ent = entity_of_node(val0->UnaryExpr.expr);
				} else {
					v0_ent = entity_of_node(val0);
				}
			}
			cbLocal *v0_loc = nullptr;
			if (v0_ent != nullptr) {
				if (by_ref) {
					v0_loc = permanent_alloc_item<cbLocal>();
					v0_loc->kind = cbLocal_Ref;
					v0_loc->type = v0_ent->type;
					v0_loc->vars[0] = cl_declare_var(p->b, CL_I64);
					cl_def_var(p->b, v0_loc->vars[0], cl_iconst(p->b, CL_I64, 0));
					map_set(&p->locals, v0_ent, v0_loc);
				} else {
					v0_loc = cb_create_local(p, v0_ent, v0_ent->type);
				}
			}
			cbLocal *v1_loc = (val1 != nullptr && entity_of_node(val1) != nullptr) ? cb_create_local(p, entity_of_node(val1), entity_of_node(val1)->type) : nullptr;

			cb_emit_jump(p, cond_blk);
			cb_start_block(p, cond_blk);
			ClValue cur = cl_use_var(p->b, iv);
			ClValue loop_count = (!reverse && is_live_dyn_len && !has_unroll_tail_trunc)
				? cl_load(p->b, CL_I64, dyn_arr_ptr, cast(i32)dyn_len_off, CL_MEM_NORMAL)
				: count_val;
			ClValue cmp = reverse
				? cl_icmp(p->b, CL_ICC_SGE, cur, cl_iconst(p->b, CL_I64, 0))
				: cl_icmp(p->b, CL_ICC_SLT, cur, loop_count);
			cb_emit_brif(p, cmp, body_blk, exit_blk);

			cb_start_block(p, body_blk);
			ClValue ep = 0;
			if (is_soa_split_arr) {
				Type *soa_t = base_type(soa_arr_addr.soa_struct_type);
				for (i64 k = 0; k < bt->Array.count; k++) {
					ClValue kp = cb_soa_col_elem_ptr(p, soa_t, soa_arr_addr.ptr, soa_arr_addr.soa_col_offset + cast(i32)k, soa_arr_addr.soa_idx, elem_t);
					ep = (k == 0) ? kp : cl_select(p->b, cl_icmp(p->b, CL_ICC_EQ, cur, cl_iconst(p->b, CL_I64, k)), kp, ep);
				}
			} else {
				ClValue cur_data = is_live_dyn_data ? cl_load(p->b, CL_I64, dyn_arr_ptr, 0, CL_MEM_NORMAL) : data_ptr;
				ep = cl_iadd(p->b, cur_data, cl_imul(p->b, cur, cl_iconst(p->b, CL_I64, esz)));
			}
			if (v0_loc != nullptr) {
				if (by_ref) {
					cl_def_var(p->b, v0_loc->vars[0], ep);
				} else if (array_may_be_nil) {
					ClBlock load_blk = cl_block_new(p->b);
					ClBlock zero_blk = cl_block_new(p->b);
					ClBlock elem_done = cl_block_new(p->b);
					cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, data_ptr, cl_iconst(p->b, CL_I64, 0)), zero_blk, load_blk);
					cb_start_block(p, load_blk);
					cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_load_from_ptr(p, ep, elem_t));
					cb_emit_jump(p, elem_done);
					cb_start_block(p, zero_blk);
					cb_zero_addr(p, cb_local_to_addr(p, v0_loc));
					cb_emit_jump(p, elem_done);
					cb_start_block(p, elem_done);
				} else {
					cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_load_from_ptr(p, ep, elem_t));
				}
			}
			if (v1_loc != nullptr) {
				ClValue idx_val = (enum_idx_offset != 0) ? cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, enum_idx_offset)) : cur;
				cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_emit_convert(p, cb_scalar_value(idx_val, t_i64), v1_loc->type));
			}
			emit_store_lane(cur);
			{
				cbContextScopeGuard _body_ctx(p);
				cb_emit_stmt(p, stmt->RangeStmt.body);
			}
			if (!p->block_terminated) cb_emit_jump(p, step_blk);

			cb_start_block(p, step_blk);
			cl_def_var(p->b, iv, reverse ? cl_isub(p->b, cur, cl_iconst(p->b, CL_I64, 1)) : cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, 1)));
			cb_emit_jump(p, cond_blk);
			}
		}

		cb_start_block(p, exit_blk);
		array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_SwitchStmt: {
		cbContextScopeGuard _switch_ctx(p);
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		if (stmt->SwitchStmt.init != nullptr) cb_emit_stmt(p, stmt->SwitchStmt.init);
		bool has_tag = stmt->SwitchStmt.tag != nullptr;
		cbValue tag_val = has_tag ? cb_emit_expr(p, stmt->SwitchStmt.tag) : cb_empty_value(t_bool);
		Ast *body = stmt->SwitchStmt.body;
		Slice<Ast *> clauses = body->BlockStmt.stmts;

		ClBlock exit_blk = cl_block_new(p->b);
		cbLoopTarget lt = {};
		lt.label_node = stmt->SwitchStmt.label;
		lt.label_name = stmt->SwitchStmt.label != nullptr ? stmt->SwitchStmt.label->Ident.token.string : str_lit("");
		lt.break_block = exit_blk;
		lt.continue_block = 0;
		lt.defer_depth = p->defers.count;
		lt.inline_depth = p->inline_frames.count;
		array_add(&p->loops, lt);

		isize nclauses = clauses.count;
		ClBlock *case_blks = gb_alloc_array(temporary_allocator(), ClBlock, gb_max(1, nclauses));
		isize default_idx = -1;
		for (isize i = 0; i < nclauses; i++) {
			case_blks[i] = cl_block_new(p->b);
			if (clauses[i]->CaseClause.list.count == 0) default_idx = i;
		}
		ClBlock default_blk = default_idx >= 0 ? case_blks[default_idx] : exit_blk;

		// Try jump table for dense integer switches
		bool used_jt = false;
		if (has_tag && cb_is_int_type(tag_val.type) && nclauses >= 3) {
			bool all_const = true;
			i64 min_v = 0x7fffffffffffffffLL, max_v = -0x7fffffffffffffffLL - 1;
			for (isize i = 0; i < nclauses; i++) {
				for (Ast *ce : clauses[i]->CaseClause.list) {
					if (ce->tav.mode != Addressing_Constant || ce->tav.value().kind != ExactValue_Integer) {
						all_const = false;
						break;
					}
					i64 v = exact_value_to_i64(ce->tav.value());
					if (v < min_v) min_v = v;
					if (v > max_v) max_v = v;
				}
				if (!all_const) break;
			}
			i64 span = max_v - min_v + 1;
			if (all_const && span > 0 && span <= 256) {
				ClBlock *jt_targets = gb_alloc_array(temporary_allocator(), ClBlock, span);
				for (i64 k = 0; k < span; k++) jt_targets[k] = default_blk;
				for (isize i = 0; i < nclauses; i++) {
					for (Ast *ce : clauses[i]->CaseClause.list) {
						i64 v = exact_value_to_i64(ce->tav.value());
						jt_targets[v - min_v] = case_blks[i];
					}
				}
				ClValue tv = cb_value_to_i64(p, tag_val);
				ClValue shifted = cl_isub(p->b, tv, cl_iconst(p->b, CL_I64, min_v));
				ClValue in_range = cl_icmp(p->b, CL_ICC_ULT, shifted, cl_iconst(p->b, CL_I64, span));
				ClBlock jt_blk = cl_block_new(p->b);
				cb_emit_brif(p, in_range, jt_blk, default_blk);
				cb_start_block(p, jt_blk);
				cl_br_table(p->b, cl_ireduce(p->b, CL_I32, shifted), default_blk, jt_targets, cast(size_t)span);
				p->block_terminated = true;
				used_jt = true;
			}
		}

		if (!used_jt) {
			for (isize i = 0; i < nclauses; i++) {
				Ast *cc = clauses[i];
				if (cc->CaseClause.list.count == 0) continue;
				for (Ast *ce : cc->CaseClause.list) {
					ClValue match = 0;
					if (!has_tag) {
						cbValue cv = cb_emit_expr(p, ce);
						match = cb_ensure_i1_bool(p, cb_as_scalar(p, cv), cv.type);
					} else if (ce->kind == Ast_BinaryExpr && (ce->BinaryExpr.op.kind == Token_RangeFull || ce->BinaryExpr.op.kind == Token_RangeHalf)) {
						bool incl = ce->BinaryExpr.op.kind == Token_RangeFull;
						cbValue lo = cb_emit_convert(p, cb_emit_expr(p, ce->BinaryExpr.left, tag_val.type), tag_val.type);
						cbValue hi = cb_emit_convert(p, cb_emit_expr(p, ce->BinaryExpr.right, tag_val.type), tag_val.type);
						ClValue c1 = cb_as_scalar(p, cb_emit_binary_op(p, Token_GtEq, tag_val, lo, t_bool));
						ClValue c2 = cb_as_scalar(p, cb_emit_binary_op(p, incl ? Token_LtEq : Token_Lt, tag_val, hi, t_bool));
						match = cl_band(p->b, c1, c2);
					} else {
						cbValue cv = cb_emit_convert(p, cb_emit_expr(p, ce, tag_val.type), tag_val.type);
						match = cb_as_scalar(p, cb_emit_binary_op(p, Token_CmpEq, tag_val, cv, t_bool));
					}
					ClBlock next_chk = cl_block_new(p->b);
					cb_emit_brif(p, match, case_blks[i], next_chk);
					cb_start_block(p, next_chk);
				}
			}
			cb_emit_jump(p, default_blk);
		}

		for (isize i = 0; i < nclauses; i++) {
			cb_start_block(p, case_blks[i]);
			cbContextScopeGuard _case_ctx(p);
			p->scope_depth++;
			isize case_depth = p->scope_depth;
			Slice<Ast *> cstmts = clauses[i]->CaseClause.stmts;
			bool fell_through = false;
			for (Ast *cs : cstmts) {
				if (cs->kind == Ast_BranchStmt && cs->BranchStmt.token.kind == Token_fallthrough) {
					cb_pop_defers_to_scope(p, case_depth);
					if (i + 1 < nclauses) {
						cb_emit_jump(p, case_blks[i + 1]);
						fell_through = true;
					}
					break;
				}
				cb_emit_stmt(p, cs);
				if (p->block_terminated) break;
			}
			cb_pop_defers_to_scope(p, case_depth);
			p->scope_depth--;
			if (!fell_through && !p->block_terminated) {
				cb_emit_jump(p, exit_blk);
			}
		}

		cb_start_block(p, exit_blk);
		array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_TypeSwitchStmt: {
		cbContextScopeGuard _tswitch_ctx(p);
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		Ast *tag_stmt = stmt->TypeSwitchStmt.tag;
		Ast *lhs_node = unparen_expr(tag_stmt->AssignStmt.lhs[0]);
		Ast *rhs_node = tag_stmt->AssignStmt.rhs[0];
		bool is_addr = (lhs_node->kind == Ast_UnaryExpr && lhs_node->UnaryExpr.op.kind == Token_And);

		cbValue parent = {};
		ClValue parent_ptr = 0;
		if (is_addr && !is_type_pointer(rhs_node->tav.type)) {
			cbAddr addr = cb_emit_addr(p, rhs_node);
			parent = cb_load_addr(p, addr);
			parent_ptr = (addr.kind == cbAddr_Mem) ? addr.ptr : cb_value_to_ptr(p, parent);
		} else {
			parent = cb_emit_expr(p, rhs_node);
			parent_ptr = is_type_pointer(parent.type) ? cb_as_scalar(p, parent) : cb_value_to_ptr(p, parent);
		}
		Type *parent_deref = type_deref(parent.type);
		Type *pbt = base_type(parent_deref);
		bool is_any = (pbt != nullptr && pbt->kind == Type_Basic && pbt->Basic.kind == Basic_any);

		ClValue tag_val = 0;
		ClValue data_ptr = parent_ptr;
		if (is_any) {
			data_ptr = cl_load(p->b, CL_I64, parent_ptr, 0, CL_MEM_NORMAL);
			tag_val  = cl_load(p->b, CL_I64, parent_ptr, 8, CL_MEM_NORMAL);
		} else if (pbt != nullptr && pbt->kind == Type_Union) {
			cbValue loaded_u = cb_load_from_ptr(p, parent_ptr, parent_deref);
			tag_val = cb_emit_union_tag_load(p, loaded_u, pbt);
		}

		Ast *body = stmt->TypeSwitchStmt.body;
		Slice<Ast *> clauses = body->BlockStmt.stmts;
		ClBlock exit_blk = cl_block_new(p->b);
		cbLoopTarget lt = {};
		lt.label_node = stmt->TypeSwitchStmt.label;
		lt.label_name = stmt->TypeSwitchStmt.label != nullptr ? stmt->TypeSwitchStmt.label->Ident.token.string : str_lit("");
		lt.break_block = exit_blk;
		lt.defer_depth = p->defers.count;
		lt.inline_depth = p->inline_frames.count;
		array_add(&p->loops, lt);

		isize nclauses = clauses.count;
		ClBlock *case_blks = gb_alloc_array(temporary_allocator(), ClBlock, gb_max(1, nclauses));
		isize default_idx = -1;
		for (isize i = 0; i < nclauses; i++) {
			case_blks[i] = cl_block_new(p->b);
			if (clauses[i]->CaseClause.list.count == 0) default_idx = i;
		}
		ClBlock default_blk = default_idx >= 0 ? case_blks[default_idx] : exit_blk;

		for (isize i = 0; i < nclauses; i++) {
			Ast *cc = clauses[i];
			if (cc->CaseClause.list.count == 0) continue;
			for (Ast *te : cc->CaseClause.list) {
				ClValue match = cl_iconst(p->b, CL_I8, 0);
				if (te->tav.mode == Addressing_Value && is_type_untyped_nil(te->tav.type)) {
					match = cl_icmp(p->b, CL_ICC_EQ, tag_val, cl_iconst(p->b, CL_I64, 0));
				} else {
					Type *case_t = te->tav.type;
					if (is_any) {
						u64 h = type_hash_canonical_type(default_type(case_t));
						match = cl_icmp(p->b, CL_ICC_EQ, tag_val, cl_iconst(p->b, CL_I64, cast(i64)h));
					} else if (pbt != nullptr && pbt->kind == Type_Union) {
						if (is_type_union_maybe_pointer(pbt)) {
							match = cl_icmp(p->b, CL_ICC_NE, tag_val, cl_iconst(p->b, CL_I64, 0));
						} else {
							i64 tidx = cb_union_variant_index(pbt, case_t);
							match = cl_icmp(p->b, CL_ICC_EQ, tag_val, cl_iconst(p->b, CL_I64, tidx));
						}
					}
				}
				ClBlock next_chk = cl_block_new(p->b);
				cb_emit_brif(p, match, case_blks[i], next_chk);
				cb_start_block(p, next_chk);
			}
		}
		cb_emit_jump(p, default_blk);

		for (isize i = 0; i < nclauses; i++) {
			cb_start_block(p, case_blks[i]);
			cbContextScopeGuard _case_ctx(p);
			Ast *cc = clauses[i];
			Entity *ce = implicit_entity_of_node(cc);
			if (ce == nullptr) ce = cc->CaseClause.implicit_entity;
			if (ce != nullptr && ce->kind == Entity_Variable) {
				bool single_type = (cc->CaseClause.list.count == 1);
				bool by_ref = (is_addr || (ce->flags & EntityFlag_Value) == 0);
				if (by_ref && single_type && !is_type_untyped_nil(cc->CaseClause.list[0]->tav.type)) {
					cbLocal *loc = permanent_alloc_item<cbLocal>();
					loc->kind = cbLocal_Ref;
					loc->type = ce->type;
					loc->vars[0] = cl_declare_var(p->b, CL_I64);
					cl_def_var(p->b, loc->vars[0], data_ptr);
					map_set(&p->locals, ce, loc);
				} else if (by_ref) {
					cbLocal *loc = permanent_alloc_item<cbLocal>();
					loc->kind = cbLocal_Ref;
					loc->type = ce->type;
					loc->vars[0] = cl_declare_var(p->b, CL_I64);
					cl_def_var(p->b, loc->vars[0], parent_ptr);
					map_set(&p->locals, ce, loc);
				} else if (single_type && !is_type_untyped_nil(cc->CaseClause.list[0]->tav.type)) {
					cbLocal *loc = cb_create_local(p, ce, ce->type);
					cb_store_addr(p, cb_local_to_addr(p, loc), cb_load_from_ptr(p, data_ptr, ce->type));
				} else {
					cbLocal *loc = cb_create_local(p, ce, ce->type);
					cb_store_addr(p, cb_local_to_addr(p, loc), cb_load_from_ptr(p, parent_ptr, ce->type));
				}
			}
			p->scope_depth++;
			isize case_depth = p->scope_depth;
			for (Ast *cs : cc->CaseClause.stmts) {
				cb_emit_stmt(p, cs);
				if (p->block_terminated) break;
			}
			cb_pop_defers_to_scope(p, case_depth);
			p->scope_depth--;
			if (!p->block_terminated) cb_emit_jump(p, exit_blk);
		}

		cb_start_block(p, exit_blk);
		array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_WithStmt: {
		if (stmt->WithStmt.body == nullptr) {
			cb_emit_stmt(p, stmt->WithStmt.opener);
			break;
		}
		cbContextScopeGuard _with_ctx(p);
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		bool has_label = (stmt->WithStmt.label != nullptr);
		ClBlock label_exit = 0;
		if (has_label) {
			label_exit = cl_block_new(p->b);
			cbLoopTarget lt = {};
			lt.label_node = stmt->WithStmt.label;
			lt.label_name = stmt->WithStmt.label->Ident.token.string;
			lt.break_block = label_exit;
			lt.defer_depth = p->defers.count;
			lt.inline_depth = p->inline_frames.count;
			lt.label_only = true;
			array_add(&p->loops, lt);
		}
		cb_emit_stmt(p, stmt->WithStmt.opener);
		cb_emit_stmt(p, stmt->WithStmt.body);
		cb_pop_defers_to_scope(p, my_depth);
		if (has_label) {
			if (!p->block_terminated) cb_emit_jump(p, label_exit);
			cb_start_block(p, label_exit);
			array_pop(&p->loops);
		}
		p->scope_depth--;
		break;
	}

	case Ast_BranchStmt: {
		TokenKind tk = stmt->BranchStmt.token.kind;
		cbLoopTarget *lt = cb_find_loop_target(p, stmt->BranchStmt.label, tk == Token_continue);
		if (lt == nullptr) {
			cb_errorf(p->gen, "cranelift: unresolved branch target");
			return;
		}
		cb_emit_defers(p, lt->defer_depth, ast_token(stmt).pos);
		if (tk == Token_break) cb_emit_jump(p, lt->break_block);
		else if (tk == Token_continue) cb_emit_jump(p, lt->continue_block);
		break;
	}

	case Ast_ReturnStmt: {
		bool in_inline = p->inline_frames.count > 0;
		Type *ret_type = in_inline ? p->inline_frames[p->inline_frames.count - 1].ret_type : base_type(p->type)->Proc.results;
		isize defer_floor = in_inline ? p->inline_frames[p->inline_frames.count - 1].defer_depth : 0;

		cbValue ret_val = cb_empty_value(ret_type);
		Array<cbLocal *> *nres = in_inline ? &p->inline_frames[p->inline_frames.count - 1].named_results : &p->named_results;
		bool use_sret_direct = (!in_inline && p->sig.has_sret && ret_type != nullptr && !cb_is_zero_sized(ret_type));

		// Match Odin/LLVM semantics: evaluate return values and assign explicit returns into
		// named return locals BEFORE running defers, then return the already-evaluated values
		// (defers observe the returned values in named locals, but mutating a local in a defer
		// does not alter the captured return value).
		if (nres->count > 0) {
			if (stmt->ReturnStmt.results.count > 0) {
				Type **lhs_types = gb_alloc_array(temporary_allocator(), Type *, nres->count);
				bool *empty_ret = gb_alloc_array(temporary_allocator(), bool, nres->count);
				for (isize i = 0; i < nres->count; i++) {
					lhs_types[i] = (*nres)[i]->type;
					empty_ret[i] = false;
				}
				Array<cbValue> rhs_vals = {};
				array_init(&rhs_vals, temporary_allocator());
				if (stmt->ReturnStmt.results.count == nres->count) {
					for (isize i = 0; i < stmt->ReturnStmt.results.count; i++) {
						if (cb_is_empty_comp_lit_for_type(stmt->ReturnStmt.results[i], lhs_types[i])) {
							empty_ret[i] = true;
							array_add(&rhs_vals, cb_empty_value(lhs_types[i]));
							continue;
						}
						cbValue rv = cb_emit_expr(p, stmt->ReturnStmt.results[i], lhs_types[i]);
						bool later_may_mutate = false;
						for (isize k = i + 1; k < stmt->ReturnStmt.results.count; k++) {
							if (cb_expr_may_have_side_effects(stmt->ReturnStmt.results[k])) {
								later_may_mutate = true;
								break;
							}
						}
						if (later_may_mutate && rv.kind == cbVal_Addr && rv.type != nullptr) {
							i64 sz = type_size_of(rv.type);
							i64 al = gb_max(1, type_align_of(rv.type));
							if (sz > 0) {
								ClStackSlot tmp = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
								ClValue tmp_ptr = cl_stack_addr(p->b, CL_I64, tmp, 0);
								cb_emit_memcpy(p, tmp_ptr, rv.addr, sz, al, al);
								rv.addr = tmp_ptr;
							}
						}
						array_add(&rhs_vals, rv);
					}
				} else {
					cb_unpack_multi_assign_rhs(p, stmt->ReturnStmt.results, &rhs_vals, nres->count, lhs_types);
				}
				for (isize i = 0; i < nres->count && i < rhs_vals.count; i++) {
					if (empty_ret[i]) {
						cb_zero_addr(p, cb_local_to_addr(p, (*nres)[i]));
						continue;
					}
					cbValue cv = cb_emit_convert(p, rhs_vals[i], (*nres)[i]->type);
					cb_store_addr(p, cb_local_to_addr(p, (*nres)[i]), cv);
				}
			}
			ret_val = cb_pack_named_results(p, ret_type, nres, use_sret_direct ? &p->sret_ptr : nullptr);
		} else if (stmt->ReturnStmt.results.count > 0) {
			ret_val = cb_build_tuple_value(p, stmt->ReturnStmt.results, ret_type, use_sret_direct ? &p->sret_ptr : nullptr);
		}

		if (in_inline) {
			cbInlineFrame &fr = p->inline_frames[p->inline_frames.count - 1];
			if (fr.ret_local != nullptr) {
				cb_store_addr(p, cb_local_to_addr(p, fr.ret_local), ret_val);
			}
			cb_emit_defers(p, defer_floor, ast_token(stmt).pos);
			cb_emit_jump(p, fr.return_block);
		} else if (use_sret_direct) {
			if (!(ret_val.kind == cbVal_Addr && ret_val.addr == p->sret_ptr)) {
				cb_store_to_ptr(p, p->sret_ptr, ret_val, ret_type);
			}
			cb_emit_defers(p, defer_floor, ast_token(stmt).pos);
			if (!p->block_terminated) {
				cb_emit_alloca_cleanup(p);
				cl_return(p->b, nullptr, 0);
				p->block_terminated = true;
			}
		} else {
			if (p->defers.count > defer_floor && ret_val.kind == cbVal_Addr && ret_val.type != nullptr && !cb_is_zero_sized(ret_val.type)) {
				i64 sz = gb_max(1, type_size_of(ret_val.type));
				i64 al = gb_max(1, type_align_of(ret_val.type));
				ClValue snap = cb_alloc_temp_ptr(p, sz, al);
				cb_emit_memcpy(p, snap, ret_val.addr, sz, al, al);
				ret_val.addr = snap;
			}
			cb_emit_defers(p, defer_floor, ast_token(stmt).pos);
			cb_emit_return_values(p, ret_val);
		}
		break;
	}

	case Ast_UsingStmt:
		break;

	default:
		cb_errorf(p->gen, "cranelift: unsupported statement kind %d (%.*s)", cast(int)stmt->kind, LIT(ast_strings[stmt->kind]));
		break;
	}
}
