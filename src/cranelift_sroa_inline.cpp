gb_internal Entity *cb_unwrap_addr_entity(Ast *expr) {
	while (expr != nullptr) {
		if (expr->kind == Ast_ParenExpr) {
			expr = expr->ParenExpr.expr;
		} else if (expr->kind == Ast_UnaryExpr && expr->UnaryExpr.op.kind == Token_Add) {
			expr = expr->UnaryExpr.expr;
		} else if (expr->kind == Ast_TypeCast && expr->TypeCast.token.kind == Token_cast &&
		           expr->tav.type != nullptr && expr->TypeCast.expr != nullptr && expr->TypeCast.expr->tav.type != nullptr &&
		           are_types_identical(base_type(expr->tav.type), base_type(expr->TypeCast.expr->tav.type))) {
			expr = expr->TypeCast.expr;
		} else if (expr->kind == Ast_CallExpr && expr->CallExpr.args.count == 1) {
			Ast *pe = unparen_expr(expr->CallExpr.proc);
			Entity *ce = pe != nullptr ? entity_of_node(pe) : nullptr;
			if (pe != nullptr && (pe->tav.mode == Addressing_Type || (ce != nullptr && ce->kind == Entity_TypeName)) &&
			    expr->tav.type != nullptr && expr->CallExpr.args[0] != nullptr && expr->CallExpr.args[0]->tav.type != nullptr &&
			    are_types_identical(base_type(expr->tav.type), base_type(expr->CallExpr.args[0]->tav.type))) {
				expr = expr->CallExpr.args[0];
			} else {
				break;
			}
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

gb_internal bool cb_ast_has_defer(Ast *node) {
	if (node == nullptr) return false;
	switch (node->kind) {
	case Ast_DeferStmt:
		return true;
	case Ast_BlockStmt:
		for (Ast *s : node->BlockStmt.stmts) {
			if (cb_ast_has_defer(s)) return true;
		}
		return false;
	case Ast_IfStmt:
		return cb_ast_has_defer(node->IfStmt.init) ||
		       cb_ast_has_defer(node->IfStmt.cond) ||
		       cb_ast_has_defer(node->IfStmt.body) ||
		       cb_ast_has_defer(node->IfStmt.else_stmt);
	case Ast_WhenStmt:
		return cb_ast_has_defer(node->WhenStmt.body) ||
		       cb_ast_has_defer(node->WhenStmt.else_stmt);
	case Ast_ForStmt:
		return cb_ast_has_defer(node->ForStmt.init) ||
		       cb_ast_has_defer(node->ForStmt.cond) ||
		       cb_ast_has_defer(node->ForStmt.post) ||
		       cb_ast_has_defer(node->ForStmt.body);
	case Ast_RangeStmt:
		return cb_ast_has_defer(node->RangeStmt.init) ||
		       cb_ast_has_defer(node->RangeStmt.expr) ||
		       cb_ast_has_defer(node->RangeStmt.body);
	case Ast_SwitchStmt:
		return cb_ast_has_defer(node->SwitchStmt.init) ||
		       cb_ast_has_defer(node->SwitchStmt.tag) ||
		       cb_ast_has_defer(node->SwitchStmt.body);
	case Ast_TypeSwitchStmt:
		return cb_ast_has_defer(node->TypeSwitchStmt.tag) ||
		       cb_ast_has_defer(node->TypeSwitchStmt.body);
	case Ast_CaseClause:
		for (Ast *s : node->CaseClause.stmts) {
			if (cb_ast_has_defer(s)) return true;
		}
		return false;
	case Ast_ExprStmt:
		return cb_ast_has_defer(node->ExprStmt.expr);
	case Ast_ValueDecl:
		for (Ast *v : node->ValueDecl.values) {
			if (cb_ast_has_defer(v)) return true;
		}
		return false;
	case Ast_AssignStmt:
		for (Ast *r : node->AssignStmt.rhs) {
			if (cb_ast_has_defer(r)) return true;
		}
		return false;
	case Ast_CallExpr: {
		Ast *pe = unparen_expr(node->CallExpr.proc);
		Entity *ce = pe != nullptr ? entity_of_node(pe) : nullptr;
		if (ce != nullptr && ce->kind == Entity_Procedure &&
		    entity_procedure_cold(ce)->deferred_procedure.kind != DeferredProcedure_none) {
			return true;
		}
		for (Ast *a : node->CallExpr.args) {
			if (a != nullptr && a->kind == Ast_FieldValue) {
				if (cb_ast_has_defer(a->FieldValue.value)) return true;
			} else if (cb_ast_has_defer(a)) {
				return true;
			}
		}
		return false;
	}
	default:
		return false;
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

gb_internal bool cb_type_is_any(Type *t) {
	if (t == nullptr) return false;
	Type *bt = base_type(t);
	return bt != nullptr && bt->kind == Type_Basic && bt->Basic.kind == Basic_any;
}

gb_internal void cb_mark_addr_taken_if_any(cbProcedure *p, Type *dst_t, Ast *expr) {
	if (expr == nullptr || !cb_type_is_any(dst_t)) return;
	Type *et = expr->tav.type;
	if (et != nullptr && cb_type_is_any(et)) return;
	cb_mark_addr_taken(p, expr);
}

gb_internal void cb_collect_addr_taken(cbProcedure *p, Ast *node, Type *curr_proc_type) {
	if (node == nullptr) return;
	if (curr_proc_type == nullptr) curr_proc_type = p->type;
	switch (node->kind) {
	case Ast_UnaryExpr:
		if (node->UnaryExpr.op.kind == Token_And) {
			cb_mark_addr_taken(p, node->UnaryExpr.expr);
		}
		cb_collect_addr_taken(p, node->UnaryExpr.expr, curr_proc_type);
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
		cb_collect_addr_taken(p, node->SliceExpr.expr, curr_proc_type);
		cb_collect_addr_taken(p, node->SliceExpr.low, curr_proc_type);
		cb_collect_addr_taken(p, node->SliceExpr.high, curr_proc_type);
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
		cb_collect_addr_taken(p, node->IndexExpr.expr, curr_proc_type);
		cb_collect_addr_taken(p, idx, curr_proc_type);
		break;
	}
	case Ast_MatrixIndexExpr:
		cb_mark_addr_taken(p, node->MatrixIndexExpr.expr);
		cb_collect_addr_taken(p, node->MatrixIndexExpr.expr, curr_proc_type);
		cb_collect_addr_taken(p, node->MatrixIndexExpr.row_index, curr_proc_type);
		cb_collect_addr_taken(p, node->MatrixIndexExpr.column_index, curr_proc_type);
		break;
	case Ast_TypeSwitchStmt:
		if (node->TypeSwitchStmt.tag != nullptr && node->TypeSwitchStmt.tag->kind == Ast_AssignStmt) {
			for (Ast *r : node->TypeSwitchStmt.tag->AssignStmt.rhs) cb_mark_addr_taken(p, r);
		}
		cb_collect_addr_taken(p, node->TypeSwitchStmt.tag, curr_proc_type);
		cb_collect_addr_taken(p, node->TypeSwitchStmt.body, curr_proc_type);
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
		cb_collect_addr_taken(p, node->RangeStmt.init, curr_proc_type);
		cb_collect_addr_taken(p, node->RangeStmt.expr, curr_proc_type);
		cb_collect_addr_taken(p, node->RangeStmt.body, curr_proc_type);
		break;
	}
	case Ast_BlockStmt:
		for (Ast *s : node->BlockStmt.stmts) cb_collect_addr_taken(p, s, curr_proc_type);
		break;
	case Ast_IfStmt:
		cb_collect_addr_taken(p, node->IfStmt.init, curr_proc_type);
		cb_collect_addr_taken(p, node->IfStmt.cond, curr_proc_type);
		cb_collect_addr_taken(p, node->IfStmt.body, curr_proc_type);
		cb_collect_addr_taken(p, node->IfStmt.else_stmt, curr_proc_type);
		break;
	case Ast_ForStmt:
		cb_collect_addr_taken(p, node->ForStmt.init, curr_proc_type);
		cb_collect_addr_taken(p, node->ForStmt.cond, curr_proc_type);
		cb_collect_addr_taken(p, node->ForStmt.post, curr_proc_type);
		cb_collect_addr_taken(p, node->ForStmt.body, curr_proc_type);
		break;
	case Ast_SwitchStmt:
		cb_collect_addr_taken(p, node->SwitchStmt.init, curr_proc_type);
		cb_collect_addr_taken(p, node->SwitchStmt.tag, curr_proc_type);
		cb_collect_addr_taken(p, node->SwitchStmt.body, curr_proc_type);
		break;
	case Ast_CaseClause:
		for (Ast *e : node->CaseClause.list) cb_collect_addr_taken(p, e, curr_proc_type);
		for (Ast *s : node->CaseClause.stmts) cb_collect_addr_taken(p, s, curr_proc_type);
		break;
	case Ast_ValueDecl: {
		for (isize i = 0; i < node->ValueDecl.names.count && i < node->ValueDecl.values.count; i++) {
			Entity *ne = entity_of_node(node->ValueDecl.names[i]);
			Type *dst_t = (ne != nullptr && ne->type != nullptr)
				? ne->type
				: (node->ValueDecl.type != nullptr ? node->ValueDecl.type->tav.type : nullptr);
			cb_mark_addr_taken_if_any(p, dst_t, node->ValueDecl.values[i]);
		}
		for (Ast *v : node->ValueDecl.values) cb_collect_addr_taken(p, v, curr_proc_type);
		break;
	}
	case Ast_AssignStmt:
		for (Ast *l : node->AssignStmt.lhs) {
			if (cb_is_context_root(l)) p->mutates_context = true;
			cb_collect_addr_taken(p, l, curr_proc_type);
		}
		if (node->AssignStmt.op.kind == Token_Eq && node->AssignStmt.lhs.count == node->AssignStmt.rhs.count) {
			for (isize i = 0; i < node->AssignStmt.lhs.count; i++) {
				cb_mark_addr_taken_if_any(p, node->AssignStmt.lhs[i]->tav.type, node->AssignStmt.rhs[i]);
			}
		}
		for (Ast *r : node->AssignStmt.rhs) cb_collect_addr_taken(p, r, curr_proc_type);
		break;
	case Ast_ReturnStmt: {
		if (curr_proc_type != nullptr) {
			Type *pbt = base_type(curr_proc_type);
			if (pbt != nullptr && pbt->kind == Type_Proc && pbt->Proc.results != nullptr) {
				TypeTuple *rtup = &pbt->Proc.results->Tuple;
				if (node->ReturnStmt.results.count == rtup->variables.count) {
					for (isize i = 0; i < node->ReturnStmt.results.count; i++) {
						cb_mark_addr_taken_if_any(p, rtup->variables[i]->type, node->ReturnStmt.results[i]);
					}
				}
			}
		}
		for (Ast *r : node->ReturnStmt.results) cb_collect_addr_taken(p, r, curr_proc_type);
		break;
	}
	case Ast_ExprStmt:
		cb_collect_addr_taken(p, node->ExprStmt.expr, curr_proc_type);
		break;
	case Ast_DeferStmt:
		cb_collect_addr_taken(p, node->DeferStmt.stmt, curr_proc_type);
		break;
	case Ast_BinaryExpr:
		if (node->BinaryExpr.op.kind == Token_in || node->BinaryExpr.op.kind == Token_not_in) {
			cb_mark_addr_taken(p, node->BinaryExpr.right);
		}
		cb_collect_addr_taken(p, node->BinaryExpr.left, curr_proc_type);
		cb_collect_addr_taken(p, node->BinaryExpr.right, curr_proc_type);
		break;
	case Ast_ParenExpr:
		cb_collect_addr_taken(p, node->ParenExpr.expr, curr_proc_type);
		break;
	case Ast_SelectorExpr: {
		Ast *base = unparen_expr(node->SelectorExpr.expr);
		if (base != nullptr && base->tav.type != nullptr) {
			Type *bt = base_type(base->tav.type);
			if (bt->kind == Type_DynamicArray || bt->kind == Type_Map) {
				cb_mark_addr_taken(p, base);
			}
		}
		cb_collect_addr_taken(p, node->SelectorExpr.expr, curr_proc_type);
		break;
	}
	case Ast_SelectorCallExpr:
		cb_collect_addr_taken(p, node->SelectorCallExpr.expr, curr_proc_type);
		cb_collect_addr_taken(p, node->SelectorCallExpr.call, curr_proc_type);
		break;
	case Ast_DerefExpr:
		cb_collect_addr_taken(p, node->DerefExpr.expr, curr_proc_type);
		break;
	case Ast_CallExpr: {
		Ast *pe = unparen_expr(node->CallExpr.proc);
		Entity *ce = pe != nullptr ? entity_of_node(pe) : nullptr;
		if (ce != nullptr && ce->kind == Entity_Builtin && ce->Builtin.id == BuiltinProc_raw_data && node->CallExpr.args.count == 1) {
			cb_mark_addr_taken(p, node->CallExpr.args[0]);
		}
		if (cb_is_dyn_alloca_call(node)) {
			p->has_dyn_alloca = true;
		}
		if (node->CallExpr.args.count == 1 && pe != nullptr &&
		    (pe->tav.mode == Addressing_Type || (ce != nullptr && ce->kind == Entity_TypeName))) {
			Type *dst_t = node->tav.type != nullptr ? node->tav.type : (pe->tav.type != nullptr ? pe->tav.type : ce->type);
			cb_mark_addr_taken_if_any(p, dst_t, node->CallExpr.args[0]);
		} else if (ce == nullptr || ce->kind != Entity_Builtin) {
			Type *full_proc_type = (ce != nullptr && ce->kind == Entity_Procedure) ? proc_entity_full_type(ce) : (pe != nullptr ? pe->tav.type : nullptr);
			Type *full_bt = full_proc_type != nullptr ? base_type(full_proc_type) : nullptr;
			if (full_bt != nullptr && full_bt->kind == Type_Proc && full_bt->Proc.params != nullptr) {
				TypeTuple *full_tup = &full_bt->Proc.params->Tuple;
				isize full_count = full_tup->variables.count;
				isize var_start = full_bt->Proc.variadic ? cast(isize)full_bt->Proc.variadic_index : full_count;
				Type *var_elem_t = nullptr;
				if (full_bt->Proc.variadic && var_start >= 0 && var_start < full_count) {
					Type *slice_bt = full_tup->variables[var_start]->type != nullptr ? base_type(full_tup->variables[var_start]->type) : nullptr;
					if (slice_bt != nullptr && slice_bt->kind == Type_Slice) {
						var_elem_t = slice_bt->Slice.elem;
					}
				}
				isize pos_i = 0;
				for (Ast *a : node->CallExpr.args) {
					if (a == nullptr) continue;
					if (a->kind == Ast_FieldValue) {
						if (a->FieldValue.field != nullptr && a->FieldValue.field->kind == Ast_Ident) {
							String name = a->FieldValue.field->Ident.token.string;
							for (isize fi = 0; fi < full_count; fi++) {
								Entity *fe = full_tup->variables[fi];
								if (fe != nullptr && fe->token.string == name) {
									cb_mark_addr_taken_if_any(p, fe->type, a->FieldValue.value);
									break;
								}
							}
						}
					} else if (pos_i < var_start) {
						Type *arg_bt = a->tav.type != nullptr ? base_type(a->tav.type) : nullptr;
						if (arg_bt != nullptr && arg_bt->kind == Type_Tuple && arg_bt->Tuple.variables.count > 1) {
							pos_i += arg_bt->Tuple.variables.count;
						} else {
							cb_mark_addr_taken_if_any(p, full_tup->variables[pos_i]->type, a);
							pos_i++;
						}
					} else if (full_bt->Proc.variadic && node->CallExpr.ellipsis.kind == Token_Invalid && var_elem_t != nullptr) {
						cb_mark_addr_taken_if_any(p, var_elem_t, a);
					}
				}
			}
		}
		cb_collect_addr_taken(p, node->CallExpr.proc, curr_proc_type);
		for (Ast *a : node->CallExpr.args) {
			if (a != nullptr && a->kind == Ast_FieldValue) {
				cb_collect_addr_taken(p, a->FieldValue.value, curr_proc_type);
			} else {
				cb_collect_addr_taken(p, a, curr_proc_type);
			}
		}
		break;
	}
	case Ast_CompoundLit: {
		Type *ct = node->tav.type != nullptr ? base_type(node->tav.type) : nullptr;
		if (ct != nullptr) {
			switch (ct->kind) {
			case Type_Slice:
			case Type_Array:
			case Type_DynamicArray:
			case Type_FixedCapacityDynamicArray:
			case Type_EnumeratedArray: {
				Type *elem_t = nullptr;
				if (ct->kind == Type_Slice) elem_t = ct->Slice.elem;
				else if (ct->kind == Type_Array) elem_t = ct->Array.elem;
				else if (ct->kind == Type_DynamicArray) elem_t = ct->DynamicArray.elem;
				else if (ct->kind == Type_FixedCapacityDynamicArray) elem_t = ct->FixedCapacityDynamicArray.elem;
				else elem_t = ct->EnumeratedArray.elem;
				if (cb_type_is_any(elem_t)) {
					for (Ast *e : node->CompoundLit.elems) {
						Ast *ve = (e != nullptr && e->kind == Ast_FieldValue) ? e->FieldValue.value : e;
						cb_mark_addr_taken_if_any(p, elem_t, ve);
					}
				}
				break;
			}
			case Type_Struct: {
				isize fi = 0;
				for (Ast *e : node->CompoundLit.elems) {
					if (e == nullptr) continue;
					if (e->kind == Ast_FieldValue && e->FieldValue.field != nullptr && e->FieldValue.field->kind == Ast_Ident) {
						String fname = e->FieldValue.field->Ident.token.string;
						Selection sel = lookup_field(ct, string_interner_insert(fname), false, true);
						if (sel.entity != nullptr) {
							cb_mark_addr_taken_if_any(p, sel.entity->type, e->FieldValue.value);
						}
					} else if (fi < ct->Struct.fields.count) {
						cb_mark_addr_taken_if_any(p, ct->Struct.fields[fi]->type, e);
						fi++;
					}
				}
				break;
			}
			case Type_Map:
				for (Ast *e : node->CompoundLit.elems) {
					if (e != nullptr && e->kind == Ast_FieldValue) {
						cb_mark_addr_taken_if_any(p, ct->Map.key, e->FieldValue.field);
						cb_mark_addr_taken_if_any(p, ct->Map.value, e->FieldValue.value);
					}
				}
				break;
			}
		}
		for (Ast *e : node->CompoundLit.elems) {
			if (e != nullptr && e->kind == Ast_FieldValue) {
				cb_collect_addr_taken(p, e->FieldValue.field, curr_proc_type);
				cb_collect_addr_taken(p, e->FieldValue.value, curr_proc_type);
			} else {
				cb_collect_addr_taken(p, e, curr_proc_type);
			}
		}
		break;
	}
	case Ast_TernaryIfExpr:
		cb_mark_addr_taken_if_any(p, node->tav.type, node->TernaryIfExpr.x);
		cb_mark_addr_taken_if_any(p, node->tav.type, node->TernaryIfExpr.y);
		cb_collect_addr_taken(p, node->TernaryIfExpr.cond, curr_proc_type);
		cb_collect_addr_taken(p, node->TernaryIfExpr.x, curr_proc_type);
		cb_collect_addr_taken(p, node->TernaryIfExpr.y, curr_proc_type);
		break;
	case Ast_TernaryWhenExpr:
		cb_mark_addr_taken_if_any(p, node->tav.type, node->TernaryWhenExpr.x);
		cb_mark_addr_taken_if_any(p, node->tav.type, node->TernaryWhenExpr.y);
		cb_collect_addr_taken(p, node->TernaryWhenExpr.cond, curr_proc_type);
		cb_collect_addr_taken(p, node->TernaryWhenExpr.x, curr_proc_type);
		cb_collect_addr_taken(p, node->TernaryWhenExpr.y, curr_proc_type);
		break;
	case Ast_OrElseExpr:
		cb_mark_addr_taken_if_any(p, node->tav.type, node->OrElseExpr.x);
		cb_mark_addr_taken_if_any(p, node->tav.type, node->OrElseExpr.y);
		cb_collect_addr_taken(p, node->OrElseExpr.x, curr_proc_type);
		cb_collect_addr_taken(p, node->OrElseExpr.y, curr_proc_type);
		break;
	case Ast_OrReturnExpr:
		cb_collect_addr_taken(p, node->OrReturnExpr.expr, curr_proc_type);
		break;
	case Ast_OrBranchExpr:
		cb_collect_addr_taken(p, node->OrBranchExpr.expr, curr_proc_type);
		break;
	case Ast_TypeCast:
		if (node->TypeCast.token.kind == Token_cast) {
			cb_mark_addr_taken_if_any(p, node->tav.type, node->TypeCast.expr);
		}
		cb_collect_addr_taken(p, node->TypeCast.expr, curr_proc_type);
		break;
	case Ast_TypeAssertion:
		cb_mark_addr_taken(p, node->TypeAssertion.expr);
		cb_collect_addr_taken(p, node->TypeAssertion.expr, curr_proc_type);
		break;
	case Ast_AutoCast:
		cb_mark_addr_taken_if_any(p, node->tav.type, node->AutoCast.expr);
		cb_collect_addr_taken(p, node->AutoCast.expr, curr_proc_type);
		break;
	case Ast_WhenStmt:
		if (node->WhenStmt.is_cond_determined) {
			cb_collect_addr_taken(p, node->WhenStmt.determined_cond ? node->WhenStmt.body : node->WhenStmt.else_stmt, curr_proc_type);
		}
		break;
	case Ast_WithStmt:
		cb_collect_addr_taken(p, node->WithStmt.opener, curr_proc_type);
		cb_collect_addr_taken(p, node->WithStmt.body, curr_proc_type);
		break;
	case Ast_UsingStmt:
		for (Ast *u : node->UsingStmt.list) cb_collect_addr_taken(p, u, curr_proc_type);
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

gb_internal bool cb_ast_has_local_static(Ast *node) {
	if (node == nullptr) return false;
	switch (node->kind) {
	case Ast_ValueDecl:
		if (node->ValueDecl.is_mutable) {
			for (Ast *nm : node->ValueDecl.names) {
				Entity *e = entity_of_node(nm);
				if (e != nullptr && e->kind == Entity_Variable && (e->flags & EntityFlag_Static) != 0) {
					return true;
				}
			}
		}
		return false;
	case Ast_BlockStmt:
		for (Ast *s : node->BlockStmt.stmts) {
			if (cb_ast_has_local_static(s)) return true;
		}
		return false;
	case Ast_IfStmt:
		return cb_ast_has_local_static(node->IfStmt.init) ||
		       cb_ast_has_local_static(node->IfStmt.body) ||
		       cb_ast_has_local_static(node->IfStmt.else_stmt);
	case Ast_ForStmt:
		return cb_ast_has_local_static(node->ForStmt.init) ||
		       cb_ast_has_local_static(node->ForStmt.post) ||
		       cb_ast_has_local_static(node->ForStmt.body);
	case Ast_RangeStmt:
		return cb_ast_has_local_static(node->RangeStmt.init) ||
		       cb_ast_has_local_static(node->RangeStmt.body);
	case Ast_SwitchStmt:
		return cb_ast_has_local_static(node->SwitchStmt.init) ||
		       cb_ast_has_local_static(node->SwitchStmt.body);
	case Ast_TypeSwitchStmt:
		return cb_ast_has_local_static(node->TypeSwitchStmt.body);
	case Ast_CaseClause:
		for (Ast *s : node->CaseClause.stmts) {
			if (cb_ast_has_local_static(s)) return true;
		}
		return false;
	case Ast_DeferStmt:
		return cb_ast_has_local_static(node->DeferStmt.stmt);
	case Ast_WhenStmt:
		if (node->WhenStmt.is_cond_determined) {
			return cb_ast_has_local_static(node->WhenStmt.determined_cond ? node->WhenStmt.body : node->WhenStmt.else_stmt);
		}
		return false;
	case Ast_WithStmt:
		return cb_ast_has_local_static(node->WithStmt.opener) ||
		       cb_ast_has_local_static(node->WithStmt.body);
	case Ast_ProcLit:
		return false;
	default:
		return false;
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

	// Guard cross-module inlining against duplicating procedure-local @(static) storage
	// or referencing module-local @(linkage="internal") symbols.
	if (p->gen->multi != nullptr && cb_is_cross_module_callee(p->gen, callee)) {
		if ((callee->flags & EntityFlag_CustomLinkage_Internal) != 0) {
			return false;
		}
		if (decl->fingerprint != nullptr) {
			if ((decl->fingerprint->flags & DeclFingerprint_InternalLinkage) != 0) {
				return false;
			}
		} else {
			FOR_PTR_SET(dep, decl->deps) {
				if (dep != nullptr && (dep->flags & EntityFlag_CustomLinkage_Internal) != 0) {
					return false;
				}
			}
		}
		if (cb_ast_has_local_static(decl->proc_lit->ProcLit.body)) {
			return false;
		}
	}

	isize depth = p->inline_frames.count;
	bool force = (call_inl == ProcInlining_inline || proc_inl == ProcInlining_inline);
	if (force) {
		return depth < CB_MAX_INLINE_DEPTH_FORCE;
	}

	// In multi-module mode, every proc is already compiled in its own module and cross-module
	// inlining creates invalidation edges and inflates caller IR for Cranelift regalloc.
	// Respect #force_inline across modules, and only auto-inline tiny 1-2 stmt same-module helpers.
	if (build_context.optimization_level >= OptimizationLevel_Minimal && depth < CB_MAX_INLINE_DEPTH_AUTO) {
		bool is_multi = (p->gen->multi != nullptr);
		if (is_multi && cb_is_cross_module_callee(p->gen, callee)) {
			return false;
		}
		isize max_stmts = is_multi ? 2 : CB_MAX_AUTO_INLINE_STMTS;
		isize max_budget = is_multi ? 16 : 120;
		if (bt->Proc.results != nullptr && type_size_of(bt->Proc.results) > 4096) {
			return false;
		}
		if (bt->Proc.params != nullptr) {
			for (Entity *param : bt->Proc.params->Tuple.variables) {
				if (param != nullptr && param->kind == Entity_Variable && param->type != nullptr && type_size_of(param->type) > 4096) {
					return false;
				}
			}
		}
		isize sc = cb_count_stmts(decl->proc_lit->ProcLit.body, max_stmts);
		if (sc <= max_stmts && p->inlined_stmts + sc <= max_budget) {
			p->inlined_stmts += sc;
			return true;
		}
		return false;
	}
	return false;
}
