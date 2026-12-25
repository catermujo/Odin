gb_internal Entity *cb_unwrap_addr_entity(Ast *expr) {
	while (expr != nullptr) {
		if (expr->kind == Ast_ParenExpr) {
			expr = expr->ParenExpr.expr;
		} else if (expr->kind == Ast_Ident) {
			return entity_of_node(expr);
		} else if (expr->kind == Ast_SelectorExpr) {
			expr = expr->SelectorExpr.expr;
		} else if (expr->kind == Ast_IndexExpr) {
			expr = expr->IndexExpr.expr;
		} else if (expr->kind == Ast_TypeAssertion) {
			expr = expr->TypeAssertion.expr;
		} else {
			break;
		}
	}
	return nullptr;
}

gb_internal bool cb_is_context_root(Ast *expr) {
	while (expr != nullptr) {
		if (expr->kind == Ast_ParenExpr) {
			expr = expr->ParenExpr.expr;
		} else if (expr->kind == Ast_SelectorExpr) {
			expr = expr->SelectorExpr.expr;
		} else if (expr->kind == Ast_IndexExpr) {
			expr = expr->IndexExpr.expr;
		} else if (expr->kind == Ast_Implicit && expr->Implicit.kind == Token_context) {
			return true;
		} else {
			break;
		}
	}
	return false;
}

gb_internal void cb_mark_addr_taken(cbProcedure *p, Ast *expr) {
	Entity *e = cb_unwrap_addr_entity(expr);
	while (e != nullptr && e->kind == Entity_Variable && (e->flags & EntityFlag_Using) != 0 && e->using_parent != nullptr) {
		e = e->using_parent;
	}
	if (e != nullptr && e->kind == Entity_Variable && !e->Variable.is_global && (e->flags & EntityFlag_Static) == 0) {
		ptr_set_update(&p->addr_taken, e);
	}
}

gb_internal bool cb_is_dyn_alloca_call(Ast *node) {
	if (node == nullptr || node->kind != Ast_CallExpr || node->CallExpr.args.count != 2) return false;
	Ast *pe = unparen_expr(node->CallExpr.proc);
	Entity *ce = entity_of_node(pe);
	if (ce == nullptr || ce->kind != Entity_Builtin || ce->Builtin.id != BuiltinProc_alloca) return false;
	Ast *sz_ast = node->CallExpr.args[0];
	Ast *al_ast = node->CallExpr.args[1];
	bool const_sz = (sz_ast != nullptr && sz_ast->tav.mode == Addressing_Constant);
	bool const_al = (al_ast != nullptr && al_ast->tav.mode == Addressing_Constant);
	return !(const_sz && const_al);
}

