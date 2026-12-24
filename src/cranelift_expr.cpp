// Forward decl for AST inline execution
gb_internal bool cb_try_inline_call(cbProcedure *p, Ast *call_node, Entity *callee, cbValue *out_val);

gb_internal bool cb_emit_int_cmp(cbProcedure *p, TokenKind op, ClValue lhs, ClValue rhs, bool is_signed, ClValue *out) {
	u32 cc = CL_ICC_EQ;
	switch (op) {
	case Token_CmpEq: cc = CL_ICC_EQ; break;
	case Token_NotEq: cc = CL_ICC_NE; break;
	case Token_Lt:    cc = is_signed ? CL_ICC_SLT : CL_ICC_ULT; break;
	case Token_LtEq:  cc = is_signed ? CL_ICC_SLE : CL_ICC_ULE; break;
	case Token_Gt:    cc = is_signed ? CL_ICC_SGT : CL_ICC_UGT; break;
	case Token_GtEq:  cc = is_signed ? CL_ICC_SGE : CL_ICC_UGE; break;
	default: return false;
	}
	*out = cl_icmp(p->b, cc, lhs, rhs);
	return true;
}

gb_internal bool cb_emit_float_cmp(cbProcedure *p, TokenKind op, ClValue lhs, ClValue rhs, ClValue *out) {
	u32 cc = CL_FCC_EQ;
	switch (op) {
	case Token_CmpEq: cc = CL_FCC_EQ; break;
	case Token_NotEq: cc = CL_FCC_NE; break;
	case Token_Lt:    cc = CL_FCC_LT; break;
	case Token_LtEq:  cc = CL_FCC_LE; break;
	case Token_Gt:    cc = CL_FCC_GT; break;
	case Token_GtEq:  cc = CL_FCC_GE; break;
	default: return false;
	}
	*out = cl_fcmp(p->b, cc, lhs, rhs);
	return true;
}

gb_internal ClValue cb_emit_scalar_binop(cbProcedure *p, TokenKind op, ClValue lv, ClValue rv, Type *op_type, Type *res_type) {
	if (cb_is_float_type(op_type)) {
		ClValue cmp = 0;
		if (cb_emit_float_cmp(p, op, lv, rv, &cmp)) {
			return cb_bool_to_type(p, cmp, res_type);
		}
		switch (op) {
		case Token_Add: case Token_AddEq: return cl_fadd(p->b, lv, rv);
		case Token_Sub: case Token_SubEq: return cl_fsub(p->b, lv, rv);
		case Token_Mul: case Token_MulEq: return cl_fmul(p->b, lv, rv);
		case Token_Quo: case Token_QuoEq: return cl_fdiv(p->b, lv, rv);
		default:
			cb_errorf(p->gen, "cranelift: unsupported float binop %d", cast(int)op);
			return lv;
		}
	}

	bool is_signed = cb_is_signed_type(op_type);
	ClValue cmp = 0;
	if (cb_emit_int_cmp(p, op, lv, rv, is_signed, &cmp)) {
		return cb_bool_to_type(p, cmp, res_type);
	}
	switch (op) {
	case Token_Add:    case Token_AddEq:    return cl_iadd(p->b, lv, rv);
	case Token_Sub:    case Token_SubEq:    return cl_isub(p->b, lv, rv);
	case Token_Mul:    case Token_MulEq:    return cl_imul(p->b, lv, rv);
	case Token_Quo:    case Token_QuoEq:    return is_signed ? cl_sdiv(p->b, lv, rv) : cl_udiv(p->b, lv, rv);
	case Token_Mod:    case Token_ModEq:    return is_signed ? cl_srem(p->b, lv, rv) : cl_urem(p->b, lv, rv);
	case Token_ModMod: case Token_ModModEq: {
		if (!is_signed) return cl_urem(p->b, lv, rv);
		ClValue r = cl_srem(p->b, lv, rv);
		u32 cl = cb_scalar_cl_type(op_type);
		ClValue z = cl_iconst(p->b, cl, 0);
		ClValue r_neg = cl_icmp(p->b, CL_ICC_SLT, r, z);
		ClValue b_neg = cl_icmp(p->b, CL_ICC_SLT, rv, z);
		ClValue r_pos = cl_icmp(p->b, CL_ICC_SGT, r, z);
		ClValue b_pos = cl_icmp(p->b, CL_ICC_SGT, rv, z);
		ClValue c1 = cl_band(p->b, r_neg, b_pos);
		ClValue c2 = cl_band(p->b, r_pos, b_neg);
		ClValue fix = cl_bor(p->b, c1, c2);
		return cl_select(p->b, fix, cl_iadd(p->b, r, rv), r);
	}
	case Token_And:    case Token_AndEq:    return cl_band(p->b, lv, rv);
	case Token_Or:     case Token_OrEq:     return cl_bor(p->b, lv, rv);
	case Token_Xor:    case Token_XorEq:    return cl_bxor(p->b, lv, rv);
	case Token_AndNot: case Token_AndNotEq: return cl_band(p->b, lv, cl_bnot(p->b, rv));
	case Token_Shl:    case Token_ShlEq:    return cl_ishl(p->b, lv, rv);
	case Token_Shr:    case Token_ShrEq:    return is_signed ? cl_sshr(p->b, lv, rv) : cl_ushr(p->b, lv, rv);
	default:
		cb_errorf(p->gen, "cranelift: unsupported int binop %d", cast(int)op);
		return lv;
	}
}

gb_internal cbValue cb_emit_binary_op(cbProcedure *p, TokenKind op, cbValue lhs, cbValue rhs, Type *result_type) {
	Type *lt = lhs.type != nullptr ? base_type(lhs.type) : nullptr;
	Type *rt = rhs.type != nullptr ? base_type(rhs.type) : nullptr;

	// String comparison (==, !=)
	if (lt != nullptr && lt->kind == Type_Basic && lt->Basic.kind == Basic_string &&
	    rt != nullptr && rt->kind == Type_Basic && rt->Basic.kind == Basic_string &&
	    (op == Token_CmpEq || op == Token_NotEq)) {
		ClValue lptr = lhs.scalars.vals[0], llen = lhs.scalars.vals[1];
		ClValue rptr = rhs.scalars.vals[0], rlen = rhs.scalars.vals[1];
		ClValue same_len = cl_icmp(p->b, CL_ICC_EQ, llen, rlen);
		ClBlock check_bytes = cl_block_new(p->b);
		ClBlock loop_hdr = cl_block_new(p->b);
		ClBlock loop_body = cl_block_new(p->b);
		ClBlock eq_blk = cl_block_new(p->b);
		ClBlock ne_blk = cl_block_new(p->b);
		ClBlock done_blk = cl_block_new(p->b);
		ClVar res_var = cl_declare_var(p->b, CL_I8);
		ClVar idx_var = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, res_var, cl_iconst(p->b, CL_I8, 0));
		cl_def_var(p->b, idx_var, cl_iconst(p->b, CL_I64, 0));
		cb_emit_brif(p, same_len, check_bytes, ne_blk);
		cb_start_block(p, check_bytes);
		cb_emit_jump(p, loop_hdr);
		cb_start_block(p, loop_hdr);
		ClValue i = cl_use_var(p->b, idx_var);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, i, llen), loop_body, eq_blk);
		cb_start_block(p, loop_body);
		ClValue lb = cl_load(p->b, CL_I8, cl_iadd(p->b, lptr, i), 0, CL_MEM_NORMAL);
		ClValue rb = cl_load(p->b, CL_I8, cl_iadd(p->b, rptr, i), 0, CL_MEM_NORMAL);
		cl_def_var(p->b, idx_var, cl_iadd(p->b, i, cl_iconst(p->b, CL_I64, 1)));
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, lb, rb), loop_hdr, ne_blk);
		cb_start_block(p, eq_blk);
		cl_def_var(p->b, res_var, cl_iconst(p->b, CL_I8, op == Token_CmpEq ? 1 : 0));
		cb_emit_jump(p, done_blk);
		cb_start_block(p, ne_blk);
		cl_def_var(p->b, res_var, cl_iconst(p->b, CL_I8, op == Token_CmpEq ? 0 : 1));
		cb_emit_jump(p, done_blk);
		cb_start_block(p, done_blk);
		return cb_scalar_value(cb_bool_to_type(p, cl_use_var(p->b, res_var), result_type), result_type);
	}

	// Fixed-array element-wise math & broadcast (direct in SSA registers when flattenable!)
	bool l_arr = lt != nullptr && lt->kind == Type_Array;
	bool r_arr = rt != nullptr && rt->kind == Type_Array;
	if (l_arr || r_arr) {
		Type *arr_t = l_arr ? lt : rt;
		Type *elem_t = arr_t->Array.elem;
		i64 n = arr_t->Array.count;
		if ((op == Token_CmpEq || op == Token_NotEq) && l_arr && r_arr && lhs.kind == cbVal_Scalars && rhs.kind == cbVal_Scalars && lhs.scalars.count == n) {
			ClValue acc = cl_iconst(p->b, CL_I8, 1);
			for (i64 i = 0; i < n; i++) {
				ClValue c = cb_emit_scalar_binop(p, Token_CmpEq, lhs.scalars.vals[i], rhs.scalars.vals[i], elem_t, t_bool);
				acc = cl_band(p->b, acc, c);
			}
			if (op == Token_NotEq) acc = cl_bxor(p->b, acc, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, acc, result_type), result_type);
		}
		if (l_arr && r_arr && lhs.kind == cbVal_Scalars && rhs.kind == cbVal_Scalars && lhs.scalars.count == rhs.scalars.count) {
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = result_type;
			out.scalars.count = lhs.scalars.count;
			for (isize i = 0; i < lhs.scalars.count; i++) {
				out.scalars.vals[i] = cb_emit_scalar_binop(p, op, lhs.scalars.vals[i], rhs.scalars.vals[i], elem_t, elem_t);
			}
			return out;
		}
		if (l_arr && !r_arr && lhs.kind == cbVal_Scalars && lhs.scalars.count == n) {
			ClValue rs = cb_as_scalar(p, cb_emit_convert(p, rhs, elem_t));
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = result_type;
			out.scalars.count = n;
			for (i64 i = 0; i < n; i++) {
				out.scalars.vals[i] = cb_emit_scalar_binop(p, op, lhs.scalars.vals[i], rs, elem_t, elem_t);
			}
			return out;
		}
		if (!l_arr && r_arr && rhs.kind == cbVal_Scalars && rhs.scalars.count == n) {
			ClValue ls = cb_as_scalar(p, cb_emit_convert(p, lhs, elem_t));
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = result_type;
			out.scalars.count = n;
			for (i64 i = 0; i < n; i++) {
				out.scalars.vals[i] = cb_emit_scalar_binop(p, op, ls, rhs.scalars.vals[i], elem_t, elem_t);
			}
			return out;
		}
	}

	// Pointer equality / arithmetic
	if (cb_is_ptr_like_type(lt) || cb_is_ptr_like_type(rt)) {
		ClValue lv = cb_as_scalar(p, lhs);
		ClValue rv = cb_as_scalar(p, rhs);
		ClValue cmp = 0;
		if (cb_emit_int_cmp(p, op, lv, rv, false, &cmp)) {
			return cb_scalar_value(cb_bool_to_type(p, cmp, result_type), result_type);
		}
	}

	Type *op_t = lhs.type != nullptr ? lhs.type : rhs.type;
	u32 l_cl = cb_scalar_cl_type(lhs.type);
	u32 r_cl = cb_scalar_cl_type(rhs.type);
	ClValue lv = cb_as_scalar(p, lhs);
	ClValue rv = cb_as_scalar(p, rhs);
	if (op != Token_Shl && op != Token_Shr && op != Token_ShlEq && op != Token_ShrEq) {
		if (l_cl != CL_VOID && r_cl != CL_VOID && l_cl != r_cl) {
			if (cb_is_int_type(lhs.type) && cb_is_int_type(rhs.type)) {
				i64 lsz = cb_cl_type_size(l_cl);
				i64 rsz = cb_cl_type_size(r_cl);
				if (lsz < rsz) {
					lv = cb_coerce_int(p, lv, l_cl, r_cl, cb_is_signed_type(lhs.type));
					op_t = rhs.type;
				} else {
					rv = cb_coerce_int(p, rv, r_cl, l_cl, cb_is_signed_type(rhs.type));
				}
			}
		}
	} else if (l_cl != CL_VOID && r_cl != CL_VOID && l_cl != r_cl) {
		rv = cb_coerce_int(p, rv, r_cl, l_cl, false);
	}
	return cb_scalar_value(cb_emit_scalar_binop(p, op, lv, rv, op_t, result_type), result_type);
}

