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

gb_internal void cb_emit_defers(cbProcedure *p, isize to_defer_depth) {
	isize saved_count = p->defers.count;
	for (isize i = saved_count - 1; i >= to_defer_depth; i--) {
		cbDefer d = p->defers[i];
		cb_emit_stmt(p, d.stmt);
	}
}

gb_internal void cb_pop_defers_to_scope(cbProcedure *p, isize scope_depth) {
	while (p->defers.count > 0 && p->defers[p->defers.count - 1].scope_depth >= scope_depth) {
		cbDefer d = array_pop(&p->defers);
		if (!p->block_terminated) {
			cb_emit_stmt(p, d.stmt);
		}
	}
}

gb_internal void cb_emit_return_values(cbProcedure *p, cbValue val) {
	if (p->block_terminated) return;
	if (p->sig.ret.kind == cbAbi_Ignore) {
		cl_return(p->b, nullptr, 0);
		p->block_terminated = true;
		return;
	}
	if (p->sig.has_sret) {
		cb_store_to_ptr(p, p->sret_ptr, val, p->sig.ret.type);
		cl_return(p->b, nullptr, 0);
		p->block_terminated = true;
		return;
	}
	Array<ClValue> rvals = {};
	array_init(&rvals, temporary_allocator());
	cb_pack_value_for_abi(p, val, p->sig.ret, &rvals);
	cl_return(p->b, rvals.data, cast(size_t)rvals.count);
	p->block_terminated = true;
}

gb_internal cbValue cb_build_tuple_value(cbProcedure *p, Slice<Ast *> exprs, Type *ret_type) {
	Type *bt = ret_type != nullptr ? base_type(ret_type) : nullptr;
	if (exprs.count == 1) {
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
			if (vft.count == 1) {
				out.scalars.vals[li++] = cb_as_scalar(p, v);
			} else if (v.kind == cbVal_Scalars) {
				for (isize j = 0; j < vft.count; j++) out.scalars.vals[li++] = v.scalars.vals[j];
			}
		}
		return out;
	}
	// Stack-backed tuple return
	i64 sz = gb_max(1, type_size_of(ret_type));
	i64 al = gb_max(1, type_align_of(ret_type));
	ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
	ClValue ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
	i64 off = 0;
	for (isize i = 0; i < exprs.count && i < bt->Tuple.variables.count; i++) {
		Type *vt = bt->Tuple.variables[i]->type;
		i64 va = gb_max(1, type_align_of(vt));
		off = align_formula_isize(off, va);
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
		array_add(out, cb_emit_expr(p, rhs[i], hint));
	}
}