gb_internal bool cb_ast_has_dyn_alloca(Ast *node) {
	if (node == nullptr) return false;
	switch (node->kind) {
	case Ast_UnaryExpr:
		return cb_ast_has_dyn_alloca(node->UnaryExpr.expr);
	case Ast_SliceExpr:
		return cb_ast_has_dyn_alloca(node->SliceExpr.expr) ||
		       cb_ast_has_dyn_alloca(node->SliceExpr.low) ||
		       cb_ast_has_dyn_alloca(node->SliceExpr.high);
	case Ast_IndexExpr:
		return cb_ast_has_dyn_alloca(node->IndexExpr.expr) ||
		       cb_ast_has_dyn_alloca(node->IndexExpr.index);
	case Ast_MatrixIndexExpr:
		return cb_ast_has_dyn_alloca(node->MatrixIndexExpr.expr) ||
		       cb_ast_has_dyn_alloca(node->MatrixIndexExpr.row_index) ||
		       cb_ast_has_dyn_alloca(node->MatrixIndexExpr.column_index);
	case Ast_TypeSwitchStmt:
		return cb_ast_has_dyn_alloca(node->TypeSwitchStmt.tag) ||
		       cb_ast_has_dyn_alloca(node->TypeSwitchStmt.body);
	case Ast_RangeStmt:
		return cb_ast_has_dyn_alloca(node->RangeStmt.init) ||
		       cb_ast_has_dyn_alloca(node->RangeStmt.expr) ||
		       cb_ast_has_dyn_alloca(node->RangeStmt.body);
	case Ast_BlockStmt:
		for (Ast *s : node->BlockStmt.stmts) {
			if (cb_ast_has_dyn_alloca(s)) return true;
		}
		return false;
	case Ast_IfStmt:
		return cb_ast_has_dyn_alloca(node->IfStmt.init) ||
		       cb_ast_has_dyn_alloca(node->IfStmt.cond) ||
		       cb_ast_has_dyn_alloca(node->IfStmt.body) ||
		       cb_ast_has_dyn_alloca(node->IfStmt.else_stmt);
	case Ast_ForStmt:
		return cb_ast_has_dyn_alloca(node->ForStmt.init) ||
		       cb_ast_has_dyn_alloca(node->ForStmt.cond) ||
		       cb_ast_has_dyn_alloca(node->ForStmt.post) ||
		       cb_ast_has_dyn_alloca(node->ForStmt.body);
	case Ast_SwitchStmt:
		return cb_ast_has_dyn_alloca(node->SwitchStmt.init) ||
		       cb_ast_has_dyn_alloca(node->SwitchStmt.tag) ||
		       cb_ast_has_dyn_alloca(node->SwitchStmt.body);
	case Ast_CaseClause:
		for (Ast *e : node->CaseClause.list) {
			if (cb_ast_has_dyn_alloca(e)) return true;
		}
		for (Ast *s : node->CaseClause.stmts) {
			if (cb_ast_has_dyn_alloca(s)) return true;
		}
		return false;
	case Ast_ValueDecl:
		for (Ast *v : node->ValueDecl.values) {
			if (cb_ast_has_dyn_alloca(v)) return true;
		}
		return false;
	case Ast_AssignStmt:
		for (Ast *l : node->AssignStmt.lhs) {
			if (cb_ast_has_dyn_alloca(l)) return true;
		}
		for (Ast *r : node->AssignStmt.rhs) {
			if (cb_ast_has_dyn_alloca(r)) return true;
		}
		return false;
	case Ast_ReturnStmt:
		for (Ast *r : node->ReturnStmt.results) {
			if (cb_ast_has_dyn_alloca(r)) return true;
		}
		return false;
	case Ast_ExprStmt:
		return cb_ast_has_dyn_alloca(node->ExprStmt.expr);
	case Ast_DeferStmt:
		return cb_ast_has_dyn_alloca(node->DeferStmt.stmt);
	case Ast_BinaryExpr:
		return cb_ast_has_dyn_alloca(node->BinaryExpr.left) ||
		       cb_ast_has_dyn_alloca(node->BinaryExpr.right);
	case Ast_ParenExpr:
		return cb_ast_has_dyn_alloca(node->ParenExpr.expr);
	case Ast_SelectorExpr:
		return cb_ast_has_dyn_alloca(node->SelectorExpr.expr);
	case Ast_SelectorCallExpr:
		return cb_ast_has_dyn_alloca(node->SelectorCallExpr.expr) ||
		       cb_ast_has_dyn_alloca(node->SelectorCallExpr.call);
	case Ast_DerefExpr:
		return cb_ast_has_dyn_alloca(node->DerefExpr.expr);
	case Ast_CallExpr:
		if (cb_is_dyn_alloca_call(node)) return true;
		if (cb_ast_has_dyn_alloca(node->CallExpr.proc)) return true;
		for (Ast *a : node->CallExpr.args) {
			if (a != nullptr && a->kind == Ast_FieldValue) {
				if (cb_ast_has_dyn_alloca(a->FieldValue.value)) return true;
			} else if (cb_ast_has_dyn_alloca(a)) {
				return true;
			}
		}
		return false;
	case Ast_CompoundLit:
		for (Ast *e : node->CompoundLit.elems) {
			if (e != nullptr && e->kind == Ast_FieldValue) {
				if (cb_ast_has_dyn_alloca(e->FieldValue.value)) return true;
			} else if (cb_ast_has_dyn_alloca(e)) {
				return true;
			}
		}
		return false;
	case Ast_TernaryIfExpr:
		return cb_ast_has_dyn_alloca(node->TernaryIfExpr.cond) ||
		       cb_ast_has_dyn_alloca(node->TernaryIfExpr.x) ||
		       cb_ast_has_dyn_alloca(node->TernaryIfExpr.y);
	case Ast_TernaryWhenExpr:
		return cb_ast_has_dyn_alloca(node->TernaryWhenExpr.cond) ||
		       cb_ast_has_dyn_alloca(node->TernaryWhenExpr.x) ||
		       cb_ast_has_dyn_alloca(node->TernaryWhenExpr.y);
	case Ast_OrElseExpr:
		return cb_ast_has_dyn_alloca(node->OrElseExpr.x) ||
		       cb_ast_has_dyn_alloca(node->OrElseExpr.y);
	case Ast_OrReturnExpr:
		return cb_ast_has_dyn_alloca(node->OrReturnExpr.expr);
	case Ast_OrBranchExpr:
		return cb_ast_has_dyn_alloca(node->OrBranchExpr.expr);
	case Ast_TypeCast:
		return cb_ast_has_dyn_alloca(node->TypeCast.expr);
	case Ast_TypeAssertion:
		return cb_ast_has_dyn_alloca(node->TypeAssertion.expr);
	case Ast_AutoCast:
		return cb_ast_has_dyn_alloca(node->AutoCast.expr);
	case Ast_WhenStmt:
		if (node->WhenStmt.is_cond_determined) {
			return cb_ast_has_dyn_alloca(node->WhenStmt.determined_cond ? node->WhenStmt.body : node->WhenStmt.else_stmt);
		}
		return false;
	case Ast_WithStmt:
		return cb_ast_has_dyn_alloca(node->WithStmt.opener) ||
		       cb_ast_has_dyn_alloca(node->WithStmt.body);
	case Ast_UsingStmt:
		for (Ast *u : node->UsingStmt.list) {
			if (cb_ast_has_dyn_alloca(u)) return true;
		}
		return false;
	case Ast_ProcLit:
		// Nested proc literals own their own frame.
		return false;
	default:
		return false;
	}
}