gb_internal cbValue cb_emit_convert(cbProcedure *p, cbValue val, Type *dst_type) {
	if (dst_type == nullptr) return val;
	dst_type = cb_unwrap_single_tuple(dst_type);
	Type *src_t = val.type != nullptr ? base_type(cb_unwrap_single_tuple(val.type)) : nullptr;
	Type *dst_t = base_type(dst_type);
	if (src_t == dst_t || are_types_identical(src_t, dst_t)) {
		val.type = dst_type;
		return val;
	}
	if (cb_is_zero_sized(dst_t)) {
		return cb_empty_value(dst_type);
	}

	// Untyped nil or empty value to aggregate/pointer/slice/string
	if (val.kind == cbVal_Empty || (src_t != nullptr && !is_type_typed(src_t) && is_type_untyped_nil(src_t))) {
		return cb_zero_value(p, dst_type);
	}

	u32 s_cl = cb_scalar_cl_type(src_t);
	u32 d_cl = cb_scalar_cl_type(dst_t);

	// Scalar <-> Scalar
	if (s_cl != CL_VOID && d_cl != CL_VOID) {
		ClValue sv = cb_as_scalar(p, val);
		if (s_cl == d_cl) {
			return cb_scalar_value(sv, dst_type);
		}
		bool s_flt = (s_cl == CL_F32 || s_cl == CL_F64);
		bool d_flt = (d_cl == CL_F32 || d_cl == CL_F64);
		if (!s_flt && !d_flt) {
			return cb_scalar_value(cb_coerce_int(p, sv, s_cl, d_cl, cb_is_signed_type(src_t)), dst_type);
		}
		if (s_flt && d_flt) {
			ClValue out = (d_cl == CL_F64) ? cl_fpromote(p->b, CL_F64, sv) : cl_fdemote(p->b, CL_F32, sv);
			return cb_scalar_value(out, dst_type);
		}
		if (!s_flt && d_flt) {
			bool s_sig = cb_is_signed_type(src_t);
			ClValue wide = cb_coerce_int(p, sv, s_cl, cb_cl_type_size(s_cl) < 4 ? CL_I32 : s_cl, s_sig);
			ClValue out = s_sig ? cl_fcvt_from_sint(p->b, d_cl, wide) : cl_fcvt_from_uint(p->b, d_cl, wide);
			return cb_scalar_value(out, dst_type);
		}
		if (s_flt && !d_flt) {
			bool d_sig = cb_is_signed_type(dst_t);
			u32 tmp_cl = cb_cl_type_size(d_cl) < 4 ? CL_I32 : d_cl;
			ClValue tmp = d_sig ? cl_fcvt_to_sint_sat(p->b, tmp_cl, sv) : cl_fcvt_to_uint_sat(p->b, tmp_cl, sv);
			ClValue out = cb_coerce_int(p, tmp, tmp_cl, d_cl, d_sig);
			return cb_scalar_value(out, dst_type);
		}
	}

	// string <-> cstring
	if (src_t && src_t->kind == Type_Basic && src_t->Basic.kind == Basic_string &&
	    dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_cstring) {
		return cb_scalar_value(val.scalars.vals[0], dst_type);
	}
	if (src_t && src_t->kind == Type_Basic && src_t->Basic.kind == Basic_cstring &&
	    dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_string) {
		ClValue ptr = cb_as_scalar(p, val);
		// Compute strlen inline
		ClVar i_var = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, i_var, cl_iconst(p->b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p->b);
		ClBlock body = cl_block_new(p->b);
		ClBlock done = cl_block_new(p->b);
		cb_emit_jump(p, hdr);
		cb_start_block(p, hdr);
		ClValue i = cl_use_var(p->b, i_var);
		ClValue ch = cl_load(p->b, CL_I8, cl_iadd(p->b, ptr, i), 0, CL_MEM_NORMAL);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, ch, cl_iconst(p->b, CL_I8, 0)), body, done);
		cb_start_block(p, body);
		cl_def_var(p->b, i_var, cl_iadd(p->b, i, cl_iconst(p->b, CL_I64, 1)));
		cb_emit_jump(p, hdr);
		cb_start_block(p, done);
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = dst_type;
		out.scalars.count = 2;
		out.scalars.vals[0] = ptr;
		out.scalars.vals[1] = cl_use_var(p->b, i_var);
		return out;
	}

	// Scalar -> Fixed array broadcast (e.g. f32 -> [3]f32)
	if (s_cl != CL_VOID && dst_t->kind == Type_Array) {
		cbValue ev = cb_emit_convert(p, val, dst_t->Array.elem);
		cbFlatType ft = cb_flatten_type(dst_t);
		if (ft.ok && ft.count == dst_t->Array.count) {
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = dst_type;
			out.scalars.count = ft.count;
			ClValue sv = cb_as_scalar(p, ev);
			for (isize i = 0; i < ft.count; i++) out.scalars.vals[i] = sv;
			return out;
		}
	}

	// Same-layout transmute fallback (e.g. distinct or struct/array bitcast)
	if (src_t && is_type_typed(src_t) && is_type_typed(dst_t) && type_size_of(src_t) == type_size_of(dst_t)) {
		ClValue ptr = cb_value_to_ptr(p, val);
		return cb_load_from_ptr(p, ptr, dst_type);
	}

	val.type = dst_type;
	return val;
}

gb_internal void cb_emit_bounds_check(cbProcedure *p, ClValue idx, ClValue len, Ast *node) {
	if (build_context.no_bounds_check) return;
	if (node != nullptr && (node->state_flags & StateFlag_no_bounds_check)) return;
	if (node != nullptr && (node->state_flags & StateFlag_bounds_check_proven)) return;
	ClValue u_ok = cl_icmp(p->b, CL_ICC_ULT, idx, len);
	ClBlock ok_blk = cl_block_new(p->b);
	ClBlock trap_blk = cl_block_new(p->b);
	cb_emit_brif(p, u_ok, ok_blk, trap_blk);
	cb_start_block(p, trap_blk);
	cl_trap(p->b, 2); // bounds check trap
	p->block_terminated = true;
	cb_start_block(p, ok_blk);
}

gb_internal cbAddr cb_emit_addr(cbProcedure *p, Ast *expr) {
	cbAddr bad = {};
	if (expr == nullptr) return bad;
	switch (expr->kind) {
	case Ast_ParenExpr:
		return cb_emit_addr(p, expr->ParenExpr.expr);
	case Ast_Implicit:
		if (expr->Implicit.kind == Token_context) {
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = t_context;
			a.ptr = p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0);
			return a;
		}
		return bad;
	case Ast_Ident: {
		Entity *e = entity_of_node(expr);
		if (e == nullptr) return bad;
		if (e->kind == Entity_Variable) {
			if (cbLocal *loc = cb_lookup_local(p, e)) {
				return cb_local_to_addr(p, loc);
			}
			// Global variable
			ClGlobalValue gv = cb_import_global(p, e);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = e->type;
			a.ptr = entity_variable_cold(e)->thread_local_model.len != 0
				? cl_tls_value(p->b, CL_I64, gv)
				: cl_symbol_value(p->b, CL_I64, gv);
			return a;
		}
		return bad;
	}
	case Ast_DerefExpr: {
		cbValue pv = cb_emit_expr(p, expr->DerefExpr.expr);
		cbAddr a = {};
		a.kind = cbAddr_Mem;
		a.type = expr->tav.type;
		a.ptr = cb_as_scalar(p, pv);
		return a;
	}
	case Ast_SelectorExpr: {
		// Package-qualified global variable (e.g. pkg.global_var)
		Ast *base_expr = expr->SelectorExpr.expr;
		Entity *base_ent = entity_of_node(base_expr);
		if (base_ent != nullptr && base_ent->kind == Entity_ImportName) {
			if (Entity *qe = entity_of_node(expr)) {
				if (qe->kind == Entity_Variable) {
					if (cbLocal *loc = cb_lookup_local(p, qe)) {
						return cb_local_to_addr(p, loc);
					}
					ClGlobalValue gv = cb_import_global(p, qe);
					cbAddr a = {};
					a.kind = cbAddr_Mem;
					a.type = qe->type;
					a.ptr = entity_variable_cold(qe)->thread_local_model.len != 0
						? cl_tls_value(p->b, CL_I64, gv)
						: cl_symbol_value(p->b, CL_I64, gv);
					return a;
				}
			}
		}
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt == nullptr) {
			cb_errorf(p->gen, "cranelift: selector base has null type in %.*s", LIT(p->name));
			return bad;
		}

		// Vector swizzle lvalue (e.g. v.xy = ...)
		if (expr->SelectorExpr.swizzle_count >= 2) {
			cbAddr *base_addr = permanent_alloc_item<cbAddr>();
			*base_addr = cb_emit_addr(p, base_expr);
			cbAddr a = {};
			a.kind = cbAddr_Swizzle;
			a.type = expr->tav.type;
			a.base = base_addr;
			a.swizzle_count = expr->SelectorExpr.swizzle_count;
			for (u8 i = 0; i < a.swizzle_count; i++) {
				a.swizzle_indices[i] = (expr->SelectorExpr.swizzle_indices >> (i * 2)) & 3;
			}
			return a;
		}

		cbAddr base_addr = {};
		if (bt->kind == Type_Pointer) {
			cbValue pv = cb_emit_expr(p, base_expr);
			base_addr.kind = cbAddr_Mem;
			base_addr.type = bt->Pointer.elem;
			base_addr.ptr = cb_as_scalar(p, pv);
			bt = base_type(bt->Pointer.elem);
		} else {
			base_addr = cb_emit_addr(p, base_expr);
		}

		String fname = expr->SelectorExpr.selector->Ident.token.string;
		if (bt->kind == Type_Array && fname.len == 1) {
			i64 idx = -1;
			switch (fname.text[0]) {
			case 'x': case 'r': idx = 0; break;
			case 'y': case 'g': idx = 1; break;
			case 'z': case 'b': idx = 2; break;
			case 'w': case 'a': idx = 3; break;
			}
			if (idx >= 0) {
				i64 elem_sz = type_size_of(bt->Array.elem);
				if (base_addr.kind == cbAddr_LocalVars) {
					cbFlatType eft = cb_flatten_type(bt->Array.elem);
					if (eft.ok) {
						cbAddr a = base_addr;
						a.type = bt->Array.elem;
						a.leaf_start += idx * eft.count;
						a.leaf_count = eft.count;
						return a;
					}
				}
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = bt->Array.elem;
				a.ptr = cl_iadd(p->b, base_addr.ptr, cl_iconst(p->b, CL_I64, idx * elem_sz));
				return a;
			}
		}

		if (bt->kind == Type_Struct) {
			Selection sel = lookup_field(bt, string_interner_insert(fname), false);
			if (sel.entity != nullptr) {
				i64 off = type_offset_of_from_selection(bt, sel);
				if (base_addr.kind == cbAddr_LocalVars) {
					cbFlatType eft = cb_flatten_type(sel.entity->type);
					if (eft.ok) {
						// Find leaf index matching byte offset
						isize base_off = base_addr.local->flat.leaves[base_addr.leaf_start].byte_offset;
						for (isize li = base_addr.leaf_start; li < base_addr.leaf_start + base_addr.leaf_count; li++) {
							if (base_addr.local->flat.leaves[li].byte_offset == base_off + off) {
								cbAddr a = base_addr;
								a.type = sel.entity->type;
								a.leaf_start = li;
								a.leaf_count = eft.count;
								return a;
							}
						}
					}
				}
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = sel.entity->type;
				a.ptr = off == 0 ? base_addr.ptr : cl_iadd(p->b, base_addr.ptr, cl_iconst(p->b, CL_I64, off));
				return a;
			}
		}
		if (bt->kind == Type_BitField) {
			for (isize i = 0; i < bt->BitField.fields.count; i++) {
				if (bt->BitField.fields[i]->token.string == fname) {
					cbValue bv = cb_load_addr(p, base_addr);
					u32 back_cl = cb_scalar_cl_type(bt->BitField.backing_type);
					i64 off = bt->BitField.bit_offsets[i];
					i64 bits = bt->BitField.bit_sizes[i];
					ClValue raw = cb_as_scalar(p, bv);
					if (off > 0) raw = cl_ushr(p->b, raw, cl_iconst(p->b, back_cl, off));
					u64 mask = (bits >= 64) ? ~0ull : ((1ull << bits) - 1ull);
					if (bits < 64) raw = cl_band(p->b, raw, cl_iconst(p->b, back_cl, cast(i64)mask));
					if (cb_is_signed_type(bt->BitField.fields[i]->type) && bits < 64) {
						i64 sh = cb_cl_type_size(back_cl) * 8 - bits;
						raw = cl_sshr(p->b, cl_ishl(p->b, raw, cl_iconst(p->b, back_cl, sh)), cl_iconst(p->b, back_cl, sh));
					}
					u32 fcl = cb_scalar_cl_type(bt->BitField.fields[i]->type);
					raw = cb_coerce_int(p, raw, back_cl, fcl, cb_is_signed_type(bt->BitField.fields[i]->type));
					// Return as temp memory slot only if needed; rvalue callers should use cb_emit_expr.
					return cbAddr{cbAddr_Mem, bt->BitField.fields[i]->type, nullptr, 0, 0, cb_value_to_ptr(p, cb_scalar_value(raw, bt->BitField.fields[i]->type)), nullptr, 0, {}};
				}
			}
		}
		cb_errorf(p->gen, "cranelift: unhandled selector in %.*s (field=%.*s, bt_kind=%d)", LIT(p->name), LIT(fname), cast(int)bt->kind);
		return bad;
	}
	case Ast_IndexExpr: {
		Ast *base_expr = expr->IndexExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt == nullptr) return bad;
		Ast *idx_expr = expr->IndexExpr.index;
		if (bt->kind == Type_Array) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			if (idx_expr->tav.mode == Addressing_Constant && base_addr.kind == cbAddr_LocalVars) {
				i64 ci = exact_value_to_i64(idx_expr->tav.value());
				cbFlatType eft = cb_flatten_type(bt->Array.elem);
				if (eft.ok) {
					cbAddr a = base_addr;
					a.type = bt->Array.elem;
					a.leaf_start += ci * eft.count;
					a.leaf_count = eft.count;
					return a;
				}
			}
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_coerce_int(p, cb_as_scalar(p, iv), cb_scalar_cl_type(iv.type), CL_I64, cb_is_signed_type(iv.type));
			cb_emit_bounds_check(p, idx, cl_iconst(p->b, CL_I64, bt->Array.count), expr);
			i64 elem_sz = type_size_of(bt->Array.elem);
			ClValue off = cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz));
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->Array.elem;
			a.ptr = cl_iadd(p->b, base_addr.ptr, off);
			return a;
		}
		if (bt->kind == Type_Slice) {
			cbValue sv = cb_emit_expr(p, base_expr);
			ClValue data_ptr = sv.scalars.vals[0];
			ClValue slice_len = sv.scalars.vals[1];
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_coerce_int(p, cb_as_scalar(p, iv), cb_scalar_cl_type(iv.type), CL_I64, cb_is_signed_type(iv.type));
			cb_emit_bounds_check(p, idx, slice_len, expr);
			i64 elem_sz = type_size_of(bt->Slice.elem);
			ClValue off = cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz));
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->Slice.elem;
			a.ptr = cl_iadd(p->b, data_ptr, off);
			return a;
		}
		if (bt->kind == Type_MultiPointer) {
			cbValue pv = cb_emit_expr(p, base_expr);
			ClValue data_ptr = cb_as_scalar(p, pv);
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_coerce_int(p, cb_as_scalar(p, iv), cb_scalar_cl_type(iv.type), CL_I64, cb_is_signed_type(iv.type));
			i64 elem_sz = type_size_of(bt->MultiPointer.elem);
			ClValue off = cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz));
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->MultiPointer.elem;
			a.ptr = cl_iadd(p->b, data_ptr, off);
			return a;
		}
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string) {
			cbValue sv = cb_emit_expr(p, base_expr);
			ClValue data_ptr = sv.scalars.vals[0];
			ClValue str_len = sv.scalars.vals[1];
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_coerce_int(p, cb_as_scalar(p, iv), cb_scalar_cl_type(iv.type), CL_I64, cb_is_signed_type(iv.type));
			cb_emit_bounds_check(p, idx, str_len, expr);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = t_u8;
			a.ptr = cl_iadd(p->b, data_ptr, idx);
			return a;
		}
		cb_errorf(p->gen, "cranelift: unhandled index expr in %.*s (bt_kind=%d)", LIT(p->name), cast(int)bt->kind);
		return bad;
	}
	default:
		break;
	}
	// Fallback: evaluate rvalue and spill to temp slot if caller needs addressable storage.
	cbValue rv = cb_emit_expr(p, expr);
	cbAddr a = {};
	a.kind = cbAddr_Mem;
	a.type = rv.type;
	a.ptr = cb_value_to_ptr(p, rv);
	return a;
}