gb_internal cbLoopTarget *cb_find_loop_target(cbProcedure *p, Ast *label) {
	isize min_idx = p->inline_frames.count > 0 ? p->inline_frames[p->inline_frames.count - 1].loop_depth : 0;
	if (label == nullptr) {
		if (p->loops.count > min_idx) {
			return &p->loops[p->loops.count - 1];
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

	switch (stmt->kind) {
	case Ast_EmptyStmt:
	case Ast_ImportDecl:
	case Ast_ForeignImportDecl:
	case Ast_ForeignBlockDecl:
		break;

	case Ast_WhenStmt:
		if (stmt->WhenStmt.is_cond_determined) {
			cb_emit_stmt(p, stmt->WhenStmt.determined_cond ? stmt->WhenStmt.body : stmt->WhenStmt.else_stmt);
		}
		break;

	case Ast_BlockStmt: {
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		for (Ast *s : stmt->BlockStmt.stmts) {
			cb_emit_stmt(p, s);
			if (p->block_terminated) break;
		}
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_ExprStmt:
		(void)cb_emit_expr(p, stmt->ExprStmt.expr);
		break;

	case Ast_DeferStmt: {
		cbDefer d = {stmt->DeferStmt.stmt, p->scope_depth, p->inline_frames.count};
		array_add(&p->defers, d);
		break;
	}

	case Ast_ValueDecl: {
		if (!stmt->ValueDecl.is_mutable) break;
		Slice<Ast *> names = stmt->ValueDecl.names;
		Slice<Ast *> vals = stmt->ValueDecl.values;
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
		Array<cbValue> rhs_vals = {};
		array_init(&rhs_vals, temporary_allocator());
		cb_unpack_multi_assign_rhs(p, vals, &rhs_vals, names.count, lhs_types);
		for (isize i = 0; i < names.count; i++) {
			Ast *nm = names[i];
			if (nm->kind == Ast_Ident && nm->Ident.token.string == "_") continue;
			Entity *e = entity_of_node(nm);
			if (e == nullptr || e->kind != Entity_Variable) continue;
			cbLocal *loc = cb_create_local(p, e, e->type);
			if (i < rhs_vals.count) {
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

		if (op == Token_Eq) {
			// Evaluate ALL RHS values before writing any LHS (handles swaps: a, b = b, a!).
			Type **lhs_types = gb_alloc_array(temporary_allocator(), Type *, gb_max(1, lhs.count));
			for (isize i = 0; i < lhs.count; i++) lhs_types[i] = lhs[i]->tav.type;
			Array<cbValue> rhs_vals = {};
			array_init(&rhs_vals, temporary_allocator());
			cb_unpack_multi_assign_rhs(p, rhs, &rhs_vals, lhs.count, lhs_types);

			// Compute all non-blank LHS addresses before storing so aliasing doesn't interfere.
			Array<cbAddr> lhs_addrs = {};
			array_init(&lhs_addrs, temporary_allocator());
			for (isize i = 0; i < lhs.count; i++) {
				if (lhs[i]->kind == Ast_Ident && lhs[i]->Ident.token.string == "_") {
					cbAddr blank = {};
					array_add(&lhs_addrs, blank);
				} else {
					array_add(&lhs_addrs, cb_emit_addr(p, lhs[i]));
				}
			}
			for (isize i = 0; i < lhs.count && i < rhs_vals.count; i++) {
				if (lhs_addrs[i].kind == cbAddr_Invalid) continue;
				cbValue rv = cb_emit_convert(p, rhs_vals[i], lhs_addrs[i].type);
				cb_store_addr(p, lhs_addrs[i], rv);
			}
		} else {
			// Compound assignment: +=, -=, *=, /=, etc.
			cbAddr dst = cb_emit_addr(p, lhs[0]);
			cbValue lv = cb_load_addr(p, dst);
			cbValue rv = cb_emit_expr(p, rhs[0]);
			cbValue res = cb_emit_binary_op(p, op, lv, rv, dst.type);
			cb_store_addr(p, dst, cb_emit_convert(p, res, dst.type));
		}
		break;
	}

	case Ast_IfStmt: {
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		if (stmt->IfStmt.init != nullptr) cb_emit_stmt(p, stmt->IfStmt.init);
		cbValue cv = cb_emit_expr(p, stmt->IfStmt.cond);
		ClValue cond = cb_ensure_i1_bool(p, cb_as_scalar(p, cv), cv.type);
		ClBlock then_blk = cl_block_new(p->b);
		ClBlock else_blk = stmt->IfStmt.else_stmt != nullptr ? cl_block_new(p->b) : 0;
		ClBlock end_blk = cl_block_new(p->b);
		cb_emit_brif(p, cond, then_blk, stmt->IfStmt.else_stmt != nullptr ? else_blk : end_blk);
		cb_start_block(p, then_blk);
		cb_emit_stmt(p, stmt->IfStmt.body);
		if (!p->block_terminated) cb_emit_jump(p, end_blk);
		if (stmt->IfStmt.else_stmt != nullptr) {
			cb_start_block(p, else_blk);
			cb_emit_stmt(p, stmt->IfStmt.else_stmt);
			if (!p->block_terminated) cb_emit_jump(p, end_blk);
		}
		cb_start_block(p, end_blk);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_ForStmt: {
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
		cb_emit_stmt(p, stmt->ForStmt.body);
		if (!p->block_terminated) cb_emit_jump(p, post_blk);
		cb_start_block(p, post_blk);
		if (stmt->ForStmt.post != nullptr) cb_emit_stmt(p, stmt->ForStmt.post);
		if (!p->block_terminated) cb_emit_jump(p, cond_blk);
		cb_start_block(p, exit_blk);
		array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_RangeStmt: {
		p->scope_depth++;
		isize my_depth = p->scope_depth;
		if (stmt->RangeStmt.init != nullptr) cb_emit_stmt(p, stmt->RangeStmt.init);
		Ast *rexpr = unparen_expr(stmt->RangeStmt.expr);
		bool reverse = stmt->RangeStmt.reverse;
		Slice<Ast *> vals = stmt->RangeStmt.vals;
		Ast *val0 = vals.count >= 1 ? vals[0] : nullptr;
		Ast *val1 = vals.count >= 2 ? vals[1] : nullptr;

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
			ClValue lo = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, rexpr->BinaryExpr.left, vt), vt));
			ClValue hi = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, rexpr->BinaryExpr.right, vt), vt));
			ClVar iv = cl_declare_var(p->b, vcl);
			cl_def_var(p->b, iv, reverse ? (inclusive ? hi : cl_isub(p->b, hi, cl_iconst(p->b, vcl, 1))) : lo);

			cbLocal *v0_loc = (val0 != nullptr && entity_of_node(val0) != nullptr) ? cb_create_local(p, entity_of_node(val0), vt) : nullptr;
			cbLocal *v1_loc = (val1 != nullptr && entity_of_node(val1) != nullptr) ? cb_create_local(p, entity_of_node(val1), t_int) : nullptr;
			ClVar cnt = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, cnt, cl_iconst(p->b, CL_I64, 0));

			cb_emit_jump(p, cond_blk);
			cb_start_block(p, cond_blk);
			ClValue cur = cl_use_var(p->b, iv);
			u32 cc = reverse ? (is_sig ? CL_ICC_SGE : CL_ICC_UGE)
			                 : (inclusive ? (is_sig ? CL_ICC_SLE : CL_ICC_ULE) : (is_sig ? CL_ICC_SLT : CL_ICC_ULT));
			ClValue cmp = cl_icmp(p->b, cc, cur, reverse ? lo : hi);
			cb_emit_brif(p, cmp, body_blk, exit_blk);

			cb_start_block(p, body_blk);
			if (v0_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_scalar_value(cur, vt));
			if (v1_loc != nullptr) cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cl_use_var(p->b, cnt), t_int));
			cb_emit_stmt(p, stmt->RangeStmt.body);
			if (!p->block_terminated) cb_emit_jump(p, step_blk);

			cb_start_block(p, step_blk);
			ClValue next_i = reverse ? cl_isub(p->b, cur, cl_iconst(p->b, vcl, 1)) : cl_iadd(p->b, cur, cl_iconst(p->b, vcl, 1));
			cl_def_var(p->b, iv, next_i);
			cl_def_var(p->b, cnt, cl_iadd(p->b, cl_use_var(p->b, cnt), cl_iconst(p->b, CL_I64, 1)));
			cb_emit_jump(p, cond_blk);
		} else {
			// Array, slice, or string iteration
			Type *bt = base_type(rexpr->tav.type);
			ClValue data_ptr = 0;
			ClValue count_val = 0;
			Type *elem_t = t_u8;
			if (bt->kind == Type_Array) {
				elem_t = bt->Array.elem;
				data_ptr = cb_addr_to_ptr(p, cb_emit_addr(p, rexpr));
				count_val = cl_iconst(p->b, CL_I64, bt->Array.count);
			} else if (bt->kind == Type_Slice) {
				elem_t = bt->Slice.elem;
				cbValue sv = cb_emit_expr(p, rexpr);
				data_ptr = sv.scalars.vals[0];
				count_val = sv.scalars.vals[1];
			} else if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string) {
				elem_t = t_u8;
				cbValue sv = cb_emit_expr(p, rexpr);
				data_ptr = sv.scalars.vals[0];
				count_val = sv.scalars.vals[1];
			}
			i64 esz = type_size_of(elem_t);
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
			cbLocal *v1_loc = (val1 != nullptr && entity_of_node(val1) != nullptr) ? cb_create_local(p, entity_of_node(val1), t_int) : nullptr;

			cb_emit_jump(p, cond_blk);
			cb_start_block(p, cond_blk);
			ClValue cur = cl_use_var(p->b, iv);
			ClValue cmp = reverse
				? cl_icmp(p->b, CL_ICC_SGE, cur, cl_iconst(p->b, CL_I64, 0))
				: cl_icmp(p->b, CL_ICC_SLT, cur, count_val);
			cb_emit_brif(p, cmp, body_blk, exit_blk);

			cb_start_block(p, body_blk);
			ClValue ep = cl_iadd(p->b, data_ptr, cl_imul(p->b, cur, cl_iconst(p->b, CL_I64, esz)));
			if (v0_loc != nullptr) {
				if (by_ref) {
					cl_def_var(p->b, v0_loc->vars[0], ep);
				} else {
					cb_store_addr(p, cb_local_to_addr(p, v0_loc), cb_load_from_ptr(p, ep, elem_t));
				}
			}
			if (v1_loc != nullptr) {
				cb_store_addr(p, cb_local_to_addr(p, v1_loc), cb_scalar_value(cur, t_int));
			}
			cb_emit_stmt(p, stmt->RangeStmt.body);
			if (!p->block_terminated) cb_emit_jump(p, step_blk);

			cb_start_block(p, step_blk);
			cl_def_var(p->b, iv, reverse ? cl_isub(p->b, cur, cl_iconst(p->b, CL_I64, 1)) : cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, 1)));
			cb_emit_jump(p, cond_blk);
		}

		cb_start_block(p, exit_blk);
		array_pop(&p->loops);
		cb_pop_defers_to_scope(p, my_depth);
		p->scope_depth--;
		break;
	}

	case Ast_SwitchStmt: {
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
				u32 tcl = cb_scalar_cl_type(tag_val.type);
				ClValue tv = cb_coerce_int(p, cb_as_scalar(p, tag_val), tcl, CL_I64, cb_is_signed_type(tag_val.type));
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
			Slice<Ast *> cstmts = clauses[i]->CaseClause.stmts;
			bool fell_through = false;
			for (Ast *cs : cstmts) {
				if (cs->kind == Ast_BranchStmt && cs->BranchStmt.token.kind == Token_fallthrough) {
					if (i + 1 < nclauses) {
						cb_emit_jump(p, case_blks[i + 1]);
						fell_through = true;
					}
					break;
				}
				cb_emit_stmt(p, cs);
				if (p->block_terminated) break;
			}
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

	case Ast_BranchStmt: {
		TokenKind tk = stmt->BranchStmt.token.kind;
		cbLoopTarget *lt = cb_find_loop_target(p, stmt->BranchStmt.label);
		if (lt == nullptr) {
			cb_errorf(p->gen, "cranelift: unresolved branch target");
			return;
		}
		cb_emit_defers(p, lt->defer_depth);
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
		if (stmt->ReturnStmt.results.count > 0) {
			ret_val = cb_build_tuple_value(p, stmt->ReturnStmt.results, ret_type);
		} else if (nres->count > 0) {
			// Naked return: pack named result locals
			cbFlatType ft = cb_flatten_type(ret_type);
			if (nres->count == 1) {
				ret_val = cb_load_addr(p, cb_local_to_addr(p, (*nres)[0]));
			} else if (ft.ok) {
				ret_val.kind = cbVal_Scalars;
				ret_val.type = ret_type;
				ret_val.scalars.count = ft.count;
				isize li = 0;
				for (cbLocal *nl : *nres) {
					cbValue lv = cb_load_addr(p, cb_local_to_addr(p, nl));
					if (lv.kind == cbVal_Scalar) ret_val.scalars.vals[li++] = lv.scalar;
					else if (lv.kind == cbVal_Scalars) {
						for (isize j = 0; j < lv.scalars.count; j++) ret_val.scalars.vals[li++] = lv.scalars.vals[j];
					}
				}
			}
		}

		if (in_inline) {
			cbInlineFrame &fr = p->inline_frames[p->inline_frames.count - 1];
			if (fr.ret_local != nullptr) {
				cb_store_addr(p, cb_local_to_addr(p, fr.ret_local), ret_val);
			}
			cb_emit_defers(p, defer_floor);
			cb_emit_jump(p, fr.return_block);
		} else {
			cb_emit_defers(p, defer_floor);
			cb_emit_return_values(p, ret_val);
		}
		break;
	}

	default:
		cb_errorf(p->gen, "cranelift: unsupported statement kind %d (%.*s)", cast(int)stmt->kind, LIT(ast_strings[stmt->kind]));
		break;
	}
}