gb_internal void cb_collect_addr_taken(cbProcedure *p, Ast *node) {
	if (node == nullptr) return;
	switch (node->kind) {
	case Ast_UnaryExpr:
		if (node->UnaryExpr.op.kind == Token_And) {
			cb_mark_addr_taken(p, node->UnaryExpr.expr);
		}
		cb_collect_addr_taken(p, node->UnaryExpr.expr);
		break;
	case Ast_SliceExpr: {
		Ast *base = unparen_expr(node->SliceExpr.expr);
		if (base != nullptr && base->tav.type != nullptr) {
			Type *bt = base_type(base->tav.type);
			if (is_type_array(bt) || is_type_dynamic_array(bt) || bt->kind == Type_FixedCapacityDynamicArray ||
			    (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None)) {
				cb_mark_addr_taken(p, base);
			}
		}
		cb_collect_addr_taken(p, node->SliceExpr.expr);
		cb_collect_addr_taken(p, node->SliceExpr.low);
		cb_collect_addr_taken(p, node->SliceExpr.high);
		break;
	}
	case Ast_IndexExpr: {
		Ast *base = unparen_expr(node->IndexExpr.expr);
		Ast *idx = node->IndexExpr.index;
		if (base != nullptr && base->tav.type != nullptr) {
			Type *bt = base_type(base->tav.type);
			if (is_type_array(bt)) {
				if (idx == nullptr || idx->tav.mode != Addressing_Constant) cb_mark_addr_taken(p, base);
			} else if (bt->kind == Type_DynamicArray || bt->kind == Type_FixedCapacityDynamicArray ||
			           bt->kind == Type_Map || bt->kind == Type_EnumeratedArray ||
			           (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None)) {
				cb_mark_addr_taken(p, base);
			}
		}
		cb_collect_addr_taken(p, node->IndexExpr.expr);
		cb_collect_addr_taken(p, idx);
		break;
	}
	case Ast_MatrixIndexExpr:
		cb_mark_addr_taken(p, node->MatrixIndexExpr.expr);
		cb_collect_addr_taken(p, node->MatrixIndexExpr.expr);
		cb_collect_addr_taken(p, node->MatrixIndexExpr.row_index);
		cb_collect_addr_taken(p, node->MatrixIndexExpr.column_index);
		break;
	case Ast_TypeSwitchStmt:
		if (node->TypeSwitchStmt.tag != nullptr && node->TypeSwitchStmt.tag->kind == Ast_AssignStmt) {
			for (Ast *r : node->TypeSwitchStmt.tag->AssignStmt.rhs) cb_mark_addr_taken(p, r);
		}
		cb_collect_addr_taken(p, node->TypeSwitchStmt.tag);
		cb_collect_addr_taken(p, node->TypeSwitchStmt.body);
		break;
	case Ast_RangeStmt: {
		Ast *rexpr = unparen_expr(node->RangeStmt.expr);
		if (rexpr != nullptr && rexpr->tav.type != nullptr) {
			Type *bt = base_type(rexpr->tav.type);
			if (is_type_array(bt) || bt->kind == Type_EnumeratedArray || bt->kind == Type_DynamicArray || bt->kind == Type_FixedCapacityDynamicArray ||
			    bt->kind == Type_Map || (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None)) {
				cb_mark_addr_taken(p, rexpr);
			}
		}
		for (Ast *v : node->RangeStmt.vals) {
			if (v != nullptr && v->kind == Ast_UnaryExpr && v->UnaryExpr.op.kind == Token_And) {
				cb_mark_addr_taken(p, node->RangeStmt.expr);
			}
		}
		cb_collect_addr_taken(p, node->RangeStmt.init);
		cb_collect_addr_taken(p, node->RangeStmt.expr);
		cb_collect_addr_taken(p, node->RangeStmt.body);
		break;
	}
	case Ast_BlockStmt:
		for (Ast *s : node->BlockStmt.stmts) cb_collect_addr_taken(p, s);
		break;
	case Ast_IfStmt:
		cb_collect_addr_taken(p, node->IfStmt.init);
		cb_collect_addr_taken(p, node->IfStmt.cond);
		cb_collect_addr_taken(p, node->IfStmt.body);
		cb_collect_addr_taken(p, node->IfStmt.else_stmt);
		break;
	case Ast_ForStmt:
		cb_collect_addr_taken(p, node->ForStmt.init);
		cb_collect_addr_taken(p, node->ForStmt.cond);
		cb_collect_addr_taken(p, node->ForStmt.post);
		cb_collect_addr_taken(p, node->ForStmt.body);
		break;
	case Ast_SwitchStmt:
		cb_collect_addr_taken(p, node->SwitchStmt.init);
		cb_collect_addr_taken(p, node->SwitchStmt.tag);
		cb_collect_addr_taken(p, node->SwitchStmt.body);
		break;
	case Ast_CaseClause:
		for (Ast *e : node->CaseClause.list) cb_collect_addr_taken(p, e);
		for (Ast *s : node->CaseClause.stmts) cb_collect_addr_taken(p, s);
		break;
	case Ast_ValueDecl:
		for (Ast *v : node->ValueDecl.values) cb_collect_addr_taken(p, v);
		break;
	case Ast_AssignStmt:
		for (Ast *l : node->AssignStmt.lhs) {
			if (cb_is_context_root(l)) p->mutates_context = true;
			cb_collect_addr_taken(p, l);
		}
		for (Ast *r : node->AssignStmt.rhs) cb_collect_addr_taken(p, r);
		break;
	case Ast_ReturnStmt:
		for (Ast *r : node->ReturnStmt.results) cb_collect_addr_taken(p, r);
		break;
	case Ast_ExprStmt:
		cb_collect_addr_taken(p, node->ExprStmt.expr);
		break;
	case Ast_DeferStmt:
		cb_collect_addr_taken(p, node->DeferStmt.stmt);
		break;
	case Ast_BinaryExpr:
		if (node->BinaryExpr.op.kind == Token_in || node->BinaryExpr.op.kind == Token_not_in) {
			cb_mark_addr_taken(p, node->BinaryExpr.right);
		}
		cb_collect_addr_taken(p, node->BinaryExpr.left);
		cb_collect_addr_taken(p, node->BinaryExpr.right);
		break;
	case Ast_ParenExpr:
		cb_collect_addr_taken(p, node->ParenExpr.expr);
		break;
	case Ast_SelectorExpr: {
		Ast *base = unparen_expr(node->SelectorExpr.expr);
		if (base != nullptr && base->tav.type != nullptr) {
			Type *bt = base_type(base->tav.type);
			if (bt->kind == Type_DynamicArray || bt->kind == Type_Map) {
				cb_mark_addr_taken(p, base);
			}
		}
		cb_collect_addr_taken(p, node->SelectorExpr.expr);
		break;
	}
	case Ast_SelectorCallExpr:
		cb_collect_addr_taken(p, node->SelectorCallExpr.expr);
		cb_collect_addr_taken(p, node->SelectorCallExpr.call);
		break;
	case Ast_DerefExpr:
		cb_collect_addr_taken(p, node->DerefExpr.expr);
		break;
	case Ast_CallExpr: {
		Ast *pe = unparen_expr(node->CallExpr.proc);
		Entity *ce = entity_of_node(pe);
		if (ce != nullptr && ce->kind == Entity_Builtin && ce->Builtin.id == BuiltinProc_raw_data && node->CallExpr.args.count == 1) {
			cb_mark_addr_taken(p, node->CallExpr.args[0]);
		}
		if (cb_is_dyn_alloca_call(node)) {
			p->has_dyn_alloca = true;
		}
		cb_collect_addr_taken(p, node->CallExpr.proc);
		for (Ast *a : node->CallExpr.args) {
			if (a != nullptr && a->kind == Ast_FieldValue) {
				cb_collect_addr_taken(p, a->FieldValue.value);
			} else {
				cb_collect_addr_taken(p, a);
			}
		}
		break;
	}
	case Ast_CompoundLit:
		for (Ast *e : node->CompoundLit.elems) {
			if (e != nullptr && e->kind == Ast_FieldValue) {
				cb_collect_addr_taken(p, e->FieldValue.value);
			} else {
				cb_collect_addr_taken(p, e);
			}
		}
		break;
	case Ast_TernaryIfExpr:
		cb_collect_addr_taken(p, node->TernaryIfExpr.cond);
		cb_collect_addr_taken(p, node->TernaryIfExpr.x);
		cb_collect_addr_taken(p, node->TernaryIfExpr.y);
		break;
	case Ast_TernaryWhenExpr:
		cb_collect_addr_taken(p, node->TernaryWhenExpr.cond);
		cb_collect_addr_taken(p, node->TernaryWhenExpr.x);
		cb_collect_addr_taken(p, node->TernaryWhenExpr.y);
		break;
	case Ast_OrElseExpr:
		cb_collect_addr_taken(p, node->OrElseExpr.x);
		cb_collect_addr_taken(p, node->OrElseExpr.y);
		break;
	case Ast_OrReturnExpr:
		cb_collect_addr_taken(p, node->OrReturnExpr.expr);
		break;
	case Ast_OrBranchExpr:
		cb_collect_addr_taken(p, node->OrBranchExpr.expr);
		break;
	case Ast_TypeCast:
		cb_collect_addr_taken(p, node->TypeCast.expr);
		break;
	case Ast_TypeAssertion:
		cb_mark_addr_taken(p, node->TypeAssertion.expr);
		cb_collect_addr_taken(p, node->TypeAssertion.expr);
		break;
	case Ast_AutoCast:
		cb_collect_addr_taken(p, node->AutoCast.expr);
		break;
	case Ast_WhenStmt:
		if (node->WhenStmt.is_cond_determined) {
			cb_collect_addr_taken(p, node->WhenStmt.determined_cond ? node->WhenStmt.body : node->WhenStmt.else_stmt);
		}
		break;
	case Ast_WithStmt:
		cb_collect_addr_taken(p, node->WithStmt.opener);
		cb_collect_addr_taken(p, node->WithStmt.body);
		break;
	case Ast_UsingStmt:
		for (Ast *u : node->UsingStmt.list) cb_collect_addr_taken(p, u);
		break;
	case Ast_ProcLit: {
		// Nested proc literals have their own SROA frame, but by-ref captures take the outer variable's address.
		Type *bt = node->tav.type != nullptr ? base_type(node->tav.type) : nullptr;
		if (bt != nullptr && bt->kind == Type_Proc && bt->Proc.is_closure) {
			for (Entity *shadow : bt->Proc.captures) {
				if (shadow != nullptr && (shadow->flags & EntityFlag_CaptureByRef) != 0 && shadow->aliased_of != nullptr) {
					ptr_set_add(&p->addr_taken, shadow->aliased_of);
				}
			}
		}
		break;
	}
	default:
		break;
	}
}