gb_internal cbValue cb_emit_builtin_call(cbProcedure *p, Ast *call_node, BuiltinProcId id) {
	Slice<Ast *> args = call_node->CallExpr.args;
	Type *res_t = call_node->tav.type;
	switch (id) {
	case BuiltinProc_len: {
		if (args.count != 1) break;
		cbValue av = cb_emit_expr(p, args[0]);
		Type *bt = av.type != nullptr ? base_type(av.type) : nullptr;
		if (bt == nullptr) break;
		if (bt->kind == Type_Array) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->Array.count), res_t);
		if (bt->kind == Type_Slice || (bt->kind == Type_Basic && bt->Basic.kind == Basic_string)) {
			return cb_scalar_value(av.scalars.vals[1], res_t);
		}
		return cb_scalar_value(cl_iconst(p->b, CL_I64, 0), res_t);
	}
	case BuiltinProc_cap: {
		if (args.count != 1) break;
		cbValue av = cb_emit_expr(p, args[0]);
		Type *bt = av.type != nullptr ? base_type(av.type) : nullptr;
		if (bt && bt->kind == Type_Array) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->Array.count), res_t);
		if (bt && bt->kind == Type_Slice) return cb_scalar_value(av.scalars.vals[1], res_t);
		return cb_scalar_value(cl_iconst(p->b, CL_I64, 0), res_t);
	}
	case BuiltinProc_raw_data: {
		if (args.count != 1) break;
		Ast *a = args[0];
		Type *bt = a->tav.type != nullptr ? base_type(a->tav.type) : nullptr;
		if (bt && bt->kind == Type_Array) {
			return cb_scalar_value(cb_addr_to_ptr(p, cb_emit_addr(p, a)), res_t);
		}
		cbValue av = cb_emit_expr(p, a);
		if (bt && (bt->kind == Type_Slice || (bt->kind == Type_Basic && bt->Basic.kind == Basic_string))) {
			return cb_scalar_value(av.scalars.vals[0], res_t);
		}
		return cb_scalar_value(cb_as_scalar(p, av), res_t);
	}
	case BuiltinProc_abs: {
		if (args.count != 1) break;
		cbValue x = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
		ClValue xv = cb_as_scalar(p, x);
		if (cb_is_float_type(res_t)) return cb_scalar_value(cl_fabs(p->b, xv), res_t);
		if (cb_is_signed_type(res_t)) return cb_scalar_value(cl_iabs(p->b, xv), res_t);
		return x;
	}
	case BuiltinProc_min: {
		if (args.count < 1) break;
		cbValue acc = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
		for (isize i = 1; i < args.count; i++) {
			cbValue cur = cb_emit_convert(p, cb_emit_expr(p, args[i], res_t), res_t);
			ClValue a = cb_as_scalar(p, acc), b = cb_as_scalar(p, cur);
			if (cb_is_float_type(res_t)) acc = cb_scalar_value(cl_fmin(p->b, a, b), res_t);
			else if (cb_is_signed_type(res_t)) acc = cb_scalar_value(cl_smin(p->b, a, b), res_t);
			else acc = cb_scalar_value(cl_umin(p->b, a, b), res_t);
		}
		return acc;
	}
	case BuiltinProc_max: {
		if (args.count < 1) break;
		cbValue acc = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
		for (isize i = 1; i < args.count; i++) {
			cbValue cur = cb_emit_convert(p, cb_emit_expr(p, args[i], res_t), res_t);
			ClValue a = cb_as_scalar(p, acc), b = cb_as_scalar(p, cur);
			if (cb_is_float_type(res_t)) acc = cb_scalar_value(cl_fmax(p->b, a, b), res_t);
			else if (cb_is_signed_type(res_t)) acc = cb_scalar_value(cl_smax(p->b, a, b), res_t);
			else acc = cb_scalar_value(cl_umax(p->b, a, b), res_t);
		}
		return acc;
	}
	case BuiltinProc_clamp: {
		if (args.count != 3) break;
		ClValue v = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t));
		ClValue lo = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t));
		ClValue hi = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[2], res_t), res_t));
		if (cb_is_float_type(res_t)) return cb_scalar_value(cl_fmin(p->b, cl_fmax(p->b, v, lo), hi), res_t);
		if (cb_is_signed_type(res_t)) return cb_scalar_value(cl_smin(p->b, cl_smax(p->b, v, lo), hi), res_t);
		return cb_scalar_value(cl_umin(p->b, cl_umax(p->b, v, lo), hi), res_t);
	}
	case BuiltinProc_swizzle: {
		if (args.count < 2) break;
		cbValue vec = cb_emit_expr(p, args[0]);
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = res_t;
		out.scalars.count = args.count - 1;
		for (isize i = 1; i < args.count; i++) {
			i64 lane = exact_value_to_i64(args[i]->tav.value());
			if (vec.kind == cbVal_Scalars) {
				out.scalars.vals[i - 1] = vec.scalars.vals[lane];
			} else {
				Type *bt = base_type(vec.type);
				i64 esz = type_size_of(bt->Array.elem);
				u32 ecl = cb_scalar_cl_type(bt->Array.elem);
				out.scalars.vals[i - 1] = cl_load(p->b, ecl, vec.addr, cast(i32)(lane * esz), CL_MEM_NORMAL);
			}
		}
		return out;
	}
	case BuiltinProc_unreachable: {
		cl_trap(p->b, 4);
		p->block_terminated = true;
		return cb_empty_value(res_t);
	}
	case BuiltinProc_size_of:
		if (res_t && call_node->tav.mode == Addressing_Constant) {
			return cb_emit_const_value(p, call_node->tav.value(), res_t);
		}
		return cb_scalar_value(cl_iconst(p->b, CL_I64, args.count >= 1 ? type_size_of(args[0]->tav.type) : 0), res_t);
	case BuiltinProc_align_of:
		if (res_t && call_node->tav.mode == Addressing_Constant) {
			return cb_emit_const_value(p, call_node->tav.value(), res_t);
		}
		return cb_scalar_value(cl_iconst(p->b, CL_I64, args.count >= 1 ? type_align_of(args[0]->tav.type) : 1), res_t);
	case BuiltinProc_trap:
		cl_trap(p->b, 1);
		p->block_terminated = true;
		return cb_empty_value(res_t);
	case BuiltinProc_debug_trap:
		cl_debugtrap(p->b);
		return cb_empty_value(res_t);
	case BuiltinProc_cpu_relax:
	case BuiltinProc_prefetch_read_instruction:
	case BuiltinProc_prefetch_read_data:
	case BuiltinProc_prefetch_write_instruction:
	case BuiltinProc_prefetch_write_data:
		return cb_empty_value(res_t);
	case BuiltinProc_sqrt:
		if (args.count == 1) {
			cbValue x = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
			return cb_scalar_value(cl_sqrt(p->b, cb_as_scalar(p, x)), res_t);
		}
		break;
	case BuiltinProc_fused_mul_add:
		if (args.count == 3) {
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t));
			ClValue c = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[2], res_t), res_t));
			return cb_scalar_value(cl_fma(p->b, a, b, c), res_t);
		}
		break;
	case BuiltinProc_count_ones:
		if (args.count == 1) return cb_scalar_value(cl_popcnt(p->b, cb_as_scalar(p, cb_emit_expr(p, args[0], res_t))), res_t);
		break;
	case BuiltinProc_count_leading_zeros:
		if (args.count == 1) return cb_scalar_value(cl_clz(p->b, cb_as_scalar(p, cb_emit_expr(p, args[0], res_t))), res_t);
		break;
	case BuiltinProc_count_trailing_zeros:
		if (args.count == 1) return cb_scalar_value(cl_ctz(p->b, cb_as_scalar(p, cb_emit_expr(p, args[0], res_t))), res_t);
		break;
	case BuiltinProc_reverse_bits:
		if (args.count == 1) return cb_scalar_value(cl_bitrev(p->b, cb_as_scalar(p, cb_emit_expr(p, args[0], res_t))), res_t);
		break;
	case BuiltinProc_byte_swap:
		if (args.count == 1) return cb_scalar_value(cl_bswap(p->b, cb_as_scalar(p, cb_emit_expr(p, args[0], res_t))), res_t);
		break;
	case BuiltinProc_overflow_add:
	case BuiltinProc_overflow_sub:
	case BuiltinProc_overflow_mul:
		if (args.count == 2) {
			Type *vt = args[0]->tav.type;
			u32 cl = cb_scalar_cl_type(vt);
			bool is_sig = cb_is_signed_type(vt);
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt));
			ClValue z = cl_iconst(p->b, cl, 0);
			ClValue res = z;
			ClValue ov = cl_iconst(p->b, CL_I8, 0);
			if (id == BuiltinProc_overflow_add) {
				res = cl_iadd(p->b, a, b);
				if (is_sig) ov = cl_icmp(p->b, CL_ICC_SLT, cl_band(p->b, cl_bxor(p->b, a, res), cl_bxor(p->b, b, res)), z);
				else ov = cl_icmp(p->b, CL_ICC_ULT, res, a);
			} else if (id == BuiltinProc_overflow_sub) {
				res = cl_isub(p->b, a, b);
				if (is_sig) ov = cl_icmp(p->b, CL_ICC_SLT, cl_band(p->b, cl_bxor(p->b, a, b), cl_bxor(p->b, a, res)), z);
				else ov = cl_icmp(p->b, CL_ICC_UGT, res, a);
			} else {
				res = cl_imul(p->b, a, b);
				// Exact overflow check via division when a != 0 (plus signed min_int * -1).
				ClValue a_nz = cl_icmp(p->b, CL_ICC_NE, a, z);
				ClBlock nz_blk = cl_block_new(p->b);
				ClBlock done_blk = cl_block_new(p->b);
				ClVar ov_var = cl_declare_var(p->b, CL_I8);
				cl_def_var(p->b, ov_var, cl_iconst(p->b, CL_I8, 0));
				cb_emit_brif(p, a_nz, nz_blk, done_blk);
				cb_start_block(p, nz_blk);
				ClValue q = is_sig ? cl_sdiv(p->b, res, a) : cl_udiv(p->b, res, a);
				cl_def_var(p->b, ov_var, cl_icmp(p->b, CL_ICC_NE, q, b));
				cb_emit_jump(p, done_blk);
				cb_start_block(p, done_blk);
				ov = cl_use_var(p->b, ov_var);
			}
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = res_t;
			out.scalars.count = 2;
			out.scalars.vals[0] = res;
			out.scalars.vals[1] = ov;
			return out;
		}
		break;
	case BuiltinProc_saturating_add:
	case BuiltinProc_saturating_sub:
		if (args.count == 2) {
			u32 cl = cb_scalar_cl_type(res_t);
			bool is_sig = cb_is_signed_type(res_t);
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t));
			ClValue z = cl_iconst(p->b, cl, 0);
			if (id == BuiltinProc_saturating_add) {
				ClValue res = cl_iadd(p->b, a, b);
				if (!is_sig) {
					ClValue ov = cl_icmp(p->b, CL_ICC_ULT, res, a);
					return cb_scalar_value(cl_select(p->b, ov, cl_iconst(p->b, cl, -1), res), res_t);
				}
				return cb_scalar_value(res, res_t);
			} else {
				ClValue res = cl_isub(p->b, a, b);
				if (!is_sig) {
					ClValue under = cl_icmp(p->b, CL_ICC_UGT, res, a);
					return cb_scalar_value(cl_select(p->b, under, z, res), res_t);
				}
				return cb_scalar_value(res, res_t);
			}
		}
		break;
	case BuiltinProc_mem_copy:
	case BuiltinProc_mem_copy_non_overlapping:
		if (args.count == 3) {
			ClValue dst = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			ClValue src = cb_as_scalar(p, cb_emit_expr(p, args[1]));
			cbValue lv = cb_emit_expr(p, args[2], t_int);
			ClValue len = cb_coerce_int(p, cb_as_scalar(p, lv), cb_scalar_cl_type(lv.type), CL_I64, cb_is_signed_type(lv.type));
			cl_call_memcpy(p->b, p->gen->mod, dst, src, len, 1, 1);
			return cb_empty_value(res_t);
		}
		break;
	case BuiltinProc_mem_zero:
	case BuiltinProc_mem_zero_volatile:
		if (args.count == 2) {
			ClValue dst = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			cbValue lv = cb_emit_expr(p, args[1], t_int);
			ClValue len = cb_coerce_int(p, cb_as_scalar(p, lv), cb_scalar_cl_type(lv.type), CL_I64, cb_is_signed_type(lv.type));
			cl_call_memset(p->b, p->gen->mod, dst, cl_iconst(p->b, CL_I8, 0), len, 1);
			return cb_empty_value(res_t);
		}
		break;
	case BuiltinProc_ptr_offset:
		if (args.count == 2) {
			cbValue pv = cb_emit_expr(p, args[0]);
			cbValue iv = cb_emit_expr(p, args[1], t_int);
			Type *bt = base_type(pv.type);
			Type *et = bt->kind == Type_MultiPointer ? bt->MultiPointer.elem : (bt->kind == Type_Pointer ? bt->Pointer.elem : t_u8);
			i64 esz = gb_max(1, type_size_of(et));
			ClValue idx = cb_coerce_int(p, cb_as_scalar(p, iv), cb_scalar_cl_type(iv.type), CL_I64, cb_is_signed_type(iv.type));
			return cb_scalar_value(cl_iadd(p->b, cb_as_scalar(p, pv), cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, esz))), res_t);
		}
		break;
	case BuiltinProc_ptr_sub:
		if (args.count == 2) {
			cbValue av = cb_emit_expr(p, args[0]);
			cbValue bv = cb_emit_expr(p, args[1]);
			Type *bt = base_type(av.type);
			Type *et = bt->kind == Type_MultiPointer ? bt->MultiPointer.elem : (bt->kind == Type_Pointer ? bt->Pointer.elem : t_u8);
			i64 esz = gb_max(1, type_size_of(et));
			ClValue diff = cl_isub(p->b, cb_as_scalar(p, av), cb_as_scalar(p, bv));
			return cb_scalar_value(esz == 1 ? diff : cl_sdiv(p->b, diff, cl_iconst(p->b, CL_I64, esz)), res_t);
		}
		break;
	case BuiltinProc_volatile_load:
	case BuiltinProc_unaligned_load:
	case BuiltinProc_non_temporal_load:
		if (args.count == 1) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			return cb_load_from_ptr(p, ptr, res_t);
		}
		break;
	case BuiltinProc_volatile_store:
	case BuiltinProc_unaligned_store:
	case BuiltinProc_non_temporal_store:
		if (args.count == 2) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			cbValue val = cb_emit_expr(p, args[1]);
			cb_store_to_ptr(p, ptr, val, val.type);
			return cb_empty_value(res_t);
		}
		break;
	case BuiltinProc_expect:
	case BuiltinProc_likely:
	case BuiltinProc_unlikely:
		if (args.count >= 1) return cb_emit_expr(p, args[0], res_t);
		break;
	case BuiltinProc_atomic_thread_fence:
	case BuiltinProc_atomic_signal_fence:
		cl_fence(p->b);
		return cb_empty_value(res_t);
	case BuiltinProc_atomic_load:
	case BuiltinProc_atomic_load_explicit:
		if (args.count >= 1) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			u32 cl = cb_scalar_cl_type(res_t);
			return cb_scalar_value(cl_atomic_load(p->b, cl, ptr, CL_MEM_NORMAL), res_t);
		}
		break;
	case BuiltinProc_atomic_store:
	case BuiltinProc_atomic_store_explicit:
		if (args.count >= 2) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			cbValue val = cb_emit_expr(p, args[1]);
			cl_atomic_store(p->b, cb_as_scalar(p, val), ptr, CL_MEM_NORMAL);
			return cb_empty_value(res_t);
		}
		break;
	case BuiltinProc_atomic_add:
	case BuiltinProc_atomic_add_explicit:
	case BuiltinProc_atomic_sub:
	case BuiltinProc_atomic_sub_explicit:
	case BuiltinProc_atomic_and:
	case BuiltinProc_atomic_and_explicit:
	case BuiltinProc_atomic_or:
	case BuiltinProc_atomic_or_explicit:
	case BuiltinProc_atomic_xor:
	case BuiltinProc_atomic_xor_explicit:
	case BuiltinProc_atomic_exchange:
	case BuiltinProc_atomic_exchange_explicit:
		if (args.count >= 2) {
			u32 op = CL_ATOMIC_ADD;
			switch (id) {
			case BuiltinProc_atomic_add: case BuiltinProc_atomic_add_explicit: op = CL_ATOMIC_ADD; break;
			case BuiltinProc_atomic_sub: case BuiltinProc_atomic_sub_explicit: op = CL_ATOMIC_SUB; break;
			case BuiltinProc_atomic_and: case BuiltinProc_atomic_and_explicit: op = CL_ATOMIC_AND; break;
			case BuiltinProc_atomic_or:  case BuiltinProc_atomic_or_explicit:  op = CL_ATOMIC_OR;  break;
			case BuiltinProc_atomic_xor: case BuiltinProc_atomic_xor_explicit: op = CL_ATOMIC_XOR; break;
			case BuiltinProc_atomic_exchange: case BuiltinProc_atomic_exchange_explicit: op = CL_ATOMIC_XCHG; break;
			}
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			cbValue val = cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t);
			u32 cl = cb_scalar_cl_type(res_t);
			return cb_scalar_value(cl_atomic_rmw(p->b, cl, op, ptr, cb_as_scalar(p, val), CL_MEM_NORMAL), res_t);
		}
		break;
	case BuiltinProc_atomic_compare_exchange_strong:
	case BuiltinProc_atomic_compare_exchange_strong_explicit:
	case BuiltinProc_atomic_compare_exchange_weak:
	case BuiltinProc_atomic_compare_exchange_weak_explicit:
		if (args.count >= 3) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			Type *vt = args[1]->tav.type;
			ClValue expected = cb_as_scalar(p, cb_emit_expr(p, args[1], vt));
			ClValue desired  = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[2], vt), vt));
			ClValue old = cl_atomic_cas(p->b, ptr, expected, desired, CL_MEM_NORMAL);
			ClValue ok = cl_icmp(p->b, CL_ICC_EQ, old, expected);
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = res_t;
			out.scalars.count = 2;
			out.scalars.vals[0] = old;
			out.scalars.vals[1] = ok;
			return out;
		}
		break;
	case BuiltinProc_simd_add:
	case BuiltinProc_simd_sub:
	case BuiltinProc_simd_mul:
	case BuiltinProc_simd_div:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt));
			if (id == BuiltinProc_simd_add) return cb_scalar_value(is_flt ? cl_fadd(p->b, a, b) : cl_iadd(p->b, a, b), vt);
			if (id == BuiltinProc_simd_sub) return cb_scalar_value(is_flt ? cl_fsub(p->b, a, b) : cl_isub(p->b, a, b), vt);
			if (id == BuiltinProc_simd_mul) return cb_scalar_value(is_flt ? cl_fmul(p->b, a, b) : cl_imul(p->b, a, b), vt);
			if (is_flt) return cb_scalar_value(cl_fdiv(p->b, a, b), vt);
			u32 vcl = cb_scalar_cl_type(vt);
			ClValue out = cb_zero_cl_value(p, vcl);
			i64 lanes = bt->SimdVector.count;
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_extractlane(p->b, a, cast(u8)i);
				ClValue lb = cl_extractlane(p->b, b, cast(u8)i);
				ClValue lr = is_sig ? cl_sdiv(p->b, la, lb) : cl_udiv(p->b, la, lb);
				out = cl_insertlane(p->b, out, lr, cast(u8)i);
			}
			return cb_scalar_value(out, vt);
		}
		break;
	case BuiltinProc_simd_bit_and:
	case BuiltinProc_simd_bit_or:
	case BuiltinProc_simd_bit_xor:
	case BuiltinProc_simd_bit_and_not:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt));
			if (id == BuiltinProc_simd_bit_and) return cb_scalar_value(cl_band(p->b, a, b), vt);
			if (id == BuiltinProc_simd_bit_or)  return cb_scalar_value(cl_bor(p->b, a, b), vt);
			if (id == BuiltinProc_simd_bit_xor) return cb_scalar_value(cl_bxor(p->b, a, b), vt);
			return cb_scalar_value(cl_band(p->b, a, cl_bnot(p->b, b)), vt);
		}
		break;
	case BuiltinProc_simd_shl:
	case BuiltinProc_simd_shr:
	case BuiltinProc_simd_shl_masked:
	case BuiltinProc_simd_shr_masked:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : t_u32;
			bool is_shl = (id == BuiltinProc_simd_shl || id == BuiltinProc_simd_shl_masked);
			bool is_masked = (id == BuiltinProc_simd_shl_masked || id == BuiltinProc_simd_shr_masked);
			bool is_sig = cb_is_signed_type(et);
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 lane_bits = type_size_of(et) * 8;
			u32 vcl = cb_scalar_cl_type(vt);
			u32 ecl = cb_scalar_cl_type(et);
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));

			// Fast path: uniform constant splat shift amount (Cranelift vector shift takes scalar i32).
			bool has_splat = false;
			i64 splat_val = 0;
			Ast *rhs_ast = unparen_expr(args[1]);
			Ast *clit = nullptr;
			if (rhs_ast->kind == Ast_CompoundLit) {
				clit = rhs_ast;
			} else if (rhs_ast->tav.mode == Addressing_Constant && rhs_ast->tav.value().kind == ExactValue_Compound) {
				if (rhs_ast->tav.value().value_compound != nullptr && rhs_ast->tav.value().value_compound->kind == Ast_CompoundLit) {
					clit = rhs_ast->tav.value().value_compound;
				}
			}
			if (clit != nullptr && clit->CompoundLit.elems.count > 0) {
				bool all_eq = true;
				bool first_set = false;
				for (Ast *el : clit->CompoundLit.elems) {
					if (el->kind == Ast_FieldValue || el->tav.mode != Addressing_Constant) {
						all_eq = false;
						break;
					}
					i64 ev = exact_value_to_i64(el->tav.value());
					if (!first_set) {
						splat_val = ev;
						first_set = true;
					} else if (ev != splat_val) {
						all_eq = false;
						break;
					}
				}
				if (all_eq && first_set) {
					has_splat = true;
				}
			}

			if (has_splat && vcl != CL_VOID) {
				if (is_masked) {
					i64 sh = splat_val & (lane_bits - 1);
					ClValue sc = cl_iconst(p->b, CL_I32, sh);
					ClValue r = is_shl ? cl_ishl(p->b, a, sc) : (is_sig ? cl_sshr(p->b, a, sc) : cl_ushr(p->b, a, sc));
					return cb_scalar_value(r, vt);
				}
				if (splat_val < 0 || splat_val >= lane_bits) {
					if (!is_shl && is_sig) {
						return cb_scalar_value(cl_sshr(p->b, a, cl_iconst(p->b, CL_I32, lane_bits - 1)), vt);
					}
					return cb_scalar_value(cb_zero_cl_value(p, vcl), vt);
				}
				ClValue sc = cl_iconst(p->b, CL_I32, splat_val);
				ClValue r = is_shl ? cl_ishl(p->b, a, sc) : (is_sig ? cl_sshr(p->b, a, sc) : cl_ushr(p->b, a, sc));
				return cb_scalar_value(r, vt);
			}

			// General fallback: per-lane shift.
			ClValue b = cb_as_scalar(p, cb_emit_expr(p, args[1]));
			ClValue out = cb_zero_cl_value(p, vcl);
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_extractlane(p->b, a, cast(u8)i);
				ClValue lb = cl_extractlane(p->b, b, cast(u8)i);
				u32 lb_cl = cl_value_type(p->b, lb);
				ClValue sh = lb;
				if (is_masked) {
					ClValue mask = cl_iconst(p->b, lb_cl, lane_bits - 1);
					sh = cl_band(p->b, lb, mask);
					ClValue lr = is_shl ? cl_ishl(p->b, la, sh) : (is_sig ? cl_sshr(p->b, la, sh) : cl_ushr(p->b, la, sh));
					out = cl_insertlane(p->b, out, lr, cast(u8)i);
				} else {
					ClValue oob = cl_icmp(p->b, CL_ICC_UGE, lb, cl_iconst(p->b, lb_cl, lane_bits));
					ClValue clamped = cl_select(p->b, oob, cl_iconst(p->b, lb_cl, is_sig && !is_shl ? lane_bits - 1 : 0), lb);
					ClValue shifted = is_shl ? cl_ishl(p->b, la, clamped) : (is_sig ? cl_sshr(p->b, la, clamped) : cl_ushr(p->b, la, clamped));
					ClValue lr = (!is_shl && is_sig) ? shifted : cl_select(p->b, oob, cl_iconst(p->b, ecl, 0), shifted);
					out = cl_insertlane(p->b, out, lr, cast(u8)i);
				}
			}
			return cb_scalar_value(out, vt);
		}
		break;
	case BuiltinProc_simd_min:
	case BuiltinProc_simd_max:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt));
			if (cb_is_float_type(et)) return cb_scalar_value(id == BuiltinProc_simd_min ? cl_fmin(p->b, a, b) : cl_fmax(p->b, a, b), vt);
			if (cb_is_signed_type(et)) return cb_scalar_value(id == BuiltinProc_simd_min ? cl_smin(p->b, a, b) : cl_smax(p->b, a, b), vt);
			return cb_scalar_value(id == BuiltinProc_simd_min ? cl_umin(p->b, a, b) : cl_umax(p->b, a, b), vt);
		}
		break;
	case BuiltinProc_simd_neg:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			return cb_scalar_value(cb_is_float_type(et) ? cl_fneg(p->b, a) : cl_ineg(p->b, a), vt);
		}
		break;
	case BuiltinProc_simd_abs:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			return cb_scalar_value(cb_is_float_type(et) ? cl_fabs(p->b, a) : cl_iabs(p->b, a), vt);
		}
		break;
	case BuiltinProc_simd_lanes_eq:
	case BuiltinProc_simd_lanes_ne:
	case BuiltinProc_simd_lanes_lt:
	case BuiltinProc_simd_lanes_le:
	case BuiltinProc_simd_lanes_gt:
	case BuiltinProc_simd_lanes_ge:
		if (args.count == 2) {
			Type *at = args[0]->tav.type;
			Type *bt = base_type(at);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : at;
			ClValue a = cb_as_scalar(p, cb_emit_expr(p, args[0], at));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], at), at));
			if (cb_is_float_type(et)) {
				u32 fcc = CL_FCC_EQ;
				switch (id) {
				case BuiltinProc_simd_lanes_eq: fcc = CL_FCC_EQ; break;
				case BuiltinProc_simd_lanes_ne: fcc = CL_FCC_NE; break;
				case BuiltinProc_simd_lanes_lt: fcc = CL_FCC_LT; break;
				case BuiltinProc_simd_lanes_le: fcc = CL_FCC_LE; break;
				case BuiltinProc_simd_lanes_gt: fcc = CL_FCC_GT; break;
				case BuiltinProc_simd_lanes_ge: fcc = CL_FCC_GE; break;
				}
				return cb_scalar_value(cl_fcmp(p->b, fcc, a, b), res_t);
			}
			bool is_sig = cb_is_signed_type(et);
			u32 icc = CL_ICC_EQ;
			switch (id) {
			case BuiltinProc_simd_lanes_eq: icc = CL_ICC_EQ; break;
			case BuiltinProc_simd_lanes_ne: icc = CL_ICC_NE; break;
			case BuiltinProc_simd_lanes_lt: icc = is_sig ? CL_ICC_SLT : CL_ICC_ULT; break;
			case BuiltinProc_simd_lanes_le: icc = is_sig ? CL_ICC_SLE : CL_ICC_ULE; break;
			case BuiltinProc_simd_lanes_gt: icc = is_sig ? CL_ICC_SGT : CL_ICC_UGT; break;
			case BuiltinProc_simd_lanes_ge: icc = is_sig ? CL_ICC_SGE : CL_ICC_UGE; break;
			}
			return cb_scalar_value(cl_icmp(p->b, icc, a, b), res_t);
		}
		break;
	case BuiltinProc_simd_select:
		if (args.count == 3) {
			ClValue cond = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			ClValue tval = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t));
			ClValue fval = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[2], res_t), res_t));
			return cb_scalar_value(cl_bitselect(p->b, cond, tval, fval), res_t);
		}
		break;
	case BuiltinProc_simd_extract_msbs:
		if (args.count == 1) {
			ClValue v = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			u32 dst_cl = cb_scalar_cl_type(res_t);
			if (dst_cl == CL_VOID) dst_cl = CL_I32;
			ClValue bits = cl_vhigh_bits(p->b, dst_cl, v);
			return cb_scalar_value(bits, res_t);
		}
		break;
	case BuiltinProc_simd_extract:
		if (args.count == 2) {
			ClValue v = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			i64 lane = exact_value_to_i64(args[1]->tav.value());
			return cb_scalar_value(cl_extractlane(p->b, v, cast(u8)lane), res_t);
		}
		break;
	case BuiltinProc_simd_replace:
		if (args.count == 3) {
			ClValue v = cb_as_scalar(p, cb_emit_expr(p, args[0], res_t));
			i64 lane = exact_value_to_i64(args[1]->tav.value());
			Type *bt = base_type(res_t);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : args[2]->tav.type;
			ClValue val = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[2], et), et));
			return cb_scalar_value(cl_insertlane(p->b, v, val, cast(u8)lane), res_t);
		}
		break;
	case BuiltinProc_simd_reduce_min:
	case BuiltinProc_simd_reduce_max:
	case BuiltinProc_simd_reduce_and:
	case BuiltinProc_simd_reduce_or:
	case BuiltinProc_simd_reduce_xor:
		if (args.count == 1) {
			Type *vt = args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : res_t;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			ClValue v = cb_as_scalar(p, cb_emit_expr(p, args[0], vt));
			ClValue acc = cl_extractlane(p->b, v, 0);
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			for (i64 i = 1; i < lanes; i++) {
				ClValue cur = cl_extractlane(p->b, v, cast(u8)i);
				switch (id) {
				case BuiltinProc_simd_reduce_min: acc = is_flt ? cl_fmin(p->b, acc, cur) : (is_sig ? cl_smin(p->b, acc, cur) : cl_umin(p->b, acc, cur)); break;
				case BuiltinProc_simd_reduce_max: acc = is_flt ? cl_fmax(p->b, acc, cur) : (is_sig ? cl_smax(p->b, acc, cur) : cl_umax(p->b, acc, cur)); break;
				case BuiltinProc_simd_reduce_and: acc = cl_band(p->b, acc, cur); break;
				case BuiltinProc_simd_reduce_or:  acc = cl_bor(p->b, acc, cur); break;
				case BuiltinProc_simd_reduce_xor: acc = cl_bxor(p->b, acc, cur); break;
				}
			}
			return cb_scalar_value(acc, res_t);
		}
		break;
	default:
		cb_errorf(p->gen, "cranelift: unsupported builtin proc id %d (%.*s)", cast(int)id, LIT(builtin_procs[id].name));
		return cb_empty_value(res_t);
	}
	cb_errorf(p->gen, "cranelift: invalid builtin proc call id %d", cast(int)id);
	return cb_empty_value(res_t);
}

gb_internal cbValue cb_emit_c_vararg_call(cbProcedure *p, Ast *call_node, Entity *callee, cbProcSig *ps) {
	Type *bt = base_type(callee->type);
	TypeTuple *param_tup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;
	isize fixed_count = ps->params.count;

	ClSig *csig = cl_sig_new(CL_CC_APPLE_AARCH64);
	ClValue sret_ptr = 0;
	if (ps->has_sret) {
		i64 sz = gb_max(1, type_size_of(ps->ret.type));
		i64 al = gb_max(1, type_align_of(ps->ret.type));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		sret_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
		cl_sig_add_param(csig, CL_I64, CL_PURPOSE_SRET);
	}
	if (ps->ret.kind == cbAbi_Direct || ps->ret.kind == cbAbi_PackedInt) {
		for (isize i = 0; i < ps->ret.cl_count; i++) {
			cl_sig_add_return(csig, ps->ret.cl_types[i]);
		}
	}

	Array<ClValue> call_args = {};
	array_init(&call_args, temporary_allocator());
	if (ps->has_sret) {
		array_add(&call_args, sret_ptr);
	}

	// Track used Apple ARM64 GPR (x0..x7) and FPR (v0..v7) registers for fixed args.
	isize fixed_gprs = 0;
	isize fixed_fprs = 0;
	for (isize i = 0; i < fixed_count; i++) {
		cbAbiArg const &arg = ps->params[i];
		Type *pt = param_tup->variables[i]->type;
		cbValue av = cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[i], pt), pt);
		cb_pack_value_for_abi(p, av, arg, &call_args);
		for (isize j = 0; j < arg.cl_count; j++) {
			u32 ct = arg.cl_types[j];
			cl_sig_add_param(csig, ct, CL_PURPOSE_NORMAL);
			if (ct == CL_F32 || ct == CL_F64) fixed_fprs++;
			else fixed_gprs++;
		}
	}

	// Check if any variadic arg is a non-scalar and log its type cleanly
	if (call_node->CallExpr.args.count > fixed_count) {
		for (isize g = fixed_gprs; g < 8; g++) {
			cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
			array_add(&call_args, cl_iconst(p->b, CL_I64, 0));
		}
		for (isize f = fixed_fprs; f < 8; f++) {
			cl_sig_add_param(csig, CL_F64, CL_PURPOSE_NORMAL);
			array_add(&call_args, cl_f64const(p->b, 0.0));
		}
		for (isize i = fixed_count; i < call_node->CallExpr.args.count; i++) {
			cbValue av = cb_emit_expr(p, call_node->CallExpr.args[i]);
			Type *at = av.type != nullptr ? base_type(av.type) : t_int;
			u32 sc = cb_scalar_cl_type(at);
			if (sc == CL_F32) {
				cl_sig_add_param(csig, CL_F64, CL_PURPOSE_NORMAL);
				array_add(&call_args, cl_fpromote(p->b, CL_F64, cb_as_scalar(p, av)));
			} else if (sc == CL_F64) {
				cl_sig_add_param(csig, CL_F64, CL_PURPOSE_NORMAL);
				array_add(&call_args, cb_as_scalar(p, av));
			} else if (sc != CL_VOID) {
				cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
				array_add(&call_args, cb_coerce_int(p, cb_as_scalar(p, av), sc, CL_I64, cb_is_signed_type(at)));
			} else {
				gbString ts = type_to_string(at);
				cb_errorf(p->gen, "cranelift: unsupported #c_vararg argument type '%s' (arg %td)", ts, i);
				gb_string_free(ts);
			}
		}
	}

	ClFuncRef fref = cb_import_proc(p, callee);
	ClValue callee_ptr = cl_func_addr(p->b, CL_I64, fref);
	ClSigRef sig_ref = cl_import_sig(p->func, csig);
	cl_sig_free(csig);

	ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
	size_t nres = cl_call_indirect(p->b, sig_ref, callee_ptr, call_args.data, cast(size_t)call_args.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
	return cb_unpack_value_from_abi(p, ps->ret, raw_res, cast(isize)nres, sret_ptr);
}