gb_internal cbLocal *cb_create_local(cbProcedure *p, Entity *e, Type *t, bool force_slot, bool zero_init) {
	cbLocal *loc = permanent_alloc_item<cbLocal>();
	loc->type = t;
	if (t == nullptr || cb_is_zero_sized(t)) {
		loc->kind = cbLocal_Empty;
		if (e != nullptr) map_set(&p->locals, e, loc);
		return loc;
	}
	i64 custom_al = (e != nullptr && e->kind == Entity_Variable) ? cast(i64)entity_variable_cold(e)->custom_align : 0;
	bool addr_taken = force_slot || custom_al > 0 || (e != nullptr && ptr_set_exists(&p->addr_taken, e));
	if (!addr_taken) {
		cbFlatType ft = cb_flatten_type(t);
		if (ft.ok && ft.count > 0) {
			loc->kind = cbLocal_Vars;
			loc->flat = ft;
			for (isize i = 0; i < ft.count; i++) {
				loc->vars[i] = cl_declare_var(p->b, ft.leaves[i].cl_type);
				cl_def_var(p->b, loc->vars[i], cb_zero_cl_value(p, ft.leaves[i].cl_type));
			}
			if (e != nullptr) map_set(&p->locals, e, loc);
			return loc;
		}
	}
	i64 sz = gb_max(1, type_size_of(t));
	i64 al = gb_max(1, type_align_of(t));
	if (custom_al > 0) al = gb_max(al, custom_al);
	if (al > 16) {
		// Over-aligned local (>16B): allocate padded 16B-aligned slot and store aligned pointer in a Ref var.
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)(sz + al - 1), 4);
		ClValue raw = cl_stack_addr(p->b, CL_I64, slot, 0);
		ClValue aligned = cl_band(p->b, cl_iadd(p->b, raw, cl_iconst(p->b, CL_I64, al - 1)), cl_iconst(p->b, CL_I64, ~(al - 1)));
		loc->kind = cbLocal_Ref;
		loc->vars[0] = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, loc->vars[0], aligned);
		if (zero_init) {
			cb_emit_memset_zero(p, aligned, sz, al);
		}
		if (e != nullptr) map_set(&p->locals, e, loc);
		return loc;
	}
	loc->kind = cbLocal_Slot;
	loc->slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
	if (zero_init) {
		cb_emit_memset_zero(p, cl_stack_addr(p->b, CL_I64, loc->slot, 0), sz, al);
	}
	if (e != nullptr) map_set(&p->locals, e, loc);
	return loc;
}

gb_internal cbLocal *cb_lookup_local(cbProcedure *p, Entity *e) {
	if (cbLocal **found = map_get(&p->locals, e)) {
		return *found;
	}
	return nullptr;
}

gb_internal cbAddr cb_local_to_addr(cbProcedure *p, cbLocal *loc) {
	cbAddr a = {};
	a.type = loc->type;
	if (loc->kind == cbLocal_Empty) {
		a.kind = cbAddr_Empty;
		return a;
	}
	if (loc->kind == cbLocal_Ref) {
		a.kind = cbAddr_Mem;
		a.ptr = cl_use_var(p->b, loc->vars[0]);
		return a;
	}
	if (loc->kind == cbLocal_SoaRef) {
		a.kind = cbAddr_SoaElem;
		a.ptr = cl_use_var(p->b, loc->vars[0]);
		a.soa_idx = cl_use_var(p->b, loc->vars[1]);
		a.soa_struct_type = loc->soa_struct_type;
		return a;
	}
	if (loc->kind == cbLocal_Vars) {
		a.kind = cbAddr_LocalVars;
		a.local = loc;
		a.leaf_start = 0;
		a.leaf_count = loc->flat.count;
		return a;
	}
	a.kind = cbAddr_Mem;
	a.ptr = cl_stack_addr(p->b, CL_I64, loc->slot, 0);
	return a;
}