gb_internal cbValue cb_emit_call(cbProcedure *p, Ast *call_node, Type *type_hint) {
	gb_unused(type_hint);
	Ast *proc_expr = unparen_expr(call_node->CallExpr.proc);

	// Odin parses type conversions like i32(x), f64(y), cstring("..."), f32(i) as Ast_CallExpr with Addressing_Type or Entity_TypeName.
	Entity *maybe_type = entity_of_node(proc_expr);
	if (call_node->CallExpr.args.count == 1 &&
	    proc_expr != nullptr &&
	    (proc_expr->tav.mode == Addressing_Type || (maybe_type != nullptr && maybe_type->kind == Entity_TypeName))) {
		Type *dst_t = call_node->tav.type != nullptr ? call_node->tav.type : (proc_expr->tav.type != nullptr ? proc_expr->tav.type : maybe_type->type);
		return cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[0], dst_t), dst_t);
	}

	Entity *callee = entity_of_node(proc_expr);

	// Builtin procedures
	if (callee != nullptr && callee->kind == Entity_Builtin) {
		return cb_emit_builtin_call(p, call_node, cast(BuiltinProcId)callee->Builtin.id);
	}

	// Math/runtime helpers that are easy to lower directly when calling foreign C math or intrinsics
	// Check AST inline eligibility first
	if (callee != nullptr && callee->kind == Entity_Procedure) {
		cbValue inlined_val = {};
		if (cb_try_inline_call(p, call_node, callee, &inlined_val)) {
			return inlined_val;
		}
	}

	// Resolve callee signature & target
	bool is_direct = (callee != nullptr && callee->kind == Entity_Procedure);
	Type *proc_type = is_direct ? callee->type : proc_expr->tav.type;
	Type *bt = base_type(proc_type);
	if (callee == nullptr && proc_expr != nullptr && proc_expr->kind == Ast_Ident && proc_expr->tav.mode == Addressing_Invalid) {
		// Unchecked/cold nested helper (e.g. `internal` inside `assert_contextless`).
		return cb_empty_value(call_node->tav.type);
	}
	if (bt == nullptr || bt->kind != Type_Proc) {
		gbString ts = bt ? type_to_string(bt) : gb_string_make(temporary_allocator(), "<null>");
		String ident_s = (proc_expr && proc_expr->kind == Ast_Ident) ? proc_expr->Ident.token.string : str_lit("");
		cb_errorf(p->gen, "cranelift: call target is not a procedure in %.*s (ident=%.*s, kind=%d, type=%s, expr=%.*s, tav_mode=%d)",
			LIT(p->name), LIT(ident_s), cast(int)(proc_expr ? proc_expr->kind : 0), ts, LIT(ast_strings[proc_expr ? proc_expr->kind : 0]), cast(int)(proc_expr ? proc_expr->tav.mode : 0));
		gb_string_free(ts);
		return cb_empty_value(call_node->tav.type);
	}

	cbProcSig *ps = nullptr;
	if (is_direct) {
		cb_declare_proc(p->gen, callee);
		ps = *map_get(&p->gen->proc_sigs, callee);
	} else {
		ps = cb_compute_proc_sig(p->gen, proc_type, false, false, bt->Proc.c_vararg);
	}

	if (is_direct && ps->is_c_vararg) {
		return cb_emit_c_vararg_call(p, call_node, callee, ps);
	}

	// Evaluate arguments (supporting positional, named FieldValue, defaults, and Odin variadic slice)
	TypeTuple *param_tup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;
	isize param_count = param_tup != nullptr ? param_tup->variables.count : 0;
	Array<cbValue> arg_vals = {};
	array_init(&arg_vals, temporary_allocator());
	array_resize(&arg_vals, param_count);
	bool *arg_set = gb_alloc_array(temporary_allocator(), bool, gb_max(1, param_count));
	gb_zero_size(arg_set, gb_max(1, param_count) * sizeof(bool));

	bool has_ellipsis_param = (param_count > 0 && (param_tup->variables[param_count - 1]->flags & EntityFlag_Ellipsis));
	isize var_start = has_ellipsis_param ? (param_count - 1) : param_count;
	Array<Ast *> var_arg_exprs = {};
	array_init(&var_arg_exprs, temporary_allocator());

	isize pos_idx = 0;
	for (Ast *arg : call_node->CallExpr.args) {
		if (arg->kind == Ast_FieldValue) {
			String name = arg->FieldValue.field->Ident.token.string;
			for (isize i = 0; i < param_count; i++) {
				if (param_tup->variables[i]->token.string == name) {
					Type *pt = param_tup->variables[i]->type;
					arg_vals[i] = cb_emit_convert(p, cb_emit_expr(p, arg->FieldValue.value, pt), pt);
					arg_set[i] = true;
					break;
				}
			}
		} else if (pos_idx < var_start) {
			Type *pt = param_tup->variables[pos_idx]->type;
			arg_vals[pos_idx] = cb_emit_convert(p, cb_emit_expr(p, arg, pt), pt);
			arg_set[pos_idx] = true;
			pos_idx++;
		} else if (has_ellipsis_param) {
			array_add(&var_arg_exprs, arg);
		}
	}

	// Default parameter values for omitted arguments
	for (isize i = 0; i < var_start; i++) {
		if (!arg_set[i]) {
			Entity *pe = param_tup->variables[i];
			Type *pt = pe->type;
			ParameterValue *pv = pe->Variable.param_value;
			if (pv != nullptr && (pv->kind == ParameterValue_Constant || pv->kind == ParameterValue_Value)) {
				arg_vals[i] = cb_emit_const_value(p, pv->value, pt);
			} else if (pv != nullptr && pv->kind == ParameterValue_Expression && pv->ast_value != nullptr) {
				arg_vals[i] = cb_emit_convert(p, cb_emit_expr(p, pv->ast_value, pt), pt);
			} else {
				arg_vals[i] = cb_zero_value(p, pt);
			}
			arg_set[i] = true;
		}
	}

	// Odin variadic slice parameter (..T)
	if (has_ellipsis_param && !arg_set[var_start]) {
		Type *slice_t = param_tup->variables[var_start]->type;
		Type *elem_t = base_type(slice_t)->Slice.elem;
		if (call_node->CallExpr.ellipsis.kind != Token_Invalid && var_arg_exprs.count == 1) {
			arg_vals[var_start] = cb_emit_convert(p, cb_emit_expr(p, var_arg_exprs[0], slice_t), slice_t);
		} else if (var_arg_exprs.count == 0) {
			arg_vals[var_start] = cb_zero_value(p, slice_t);
		} else {
			i64 esz = type_size_of(elem_t);
			i64 al = gb_max(1, type_align_of(elem_t));
			i64 total = esz * var_arg_exprs.count;
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)gb_max(1, total), cb_align_shift(al));
			ClValue base_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
			for (isize i = 0; i < var_arg_exprs.count; i++) {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, var_arg_exprs[i], elem_t), elem_t);
				ClValue ep = i == 0 ? base_ptr : cl_iadd(p->b, base_ptr, cl_iconst(p->b, CL_I64, i * esz));
				cb_store_to_ptr(p, ep, ev, elem_t);
			}
			cbValue sv = {};
			sv.kind = cbVal_Scalars;
			sv.type = slice_t;
			sv.scalars.count = 2;
			sv.scalars.vals[0] = base_ptr;
			sv.scalars.vals[1] = cl_iconst(p->b, CL_I64, var_arg_exprs.count);
			arg_vals[var_start] = sv;
		}
	}

	Array<ClValue> call_args = {};
	array_init(&call_args, temporary_allocator());

	ClValue sret_ptr = 0;
	if (ps->has_sret) {
		i64 sz = gb_max(1, type_size_of(ps->ret.type));
		i64 al = gb_max(1, type_align_of(ps->ret.type));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		sret_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
		array_add(&call_args, sret_ptr);
	}

	for (isize i = 0; i < ps->params.count; i++) {
		cb_pack_value_for_abi(p, arg_vals[i], ps->params[i], &call_args);
	}

	if (ps->has_context) {
		array_add(&call_args, p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0));
	}

	ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
	size_t nres = 0;
	if (is_direct) {
		ClFuncRef fref = cb_import_proc(p, callee);
		nres = cl_call(p->b, fref, call_args.data, cast(size_t)call_args.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
	} else {
		ClValue fn_ptr = cb_as_scalar(p, cb_emit_expr(p, proc_expr));
		ClSigRef sig_ref = cl_import_sig(p->func, ps->cl_sig);
		nres = cl_call_indirect(p->b, sig_ref, fn_ptr, call_args.data, cast(size_t)call_args.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
	}

	if (bt->Proc.diverging) {
		cl_trap(p->b, 5);
		p->block_terminated = true;
		return cb_empty_value(call_node->tav.type);
	}

	return cb_unpack_value_from_abi(p, ps->ret, raw_res, cast(isize)nres, sret_ptr);
}

gb_internal bool cb_try_inline_call(cbProcedure *p, Ast *call_node, Entity *callee, cbValue *out_val) {
	if (!cb_should_inline(p, call_node, callee)) return false;

	DeclInfo *decl = decl_info_of_entity(callee);
	Ast *pl = decl->proc_lit;
	Type *bt = base_type(callee->type);
	TypeTuple *param_tup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;
	isize param_count = param_tup != nullptr ? param_tup->variables.count : 0;

	// Skip variadic calls in AST inliner for simplicity in M1a
	if (param_count > 0 && (param_tup->variables[param_count - 1]->flags & EntityFlag_Ellipsis)) {
		return false;
	}

	// Evaluate call arguments in caller scope first
	Array<cbValue> arg_vals = {};
	array_init(&arg_vals, temporary_allocator());
	array_resize(&arg_vals, param_count);
	bool *arg_set = gb_alloc_array(temporary_allocator(), bool, gb_max(1, param_count));
	gb_zero_size(arg_set, gb_max(1, param_count) * sizeof(bool));

	isize pos_idx = 0;
	for (Ast *arg : call_node->CallExpr.args) {
		if (arg->kind == Ast_FieldValue) {
			String name = arg->FieldValue.field->Ident.token.string;
			for (isize i = 0; i < param_count; i++) {
				if (param_tup->variables[i]->token.string == name) {
					Type *pt = param_tup->variables[i]->type;
					arg_vals[i] = cb_emit_convert(p, cb_emit_expr(p, arg->FieldValue.value, pt), pt);
					arg_set[i] = true;
					break;
				}
			}
		} else if (pos_idx < param_count) {
			Type *pt = param_tup->variables[pos_idx]->type;
			arg_vals[pos_idx] = cb_emit_convert(p, cb_emit_expr(p, arg, pt), pt);
			arg_set[pos_idx] = true;
			pos_idx++;
		}
	}
	for (isize i = 0; i < param_count; i++) {
		if (!arg_set[i]) {
			Entity *pe = param_tup->variables[i];
			ParameterValue *pv = pe->Variable.param_value;
			if (pv != nullptr && (pv->kind == ParameterValue_Constant || pv->kind == ParameterValue_Value)) {
				arg_vals[i] = cb_emit_const_value(p, pv->value, pe->type);
			} else if (pv != nullptr && pv->kind == ParameterValue_Expression && pv->ast_value != nullptr) {
				arg_vals[i] = cb_emit_convert(p, cb_emit_expr(p, pv->ast_value, pe->type), pe->type);
			} else {
				arg_vals[i] = cb_zero_value(p, pe->type);
			}
		}
	}

	// Collect addr-taken inside callee body (into caller's set; fresh cbLocals isolate shadowed entities)
	cb_collect_addr_taken(p, pl->ProcLit.body);

	cbInlineFrame frame = {};
	frame.callee = callee;
	frame.ret_type = cb_unwrap_single_tuple(bt->Proc.results);
	frame.return_block = cl_block_new(p->b);
	frame.defer_depth = p->defers.count;
	frame.loop_depth = p->loops.count;
	frame.has_prev_context = p->has_context;
	frame.prev_context = p->context_ptr;
	array_init(&frame.named_results, temporary_allocator());
	map_init(&frame.saved_locals);

	if (frame.ret_type != nullptr && !cb_is_zero_sized(frame.ret_type)) {
		frame.ret_local = cb_create_local(p, nullptr, frame.ret_type);
	}

	// Save & rebind parameter entities to fresh SROA locals
	for (isize i = 0; i < param_count; i++) {
		Entity *pe = param_tup->variables[i];
		if (cbLocal *old = cb_lookup_local(p, pe)) {
			map_set(&frame.saved_locals, pe, old);
		} else {
			map_set(&frame.saved_locals, pe, cast(cbLocal *)nullptr);
		}
		cbLocal *loc = cb_create_local(p, pe, pe->type);
		cb_store_addr(p, cb_local_to_addr(p, loc), arg_vals[i]);
	}

	// Save & rebind named result entities if any
	if (bt->Proc.results != nullptr) {
		TypeTuple *rtup = &bt->Proc.results->Tuple;
		for (isize i = 0; i < rtup->variables.count; i++) {
			Entity *re = rtup->variables[i];
			bool is_named = re->token.string.len != 0;
			if (is_named) {
				if (cbLocal *old = cb_lookup_local(p, re)) {
					map_set(&frame.saved_locals, re, old);
				} else {
					map_set(&frame.saved_locals, re, cast(cbLocal *)nullptr);
				}
			}
			cbLocal *rl = cb_create_local(p, is_named ? re : nullptr, re->type);
			array_add(&frame.named_results, rl);
		}
	}

	array_add(&p->inline_frames, frame);
	array_add(&p->inline_stack, callee);

	cb_emit_stmt(p, pl->ProcLit.body);

	// Fallthrough off end of inlined body
	if (!cb_curr_block_terminated(p)) {
		cbInlineFrame &cur = p->inline_frames[p->inline_frames.count - 1];
		if (cur.ret_local != nullptr && cur.named_results.count > 0) {
			cbValue rval = cb_empty_value(cur.ret_type);
			cbFlatType ft = cb_flatten_type(cur.ret_type);
			if (cur.named_results.count == 1) {
				rval = cb_load_addr(p, cb_local_to_addr(p, cur.named_results[0]));
			} else if (ft.ok) {
				rval.kind = cbVal_Scalars;
				rval.type = cur.ret_type;
				rval.scalars.count = ft.count;
				isize li = 0;
				for (cbLocal *nl : cur.named_results) {
					cbValue lv = cb_load_addr(p, cb_local_to_addr(p, nl));
					if (lv.kind == cbVal_Scalar) rval.scalars.vals[li++] = lv.scalar;
					else if (lv.kind == cbVal_Scalars) {
						for (isize j = 0; j < lv.scalars.count; j++) rval.scalars.vals[li++] = lv.scalars.vals[j];
					}
				}
			}
			cb_store_addr(p, cb_local_to_addr(p, cur.ret_local), rval);
		}
		cb_emit_defers(p, frame.defer_depth);
		cb_emit_jump(p, frame.return_block);
	}

	// Pop inline frame and restore shadowed locals + context
	cbInlineFrame popped = array_pop(&p->inline_frames);
	array_pop(&p->inline_stack);
	for (auto const &entry : popped.saved_locals) {
		if (entry.value != nullptr) {
			map_set(&p->locals, entry.key, entry.value);
		} else {
			map_remove(&p->locals, entry.key);
		}
	}
	map_destroy(&popped.saved_locals);
	p->has_context = popped.has_prev_context;
	p->context_ptr = popped.prev_context;

	cb_start_block(p, popped.return_block);
	if (popped.ret_local != nullptr) {
		*out_val = cb_load_addr(p, cb_local_to_addr(p, popped.ret_local));
	} else {
		*out_val = cb_empty_value(call_node->tav.type);
	}
	return true;
}

gb_internal cbValue cb_emit_comp_lit(cbProcedure *p, Ast *expr, Type *type_hint) {
	Type *t = expr->tav.type != nullptr ? expr->tav.type : type_hint;
	Type *bt = base_type(t);
	if (bt == nullptr) return cb_empty_value(t);
	if (expr->CompoundLit.elems.count == 0) {
		return cb_zero_value(p, t);
	}

	// 128-bit SIMD vector literal -> splat / insertlane
	if (bt->kind == Type_SimdVector) {
		u32 vcl = cb_scalar_cl_type(t);
		if (vcl != CL_VOID) {
			Type *elem_t = bt->SimdVector.elem;
			ClValue vec = cb_zero_cl_value(p, vcl);
			i64 idx = 0;
			for (Ast *elem : expr->CompoundLit.elems) {
				if (elem->kind == Ast_FieldValue) {
					i64 k = exact_value_to_i64(elem->FieldValue.field->tav.value());
					cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, elem_t), elem_t);
					if (k >= 0 && k < bt->SimdVector.count) {
						vec = cl_insertlane(p->b, vec, cb_as_scalar(p, ev), cast(u8)k);
					}
					idx = k + 1;
				} else {
					cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, elem_t), elem_t);
					if (idx < bt->SimdVector.count) {
						vec = cl_insertlane(p->b, vec, cb_as_scalar(p, ev), cast(u8)idx);
					}
					idx++;
				}
			}
			return cb_scalar_value(vec, t);
		}
	}

	// Flattenable fixed array / struct literal directly into SSA values!
	cbFlatType ft = cb_flatten_type(t);
	if (bt->kind == Type_Array && ft.ok) {
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = ft.count;
		for (isize i = 0; i < ft.count; i++) {
			out.scalars.vals[i] = cb_zero_cl_value(p, ft.leaves[i].cl_type);
		}
		cbFlatType eft = cb_flatten_type(bt->Array.elem);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				i64 k = exact_value_to_i64(elem->FieldValue.field->tav.value());
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, bt->Array.elem), bt->Array.elem);
				if (eft.count == 1) out.scalars.vals[k] = cb_as_scalar(p, ev);
				else if (ev.kind == cbVal_Scalars) {
					for (isize j = 0; j < eft.count; j++) out.scalars.vals[k * eft.count + j] = ev.scalars.vals[j];
				}
				idx = k + 1;
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, bt->Array.elem), bt->Array.elem);
				if (idx < bt->Array.count) {
					if (eft.count == 1) out.scalars.vals[idx] = cb_as_scalar(p, ev);
					else if (ev.kind == cbVal_Scalars) {
						for (isize j = 0; j < eft.count; j++) out.scalars.vals[idx * eft.count + j] = ev.scalars.vals[j];
					}
				}
				idx++;
			}
		}
		return out;
	}

	if (bt->kind == Type_Struct && !bt->Struct.is_raw_union && ft.ok) {
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = ft.count;
		for (isize i = 0; i < ft.count; i++) {
			out.scalars.vals[i] = cb_zero_cl_value(p, ft.leaves[i].cl_type);
		}
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			i64 off = 0;
			Type *ftype = nullptr;
			Ast *vexpr = nullptr;
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				Selection sel = lookup_field(bt, string_interner_insert(fname), false);
				off = type_offset_of_from_selection(bt, sel);
				ftype = sel.entity->type;
				vexpr = elem->FieldValue.value;
			} else if (i < bt->Struct.fields.count) {
				off = type_offset_of(bt, i);
				ftype = bt->Struct.fields[i]->type;
				vexpr = elem;
			}
			if (ftype == nullptr) continue;
			cbValue fv = cb_emit_convert(p, cb_emit_expr(p, vexpr, ftype), ftype);
			cbFlatType fft = cb_flatten_type(ftype);
			for (isize li = 0; li < ft.count; li++) {
				if (ft.leaves[li].byte_offset == off) {
					if (fft.count == 1) {
						out.scalars.vals[li] = cb_as_scalar(p, fv);
					} else if (fv.kind == cbVal_Scalars) {
						for (isize j = 0; j < fft.count; j++) out.scalars.vals[li + j] = fv.scalars.vals[j];
					}
					break;
				}
			}
		}
		return out;
	}

	// Slice literal -> stack-backed array + {ptr, len}
	if (bt->kind == Type_Slice) {
		Type *elem_t = bt->Slice.elem;
		i64 n = expr->CompoundLit.elems.count;
		i64 esz = type_size_of(elem_t);
		i64 al = gb_max(1, type_align_of(elem_t));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)gb_max(1, esz * n), cb_align_shift(al));
		ClValue ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
		for (i64 i = 0; i < n; i++) {
			cbValue ev = cb_emit_convert(p, cb_emit_expr(p, expr->CompoundLit.elems[i], elem_t), elem_t);
			ClValue ep = i == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, i * esz));
			cb_store_to_ptr(p, ep, ev, elem_t);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = 2;
		out.scalars.vals[0] = ptr;
		out.scalars.vals[1] = cl_iconst(p->b, CL_I64, n);
		return out;
	}

	// Fallback: stack slot for large structs/arrays
	i64 sz = gb_max(1, type_size_of(t));
	i64 al = gb_max(1, type_align_of(t));
	ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
	ClValue ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
	cb_emit_memset_zero(p, ptr, sz, al);
	if (bt->kind == Type_Array) {
		i64 esz = type_size_of(bt->Array.elem);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				i64 k = exact_value_to_i64(elem->FieldValue.field->tav.value());
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, bt->Array.elem), bt->Array.elem);
				cb_store_to_ptr(p, cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, bt->Array.elem);
				idx = k + 1;
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, bt->Array.elem), bt->Array.elem);
				cb_store_to_ptr(p, cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, idx * esz)), ev, bt->Array.elem);
				idx++;
			}
		}
	} else if (bt->kind == Type_Struct) {
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			i64 off = 0;
			Type *ftype = nullptr;
			Ast *vexpr = nullptr;
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				Selection sel = lookup_field(bt, string_interner_insert(fname), false);
				off = type_offset_of_from_selection(bt, sel);
				ftype = sel.entity->type;
				vexpr = elem->FieldValue.value;
			} else if (i < bt->Struct.fields.count) {
				off = type_offset_of(bt, i);
				ftype = bt->Struct.fields[i]->type;
				vexpr = elem;
			}
			if (ftype == nullptr) continue;
			cbValue fv = cb_emit_convert(p, cb_emit_expr(p, vexpr, ftype), ftype);
			ClValue fp = off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off));
			cb_store_to_ptr(p, fp, fv, ftype);
		}
	}
	cbValue out = {};
	out.kind = cbVal_Addr;
	out.type = t;
	out.addr = ptr;
	return out;
}

gb_internal cbValue cb_emit_expr(cbProcedure *p, Ast *expr, Type *type_hint) {
	if (expr == nullptr) return cb_empty_value(type_hint);
	Type *t = expr->tav.type != nullptr ? expr->tav.type : type_hint;
	if (t != nullptr && is_type_untyped(t) && type_hint != nullptr) {
		t = type_hint;
	}

	if (expr->tav.mode == Addressing_Constant) {
		return cb_emit_const_value(p, expr->tav.value(), t);
	}

	switch (expr->kind) {
	case Ast_ParenExpr:
		return cb_emit_expr(p, expr->ParenExpr.expr, type_hint);

	case Ast_Implicit:
		if (expr->Implicit.kind == Token_context) {
			ClValue ptr = p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0);
			return cb_load_from_ptr(p, ptr, t != nullptr ? t : t_context);
		}
		return cb_empty_value(t);

	case Ast_BasicLit:
		return cb_emit_const_value(p, expr->tav.value(), t);

	case Ast_ImplicitSelectorExpr:
		return cb_zero_value(p, t);

	case Ast_Ident: {
		Entity *e = entity_of_node(expr);
		if (e == nullptr) return cb_empty_value(t);
		if (e->kind == Entity_Constant) {
			return cb_emit_const_value(p, e->Constant.value, t);
		}
		if (e->kind == Entity_Nil) {
			if (t != nullptr && is_type_typed(t)) {
				return cb_zero_value(p, t);
			}
			return cb_empty_value(t);
		}
		if (e->kind == Entity_Procedure) {
			ClFuncRef fref = cb_import_proc(p, e);
			return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), e->type);
		}
		if (e->kind == Entity_Variable) {
			if (cbLocal *loc = cb_lookup_local(p, e)) {
				return cb_load_addr(p, cb_local_to_addr(p, loc));
			}
			ClGlobalValue gv = cb_import_global(p, e);
			ClValue ptr = entity_variable_cold(e)->thread_local_model.len != 0
				? cl_tls_value(p->b, CL_I64, gv)
				: cl_symbol_value(p->b, CL_I64, gv);
			return cb_load_from_ptr(p, ptr, e->type);
		}
		break;
	}

	case Ast_UnaryExpr: {
		TokenKind op = expr->UnaryExpr.op.kind;
		if (op == Token_And) {
			cbAddr a = cb_emit_addr(p, expr->UnaryExpr.expr);
			return cb_scalar_value(cb_addr_to_ptr(p, a), t);
		}
		cbValue operand = cb_emit_expr(p, expr->UnaryExpr.expr, t);
		if (op == Token_Add) return operand;
		if (op == Token_Sub) {
			if (operand.type && base_type(operand.type)->kind == Type_Array && operand.kind == cbVal_Scalars) {
				Type *et = base_type(operand.type)->Array.elem;
				cbValue out = operand;
				for (isize i = 0; i < out.scalars.count; i++) {
					out.scalars.vals[i] = cb_is_float_type(et) ? cl_fneg(p->b, out.scalars.vals[i]) : cl_ineg(p->b, out.scalars.vals[i]);
				}
				return out;
			}
			ClValue v = cb_as_scalar(p, operand);
			return cb_scalar_value(cb_is_float_type(operand.type) ? cl_fneg(p->b, v) : cl_ineg(p->b, v), t);
		}
		if (op == Token_Xor) {
			return cb_scalar_value(cl_bnot(p->b, cb_as_scalar(p, operand)), t);
		}
		if (op == Token_Not) {
			ClValue b = cb_ensure_i1_bool(p, cb_as_scalar(p, operand), operand.type);
			ClValue nb = cl_bxor(p->b, b, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, nb, t), t);
		}
		break;
	}

	case Ast_BinaryExpr: {
		TokenKind op = expr->BinaryExpr.op.kind;
		// Short-circuit && and ||
		if (op == Token_CmpAnd || op == Token_CmpOr) {
			cbValue lv = cb_emit_expr(p, expr->BinaryExpr.left);
			ClValue lb = cb_ensure_i1_bool(p, cb_as_scalar(p, lv), lv.type);
			ClVar res_var = cl_declare_var(p->b, CL_I8);
			cl_def_var(p->b, res_var, lb);
			ClBlock rhs_blk = cl_block_new(p->b);
			ClBlock end_blk = cl_block_new(p->b);
			if (op == Token_CmpAnd) cb_emit_brif(p, lb, rhs_blk, end_blk);
			else cb_emit_brif(p, lb, end_blk, rhs_blk);
			cb_start_block(p, rhs_blk);
			cbValue rv = cb_emit_expr(p, expr->BinaryExpr.right);
			ClValue rb = cb_ensure_i1_bool(p, cb_as_scalar(p, rv), rv.type);
			cl_def_var(p->b, res_var, rb);
			cb_emit_jump(p, end_blk);
			cb_start_block(p, end_blk);
			return cb_scalar_value(cb_bool_to_type(p, cl_use_var(p->b, res_var), t), t);
		}
		cbValue lhs = cb_emit_expr(p, expr->BinaryExpr.left);
		cbValue rhs = cb_emit_expr(p, expr->BinaryExpr.right);
		return cb_emit_binary_op(p, op, lhs, rhs, t);
	}

	case Ast_TernaryIfExpr: {
		cbValue cv = cb_emit_expr(p, expr->TernaryIfExpr.cond);
		ClValue cond = cb_ensure_i1_bool(p, cb_as_scalar(p, cv), cv.type);
		cbLocal *res_loc = cb_create_local(p, nullptr, t);
		ClBlock then_blk = cl_block_new(p->b);
		ClBlock else_blk = cl_block_new(p->b);
		ClBlock end_blk = cl_block_new(p->b);
		cb_emit_brif(p, cond, then_blk, else_blk);
		cb_start_block(p, then_blk);
		cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, cb_emit_expr(p, expr->TernaryIfExpr.x, t), t));
		cb_emit_jump(p, end_blk);
		cb_start_block(p, else_blk);
		cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, cb_emit_expr(p, expr->TernaryIfExpr.y, t), t));
		cb_emit_jump(p, end_blk);
		cb_start_block(p, end_blk);
		return cb_load_addr(p, cb_local_to_addr(p, res_loc));
	}

	case Ast_TernaryWhenExpr: {
		bool take_x = expr->TernaryWhenExpr.cond->tav.value().value_bool;
		return cb_emit_expr(p, take_x ? expr->TernaryWhenExpr.x : expr->TernaryWhenExpr.y, t);
	}

	case Ast_TypeCast: {
		Ast *e = expr->TypeCast.expr;
		if (expr->TypeCast.token.kind == Token_transmute) {
			cbValue sv = cb_emit_expr(p, e);
			u32 scl = cb_scalar_cl_type(sv.type);
			u32 dcl = cb_scalar_cl_type(t);
			if (scl != CL_VOID && dcl != CL_VOID && cb_cl_type_size(scl) == cb_cl_type_size(dcl)) {
				return cb_scalar_value(cl_bitcast(p->b, dcl, cb_as_scalar(p, sv)), t);
			}
			ClValue ptr = cb_value_to_ptr(p, sv);
			return cb_load_from_ptr(p, ptr, t);
		}
		return cb_emit_convert(p, cb_emit_expr(p, e), t);
	}

	case Ast_AutoCast:
		return cb_emit_convert(p, cb_emit_expr(p, expr->AutoCast.expr), t);

	case Ast_DerefExpr: {
		cbValue pv = cb_emit_expr(p, expr->DerefExpr.expr);
		return cb_load_from_ptr(p, cb_as_scalar(p, pv), t);
	}

	case Ast_SelectorExpr: {
		// Package-qualified entity (pkg.proc, pkg.const, pkg.var)
		Entity *sel_base_ent = entity_of_node(expr->SelectorExpr.expr);
		bool is_pkg_qual = (sel_base_ent != nullptr && sel_base_ent->kind == Entity_ImportName);
		if (Entity *qe = entity_of_node(expr)) {
			if (qe->kind == Entity_Constant) {
				return cb_emit_const_value(p, qe->Constant.value, t);
			}
			if (qe->kind == Entity_Procedure) {
				ClFuncRef fref = cb_import_proc(p, qe);
				return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), qe->type);
			}
			if (is_pkg_qual && qe->kind == Entity_Variable) {
				if (cbLocal *loc = cb_lookup_local(p, qe)) {
					return cb_load_addr(p, cb_local_to_addr(p, loc));
				}
				ClGlobalValue gv = cb_import_global(p, qe);
				ClValue ptr = entity_variable_cold(qe)->thread_local_model.len != 0
					? cl_tls_value(p->b, CL_I64, gv)
					: cl_symbol_value(p->b, CL_I64, gv);
				return cb_load_from_ptr(p, ptr, qe->type);
			}
		}
		// Handle swizzle on rvalue too (e.g. (a + b).xy)
		if (expr->SelectorExpr.swizzle_count >= 2) {
			cbValue base = cb_emit_expr(p, expr->SelectorExpr.expr);
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = t;
			out.scalars.count = expr->SelectorExpr.swizzle_count;
			Type *bt = base_type(expr->SelectorExpr.expr->tav.type);
			for (u8 i = 0; i < expr->SelectorExpr.swizzle_count; i++) {
				u8 idx = (expr->SelectorExpr.swizzle_indices >> (i * 2)) & 3;
				if (base.kind == cbVal_Scalars) {
					out.scalars.vals[i] = base.scalars.vals[idx];
				} else {
					i64 esz = type_size_of(bt->Array.elem);
					u32 ecl = cb_scalar_cl_type(bt->Array.elem);
					out.scalars.vals[i] = cl_load(p->b, ecl, base.addr, cast(i32)(idx * esz), CL_MEM_NORMAL);
				}
			}
			return out;
		}
		// Single field on rvalue scalar aggregate (e.g. get_vec().x)
		Ast *base_expr = expr->SelectorExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt && bt->kind != Type_Pointer && base_expr->kind != Ast_Ident) {
			cbValue bv = cb_emit_expr(p, base_expr);
			if (bt->kind == Type_Array && bv.kind == cbVal_Scalars) {
				String fname = expr->SelectorExpr.selector->Ident.token.string;
				i64 idx = -1;
				if (fname.len == 1) {
					switch (fname.text[0]) {
					case 'x': case 'r': idx = 0; break;
					case 'y': case 'g': idx = 1; break;
					case 'z': case 'b': idx = 2; break;
					case 'w': case 'a': idx = 3; break;
					}
				}
				if (idx >= 0) return cb_scalar_value(bv.scalars.vals[idx], t);
			}
			ClValue ptr = cb_value_to_ptr(p, bv);
			String fname = expr->SelectorExpr.selector->Ident.token.string;
			if (bt->kind == Type_Struct) {
				Selection sel = lookup_field(bt, string_interner_insert(fname), false);
				if (sel.entity != nullptr) {
					i64 off = type_offset_of_from_selection(bt, sel);
					return cb_load_from_ptr(p, off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off)), t);
				}
			}
		}
		return cb_load_addr(p, cb_emit_addr(p, expr));
	}

	case Ast_IndexExpr: {
		Ast *base_expr = expr->IndexExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt && bt->kind == Type_Array && expr->IndexExpr.index->tav.mode == Addressing_Constant && base_expr->kind != Ast_Ident) {
			cbValue bv = cb_emit_expr(p, base_expr);
			if (bv.kind == cbVal_Scalars) {
				i64 ci = exact_value_to_i64(expr->IndexExpr.index->tav.value());
				return cb_scalar_value(bv.scalars.vals[ci], t);
			}
		}
		return cb_load_addr(p, cb_emit_addr(p, expr));
	}

	case Ast_SliceExpr: {
		Ast *base_expr = expr->SliceExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt == nullptr) break;
		ClValue data_ptr = 0;
		ClValue total_len = 0;
		i64 elem_sz = 1;
		if (bt->kind == Type_Array) {
			data_ptr = cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			total_len = cl_iconst(p->b, CL_I64, bt->Array.count);
			elem_sz = type_size_of(bt->Array.elem);
		} else if (bt->kind == Type_Slice) {
			cbValue sv = cb_emit_expr(p, base_expr);
			data_ptr = sv.scalars.vals[0];
			total_len = sv.scalars.vals[1];
			elem_sz = type_size_of(bt->Slice.elem);
		} else if (bt->kind == Type_Basic && bt->Basic.kind == Basic_string) {
			cbValue sv = cb_emit_expr(p, base_expr);
			data_ptr = sv.scalars.vals[0];
			total_len = sv.scalars.vals[1];
			elem_sz = 1;
		} else if (bt->kind == Type_MultiPointer) {
			data_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
			total_len = cl_iconst(p->b, CL_I64, 0x7fffffffffffffffLL);
			elem_sz = type_size_of(bt->MultiPointer.elem);
		}
		ClValue lo = cl_iconst(p->b, CL_I64, 0);
		if (expr->SliceExpr.low != nullptr) {
			cbValue lv = cb_emit_expr(p, expr->SliceExpr.low, t_int);
			lo = cb_coerce_int(p, cb_as_scalar(p, lv), cb_scalar_cl_type(lv.type), CL_I64, cb_is_signed_type(lv.type));
		}
		ClValue hi = total_len;
		if (expr->SliceExpr.high != nullptr) {
			cbValue hv = cb_emit_expr(p, expr->SliceExpr.high, t_int);
			hi = cb_coerce_int(p, cb_as_scalar(p, hv), cb_scalar_cl_type(hv.type), CL_I64, cb_is_signed_type(hv.type));
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = 2;
		out.scalars.vals[0] = cl_iadd(p->b, data_ptr, cl_imul(p->b, lo, cl_iconst(p->b, CL_I64, elem_sz)));
		out.scalars.vals[1] = cl_isub(p->b, hi, lo);
		return out;
	}

	case Ast_CompoundLit:
		return cb_emit_comp_lit(p, expr, type_hint);

	case Ast_CallExpr:
		return cb_emit_call(p, expr, type_hint);

	case Ast_OrElseExpr: {
		// M1a: handle (val, ok) tuple or_else fallback
		cbValue xv = cb_emit_expr(p, expr->OrElseExpr.x);
		if (xv.kind == cbVal_Scalars && xv.scalars.count == 2) {
			ClValue ok = cb_ensure_i1_bool(p, xv.scalars.vals[1], t_bool);
			cbLocal *res_loc = cb_create_local(p, nullptr, t);
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock else_blk = cl_block_new(p->b);
			ClBlock end_blk = cl_block_new(p->b);
			cb_emit_brif(p, ok, ok_blk, else_blk);
			cb_start_block(p, ok_blk);
			cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_scalar_value(xv.scalars.vals[0], t));
			cb_emit_jump(p, end_blk);
			cb_start_block(p, else_blk);
			cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, cb_emit_expr(p, expr->OrElseExpr.y, t), t));
			cb_emit_jump(p, end_blk);
			cb_start_block(p, end_blk);
			return cb_load_addr(p, cb_local_to_addr(p, res_loc));
		}
		return xv;
	}

	case Ast_OrReturnExpr: {
		// Evaluates expr returning (..., err_or_ok). If err != 0 (or !ok), return immediately.
		cbValue xv = cb_emit_expr(p, expr->OrReturnExpr.expr);
		if (xv.kind == cbVal_Scalars && xv.scalars.count >= 2) {
			isize last = xv.scalars.count - 1;
			ClValue flag = xv.scalars.vals[last];
			Type *xt = base_type(xv.type);
			Type *last_t = xt->kind == Type_Tuple ? xt->Tuple.variables[xt->Tuple.variables.count - 1]->type : t_bool;
			bool is_bool_ok = cb_is_bool_type(last_t);
			ClValue should_return = is_bool_ok
				? cl_bxor(p->b, cb_ensure_i1_bool(p, flag, last_t), cl_iconst(p->b, CL_I8, 1))
				: cb_ensure_i1_bool(p, flag, last_t);
			ClBlock ret_blk = cl_block_new(p->b);
			ClBlock ok_blk = cl_block_new(p->b);
			cb_emit_brif(p, should_return, ret_blk, ok_blk);
			cb_start_block(p, ret_blk);
			// Build return value propagating named results + last flag
			cbValue rval = cb_zero_value(p, p->inline_frames.count > 0 ? p->inline_frames[p->inline_frames.count - 1].ret_type : base_type(p->type)->Proc.results);
			if (rval.kind == cbVal_Scalars && rval.scalars.count >= 1) {
				rval.scalars.vals[rval.scalars.count - 1] = flag;
			} else if (rval.kind == cbVal_Scalar) {
				rval.scalar = flag;
			}
			if (p->inline_frames.count > 0) {
				cbInlineFrame &fr = p->inline_frames[p->inline_frames.count - 1];
				if (fr.ret_local != nullptr) cb_store_addr(p, cb_local_to_addr(p, fr.ret_local), rval);
				cb_emit_defers(p, fr.defer_depth);
				cb_emit_jump(p, fr.return_block);
			} else {
				cb_emit_defers(p, 0);
				cb_emit_return_values(p, rval);
			}
			cb_start_block(p, ok_blk);
			if (xv.scalars.count == 2) {
				return cb_scalar_value(xv.scalars.vals[0], t);
			}
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = t;
			out.scalars.count = last;
			for (isize i = 0; i < last; i++) out.scalars.vals[i] = xv.scalars.vals[i];
			return out;
		}
		return xv;
	}

	case Ast_ProcLit: {
		Type *pt = t != nullptr ? t : expr->tav.type;
		Type *bt = pt != nullptr ? base_type(pt) : nullptr;
		if (bt == nullptr || bt->kind != Type_Proc) {
			cb_errorf(p->gen, "cranelift: nested proc literal has non-proc type");
			return cb_zero_value(p, t);
		}
		gbString s = gb_string_make(permanent_allocator(), "anon_proc__");
		s = gb_string_append_fmt(s, "%llu", cast(unsigned long long)(++p->gen->anon_counter));
		String name = make_string(cast(u8 *)s, gb_string_length(s));
		cbProcSig *sig = cb_compute_proc_sig(p->gen, pt, false, false, bt->Proc.c_vararg);
		char *cname = alloc_cstring(temporary_allocator(), name);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(p->gen->mod, cname, CL_LINKAGE_LOCAL, sig->cl_sig, &err);
		if (fid == CL_INVALID_ID) {
			cb_report_error("cl_declare_func(anon) failed", err);
			p->gen->had_error = true;
			return cb_zero_value(p, t);
		}
		cbAnonProc ap = {fid, pt, name, sig, expr};
		array_add(&p->gen->anon_procs, ap);
		ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
		return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), pt);
	}

	default:
		cb_errorf(p->gen, "cranelift: unsupported expression kind %d (%.*s)", cast(int)expr->kind, LIT(ast_strings[expr->kind]));
		return cb_zero_value(p, t);
	}
	return cb_zero_value(p, t);
}