gb_internal isize cb_count_stmts(Ast *node, isize limit) {
	if (node == nullptr || limit <= 0) return 0;
	isize n = 0;
	switch (node->kind) {
	case Ast_EmptyStmt:
		return 0;
	case Ast_BlockStmt:
		for (Ast *s : node->BlockStmt.stmts) {
			n += cb_count_stmts(s, limit - n);
			if (n > limit) return n;
		}
		return n;
	case Ast_IfStmt:
		n = 1 + cb_count_stmts(node->IfStmt.body, limit) + cb_count_stmts(node->IfStmt.else_stmt, limit);
		return n;
	case Ast_ForStmt:
		return 1 + cb_count_stmts(node->ForStmt.body, limit);
	case Ast_RangeStmt:
		return 1 + cb_count_stmts(node->RangeStmt.body, limit);
	case Ast_SwitchStmt:
		return 1 + cb_count_stmts(node->SwitchStmt.body, limit);
	case Ast_TypeSwitchStmt:
		return 1 + cb_count_stmts(node->TypeSwitchStmt.body, limit);
	case Ast_DeferStmt:
		return 1 + cb_count_stmts(node->DeferStmt.stmt, limit);
	case Ast_CaseClause:
		for (Ast *s : node->CaseClause.stmts) {
			n += cb_count_stmts(s, limit - n);
			if (n > limit) return n;
		}
		return n;
	case Ast_WhenStmt:
		if (node->WhenStmt.is_cond_determined) {
			return cb_count_stmts(node->WhenStmt.determined_cond ? node->WhenStmt.body : node->WhenStmt.else_stmt, limit);
		}
		return 0;
	case Ast_ProcLit:
		// Don't inline procs that define nested proc literals.
		return limit + 1;
	case Ast_ValueDecl:
		for (Ast *v : node->ValueDecl.values) {
			if (v != nullptr && v->kind == Ast_ProcLit) {
				return limit + 1;
			}
		}
		return 1;
	case Ast_WithStmt:
		return 1 + cb_count_stmts(node->WithStmt.opener, limit) + cb_count_stmts(node->WithStmt.body, limit);
	default:
		return 1;
	}
}

gb_internal bool cb_should_inline(cbProcedure *p, Ast *call_node, Entity *callee) {
	if (callee == nullptr || callee->kind != Entity_Procedure) return false;
	if (callee->Procedure.is_foreign) return false;
	if (entity_has_deferred_procedure(callee)) return false;
	Type *bt = base_type(callee->type);
	if (bt->Proc.c_vararg) return false;
	if (bt->Proc.calling_convention != ProcCC_Odin && bt->Proc.calling_convention != ProcCC_Contextless) {
		return false;
	}

	DeclInfo *decl = decl_info_of_entity(callee);
	if (decl == nullptr || decl->proc_lit == nullptr || decl->proc_lit->ProcLit.body == nullptr) {
		return false;
	}

	// Reject recursion against self or active inline frames.
	if (callee == p->entity) return false;
	for (Entity *active : p->inline_stack) {
		if (active == callee) return false;
	}

	ProcInlining call_inl = call_node->CallExpr.inlining;
	ProcInlining proc_inl = decl->proc_lit->ProcLit.inlining;
	if (call_inl == ProcInlining_no_inline || proc_inl == ProcInlining_no_inline) {
		return false;
	}

	// Do not inline callees with dynamic alloca; their buffers must stay tied to their own frame.
	if (cb_ast_has_dyn_alloca(decl->proc_lit->ProcLit.body)) {
		return false;
	}

	isize depth = p->inline_frames.count;
	bool force = (call_inl == ProcInlining_inline || proc_inl == ProcInlining_inline);
	if (force) {
		return depth < CB_MAX_INLINE_DEPTH_FORCE;
	}

	if (build_context.optimization_level >= OptimizationLevel_Minimal && depth < CB_MAX_INLINE_DEPTH_AUTO) {
		isize sc = cb_count_stmts(decl->proc_lit->ProcLit.body, CB_MAX_AUTO_INLINE_STMTS);
		if (sc <= CB_MAX_AUTO_INLINE_STMTS && p->inlined_stmts + sc <= 120) {
			p->inlined_stmts += sc;
			return true;
		}
		return false;
	}
	return false;
}
