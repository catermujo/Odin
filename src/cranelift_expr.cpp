// Forward decl for AST inline execution
gb_internal i64 cb_union_variant_index(Type *u, Type *v) {
	if (u == nullptr || v == nullptr) return -1;
	u = base_type(u);
	if (u->kind != Type_Union) return -1;
	for_array(i, u->Union.variants) {
		Type *vt = u->Union.variants[i];
		if (union_variant_index_types_equal(v, vt)) {
			return (u->Union.kind == UnionType_no_nil) ? cast(i64)i : cast(i64)(i + 1);
		}
	}
	return -1;
}

gb_internal bool cb_try_inline_call(cbProcedure *p, Ast *call_node, Entity *callee, cbValue *out_val);

gb_internal ClValue cb_emit_union_tag_load(cbProcedure *p, cbValue uval, Type *ut) {
	ut = base_type(ut);
	if (is_type_union_maybe_pointer(ut)) {
		ClValue pv = cb_as_scalar(p, uval);
		u32 pcl = cl_value_type(p->b, pv);
		if (pcl == CL_VOID) pcl = CL_I64;
		return cl_uextend(p->b, CL_I64, cl_icmp(p->b, CL_ICC_NE, pv, cl_iconst(p->b, pcl, 0)));
	}
	i64 ts = union_tag_size(ut);
	if (ts <= 0) return cl_iconst(p->b, CL_I64, 0);
	i64 toff = align_formula(ut->Union.variant_block_size, ts);
	ClValue uptr = cb_value_to_ptr(p, uval);
	u32 tcl = cb_int_cl_type(ts);
	ClValue raw = cl_load(p->b, tcl, cl_iadd(p->b, uptr, cl_iconst(p->b, CL_I64, toff)), 0, CL_MEM_NORMAL);
	return tcl == CL_I64 ? raw : cl_uextend(p->b, CL_I64, raw);
}

gb_internal ClValue cb_emit_map_key_hash_and_ptr(cbProcedure *p, ClValue map_ptr, Type *map_type, cbValue key, ClValue *out_key_ptr) {
	Type *key_type = map_type->Map.key;
	cbValue rk = cb_emit_convert(p, key, key_type);
	ClValue key_ptr = cb_value_to_ptr(p, rk);
	if (out_key_ptr != nullptr) *out_key_ptr = key_ptr;

	ClValue seed = cl_iconst(p->b, CL_I64, 0);
	if (Entity *sp = cb_find_runtime_proc(p->gen, "map_seed_from_map_data")) {
		ClValue raw_data = cl_load(p->b, CL_I64, map_ptr, 0, CL_MEM_NORMAL);
		ClValue map_data = cl_band(p->b, raw_data, cl_iconst(p->b, CL_I64, ~63LL));
		ClFuncRef sref = cb_import_proc(p, sp);
		cl_call(p->b, sref, &map_data, 1, &seed, 1);
	}
	ClFuncId hid = cb_get_hasher_proc_id(p->gen, key_type);
	ClFuncRef href = cl_import_func(p->gen->mod, p->func, hid);
	ClValue hargs[2] = {key_ptr, seed};
	ClValue hash = 0;
	cl_call(p->b, href, hargs, 2, &hash, 1);
	return hash;
}

gb_internal ClValue cb_emit_map_get_ptr(cbProcedure *p, ClValue map_ptr, Type *map_type, cbValue key) {
	map_type = base_type(map_type);
	ClValue key_ptr = 0;
	ClValue hash = cb_emit_map_key_hash_and_ptr(p, map_ptr, map_type, key, &key_ptr);
	ClDataId mi_id = cb_get_map_info_data(p->gen, map_type);
	ClGlobalValue mi_gv = cl_import_data(p->gen->mod, p->func, mi_id);
	ClValue mi_ptr = cl_symbol_value(p->b, CL_I64, mi_gv);
	Entity *gp = cb_find_runtime_proc(p->gen, "__dynamic_map_get");
	if (gp == nullptr) {
		cb_errorf(p->gen, "cranelift: runtime.__dynamic_map_get not found");
		return cl_iconst(p->b, CL_I64, 0);
	}
	ClFuncRef gref = cb_import_proc(p, gp);
	ClValue gargs[4] = {map_ptr, mi_ptr, hash, key_ptr};
	ClValue res = cl_iconst(p->b, CL_I64, 0);
	cl_call(p->b, gref, gargs, 4, &res, 1);
	return res;
}

gb_internal void cb_emit_map_set(cbProcedure *p, ClValue map_ptr, Type *map_type, cbValue key, cbValue val, Ast *node) {
	map_type = base_type(map_type);
	ClValue key_ptr = 0;
	ClValue hash = cb_emit_map_key_hash_and_ptr(p, map_ptr, map_type, key, &key_ptr);
	cbValue cv = cb_emit_convert(p, val, map_type->Map.value);
	ClValue val_ptr = cb_value_to_ptr(p, cv);
	ClDataId mi_id = cb_get_map_info_data(p->gen, map_type);
	ClGlobalValue mi_gv = cl_import_data(p->gen->mod, p->func, mi_id);
	ClValue mi_ptr = cl_symbol_value(p->b, CL_I64, mi_gv);
	Entity *sp = cb_find_runtime_proc(p->gen, "__dynamic_map_set");
	if (sp == nullptr) {
		cb_errorf(p->gen, "cranelift: runtime.__dynamic_map_set not found");
		return;
	}
	TokenPos pos = node != nullptr ? ast_token(node).pos : TokenPos{};
	cbValue loc = cb_emit_source_code_location(p, p->name, pos);
	ClFuncRef sref = cb_import_proc(p, sp);
	Array<ClValue> sargs = {};
	array_init(&sargs, temporary_allocator());
	array_add(&sargs, map_ptr);
	array_add(&sargs, mi_ptr);
	array_add(&sargs, hash);
	array_add(&sargs, key_ptr);
	array_add(&sargs, val_ptr);
	// Pass Source_Code_Location using Odin ABI
	cbProcSig *ssig = nullptr;
	cb_declare_proc(p->gen, sp);
	ssig = *map_get(&p->gen->proc_sigs, sp);
	if (ssig->params.count >= 6) {
		cb_pack_value_for_abi(p, loc, ssig->params[5], &sargs);
	}
	if (ssig->has_context) {
		array_add(&sargs, p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0));
	}
	ClValue raw_res[CB_MAX_ODIN_DIRECT_LEAVES] = {};
	cl_call(p->b, sref, sargs.data, cast(size_t)sargs.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
}

gb_internal cbValue cb_emit_matrix_elem(cbProcedure *p, ClValue ptr, Type *mt, i64 row, i64 col) {
	i64 stride = matrix_type_stride_in_elems(mt);
	i64 esz = type_size_of(mt->Matrix.elem);
	i64 off = (mt->Matrix.is_row_major ? (row * stride + col) : (col * stride + row)) * esz;
	return cb_load_from_ptr(p, off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off)), mt->Matrix.elem);
}

gb_internal void cb_store_matrix_elem(cbProcedure *p, ClValue ptr, Type *mt, i64 row, i64 col, cbValue val) {
	i64 stride = matrix_type_stride_in_elems(mt);
	i64 esz = type_size_of(mt->Matrix.elem);
	i64 off = (mt->Matrix.is_row_major ? (row * stride + col) : (col * stride + row)) * esz;
	cb_store_to_ptr(p, off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off)), val, mt->Matrix.elem);
}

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

gb_internal ClValue cb_emit_int_divrem(cbProcedure *p, ClValue lv, ClValue rv, bool is_signed, bool is_rem) {
	u32 cl = cl_value_type(p->b, lv);
	if (cl == CL_I128) {
		if (is_signed) {
			ClValue min_v = cl_iconst128(p->b, 0ull, 0x8000000000000000ull);
			ClValue neg1 = cl_iconst128(p->b, ~0ull, ~0ull);
			ClValue is_ovf = cl_band(p->b, cl_icmp(p->b, CL_ICC_EQ, lv, min_v), cl_icmp(p->b, CL_ICC_EQ, rv, neg1));
			rv = cl_select(p->b, is_ovf, cl_iconst128(p->b, 1ull, 0ull), rv);
		}
		char const *name = is_rem
			? (is_signed ? "modti3" : "umodti3")
			: (is_signed ? "divti3" : "udivti3");
		Entity *rp = cb_find_runtime_proc(p->gen, name);
		if (rp == nullptr) {
			cb_errorf(p->gen, "cranelift: runtime.%s not found for i128 division/remainder", name);
			return lv;
		}
		ClFuncRef fref = cb_import_proc(p, rp);
		ClValue args[2] = {lv, rv};
		ClValue res = lv;
		cl_call(p->b, fref, args, 2, &res, 1);
		return res;
	}
	if (is_signed) {
		i64 min_i = I64_MIN;
		if (cl == CL_I8) min_i = -128;
		else if (cl == CL_I16) min_i = -32768;
		else if (cl == CL_I32) min_i = cast(i64)I32_MIN;
		ClValue is_ovf = cl_band(p->b,
			cl_icmp(p->b, CL_ICC_EQ, lv, cl_iconst(p->b, cl, min_i)),
			cl_icmp(p->b, CL_ICC_EQ, rv, cl_iconst(p->b, cl, -1)));
		rv = cl_select(p->b, is_ovf, cl_iconst(p->b, cl, 1), rv);
	}
	if (is_rem) return is_signed ? cl_srem(p->b, lv, rv) : cl_urem(p->b, lv, rv);
	return is_signed ? cl_sdiv(p->b, lv, rv) : cl_udiv(p->b, lv, rv);
}

gb_internal ClValue cb_emit_int_shift(cbProcedure *p, ClValue lv, ClValue rv, bool is_shl, bool is_signed) {
	u32 lcl = cl_value_type(p->b, lv);
	u32 rcl = cl_value_type(p->b, rv);
	i64 bits = 64;
	if (lcl == CL_I8) bits = 8;
	else if (lcl == CL_I16) bits = 16;
	else if (lcl == CL_I32) bits = 32;
	else if (lcl == CL_I64) bits = 64;
	else if (lcl == CL_I128) bits = 128;

	// Odin shift semantics: shift >= bitwidth yields 0 (or sign bit for arithmetic right shift).
	ClValue in_range = cl_icmp(p->b, CL_ICC_ULT, rv, cl_iconst(p->b, rcl, bits));
	ClValue sh_amt = (rcl == CL_I128) ? cl_ireduce(p->b, CL_I64, rv) : rv;
	ClValue raw = is_shl ? cl_ishl(p->b, lv, sh_amt) : (is_signed ? cl_sshr(p->b, lv, sh_amt) : cl_ushr(p->b, lv, sh_amt));
	ClValue fallback = (is_signed && !is_shl)
		? cl_sshr(p->b, lv, cl_iconst(p->b, CL_I32, bits - 1))
		: cl_iconst(p->b, lcl, 0);
	return cl_select(p->b, in_range, raw, fallback);
}

gb_internal ClValue cb_emit_udiv128_chunk(cbProcedure *p, ClValue num, ClVar rem_var, ClValue denom) {
	ClValue zero128 = cl_iconst128(p->b, 0ull, 0ull);
	ClValue sh1 = cl_iconst(p->b, CL_I32, 1);
	ClValue sh127 = cl_iconst(p->b, CL_I32, 127);
	ClValue limit = cl_iconst(p->b, CL_I32, 128);
	ClValue one32 = cl_iconst(p->b, CL_I32, 1);

	ClVar num_var = cl_declare_var(p->b, CL_I128);
	ClVar q_var = cl_declare_var(p->b, CL_I128);
	ClVar i_var = cl_declare_var(p->b, CL_I32);
	cl_def_var(p->b, num_var, num);
	cl_def_var(p->b, q_var, zero128);
	cl_def_var(p->b, i_var, cl_iconst(p->b, CL_I32, 0));

	ClBlock hdr_blk = cl_block_new(p->b);
	ClBlock body_blk = cl_block_new(p->b);
	ClBlock done_blk = cl_block_new(p->b);
	cb_emit_jump(p, hdr_blk);

	cb_start_block(p, hdr_blk);
	ClValue ci = cl_use_var(p->b, i_var);
	cb_emit_brif(p, cl_icmp(p->b, CL_ICC_ULT, ci, limit), body_blk, done_blk);

	cb_start_block(p, body_blk);
	ClValue r = cl_use_var(p->b, rem_var);
	ClValue cn = cl_use_var(p->b, num_var);
	ClValue bit = cl_ushr(p->b, cn, sh127);
	ClValue carry = cl_ushr(p->b, r, sh127);
	ClValue rem_sh = cl_bor(p->b, cl_ishl(p->b, r, sh1), bit);
	ClValue ge = cl_bor(p->b, cl_icmp(p->b, CL_ICC_NE, carry, zero128), cl_icmp(p->b, CL_ICC_UGE, rem_sh, denom));
	ClValue r_next = cl_select(p->b, ge, cl_isub(p->b, rem_sh, denom), rem_sh);
	cl_def_var(p->b, rem_var, r_next);
	cl_def_var(p->b, num_var, cl_ishl(p->b, cn, sh1));
	ClValue cq = cl_use_var(p->b, q_var);
	cl_def_var(p->b, q_var, cl_bor(p->b, cl_ishl(p->b, cq, sh1), cl_uextend(p->b, CL_I128, ge)));
	cl_def_var(p->b, i_var, cl_iadd(p->b, ci, one32));
	cb_emit_jump(p, hdr_blk);

	cb_start_block(p, done_blk);
	return cl_use_var(p->b, q_var);
}

gb_internal ClValue cb_emit_fixed_point_core(cbProcedure *p, ClValue xv, ClValue yv, u32 cl, i64 bits, i64 scale, bool is_signed, bool is_sat, bool is_div) {
	if (bits < 128) {
		u32 wide_cl = CL_I16;
		if (bits == 16) wide_cl = CL_I32;
		else if (bits == 32) wide_cl = CL_I64;
		else if (bits == 64) wide_cl = CL_I128;

		ClValue x = is_signed ? cl_sextend(p->b, wide_cl, xv) : cl_uextend(p->b, wide_cl, xv);
		ClValue y = is_signed ? cl_sextend(p->b, wide_cl, yv) : cl_uextend(p->b, wide_cl, yv);
		ClValue q = 0;
		if (!is_div) {
			ClValue m = cl_imul(p->b, x, y);
			if (scale == 0) q = m;
			else q = is_signed ? cl_sshr(p->b, m, cl_iconst(p->b, CL_I32, scale)) : cl_ushr(p->b, m, cl_iconst(p->b, CL_I32, scale));
		} else {
			ClValue n = (scale == 0) ? x : cl_ishl(p->b, x, cl_iconst(p->b, CL_I32, scale));
			if (!is_signed) {
				q = cb_emit_int_divrem(p, n, y, false, false);
			} else {
				ClValue q_trunc = cb_emit_int_divrem(p, n, y, true, false);
				ClValue rem = cb_emit_int_divrem(p, n, y, true, true);
				ClValue zero_w = (wide_cl == CL_I128) ? cl_iconst128(p->b, 0ull, 0ull) : cl_iconst(p->b, wide_cl, 0);
				ClValue inexact = cl_icmp(p->b, CL_ICC_NE, rem, zero_w);
				ClValue differ = cl_icmp(p->b, CL_ICC_SLT, cl_bxor(p->b, rem, y), zero_w);
				ClValue down = cl_uextend(p->b, wide_cl, cl_band(p->b, inexact, differ));
				q = cl_isub(p->b, q_trunc, down);
			}
		}
		if (is_sat) {
			if (is_signed) {
				ClValue hi = (wide_cl == CL_I128)
					? cl_iconst128(p->b, 0x7fffffffffffffffull, 0ull)
					: cl_iconst(p->b, wide_cl, (cast(i64)1 << (bits - 1)) - 1);
				ClValue lo = (wide_cl == CL_I128)
					? cl_iconst128(p->b, 0x8000000000000000ull, ~0ull)
					: cl_iconst(p->b, wide_cl, -(cast(i64)1 << (bits - 1)));
				q = cl_select(p->b, cl_icmp(p->b, CL_ICC_SGT, q, hi), hi, q);
				q = cl_select(p->b, cl_icmp(p->b, CL_ICC_SLT, q, lo), lo, q);
			} else {
				ClValue hi = (wide_cl == CL_I128)
					? cl_iconst128(p->b, ~0ull, 0ull)
					: cl_iconst(p->b, wide_cl, (cast(i64)1 << bits) - 1);
				q = cl_select(p->b, cl_icmp(p->b, CL_ICC_UGT, q, hi), hi, q);
			}
		}
		return cl_ireduce(p->b, cl, q);
	}

	ClValue zero128 = cl_iconst128(p->b, 0ull, 0ull);
	ClValue q_lo = zero128;
	ClValue q_hi = zero128;
	if (!is_div) {
		ClValue x0 = 0, x1 = 0, y0 = 0, y1 = 0;
		cl_isplit(p->b, xv, &x0, &x1);
		cl_isplit(p->b, yv, &y0, &y1);
		ClValue x0w = cl_uextend(p->b, CL_I128, x0);
		ClValue x1w = cl_uextend(p->b, CL_I128, x1);
		ClValue y0w = cl_uextend(p->b, CL_I128, y0);
		ClValue y1w = cl_uextend(p->b, CL_I128, y1);
		ClValue p00 = cl_imul(p->b, x0w, y0w);
		ClValue p01 = cl_imul(p->b, x0w, y1w);
		ClValue p10 = cl_imul(p->b, x1w, y0w);
		ClValue p11 = cl_imul(p->b, x1w, y1w);
		ClValue p00_lo = 0, p00_hi = 0, p01_lo = 0, p01_hi = 0, p10_lo = 0, p10_hi = 0;
		cl_isplit(p->b, p00, &p00_lo, &p00_hi);
		cl_isplit(p->b, p01, &p01_lo, &p01_hi);
		cl_isplit(p->b, p10, &p10_lo, &p10_hi);
		ClValue mid = cl_iadd(p->b, cl_iadd(p->b, cl_uextend(p->b, CL_I128, p00_hi), cl_uextend(p->b, CL_I128, p01_lo)), cl_uextend(p->b, CL_I128, p10_lo));
		ClValue r1 = 0, c1 = 0;
		cl_isplit(p->b, mid, &r1, &c1);
		ClValue p_lo = cl_iconcat(p->b, p00_lo, r1);
		ClValue p_hi = cl_iadd(p->b, cl_iadd(p->b, p11, cl_uextend(p->b, CL_I128, p01_hi)), cl_iadd(p->b, cl_uextend(p->b, CL_I128, p10_hi), cl_uextend(p->b, CL_I128, c1)));
		if (is_signed) {
			p_hi = cl_isub(p->b, p_hi, cl_select(p->b, cl_icmp(p->b, CL_ICC_SLT, xv, zero128), yv, zero128));
			p_hi = cl_isub(p->b, p_hi, cl_select(p->b, cl_icmp(p->b, CL_ICC_SLT, yv, zero128), xv, zero128));
		}
		if (scale == 0) {
			q_lo = p_lo;
			q_hi = p_hi;
		} else if (scale < 128) {
			q_lo = cl_bor(p->b, cl_ushr(p->b, p_lo, cl_iconst(p->b, CL_I32, scale)), cl_ishl(p->b, p_hi, cl_iconst(p->b, CL_I32, 128 - scale)));
			q_hi = is_signed ? cl_sshr(p->b, p_hi, cl_iconst(p->b, CL_I32, scale)) : cl_ushr(p->b, p_hi, cl_iconst(p->b, CL_I32, scale));
		} else {
			q_lo = p_hi;
			q_hi = zero128;
		}
	} else {
		ClValue ax = xv;
		ClValue ay = yv;
		ClValue neg_res = 0;
		if (is_signed) {
			ClValue x_neg = cl_icmp(p->b, CL_ICC_SLT, xv, zero128);
			ClValue y_neg = cl_icmp(p->b, CL_ICC_SLT, yv, zero128);
			neg_res = cl_bxor(p->b, x_neg, y_neg);
			ax = cl_select(p->b, x_neg, cl_ineg(p->b, xv), xv);
			ay = cl_select(p->b, y_neg, cl_ineg(p->b, yv), yv);
		}
		ClValue n_lo = zero128;
		ClValue n_hi = zero128;
		if (scale == 0) {
			n_lo = ax;
			n_hi = zero128;
		} else if (scale < 128) {
			n_lo = cl_ishl(p->b, ax, cl_iconst(p->b, CL_I32, scale));
			n_hi = cl_ushr(p->b, ax, cl_iconst(p->b, CL_I32, 128 - scale));
		} else {
			n_lo = zero128;
			n_hi = ax;
		}
		ClVar rem_var = cl_declare_var(p->b, CL_I128);
		cl_def_var(p->b, rem_var, zero128);
		if (scale > 0) {
			q_hi = cb_emit_udiv128_chunk(p, n_hi, rem_var, ay);
		}
		q_lo = cb_emit_udiv128_chunk(p, n_lo, rem_var, ay);
		if (is_signed) {
			ClValue rem = cl_use_var(p->b, rem_var);
			ClValue inc = cl_uextend(p->b, CL_I128, cl_band(p->b, neg_res, cl_icmp(p->b, CL_ICC_NE, rem, zero128)));
			ClValue q_lo2 = cl_iadd(p->b, q_lo, inc);
			ClValue c = cl_uextend(p->b, CL_I128, cl_icmp(p->b, CL_ICC_ULT, q_lo2, q_lo));
			ClValue q_hi2 = cl_iadd(p->b, q_hi, c);
			ClValue neg_lo = cl_ineg(p->b, q_lo2);
			ClValue borrow = cl_uextend(p->b, CL_I128, cl_icmp(p->b, CL_ICC_NE, q_lo2, zero128));
			ClValue neg_hi = cl_isub(p->b, cl_ineg(p->b, q_hi2), borrow);
			q_lo = cl_select(p->b, neg_res, neg_lo, q_lo2);
			q_hi = cl_select(p->b, neg_res, neg_hi, q_hi2);
		}
	}
	if (!is_sat) {
		return q_lo;
	}
	if (!is_signed) {
		return cl_select(p->b, cl_icmp(p->b, CL_ICC_NE, q_hi, zero128), cl_iconst128(p->b, ~0ull, ~0ull), q_lo);
	}
	ClValue sign_ext = cl_sshr(p->b, q_lo, cl_iconst(p->b, CL_I32, 127));
	ClValue max128 = cl_iconst128(p->b, ~0ull, 0x7fffffffffffffffull);
	ClValue min128 = cl_iconst128(p->b, 0ull, 0x8000000000000000ull);
	ClValue res = cl_select(p->b, cl_icmp(p->b, CL_ICC_SGT, q_hi, sign_ext), max128, q_lo);
	return cl_select(p->b, cl_icmp(p->b, CL_ICC_SLT, q_hi, sign_ext), min128, res);
}

gb_internal ClValue cb_emit_fixed_point(cbProcedure *p, Ast *call_node, ClValue xv, ClValue yv, Type *platform_type, i64 scale, bool is_signed, bool is_sat, bool is_div) {
	u32 cl = cb_scalar_cl_type(platform_type);
	i64 bits = 8 * type_size_of(platform_type);
	if (!is_div) {
		return cb_emit_fixed_point_core(p, xv, yv, cl, bits, scale, is_signed, is_sat, false);
	}
	IntegerDivisionByZeroKind div0 = build_context.integer_division_by_zero_behaviour;
	if (call_node != nullptr && call_node->file() != nullptr && call_node->file()->feature_flags_set) {
		u64 f = call_node->file()->feature_flags;
		if (f & OptInFeatureFlag_IntegerDivisionByZero_Trap) div0 = IntegerDivisionByZero_Trap;
		else if (f & OptInFeatureFlag_IntegerDivisionByZero_Zero) div0 = IntegerDivisionByZero_Zero;
		else if (f & OptInFeatureFlag_IntegerDivisionByZero_Self) div0 = IntegerDivisionByZero_Self;
		else if (f & OptInFeatureFlag_IntegerDivisionByZero_AllBits) div0 = IntegerDivisionByZero_AllBits;
	}
	ClValue zero = (cl == CL_I128) ? cl_iconst128(p->b, 0ull, 0ull) : cl_iconst(p->b, cl, 0);
	ClValue all_ones = (cl == CL_I128) ? cl_iconst128(p->b, ~0ull, ~0ull) : cl_iconst(p->b, cl, -1);
	ClVar res_var = cl_declare_var(p->b, cl);
	ClBlock safe_blk = cl_block_new(p->b);
	ClBlock zero_blk = cl_block_new(p->b);
	ClBlock done_blk = cl_block_new(p->b);
	cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, yv, zero), safe_blk, zero_blk);

	cb_start_block(p, safe_blk);
	ClValue q = cb_emit_fixed_point_core(p, xv, yv, cl, bits, scale, is_signed, is_sat, true);
	cl_def_var(p->b, res_var, q);
	cb_emit_jump(p, done_blk);

	cb_start_block(p, zero_blk);
	switch (div0) {
	case IntegerDivisionByZero_Trap:
		cl_trap(p->b, 2);
		p->block_terminated = true;
		break;
	case IntegerDivisionByZero_Zero:
		cl_def_var(p->b, res_var, zero);
		cb_emit_jump(p, done_blk);
		break;
	case IntegerDivisionByZero_Self:
		cl_def_var(p->b, res_var, xv);
		cb_emit_jump(p, done_blk);
		break;
	case IntegerDivisionByZero_AllBits:
		cl_def_var(p->b, res_var, all_ones);
		cb_emit_jump(p, done_blk);
		break;
	}

	cb_start_block(p, done_blk);
	return cl_use_var(p->b, res_var);
}

gb_internal ClValue cb_emit_scalar_binop(cbProcedure *p, TokenKind op, ClValue lv, ClValue rv, Type *op_type, Type *res_type) {
	u32 lcl = cl_value_type(p->b, lv);
	bool is_flt = (lcl == CL_F32 || lcl == CL_F64 || lcl == CL_F32X4 || lcl == CL_F64X2);
	if (is_flt) {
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
	if (cb_is_bool_type(op_type) && (op == Token_CmpEq || op == Token_NotEq)) {
		lv = cb_ensure_i1_bool(p, lv, op_type);
		rv = cb_ensure_i1_bool(p, rv, op_type);
	}
	ClValue cmp = 0;
	if (cb_emit_int_cmp(p, op, lv, rv, is_signed, &cmp)) {
		return cb_bool_to_type(p, cmp, res_type);
	}
	switch (op) {
	case Token_Add:    case Token_AddEq:    return cl_iadd(p->b, lv, rv);
	case Token_Sub:    case Token_SubEq:    return cl_isub(p->b, lv, rv);
	case Token_Mul:    case Token_MulEq:    return cl_imul(p->b, lv, rv);
	case Token_Quo:    case Token_QuoEq:    return cb_emit_int_divrem(p, lv, rv, is_signed, false);
	case Token_Mod:    case Token_ModEq:    return cb_emit_int_divrem(p, lv, rv, is_signed, true);
	case Token_ModMod: case Token_ModModEq: {
		if (!is_signed) return cb_emit_int_divrem(p, lv, rv, false, true);
		ClValue r = cb_emit_int_divrem(p, lv, rv, true, true);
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
	case Token_And:    case Token_AndEq:    case Token_CmpAndEq: return cl_band(p->b, lv, rv);
	case Token_Or:     case Token_OrEq:     case Token_CmpOrEq:  return cl_bor(p->b, lv, rv);
	case Token_Xor:    case Token_XorEq:    return cl_bxor(p->b, lv, rv);
	case Token_AndNot: case Token_AndNotEq: return cl_band(p->b, lv, cl_bnot(p->b, rv));
	case Token_Shl:    case Token_ShlEq:    return cb_emit_int_shift(p, lv, rv, true, is_signed);
	case Token_Shr:    case Token_ShrEq:    return cb_emit_int_shift(p, lv, rv, false, is_signed);
	default:
		cb_errorf(p->gen, "cranelift: unsupported int binop %d", cast(int)op);
		return lv;
	}
}

gb_internal cbValue cb_emit_binary_op(cbProcedure *p, TokenKind op, cbValue lhs, cbValue rhs, Type *result_type) {
	Type *lt = lhs.type != nullptr ? base_type(lhs.type) : nullptr;
	Type *rt = rhs.type != nullptr ? base_type(rhs.type) : nullptr;

	// Auto-dereference a single pointer on the RHS of `in` / `not_in` (^map, ^bit_set).
	if ((op == Token_in || op == Token_not_in) && rt != nullptr && rt->kind == Type_Pointer) {
		Type *elem_t = rt->Pointer.elem;
		ClValue ptr = cb_as_scalar(p, rhs);
		Type *ebt = base_type(elem_t);
		if (ebt != nullptr && (ebt->kind == Type_Map || (ebt->kind == Type_BitSet && cb_scalar_cl_type(ebt) == CL_VOID))) {
			rhs = cbValue{cbVal_Addr, elem_t, {ptr}};
		} else {
			rhs = cb_load_from_ptr(p, ptr, elem_t);
		}
		rt = base_type(rhs.type);
	}

	// String, string16, and cstring comparisons (==, !=, <, <=, >, >=)
	bool is_cmp_op = (op == Token_CmpEq || op == Token_NotEq || op == Token_Lt || op == Token_LtEq || op == Token_Gt || op == Token_GtEq);
	if (is_cmp_op && lt != nullptr && rt != nullptr && lt->kind == Type_Basic && rt->kind == Type_Basic &&
	    ((lt->Basic.kind == Basic_string && rt->Basic.kind == Basic_string) ||
	     (lt->Basic.kind == Basic_string16 && rt->Basic.kind == Basic_string16))) {
		bool is16 = (lt->Basic.kind == Basic_string16);
		u32 ch_cl = is16 ? CL_I16 : CL_I8;
		ClValue lptr = lhs.scalars.vals[0], llen = lhs.scalars.vals[1];
		ClValue rptr = rhs.scalars.vals[0], rlen = rhs.scalars.vals[1];
		if (op == Token_CmpEq || op == Token_NotEq) {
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
			ClValue boff = is16 ? cl_ishl(p->b, i, cl_iconst(p->b, CL_I32, 1)) : i;
			ClValue lb = cl_load(p->b, ch_cl, cl_iadd(p->b, lptr, boff), 0, CL_MEM_NORMAL);
			ClValue rb = cl_load(p->b, ch_cl, cl_iadd(p->b, rptr, boff), 0, CL_MEM_NORMAL);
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
		ClValue min_len = cl_select(p->b, cl_icmp(p->b, CL_ICC_SLT, llen, rlen), llen, rlen);
		ClBlock loop_hdr = cl_block_new(p->b);
		ClBlock loop_body = cl_block_new(p->b);
		ClBlock diff_blk = cl_block_new(p->b);
		ClBlock len_blk = cl_block_new(p->b);
		ClBlock done_blk = cl_block_new(p->b);
		ClVar cmp_var = cl_declare_var(p->b, CL_I32);
		ClVar idx_var = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, cmp_var, cl_iconst(p->b, CL_I32, 0));
		cl_def_var(p->b, idx_var, cl_iconst(p->b, CL_I64, 0));
		cb_emit_jump(p, loop_hdr);
		cb_start_block(p, loop_hdr);
		ClValue i = cl_use_var(p->b, idx_var);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, i, min_len), loop_body, len_blk);
		cb_start_block(p, loop_body);
		ClValue boff = is16 ? cl_ishl(p->b, i, cl_iconst(p->b, CL_I32, 1)) : i;
		ClValue lb = cl_load(p->b, ch_cl, cl_iadd(p->b, lptr, boff), 0, CL_MEM_NORMAL);
		ClValue rb = cl_load(p->b, ch_cl, cl_iadd(p->b, rptr, boff), 0, CL_MEM_NORMAL);
		cl_def_var(p->b, idx_var, cl_iadd(p->b, i, cl_iconst(p->b, CL_I64, 1)));
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, lb, rb), loop_hdr, diff_blk);
		cb_start_block(p, diff_blk);
		ClValue l_lt_r = cl_icmp(p->b, CL_ICC_ULT, lb, rb);
		cl_def_var(p->b, cmp_var, cl_select(p->b, l_lt_r, cl_iconst(p->b, CL_I32, -1), cl_iconst(p->b, CL_I32, 1)));
		cb_emit_jump(p, done_blk);
		cb_start_block(p, len_blk);
		ClValue len_lt = cl_icmp(p->b, CL_ICC_SLT, llen, rlen);
		ClValue len_gt = cl_icmp(p->b, CL_ICC_SGT, llen, rlen);
		ClValue lcmp = cl_select(p->b, len_lt, cl_iconst(p->b, CL_I32, -1),
		               cl_select(p->b, len_gt, cl_iconst(p->b, CL_I32, 1), cl_iconst(p->b, CL_I32, 0)));
		cl_def_var(p->b, cmp_var, lcmp);
		cb_emit_jump(p, done_blk);
		cb_start_block(p, done_blk);
		ClValue cmp = cl_use_var(p->b, cmp_var);
		ClValue out_b = 0;
		cb_emit_int_cmp(p, op, cmp, cl_iconst(p->b, CL_I32, 0), true, &out_b);
		return cb_scalar_value(cb_bool_to_type(p, out_b, result_type), result_type);
	}
	if (is_cmp_op && lt != nullptr && rt != nullptr &&
	    lt->kind == Type_Basic && rt->kind == Type_Basic &&
	    lt->Basic.kind == Basic_cstring && rt->Basic.kind == Basic_cstring) {
		ClValue lptr = cb_as_scalar(p, lhs);
		ClValue rptr = cb_as_scalar(p, rhs);
		ClValue same_ptr = cl_icmp(p->b, CL_ICC_EQ, lptr, rptr);
		ClValue z64 = cl_iconst(p->b, CL_I64, 0);
		ClValue l_nil = cl_icmp(p->b, CL_ICC_EQ, lptr, z64);
		ClValue r_nil = cl_icmp(p->b, CL_ICC_EQ, rptr, z64);
		ClBlock eq_blk = cl_block_new(p->b);
		ClBlock check_l_blk = cl_block_new(p->b);
		ClBlock l_nil_blk = cl_block_new(p->b);
		ClBlock check_r_blk = cl_block_new(p->b);
		ClBlock r_nil_blk = cl_block_new(p->b);
		ClBlock call_blk = cl_block_new(p->b);
		ClBlock done_blk = cl_block_new(p->b);
		ClVar cmp_var = cl_declare_var(p->b, CL_I32);
		cl_def_var(p->b, cmp_var, cl_iconst(p->b, CL_I32, 0));
		cb_emit_brif(p, same_ptr, eq_blk, check_l_blk);
		cb_start_block(p, eq_blk);
		cl_def_var(p->b, cmp_var, cl_iconst(p->b, CL_I32, 0));
		cb_emit_jump(p, done_blk);
		cb_start_block(p, check_l_blk);
		cb_emit_brif(p, l_nil, l_nil_blk, check_r_blk);
		cb_start_block(p, l_nil_blk);
		cl_def_var(p->b, cmp_var, cl_iconst(p->b, CL_I32, -1));
		cb_emit_jump(p, done_blk);
		cb_start_block(p, check_r_blk);
		cb_emit_brif(p, r_nil, r_nil_blk, call_blk);
		cb_start_block(p, r_nil_blk);
		cl_def_var(p->b, cmp_var, cl_iconst(p->b, CL_I32, 1));
		cb_emit_jump(p, done_blk);
		cb_start_block(p, call_blk);
		ClSig *csig = cl_sig_new(p->gen->default_cc);
		cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_return(csig, CL_I32);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(p->gen->mod, "strcmp", CL_LINKAGE_IMPORT, csig, &err);
		cl_sig_free(csig);
		ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
		ClValue cargs[2] = {lptr, rptr};
		ClValue cres = cl_iconst(p->b, CL_I32, 0);
		cl_call(p->b, fref, cargs, 2, &cres, 1);
		cl_def_var(p->b, cmp_var, cres);
		cb_emit_jump(p, done_blk);
		cb_start_block(p, done_blk);
		ClValue cmp = cl_use_var(p->b, cmp_var);
		ClValue out_b = 0;
		cb_emit_int_cmp(p, op, cmp, cl_iconst(p->b, CL_I32, 0), true, &out_b);
		return cb_scalar_value(cb_bool_to_type(p, out_b, result_type), result_type);
	}

	// Any equality
	if (lt != nullptr && lt->kind == Type_Basic && lt->Basic.kind == Basic_any &&
	    rt != nullptr && rt->kind == Type_Basic && rt->Basic.kind == Basic_any &&
	    (op == Token_CmpEq || op == Token_NotEq)) {
		ClValue eq = cl_band(p->b, cl_icmp(p->b, CL_ICC_EQ, lhs.scalars.vals[0], rhs.scalars.vals[0]),
		                           cl_icmp(p->b, CL_ICC_EQ, lhs.scalars.vals[1], rhs.scalars.vals[1]));
		if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
		return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
	}

	// Union comparisons (== nil, != nil, == V, == Union)
	bool l_uni = lt != nullptr && lt->kind == Type_Union;
	bool r_uni = rt != nullptr && rt->kind == Type_Union;
	if ((l_uni || r_uni) && (op == Token_CmpEq || op == Token_NotEq)) {
		bool l_nil = lhs.kind == cbVal_Empty || (lt != nullptr && !is_type_typed(lt) && is_type_untyped_nil(lt));
		bool r_nil = rhs.kind == cbVal_Empty || (rt != nullptr && !is_type_typed(rt) && is_type_untyped_nil(rt));
		if (l_uni && r_nil) {
			ClValue tag = cb_emit_union_tag_load(p, lhs, lt);
			ClValue eq = cl_icmp(p->b, op == Token_CmpEq ? CL_ICC_EQ : CL_ICC_NE, tag, cl_iconst(p->b, CL_I64, 0));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		if (r_uni && l_nil) {
			ClValue tag = cb_emit_union_tag_load(p, rhs, rt);
			ClValue eq = cl_icmp(p->b, op == Token_CmpEq ? CL_ICC_EQ : CL_ICC_NE, tag, cl_iconst(p->b, CL_I64, 0));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		if (l_uni && r_uni) {
			ClFuncId eq_id = cb_get_equal_proc_id(p->gen, lt);
			ClFuncRef eq_ref = cl_import_func(p->gen->mod, p->func, eq_id);
			ClValue args[2] = {cb_value_to_ptr(p, lhs), cb_value_to_ptr(p, rhs)};
			ClValue eq = 0;
			cl_call(p->b, eq_ref, args, 2, &eq, 1);
			if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		if (l_uni && !r_uni) {
			cbValue ru = cb_emit_convert(p, rhs, lt);
			return cb_emit_binary_op(p, op, lhs, ru, result_type);
		}
		if (r_uni && !l_uni) {
			cbValue lu = cb_emit_convert(p, lhs, rt);
			return cb_emit_binary_op(p, op, lu, rhs, result_type);
		}
	}

	// bit_set operations
	if ((lt != nullptr && lt->kind == Type_BitSet) || (rt != nullptr && rt->kind == Type_BitSet)) {
		Type *bst = (lt != nullptr && lt->kind == Type_BitSet) ? lt : rt;
		u32 bcl = cb_scalar_cl_type(bst);
		if (bcl != CL_VOID) {
			if (op == Token_in || op == Token_not_in) {
				bool elem_is_lhs = (op == Token_in || op == Token_not_in) && (rt != nullptr && rt->kind == Type_BitSet);
				cbValue elem_v = elem_is_lhs ? lhs : rhs;
				cbValue set_v  = elem_is_lhs ? rhs : lhs;
				ClValue ev = cb_value_to_i64(p, elem_v);
				ClValue bit_idx = cl_isub(p->b, ev, cl_iconst(p->b, CL_I64, bst->BitSet.lower));
				ClValue in_range = cl_icmp(p->b, CL_ICC_ULT, bit_idx, cl_iconst(p->b, CL_I64, cb_cl_type_size(bcl) * 8));
				ClValue shift = cl_select(p->b, in_range, bit_idx, cl_iconst(p->b, CL_I64, 0));
				ClValue sv = cb_as_scalar(p, set_v);
				ClValue bit_set = cl_icmp(p->b, CL_ICC_NE, cl_band(p->b, cl_ushr(p->b, sv, cl_ireduce(p->b, bcl == CL_I8 ? CL_I8 : CL_I32, shift)), cl_iconst(p->b, bcl, 1)), cl_iconst(p->b, bcl, 0));
				ClValue present = cl_band(p->b, in_range, bit_set);
				if (op == Token_not_in) present = cl_bxor(p->b, present, cl_iconst(p->b, CL_I8, 1));
				return cb_scalar_value(cb_bool_to_type(p, present, result_type), result_type);
			}
			ClValue lv = (lhs.kind == cbVal_Empty) ? cl_iconst(p->b, bcl, 0) : cb_as_scalar(p, lhs);
			ClValue rv = (rhs.kind == cbVal_Empty) ? cl_iconst(p->b, bcl, 0) : cb_as_scalar(p, rhs);
			u32 l_cl = cl_value_type(p->b, lv);
			u32 r_cl = cl_value_type(p->b, rv);
			if (l_cl != CL_VOID && l_cl != bcl) lv = cb_coerce_int(p, lv, l_cl, bcl, false);
			if (r_cl != CL_VOID && r_cl != bcl) rv = cb_coerce_int(p, rv, r_cl, bcl, false);
			switch (op) {
			case Token_Add: case Token_AddEq: case Token_Or: case Token_OrEq:
				return cb_scalar_value(cl_bor(p->b, lv, rv), result_type);
			case Token_Sub: case Token_SubEq: case Token_AndNot: case Token_AndNotEq:
				return cb_scalar_value(cl_band(p->b, lv, cl_bnot(p->b, rv)), result_type);
			case Token_And: case Token_AndEq:
				return cb_scalar_value(cl_band(p->b, lv, rv), result_type);
			case Token_Xor: case Token_XorEq:
				return cb_scalar_value(cl_bxor(p->b, lv, rv), result_type);
			case Token_CmpEq:
				return cb_scalar_value(cb_bool_to_type(p, cl_icmp(p->b, CL_ICC_EQ, lv, rv), result_type), result_type);
			case Token_NotEq:
				return cb_scalar_value(cb_bool_to_type(p, cl_icmp(p->b, CL_ICC_NE, lv, rv), result_type), result_type);
			case Token_LtEq:
				return cb_scalar_value(cb_bool_to_type(p, cl_icmp(p->b, CL_ICC_EQ, cl_band(p->b, lv, rv), lv), result_type), result_type);
			case Token_Lt:
				return cb_scalar_value(cb_bool_to_type(p, cl_band(p->b, cl_icmp(p->b, CL_ICC_EQ, cl_band(p->b, lv, rv), lv), cl_icmp(p->b, CL_ICC_NE, lv, rv)), result_type), result_type);
			case Token_GtEq:
				return cb_scalar_value(cb_bool_to_type(p, cl_icmp(p->b, CL_ICC_EQ, cl_band(p->b, lv, rv), rv), result_type), result_type);
			case Token_Gt:
				return cb_scalar_value(cb_bool_to_type(p, cl_band(p->b, cl_icmp(p->b, CL_ICC_EQ, cl_band(p->b, lv, rv), rv), cl_icmp(p->b, CL_ICC_NE, lv, rv)), result_type), result_type);
			default: break;
			}
		} else {
			// Array-backed bit_set operations
			Type *ut = base_type(bst->BitSet.underlying);
			i64 wcount = ut->Array.count;
			Type *wt = ut->Array.elem;
			u32 wcl = cb_scalar_cl_type(wt);
			i64 wsz = type_size_of(wt);
			i64 wbits = wsz * 8;
			i64 total_bits = bst->BitSet.upper - bst->BitSet.lower + 1;
			if (op == Token_in || op == Token_not_in) {
				bool elem_is_lhs = (rt != nullptr && rt->kind == Type_BitSet);
				cbValue elem_v = elem_is_lhs ? lhs : rhs;
				cbValue set_v  = elem_is_lhs ? rhs : lhs;
				ClValue base_ptr = cb_value_to_ptr(p, set_v);
				ClValue ev = cb_value_to_i64(p, elem_v);
				ClValue bit_idx = cl_isub(p->b, ev, cl_iconst(p->b, CL_I64, bst->BitSet.lower));
				ClValue in_range = cl_icmp(p->b, CL_ICC_ULT, bit_idx, cl_iconst(p->b, CL_I64, total_bits));
				ClBlock test_blk = cl_block_new(p->b);
				ClBlock done_blk = cl_block_new(p->b);
				ClVar res_var = cl_declare_var(p->b, CL_I8);
				cl_def_var(p->b, res_var, cl_iconst(p->b, CL_I8, 0));
				cb_emit_brif(p, in_range, test_blk, done_blk);
				cb_start_block(p, test_blk);
				ClValue wi = cl_udiv(p->b, bit_idx, cl_iconst(p->b, CL_I64, wbits));
				ClValue bi = cl_urem(p->b, bit_idx, cl_iconst(p->b, CL_I64, wbits));
				ClValue wptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, wi, cl_iconst(p->b, CL_I64, wsz)));
				ClValue wval = cl_load(p->b, wcl, wptr, 0, CL_MEM_NORMAL);
				ClValue sh = cl_ireduce(p->b, wcl == CL_I8 ? CL_I8 : CL_I32, bi);
				ClValue bit_on = cl_icmp(p->b, CL_ICC_NE, cl_band(p->b, cl_ushr(p->b, wval, sh), cl_iconst(p->b, wcl, 1)), cl_iconst(p->b, wcl, 0));
				cl_def_var(p->b, res_var, bit_on);
				cb_emit_jump(p, done_blk);
				cb_start_block(p, done_blk);
				ClValue present = cl_use_var(p->b, res_var);
				if (op == Token_not_in) present = cl_bxor(p->b, present, cl_iconst(p->b, CL_I8, 1));
				return cb_scalar_value(cb_bool_to_type(p, present, result_type), result_type);
			}
			ClValue lptr = (lhs.kind == cbVal_Empty) ? cb_alloc_temp_ptr(p, gb_max(1, type_size_of(bst)), gb_max(1, type_align_of(bst))) : cb_value_to_ptr(p, lhs);
			ClValue rptr = (rhs.kind == cbVal_Empty) ? cb_alloc_temp_ptr(p, gb_max(1, type_size_of(bst)), gb_max(1, type_align_of(bst))) : cb_value_to_ptr(p, rhs);
			if (lhs.kind == cbVal_Empty) cb_emit_memset_zero(p, lptr, type_size_of(bst), gb_max(1, type_align_of(bst)));
			if (rhs.kind == cbVal_Empty) cb_emit_memset_zero(p, rptr, type_size_of(bst), gb_max(1, type_align_of(bst)));
			if (op == Token_CmpEq || op == Token_NotEq || op == Token_LtEq || op == Token_Lt || op == Token_GtEq || op == Token_Gt) {
				ClValue all_eq = cl_iconst(p->b, CL_I8, 1);
				ClValue all_sub = cl_iconst(p->b, CL_I8, 1);
				ClValue all_sup = cl_iconst(p->b, CL_I8, 1);
				for (i64 w = 0; w < wcount; w++) {
					ClValue lw = cl_load(p->b, wcl, lptr, cast(i32)(w * wsz), CL_MEM_NORMAL);
					ClValue rw = cl_load(p->b, wcl, rptr, cast(i32)(w * wsz), CL_MEM_NORMAL);
					all_eq = cl_band(p->b, all_eq, cl_icmp(p->b, CL_ICC_EQ, lw, rw));
					ClValue band_lr = cl_band(p->b, lw, rw);
					all_sub = cl_band(p->b, all_sub, cl_icmp(p->b, CL_ICC_EQ, band_lr, lw));
					all_sup = cl_band(p->b, all_sup, cl_icmp(p->b, CL_ICC_EQ, band_lr, rw));
				}
				ClValue res = all_eq;
				switch (op) {
				case Token_CmpEq: res = all_eq; break;
				case Token_NotEq: res = cl_bxor(p->b, all_eq, cl_iconst(p->b, CL_I8, 1)); break;
				case Token_LtEq:  res = all_sub; break;
				case Token_Lt:    res = cl_band(p->b, all_sub, cl_bxor(p->b, all_eq, cl_iconst(p->b, CL_I8, 1))); break;
				case Token_GtEq:  res = all_sup; break;
				case Token_Gt:    res = cl_band(p->b, all_sup, cl_bxor(p->b, all_eq, cl_iconst(p->b, CL_I8, 1))); break;
				default: break;
				}
				return cb_scalar_value(cb_bool_to_type(p, res, result_type), result_type);
			}
			ClValue out_ptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(bst)), gb_max(1, type_align_of(bst)));
			for (i64 w = 0; w < wcount; w++) {
				ClValue lw = cl_load(p->b, wcl, lptr, cast(i32)(w * wsz), CL_MEM_NORMAL);
				ClValue rw = cl_load(p->b, wcl, rptr, cast(i32)(w * wsz), CL_MEM_NORMAL);
				ClValue resw = lw;
				switch (op) {
				case Token_Add: case Token_AddEq: case Token_Or: case Token_OrEq:
					resw = cl_bor(p->b, lw, rw); break;
				case Token_Sub: case Token_SubEq: case Token_AndNot: case Token_AndNotEq:
					resw = cl_band(p->b, lw, cl_bnot(p->b, rw)); break;
				case Token_And: case Token_AndEq:
					resw = cl_band(p->b, lw, rw); break;
				case Token_Xor: case Token_XorEq:
					resw = cl_bxor(p->b, lw, rw); break;
				default: break;
				}
				cl_store(p->b, resw, out_ptr, cast(i32)(w * wsz), CL_MEM_NORMAL);
			}
			return cbValue{cbVal_Addr, result_type, {out_ptr}};
		}
	}

	// Map `k in m` / `k not_in m`
	if ((op == Token_in || op == Token_not_in) && rt != nullptr && rt->kind == Type_Map) {
		ClValue mptr = cb_value_to_ptr(p, rhs);
		ClValue val_ptr = cb_emit_map_get_ptr(p, mptr, rt, lhs);
		ClValue present = cl_icmp(p->b, op == Token_in ? CL_ICC_NE : CL_ICC_EQ, val_ptr, cl_iconst(p->b, CL_I64, 0));
		return cb_scalar_value(cb_bool_to_type(p, present, result_type), result_type);
	}

	// Quaternion arithmetic (Odin layout: [0]=x/i, [1]=y/j, [2]=z/k, [3]=w/real)
	if ((lt != nullptr && is_type_quaternion(lt)) || (rt != nullptr && is_type_quaternion(rt))) {
		Type *qt = (lt != nullptr && is_type_quaternion(lt)) ? lt : rt;
		bool is_f16 = (qt->Basic.kind == Basic_quaternion64);
		cbValue lq = cb_emit_convert(p, lhs, qt);
		cbValue rq = cb_emit_convert(p, rhs, qt);
		if (lq.kind == cbVal_Addr) lq = cb_load_from_ptr(p, lq.addr, qt);
		if (rq.kind == cbVal_Addr) rq = cb_load_from_ptr(p, rq.addr, qt);
		ClValue lx = lq.scalars.vals[0], ly = lq.scalars.vals[1], lz = lq.scalars.vals[2], lw = lq.scalars.vals[3];
		ClValue rx = rq.scalars.vals[0], ry = rq.scalars.vals[1], rz = rq.scalars.vals[2], rw = rq.scalars.vals[3];
		if (is_f16) {
			lx = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(lx, t_f16), t_f32));
			ly = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(ly, t_f16), t_f32));
			lz = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(lz, t_f16), t_f32));
			lw = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(lw, t_f16), t_f32));
			rx = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(rx, t_f16), t_f32));
			ry = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(ry, t_f16), t_f32));
			rz = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(rz, t_f16), t_f32));
			rw = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(rw, t_f16), t_f32));
		}
		if (op == Token_CmpEq || op == Token_NotEq) {
			ClValue eq = cl_band(p->b, cl_band(p->b, cl_fcmp(p->b, CL_FCC_EQ, lx, rx), cl_fcmp(p->b, CL_FCC_EQ, ly, ry)),
			                           cl_band(p->b, cl_fcmp(p->b, CL_FCC_EQ, lz, rz), cl_fcmp(p->b, CL_FCC_EQ, lw, rw)));
			if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = result_type;
		out.scalars.count = 4;
		bool matched = true;
		switch (op) {
		case Token_Add: case Token_AddEq:
			out.scalars.vals[0] = cl_fadd(p->b, lx, rx);
			out.scalars.vals[1] = cl_fadd(p->b, ly, ry);
			out.scalars.vals[2] = cl_fadd(p->b, lz, rz);
			out.scalars.vals[3] = cl_fadd(p->b, lw, rw);
			break;
		case Token_Sub: case Token_SubEq:
			out.scalars.vals[0] = cl_fsub(p->b, lx, rx);
			out.scalars.vals[1] = cl_fsub(p->b, ly, ry);
			out.scalars.vals[2] = cl_fsub(p->b, lz, rz);
			out.scalars.vals[3] = cl_fsub(p->b, lw, rw);
			break;
		case Token_Mul: case Token_MulEq:
			out.scalars.vals[0] = cl_fadd(p->b, cl_fsub(p->b, cl_fadd(p->b, cl_fmul(p->b, lw, rx), cl_fmul(p->b, lx, rw)), cl_fmul(p->b, lz, ry)), cl_fmul(p->b, ly, rz));
			out.scalars.vals[1] = cl_fadd(p->b, cl_fsub(p->b, cl_fadd(p->b, cl_fmul(p->b, lw, ry), cl_fmul(p->b, ly, rw)), cl_fmul(p->b, lx, rz)), cl_fmul(p->b, lz, rx));
			out.scalars.vals[2] = cl_fadd(p->b, cl_fsub(p->b, cl_fadd(p->b, cl_fmul(p->b, lw, rz), cl_fmul(p->b, lz, rw)), cl_fmul(p->b, ly, rx)), cl_fmul(p->b, lx, ry));
			out.scalars.vals[3] = cl_fsub(p->b, cl_fsub(p->b, cl_fsub(p->b, cl_fmul(p->b, lw, rw), cl_fmul(p->b, lx, rx)), cl_fmul(p->b, ly, ry)), cl_fmul(p->b, lz, rz));
			break;
		case Token_Quo: case Token_QuoEq: {
			ClValue norm = cl_fadd(p->b, cl_fadd(p->b, cl_fmul(p->b, rx, rx), cl_fmul(p->b, ry, ry)),
			                             cl_fadd(p->b, cl_fmul(p->b, rz, rz), cl_fmul(p->b, rw, rw)));
			ClValue nx = cl_fneg(p->b, rx), ny = cl_fneg(p->b, ry), nz = cl_fneg(p->b, rz);
			out.scalars.vals[0] = cl_fdiv(p->b, cl_fadd(p->b, cl_fsub(p->b, cl_fadd(p->b, cl_fmul(p->b, lw, nx), cl_fmul(p->b, lx, rw)), cl_fmul(p->b, lz, ny)), cl_fmul(p->b, ly, nz)), norm);
			out.scalars.vals[1] = cl_fdiv(p->b, cl_fadd(p->b, cl_fsub(p->b, cl_fadd(p->b, cl_fmul(p->b, lw, ny), cl_fmul(p->b, ly, rw)), cl_fmul(p->b, lx, nz)), cl_fmul(p->b, lz, nx)), norm);
			out.scalars.vals[2] = cl_fdiv(p->b, cl_fadd(p->b, cl_fsub(p->b, cl_fadd(p->b, cl_fmul(p->b, lw, nz), cl_fmul(p->b, lz, rw)), cl_fmul(p->b, ly, nx)), cl_fmul(p->b, lx, ny)), norm);
			out.scalars.vals[3] = cl_fdiv(p->b, cl_fsub(p->b, cl_fsub(p->b, cl_fsub(p->b, cl_fmul(p->b, lw, rw), cl_fmul(p->b, lx, nx)), cl_fmul(p->b, ly, ny)), cl_fmul(p->b, lz, nz)), norm);
			break;
		}
		default: matched = false; break;
		}
		if (matched) {
			if (is_f16) {
				for (int i = 0; i < 4; i++) {
					out.scalars.vals[i] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(out.scalars.vals[i], t_f32), t_f16));
				}
			}
			return out;
		}
	}

	// Complex & Quaternion arithmetic
	if ((lt != nullptr && is_type_complex(lt)) || (rt != nullptr && is_type_complex(rt))) {
		Type *ct = (lt != nullptr && is_type_complex(lt)) ? lt : rt;
		bool is_f16 = (ct->Basic.kind == Basic_complex32);
		cbValue lc = cb_emit_convert(p, lhs, ct);
		cbValue rc = cb_emit_convert(p, rhs, ct);
		if (lc.kind == cbVal_Addr) lc = cb_load_from_ptr(p, lc.addr, ct);
		if (rc.kind == cbVal_Addr) rc = cb_load_from_ptr(p, rc.addr, ct);
		ClValue lr = lc.scalars.vals[0], li = lc.scalars.vals[1];
		ClValue rr = rc.scalars.vals[0], ri = rc.scalars.vals[1];
		if (is_f16) {
			lr = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(lr, t_f16), t_f32));
			li = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(li, t_f16), t_f32));
			rr = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(rr, t_f16), t_f32));
			ri = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(ri, t_f16), t_f32));
		}
		if (op == Token_CmpEq || op == Token_NotEq) {
			ClValue eq = cl_band(p->b, cl_fcmp(p->b, CL_FCC_EQ, lr, rr), cl_fcmp(p->b, CL_FCC_EQ, li, ri));
			if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = result_type;
		out.scalars.count = 2;
		bool matched = true;
		switch (op) {
		case Token_Add: case Token_AddEq:
			out.scalars.vals[0] = cl_fadd(p->b, lr, rr);
			out.scalars.vals[1] = cl_fadd(p->b, li, ri);
			break;
		case Token_Sub: case Token_SubEq:
			out.scalars.vals[0] = cl_fsub(p->b, lr, rr);
			out.scalars.vals[1] = cl_fsub(p->b, li, ri);
			break;
		case Token_Mul: case Token_MulEq:
			out.scalars.vals[0] = cl_fsub(p->b, cl_fmul(p->b, lr, rr), cl_fmul(p->b, li, ri));
			out.scalars.vals[1] = cl_fadd(p->b, cl_fmul(p->b, lr, ri), cl_fmul(p->b, li, rr));
			break;
		case Token_Quo: case Token_QuoEq: {
			ClValue denom = cl_fadd(p->b, cl_fmul(p->b, rr, rr), cl_fmul(p->b, ri, ri));
			out.scalars.vals[0] = cl_fdiv(p->b, cl_fadd(p->b, cl_fmul(p->b, lr, rr), cl_fmul(p->b, li, ri)), denom);
			out.scalars.vals[1] = cl_fdiv(p->b, cl_fsub(p->b, cl_fmul(p->b, li, rr), cl_fmul(p->b, lr, ri)), denom);
			break;
		}
		default: matched = false; break;
		}
		if (matched) {
			if (is_f16) {
				out.scalars.vals[0] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(out.scalars.vals[0], t_f32), t_f16));
				out.scalars.vals[1] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(out.scalars.vals[1], t_f32), t_f16));
			}
			return out;
		}
	}

	// Matrix arithmetic & comparisons
	bool l_mat = lt != nullptr && lt->kind == Type_Matrix;
	bool r_mat = rt != nullptr && rt->kind == Type_Matrix;
	if (l_mat || r_mat) {
		if ((l_mat != r_mat) && (op == Token_CmpEq || op == Token_NotEq)) {
			// mat == scalar (compare against scaled identity matrix)
			Type *mt = l_mat ? lt : rt;
			cbValue mv = l_mat ? lhs : rhs;
			cbValue sv = cb_emit_convert(p, l_mat ? rhs : lhs, mt->Matrix.elem);
			cbValue id_m = cb_emit_convert(p, sv, mt);
			return cb_emit_binary_op(p, op, mv, id_m, result_type);
		}
		if (l_mat && r_mat && (op == Token_CmpEq || op == Token_NotEq)) {
			ClFuncId eq_id = cb_get_equal_proc_id(p->gen, lt);
			ClFuncRef eq_ref = cl_import_func(p->gen->mod, p->func, eq_id);
			ClValue args[2] = {cb_value_to_ptr(p, lhs), cb_value_to_ptr(p, rhs)};
			ClValue eq = 0;
			cl_call(p->b, eq_ref, args, 2, &eq, 1);
			if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		Type *mt = base_type(result_type);
		if (mt != nullptr && mt->kind == Type_Matrix) {
			i64 sz = gb_max(1, type_size_of(mt));
			i64 al = gb_max(1, type_align_of(mt));
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
			ClValue out_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
			cb_emit_memset_zero(p, out_ptr, sz, al);
			Type *et = mt->Matrix.elem;
			if (l_mat && r_mat && (op == Token_Add || op == Token_Sub || op == Token_AddEq || op == Token_SubEq ||
			                       op == Token_And || op == Token_Or || op == Token_Xor || op == Token_AndNot ||
			                       op == Token_AndEq || op == Token_OrEq || op == Token_XorEq || op == Token_AndNotEq)) {
				ClValue lp = cb_value_to_ptr(p, lhs), rp = cb_value_to_ptr(p, rhs);
				for (i64 r = 0; r < mt->Matrix.row_count; r++) {
					for (i64 c = 0; c < mt->Matrix.column_count; c++) {
						cbValue a = cb_emit_matrix_elem(p, lp, lt, r, c);
						cbValue b = cb_emit_matrix_elem(p, rp, rt, r, c);
						cb_store_matrix_elem(p, out_ptr, mt, r, c, cb_emit_binary_op(p, op, a, b, et));
					}
				}
			} else if (l_mat && r_mat && (op == Token_Mul || op == Token_MulEq)) {
				ClValue lp = cb_value_to_ptr(p, lhs), rp = cb_value_to_ptr(p, rhs);
				i64 K = lt->Matrix.column_count;
				for (i64 r = 0; r < mt->Matrix.row_count; r++) {
					for (i64 c = 0; c < mt->Matrix.column_count; c++) {
						cbValue acc = cb_zero_value(p, et);
						for (i64 k = 0; k < K; k++) {
							cbValue a = cb_emit_matrix_elem(p, lp, lt, r, k);
							cbValue b = cb_emit_matrix_elem(p, rp, rt, k, c);
							acc = cb_emit_binary_op(p, Token_Add, acc, cb_emit_binary_op(p, Token_Mul, a, b, et), et);
						}
						cb_store_matrix_elem(p, out_ptr, mt, r, c, acc);
					}
				}
			} else if (l_mat && rt != nullptr && is_type_array_like(rt) && (op == Token_Mul || op == Token_MulEq)) {
				ClValue lp = cb_value_to_ptr(p, lhs);
				i64 rows = lt->Matrix.row_count;
				i64 cols = lt->Matrix.column_count;
				i64 esz = type_size_of(et);
				bool flat_rhs = (rhs.kind == cbVal_Scalars && rhs.scalars.count >= cols);
				ClValue rptr = flat_rhs ? 0 : cb_value_to_ptr(p, rhs);
				for (i64 r = 0; r < rows; r++) {
					cbValue acc = cb_zero_value(p, et);
					for (i64 c = 0; c < cols; c++) {
						cbValue a = cb_emit_matrix_elem(p, lp, lt, r, c);
						cbValue b = flat_rhs
							? cb_scalar_value(rhs.scalars.vals[c], et)
							: cb_load_from_ptr(p, c == 0 ? rptr : cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, c * esz)), et);
						acc = cb_emit_binary_op(p, Token_Add, acc, cb_emit_binary_op(p, Token_Mul, a, b, et), et);
					}
					cb_store_matrix_elem(p, out_ptr, mt, r, 0, acc);
				}
			} else if (r_mat && lt != nullptr && is_type_array_like(lt) && (op == Token_Mul || op == Token_MulEq)) {
				ClValue rp = cb_value_to_ptr(p, rhs);
				i64 rows = rt->Matrix.row_count;
				i64 cols = rt->Matrix.column_count;
				i64 esz = type_size_of(et);
				bool flat_lhs = (lhs.kind == cbVal_Scalars && lhs.scalars.count >= rows);
				ClValue lptr = flat_lhs ? 0 : cb_value_to_ptr(p, lhs);
				for (i64 c = 0; c < cols; c++) {
					cbValue acc = cb_zero_value(p, et);
					for (i64 r = 0; r < rows; r++) {
						cbValue a = flat_lhs
							? cb_scalar_value(lhs.scalars.vals[r], et)
							: cb_load_from_ptr(p, r == 0 ? lptr : cl_iadd(p->b, lptr, cl_iconst(p->b, CL_I64, r * esz)), et);
						cbValue b = cb_emit_matrix_elem(p, rp, rt, r, c);
						acc = cb_emit_binary_op(p, Token_Add, acc, cb_emit_binary_op(p, Token_Mul, a, b, et), et);
					}
					cb_store_matrix_elem(p, out_ptr, mt, 0, c, acc);
				}
			} else if ((l_mat || r_mat) && (op == Token_Mul || op == Token_MulEq || op == Token_And || op == Token_AndEq)) {
				Type *smt = l_mat ? lt : rt;
				ClValue mp = cb_value_to_ptr(p, l_mat ? lhs : rhs);
				cbValue sv = cb_emit_convert(p, l_mat ? rhs : lhs, et);
				for (i64 r = 0; r < mt->Matrix.row_count; r++) {
					for (i64 c = 0; c < mt->Matrix.column_count; c++) {
						cbValue a = cb_emit_matrix_elem(p, mp, smt, r, c);
						cb_store_matrix_elem(p, out_ptr, mt, r, c, cb_emit_binary_op(p, op, a, sv, et));
					}
				}
			}
			cbValue out = {};
			out.kind = cbVal_Addr;
			out.type = result_type;
			out.addr = out_ptr;
			return out;
		}
		// Matrix * Vector -> Vector
		if (l_mat && rt != nullptr && is_type_array_like(rt) && (op == Token_Mul || op == Token_MulEq)) {
			ClValue lp = cb_value_to_ptr(p, lhs);
			Type *et = lt->Matrix.elem;
			i64 rows = lt->Matrix.row_count;
			i64 cols = lt->Matrix.column_count;
			i64 esz = type_size_of(et);
			bool flat_rhs = (rhs.kind == cbVal_Scalars && rhs.scalars.count >= cols);
			ClValue rptr = flat_rhs ? 0 : cb_value_to_ptr(p, rhs);
			cbFlatType rft = cb_flatten_type(result_type);
			bool flat_out = rft.ok && rft.count == rows;
			cbValue out = {};
			ClValue out_ptr = 0;
			if (flat_out) {
				out.kind = cbVal_Scalars;
				out.type = result_type;
				out.scalars.count = rows;
			} else {
				out_ptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(result_type)), gb_max(1, type_align_of(result_type)));
				out.kind = cbVal_Addr;
				out.type = result_type;
				out.addr = out_ptr;
			}
			for (i64 r = 0; r < rows; r++) {
				cbValue acc = cb_zero_value(p, et);
				for (i64 c = 0; c < cols; c++) {
					cbValue a = cb_emit_matrix_elem(p, lp, lt, r, c);
					cbValue b = flat_rhs
						? cb_scalar_value(rhs.scalars.vals[c], et)
						: cb_load_from_ptr(p, c == 0 ? rptr : cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, c * esz)), et);
					acc = cb_emit_binary_op(p, Token_Add, acc, cb_emit_binary_op(p, Token_Mul, a, b, et), et);
				}
				if (flat_out) {
					out.scalars.vals[r] = cb_as_scalar(p, acc);
				} else {
					cb_store_to_ptr(p, r == 0 ? out_ptr : cl_iadd(p->b, out_ptr, cl_iconst(p->b, CL_I64, r * esz)), acc, et);
				}
			}
			return out;
		}
		// Vector * Matrix -> Vector
		if (r_mat && lt != nullptr && is_type_array_like(lt) && (op == Token_Mul || op == Token_MulEq)) {
			ClValue rp = cb_value_to_ptr(p, rhs);
			Type *et = rt->Matrix.elem;
			i64 rows = rt->Matrix.row_count;
			i64 cols = rt->Matrix.column_count;
			i64 esz = type_size_of(et);
			bool flat_lhs = (lhs.kind == cbVal_Scalars && lhs.scalars.count >= rows);
			ClValue lptr = flat_lhs ? 0 : cb_value_to_ptr(p, lhs);
			cbFlatType rft = cb_flatten_type(result_type);
			bool flat_out = rft.ok && rft.count == cols;
			cbValue out = {};
			ClValue out_ptr = 0;
			if (flat_out) {
				out.kind = cbVal_Scalars;
				out.type = result_type;
				out.scalars.count = cols;
			} else {
				out_ptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(result_type)), gb_max(1, type_align_of(result_type)));
				out.kind = cbVal_Addr;
				out.type = result_type;
				out.addr = out_ptr;
			}
			for (i64 c = 0; c < cols; c++) {
				cbValue acc = cb_zero_value(p, et);
				for (i64 r = 0; r < rows; r++) {
					cbValue a = flat_lhs
						? cb_scalar_value(lhs.scalars.vals[r], et)
						: cb_load_from_ptr(p, r == 0 ? lptr : cl_iadd(p->b, lptr, cl_iconst(p->b, CL_I64, r * esz)), et);
					cbValue b = cb_emit_matrix_elem(p, rp, rt, r, c);
					acc = cb_emit_binary_op(p, Token_Add, acc, cb_emit_binary_op(p, Token_Mul, a, b, et), et);
				}
				if (flat_out) {
					out.scalars.vals[c] = cb_as_scalar(p, acc);
				} else {
					cb_store_to_ptr(p, c == 0 ? out_ptr : cl_iadd(p->b, out_ptr, cl_iconst(p->b, CL_I64, c * esz)), acc, et);
				}
			}
			return out;
		}
	}

	// Struct / Array equality fallback (via __$equal)
	if ((op == Token_CmpEq || op == Token_NotEq) && lt != nullptr && rt != nullptr &&
	    (lt->kind == Type_Struct || lt->kind == Type_Array) &&
	    is_type_typed(lt) && is_type_comparable(lt) && are_types_identical(lt, rt)) {
		ClFuncId eq_id = cb_get_equal_proc_id(p->gen, lt);
		ClFuncRef eq_ref = cl_import_func(p->gen->mod, p->func, eq_id);
		ClValue args[2] = {cb_value_to_ptr(p, lhs), cb_value_to_ptr(p, rhs)};
		ClValue eq = 0;
		cl_call(p->b, eq_ref, args, 2, &eq, 1);
		if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
		return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
	}

	// SoaPointer comparison (pointer+index equality or nil comparison on base pointer field 0)
	bool l_soap = lt != nullptr && lt->kind == Type_SoaPointer;
	bool r_soap = rt != nullptr && rt->kind == Type_SoaPointer;
	if ((l_soap || r_soap) && (op == Token_CmpEq || op == Token_NotEq)) {
		if (l_soap && r_soap) {
			ClValue lp = 0, li = 0, rp = 0, ri = 0;
			if (lhs.kind == cbVal_Scalars && lhs.scalars.count >= 2) {
				lp = lhs.scalars.vals[0]; li = lhs.scalars.vals[1];
			} else {
				ClValue p0 = cb_value_to_ptr(p, lhs);
				lp = cl_load(p->b, CL_I64, p0, 0, CL_MEM_NORMAL);
				li = cl_load(p->b, CL_I64, p0, 8, CL_MEM_NORMAL);
			}
			if (rhs.kind == cbVal_Scalars && rhs.scalars.count >= 2) {
				rp = rhs.scalars.vals[0]; ri = rhs.scalars.vals[1];
			} else {
				ClValue p1 = cb_value_to_ptr(p, rhs);
				rp = cl_load(p->b, CL_I64, p1, 0, CL_MEM_NORMAL);
				ri = cl_load(p->b, CL_I64, p1, 8, CL_MEM_NORMAL);
			}
			ClValue eq = cl_band(p->b, cl_icmp(p->b, CL_ICC_EQ, lp, rp), cl_icmp(p->b, CL_ICC_EQ, li, ri));
			if (op == Token_NotEq) eq = cl_bxor(p->b, eq, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
		}
		cbValue spv = l_soap ? lhs : rhs;
		ClValue base_ptr = (spv.kind == cbVal_Scalars && spv.scalars.count >= 1)
			? spv.scalars.vals[0]
			: cl_load(p->b, CL_I64, cb_value_to_ptr(p, spv), 0, CL_MEM_NORMAL);
		ClValue eq = cl_icmp(p->b, op == Token_CmpEq ? CL_ICC_EQ : CL_ICC_NE, base_ptr, cl_iconst(p->b, CL_I64, 0));
		return cb_scalar_value(cb_bool_to_type(p, eq, result_type), result_type);
	}

	// Fixed-array and enumerated-array element-wise math, relational ops, & broadcast
	auto arr_elem_and_count = [](Type *at, Type **out_elem, i64 *out_count) {
		if (at->kind == Type_Array) {
			if (out_elem) *out_elem = at->Array.elem;
			if (out_count) *out_count = at->Array.count;
		} else {
			if (out_elem) *out_elem = at->EnumeratedArray.elem;
			if (out_count) *out_count = at->EnumeratedArray.count;
		}
	};
	bool l_arr = lt != nullptr && (lt->kind == Type_Array || lt->kind == Type_EnumeratedArray);
	bool r_arr = rt != nullptr && (rt->kind == Type_Array || rt->kind == Type_EnumeratedArray);
	if (l_arr || r_arr) {
		Type *arr_t = l_arr ? lt : rt;
		Type *elem_t = nullptr;
		i64 n = 0;
		arr_elem_and_count(arr_t, &elem_t, &n);
		Type *res_bt = result_type != nullptr ? base_type(result_type) : nullptr;
		Type *res_et = elem_t;
		if (res_bt != nullptr && (res_bt->kind == Type_Array || res_bt->kind == Type_EnumeratedArray)) {
			arr_elem_and_count(res_bt, &res_et, nullptr);
		}
		bool scalar_elem = (cb_scalar_cl_type(elem_t) != CL_VOID);
		if (scalar_elem) {
			if ((op == Token_CmpEq || op == Token_NotEq) && l_arr && r_arr && lhs.kind == cbVal_Scalars && rhs.kind == cbVal_Scalars && lhs.scalars.count == n) {
				ClValue acc = cl_iconst(p->b, CL_I8, 1);
				for (i64 i = 0; i < n; i++) {
					ClValue c = cb_emit_scalar_binop(p, Token_CmpEq, lhs.scalars.vals[i], rhs.scalars.vals[i], elem_t, t_bool);
					acc = cl_band(p->b, acc, c);
				}
				if (op == Token_NotEq) acc = cl_bxor(p->b, acc, cl_iconst(p->b, CL_I8, 1));
				return cb_scalar_value(cb_bool_to_type(p, acc, result_type), result_type);
			}
			if (l_arr && !r_arr && lhs.kind == cbVal_Scalars && lhs.scalars.count == n) {
				ClValue rs = cb_as_scalar(p, cb_emit_convert(p, rhs, elem_t));
				if (op == Token_CmpEq || op == Token_NotEq) {
					ClValue acc = cl_iconst(p->b, CL_I8, 1);
					for (i64 i = 0; i < n; i++) acc = cl_band(p->b, acc, cb_emit_scalar_binop(p, Token_CmpEq, lhs.scalars.vals[i], rs, elem_t, t_bool));
					if (op == Token_NotEq) acc = cl_bxor(p->b, acc, cl_iconst(p->b, CL_I8, 1));
					return cb_scalar_value(cb_bool_to_type(p, acc, result_type), result_type);
				}
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = result_type;
				out.scalars.count = n;
				for (i64 i = 0; i < n; i++) {
					out.scalars.vals[i] = cb_emit_scalar_binop(p, op, lhs.scalars.vals[i], rs, elem_t, res_et);
				}
				return out;
			}
			if (!l_arr && r_arr && rhs.kind == cbVal_Scalars && rhs.scalars.count == n) {
				ClValue ls = cb_as_scalar(p, cb_emit_convert(p, lhs, elem_t));
				if (op == Token_CmpEq || op == Token_NotEq) {
					ClValue acc = cl_iconst(p->b, CL_I8, 1);
					for (i64 i = 0; i < n; i++) acc = cl_band(p->b, acc, cb_emit_scalar_binop(p, Token_CmpEq, ls, rhs.scalars.vals[i], elem_t, t_bool));
					if (op == Token_NotEq) acc = cl_bxor(p->b, acc, cl_iconst(p->b, CL_I8, 1));
					return cb_scalar_value(cb_bool_to_type(p, acc, result_type), result_type);
				}
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = result_type;
				out.scalars.count = n;
				for (i64 i = 0; i < n; i++) {
					out.scalars.vals[i] = cb_emit_scalar_binop(p, op, ls, rhs.scalars.vals[i], elem_t, res_et);
				}
				return out;
			}
			if (l_arr && r_arr && lhs.kind == cbVal_Scalars && rhs.kind == cbVal_Scalars && lhs.scalars.count == n && rhs.scalars.count == n) {
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = result_type;
				out.scalars.count = lhs.scalars.count;
				for (isize i = 0; i < lhs.scalars.count; i++) {
					out.scalars.vals[i] = cb_emit_scalar_binop(p, op, lhs.scalars.vals[i], rhs.scalars.vals[i], elem_t, res_et);
				}
				return out;
			}
		}
		// General fallback for nested arrays (e.g. [2][3]f32) and non-flattenable / addr-backed arrays
		auto get_arr_elem = [&](cbValue const &v, Type *at, ClValue base_ptr, i64 k) -> cbValue {
			Type *aet = nullptr;
			arr_elem_and_count(at, &aet, nullptr);
			if (v.kind == cbVal_Scalars) {
				cbFlatType eft = cb_flatten_type(aet);
				if (eft.ok && eft.count == 1) {
					return cb_scalar_value(v.scalars.vals[k], aet);
				}
				if (eft.ok && (k + 1) * eft.count <= v.scalars.count) {
					cbValue ev = {};
					ev.kind = cbVal_Scalars;
					ev.type = aet;
					ev.scalars.count = eft.count;
					for (isize j = 0; j < eft.count; j++) {
						ev.scalars.vals[j] = v.scalars.vals[k * eft.count + j];
					}
					return ev;
				}
			}
			i64 esz = type_size_of(aet);
			ClValue eptr = (k == 0) ? base_ptr : cl_iadd(p->b, base_ptr, cl_iconst(p->b, CL_I64, k * esz));
			return cb_load_from_ptr(p, eptr, aet);
		};
		ClValue lbase = (l_arr && lhs.kind != cbVal_Scalars) ? cb_value_to_ptr(p, lhs) : 0;
		ClValue rbase = (r_arr && rhs.kind != cbVal_Scalars) ? cb_value_to_ptr(p, rhs) : 0;
		bool use_loop = (n > 16 || type_size_of(arr_t) > build_context.max_simd_align);
		bool loop_addrs_ok = (!l_arr || lhs.kind != cbVal_Scalars) && (!r_arr || rhs.kind != cbVal_Scalars);
		Type *l_et = nullptr, *r_et = nullptr;
		if (l_arr) arr_elem_and_count(lt, &l_et, nullptr);
		if (r_arr) arr_elem_and_count(rt, &r_et, nullptr);
		if (use_loop && loop_addrs_ok) {
			i64 lesz = l_arr ? type_size_of(l_et) : 0;
			i64 resz_in = r_arr ? type_size_of(r_et) : 0;
			if (op == Token_CmpEq || op == Token_NotEq) {
				ClVar idx_v = cl_declare_var(p->b, CL_I64);
				ClVar res_v = cl_declare_var(p->b, CL_I8);
				cl_def_var(p->b, idx_v, cl_iconst(p->b, CL_I64, 0));
				cl_def_var(p->b, res_v, cl_iconst(p->b, CL_I8, op == Token_CmpEq ? 1 : 0));
				ClBlock hdr = cl_block_new(p->b);
				ClBlock body = cl_block_new(p->b);
				ClBlock ne_blk = cl_block_new(p->b);
				ClBlock next_blk = cl_block_new(p->b);
				ClBlock done = cl_block_new(p->b);
				cb_emit_jump(p, hdr);
				cb_start_block(p, hdr);
				ClValue idx = cl_use_var(p->b, idx_v);
				cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, idx, cl_iconst(p->b, CL_I64, n)), body, done);
				cb_start_block(p, body);
				cbValue lk = l_arr ? cb_load_from_ptr(p, cl_iadd(p->b, lbase, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, lesz))), l_et) : lhs;
				cbValue rk = r_arr ? cb_load_from_ptr(p, cl_iadd(p->b, rbase, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, resz_in))), r_et) : rhs;
				ClValue ck = cb_ensure_i1_bool(p, cb_as_scalar(p, cb_emit_binary_op(p, Token_CmpEq, lk, rk, t_bool)), t_bool);
				cb_emit_brif(p, ck, next_blk, ne_blk);
				cb_start_block(p, ne_blk);
				cl_def_var(p->b, res_v, cl_iconst(p->b, CL_I8, op == Token_CmpEq ? 0 : 1));
				cb_emit_jump(p, done);
				cb_start_block(p, next_blk);
				cl_def_var(p->b, idx_v, cl_iadd(p->b, idx, cl_iconst(p->b, CL_I64, 1)));
				cb_emit_jump(p, hdr);
				cb_start_block(p, done);
				return cb_scalar_value(cb_bool_to_type(p, cl_use_var(p->b, res_v), result_type), result_type);
			}
			i64 rsz = gb_max(1, type_size_of(result_type)), ral = gb_max(1, type_align_of(result_type));
			i64 resz = type_size_of(res_et);
			ClValue out_ptr = cb_alloc_temp_ptr(p, rsz, ral);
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
			cbValue lk = l_arr ? cb_load_from_ptr(p, cl_iadd(p->b, lbase, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, lesz))), l_et) : lhs;
			cbValue rk = r_arr ? cb_load_from_ptr(p, cl_iadd(p->b, rbase, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, resz_in))), r_et) : rhs;
			cbValue er = cb_emit_binary_op(p, op, lk, rk, res_et);
			ClValue dptr = cl_iadd(p->b, out_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, resz)));
			cb_store_to_ptr(p, dptr, er, res_et);
			cl_def_var(p->b, idx_v, cl_iadd(p->b, idx, cl_iconst(p->b, CL_I64, 1)));
			cb_emit_jump(p, hdr);
			cb_start_block(p, done);
			return cbValue{cbVal_Addr, result_type, {out_ptr}};
		}
		if (op == Token_CmpEq || op == Token_NotEq) {
			ClValue acc = cl_iconst(p->b, CL_I8, 1);
			for (i64 k = 0; k < n; k++) {
				cbValue lk = l_arr ? get_arr_elem(lhs, lt, lbase, k) : lhs;
				cbValue rk = r_arr ? get_arr_elem(rhs, rt, rbase, k) : rhs;
				ClValue ck = cb_ensure_i1_bool(p, cb_as_scalar(p, cb_emit_binary_op(p, Token_CmpEq, lk, rk, t_bool)), t_bool);
				acc = cl_band(p->b, acc, ck);
			}
			if (op == Token_NotEq) acc = cl_bxor(p->b, acc, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, acc, result_type), result_type);
		}
		cbFlatType res_ft = cb_flatten_type(result_type);
		cbFlatType res_eft = cb_flatten_type(res_et);
		bool can_flat = (res_bt != nullptr && (res_bt->kind == Type_Array || res_bt->kind == Type_EnumeratedArray) &&
		                 res_ft.ok && res_eft.ok && res_ft.count == n * res_eft.count);
		if (can_flat) {
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = result_type;
			out.scalars.count = res_ft.count;
			for (i64 k = 0; k < n; k++) {
				cbValue lk = l_arr ? get_arr_elem(lhs, lt, lbase, k) : lhs;
				cbValue rk = r_arr ? get_arr_elem(rhs, rt, rbase, k) : rhs;
				cbValue er = cb_emit_binary_op(p, op, lk, rk, res_et);
				if (res_eft.count == 1) {
					out.scalars.vals[k] = cb_as_scalar(p, er);
				} else {
					if (er.kind == cbVal_Addr) er = cb_load_from_ptr(p, er.addr, res_et);
					for (isize j = 0; j < res_eft.count; j++) {
						out.scalars.vals[k * res_eft.count + j] = (er.kind == cbVal_Scalars) ? er.scalars.vals[j] : cb_as_scalar(p, er);
					}
				}
			}
			return out;
		}
		i64 rsz = gb_max(1, type_size_of(result_type)), ral = gb_max(1, type_align_of(result_type));
		i64 resz = type_size_of(res_et);
		ClValue out_ptr = cb_alloc_temp_ptr(p, rsz, ral);
		for (i64 k = 0; k < n; k++) {
			cbValue lk = l_arr ? get_arr_elem(lhs, lt, lbase, k) : lhs;
			cbValue rk = r_arr ? get_arr_elem(rhs, rt, rbase, k) : rhs;
			cbValue er = cb_emit_binary_op(p, op, lk, rk, res_et);
			ClValue dptr = (k == 0) ? out_ptr : cl_iadd(p->b, out_ptr, cl_iconst(p->b, CL_I64, k * resz));
			cb_store_to_ptr(p, dptr, er, res_et);
		}
		return cbValue{cbVal_Addr, result_type, {out_ptr}};
	}

	// SIMD vector element-wise arithmetic, bitwise, and scalar broadcast (e.g. 1 / simd.sqrt(x), s.cam.x - v)
	bool l_simd = lt != nullptr && lt->kind == Type_SimdVector;
	bool r_simd = rt != nullptr && rt->kind == Type_SimdVector;
	if (l_simd || r_simd) {
		Type *vt = l_simd ? lhs.type : rhs.type;
		Type *vbt = base_type(vt);
		Type *et = vbt->SimdVector.elem;
		u32 vcl = cb_scalar_cl_type(vt);
		cbValue lv_v = l_simd ? lhs : cb_emit_convert(p, lhs, vt);
		cbValue rv_v = r_simd ? rhs : cb_emit_convert(p, rhs, vt);
		if ((op == Token_CmpEq || op == Token_NotEq) && cb_is_bool_type(result_type)) {
			i64 count = vbt->SimdVector.count;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue acc = cl_iconst(p->b, CL_I8, 1);
			if (vcl != CL_VOID && ecl != CL_VOID) {
				ClValue lv = cb_as_scalar(p, lv_v);
				ClValue rv = cb_as_scalar(p, rv_v);
				for (i64 k = 0; k < count; k++) {
					ClValue le = cl_extractlane(p->b, lv, cast(u8)k);
					ClValue re = cl_extractlane(p->b, rv, cast(u8)k);
					ClValue ck = cb_emit_scalar_binop(p, Token_CmpEq, le, re, et, t_bool);
					acc = cl_band(p->b, acc, cb_ensure_i1_bool(p, ck, t_bool));
				}
			} else if (ecl != CL_VOID) {
				ClValue lptr = cb_value_to_ptr(p, lv_v);
				ClValue rptr = cb_value_to_ptr(p, rv_v);
				for (i64 k = 0; k < count; k++) {
					ClValue le = cl_load(p->b, ecl, lptr, cast(i32)(k * esz), CL_MEM_NORMAL);
					ClValue re = cl_load(p->b, ecl, rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
					ClValue ck = cb_emit_scalar_binop(p, Token_CmpEq, le, re, et, t_bool);
					acc = cl_band(p->b, acc, cb_ensure_i1_bool(p, ck, t_bool));
				}
			}
			if (op == Token_NotEq) acc = cl_bxor(p->b, acc, cl_iconst(p->b, CL_I8, 1));
			return cb_scalar_value(cb_bool_to_type(p, acc, result_type), result_type);
		}
		if (vcl != CL_VOID) {
			ClValue lv = cb_as_scalar(p, lv_v);
			ClValue rv = cb_as_scalar(p, rv_v);
			if (cb_is_float_type(et)) {
				switch (op) {
				case Token_Add: case Token_AddEq: return cb_scalar_value(cl_fadd(p->b, lv, rv), result_type);
				case Token_Sub: case Token_SubEq: return cb_scalar_value(cl_fsub(p->b, lv, rv), result_type);
				case Token_Mul: case Token_MulEq: return cb_scalar_value(cl_fmul(p->b, lv, rv), result_type);
				case Token_Quo: case Token_QuoEq: return cb_scalar_value(cl_fdiv(p->b, lv, rv), result_type);
				default: break;
				}
			} else {
				switch (op) {
				case Token_Add: case Token_AddEq: return cb_scalar_value(cl_iadd(p->b, lv, rv), result_type);
				case Token_Sub: case Token_SubEq: return cb_scalar_value(cl_isub(p->b, lv, rv), result_type);
				case Token_Mul: case Token_MulEq: return cb_scalar_value(cl_imul(p->b, lv, rv), result_type);
				case Token_And: case Token_AndEq: case Token_CmpAndEq: return cb_scalar_value(cl_band(p->b, lv, rv), result_type);
				case Token_Or:  case Token_OrEq:  case Token_CmpOrEq:  return cb_scalar_value(cl_bor(p->b, lv, rv), result_type);
				case Token_Xor: case Token_XorEq: return cb_scalar_value(cl_bxor(p->b, lv, rv), result_type);
				case Token_AndNot: case Token_AndNotEq: return cb_scalar_value(cl_band(p->b, lv, cl_bnot(p->b, rv)), result_type);
				default: break;
				}
			}
		}
		// Lane-wise fallback for >128-bit or ops without direct Cranelift vector inst (e.g. integer div/mod).
		i64 count = vbt->SimdVector.count;
		i64 esz = gb_max(1, type_size_of(et));
		u32 ecl = cb_scalar_cl_type(et);
		Type *res_bt = result_type != nullptr ? base_type(result_type) : nullptr;
		Type *res_et = (res_bt != nullptr && res_bt->kind == Type_SimdVector) ? res_bt->SimdVector.elem : et;
		i64 resz = gb_max(1, type_size_of(res_et));
		i64 vsz = gb_max(1, type_size_of(res_bt != nullptr ? res_bt : vbt));
		i64 val_al = gb_max(1, type_align_of(res_bt != nullptr ? res_bt : vbt));
		ClValue lptr = cb_value_to_ptr(p, lv_v);
		ClValue rptr = cb_value_to_ptr(p, rv_v);
		ClValue out_ptr = cb_alloc_temp_ptr(p, vsz, val_al);
		if (ecl != CL_VOID) {
			for (i64 k = 0; k < count; k++) {
				ClValue le = cl_load(p->b, ecl, lptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				ClValue re = cl_load(p->b, ecl, rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				ClValue r = cb_emit_scalar_binop(p, op, le, re, et, res_et);
				cl_store(p->b, r, out_ptr, cast(i32)(k * resz), CL_MEM_NORMAL);
			}
		}
		return cb_load_from_ptr(p, out_ptr, result_type);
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

	// Big-endian float and native f16 arithmetic/comparison: convert to native f32/f64 first
	auto is_f16_type = [](Type *tt) -> bool {
		if (tt == nullptr) return false;
		tt = core_type(tt);
		if (tt->kind != Type_Basic) return false;
		return tt->Basic.kind == Basic_f16 || tt->Basic.kind == Basic_f16le || tt->Basic.kind == Basic_f16be;
	};
	auto is_be_float = [](Type *tt) -> bool {
		if (tt == nullptr) return false;
		tt = core_type(tt);
		if (tt->kind != Type_Basic) return false;
		return tt->Basic.kind == Basic_f16be || tt->Basic.kind == Basic_f32be || tt->Basic.kind == Basic_f64be;
	};
	if (is_f16_type(lt) || is_f16_type(rt) ||
	    (build_context.endian_kind == TargetEndian_Little && (is_be_float(lt) || is_be_float(rt)))) {
		Type *nt = ((lt && type_size_of(lt) == 8) || (rt && type_size_of(rt) == 8)) ? t_f64 : t_f32;
		cbValue nl = cb_emit_convert(p, lhs, nt);
		cbValue nr = cb_emit_convert(p, rhs, nt);
		Type *rt_calc = cb_is_float_type(result_type) ? nt : result_type;
		cbValue res = cb_emit_binary_op(p, op, nl, nr, rt_calc);
		return cb_is_float_type(result_type) ? cb_emit_convert(p, res, result_type) : res;
	}

	auto be_int_to_native = [](Type *tt) -> Type * {
		if (tt == nullptr) return nullptr;
		tt = core_type(tt);
		if (tt->kind != Type_Basic) return nullptr;
		switch (tt->Basic.kind) {
		case Basic_i16be:  return t_i16;
		case Basic_u16be:  return t_u16;
		case Basic_i32be:  return t_i32;
		case Basic_u32be:  return t_u32;
		case Basic_i64be:  return t_i64;
		case Basic_u64be:  return t_u64;
		case Basic_i128be: return t_i128;
		case Basic_u128be: return t_u128;
		default:           return nullptr;
		}
	};
	Type *l_nat = be_int_to_native(lt);
	Type *r_nat = be_int_to_native(rt);
	if (build_context.endian_kind == TargetEndian_Little && (l_nat != nullptr || r_nat != nullptr)) {
		cbValue nl = l_nat != nullptr ? cb_emit_convert(p, lhs, l_nat) : lhs;
		cbValue nr = r_nat != nullptr ? cb_emit_convert(p, rhs, r_nat) : rhs;
		Type *res_nat = be_int_to_native(result_type);
		Type *rt_calc = res_nat != nullptr ? res_nat : result_type;
		cbValue res = cb_emit_binary_op(p, op, nl, nr, rt_calc);
		return res_nat != nullptr ? cb_emit_convert(p, res, result_type) : res;
	}

	Type *op_t = lhs.type != nullptr ? lhs.type : rhs.type;
	ClValue lv = cb_as_scalar(p, lhs);
	ClValue rv = cb_as_scalar(p, rhs);
	u32 l_cl = cl_value_type(p->b, lv);
	u32 r_cl = cl_value_type(p->b, rv);
	if (op != Token_Shl && op != Token_Shr && op != Token_ShlEq && op != Token_ShrEq) {
		if (l_cl != CL_VOID && r_cl != CL_VOID && l_cl != r_cl) {
			bool l_flt = (l_cl == CL_F32 || l_cl == CL_F64);
			bool r_flt = (r_cl == CL_F32 || r_cl == CL_F64);
			if (!l_flt && !r_flt) {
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
	Type *rbt = result_type != nullptr ? base_type(result_type) : nullptr;
	if (rbt != nullptr && (rbt->kind == Type_Array || rbt->kind == Type_EnumeratedArray ||
	    rbt->kind == Type_Matrix || rbt->kind == Type_SimdVector || rbt->kind == Type_Union)) {
		bool is_cmp = (op == Token_CmpEq || op == Token_NotEq || op == Token_Lt || op == Token_LtEq || op == Token_Gt || op == Token_GtEq);
		Type *scalar_rt = is_cmp ? t_bool : op_t;
		cbValue sv = cb_scalar_value(cb_emit_scalar_binop(p, op, lv, rv, op_t, scalar_rt), scalar_rt);
		return cb_emit_convert(p, sv, result_type);
	}
	return cb_scalar_value(cb_emit_scalar_binop(p, op, lv, rv, op_t, result_type), result_type);
}

gb_internal bool cb_can_broadcast_to_array_elem(Type *dst_elem, Type *st) {
	if (st == nullptr || dst_elem == nullptr) return false;
	Type *de = dst_elem;
	for (;;) {
		if (are_types_identical(st, de) || are_types_identical(base_type(st), base_type(de))) return true;
		Type *bde = base_type(de);
		if (bde->kind == Type_Union &&
		    (cb_union_variant_index(bde, st) >= 0 || cb_union_variant_index(bde, base_type(st)) >= 0 ||
		     cb_find_broadcast_or_nested_union_variant(bde, st) != nullptr)) {
			return true;
		}
		if (bde->kind != Type_Array) break;
		de = bde->Array.elem;
	}
	return false;
}

gb_internal cbValue cb_emit_convert(cbProcedure *p, cbValue val, Type *dst_type) {
	if (p->block_terminated) return cb_empty_value(dst_type);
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

	// Untyped nil or empty value to aggregate/pointer/slice/string (preserve typed zero-sized values for unions & any)
	bool is_untyped_nil = (src_t != nullptr && !is_type_typed(src_t) && is_type_untyped_nil(src_t));
	bool preserve_typed_empty = (src_t != nullptr && is_type_typed(src_t) &&
		(dst_t->kind == Type_Union || (dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_any)));
	if (is_untyped_nil || (val.kind == cbVal_Empty && !preserve_typed_empty)) {
		return cb_zero_value(p, dst_type);
	}

	// T -> any
	if (dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_any) {
		if (src_t != nullptr && src_t->kind == Type_Basic && src_t->Basic.kind == Basic_any) {
			val.type = dst_type;
			return val;
		}
		ClValue data_ptr = 0;
		if (val.has_src_ptr) {
			data_ptr = val.src_ptr;
		} else if (p->in_global_init) {
			i64 sz = gb_max(1, type_size_of(val.type));
			i64 al = gb_max(1, type_align_of(val.type));
			gbString name = gb_string_make(temporary_allocator(), "__$any_init_");
			name = gb_string_append_fmt(name, "%llu", cast(unsigned long long)(++p->gen->rodata_counter));
			char *err = nullptr;
			ClDataId did = cl_declare_data(p->gen->mod, name, CL_LINKAGE_LOCAL, true, false, &err);
			if (did == CL_INVALID_ID) {
				cb_report_error("cl_declare_data(any init) failed", err);
				p->gen->had_error = true;
			} else if (!cl_define_data(p->gen->mod, did, nullptr, cast(size_t)sz, true, cast(u64)al, nullptr, nullptr, 0, &err)) {
				cb_report_error("cl_define_data(any init) failed", err);
				p->gen->had_error = true;
			}
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			data_ptr = cl_symbol_value(p->b, CL_I64, gv);
			cb_store_to_ptr(p, data_ptr, val, val.type);
		} else if (val.kind == cbVal_Addr && val.is_unaligned) {
			i64 sz = gb_max(1, type_size_of(val.type));
			i64 al = gb_max(1, type_align_of(val.type));
			data_ptr = cb_alloc_temp_ptr(p, sz, al);
			cb_emit_memcpy(p, data_ptr, val.addr, sz, al, 1);
		} else {
			data_ptr = cb_value_to_ptr(p, val);
		}
		u64 tid = (src_t != nullptr && is_type_typed(src_t)) ? type_hash_canonical_type(default_type(val.type)) : 0;
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = dst_type;
		out.scalars.count = 2;
		out.scalars.vals[0] = data_ptr;
		out.scalars.vals[1] = cl_iconst(p->b, CL_I64, cast(i64)tid);
		return out;
	}

	// Tuple -> Tuple elementwise conversion (e.g. (string, Error) -> (Value, Error))
	if (dst_t->kind == Type_Tuple && src_t != nullptr && src_t->kind == Type_Tuple &&
	    dst_t->Tuple.variables.count == src_t->Tuple.variables.count &&
	    !are_types_identical(src_t, dst_t)) {
		isize n = dst_t->Tuple.variables.count;
		Array<cbValue> parts = {};
		array_init(&parts, temporary_allocator());
		if (val.kind == cbVal_Scalars) {
			isize li = 0;
			for (isize i = 0; i < n; i++) {
				Type *st = src_t->Tuple.variables[i]->type;
				Type *dt = dst_t->Tuple.variables[i]->type;
				cbFlatType sft = cb_flatten_type(st);
				cbValue part = {};
				if (sft.count == 0) {
					part = cb_empty_value(st);
				} else if (sft.count == 1) {
					part = cb_scalar_value(val.scalars.vals[li++], st);
				} else {
					part.kind = cbVal_Scalars;
					part.type = st;
					part.scalars.count = sft.count;
					for (isize j = 0; j < sft.count; j++) part.scalars.vals[j] = val.scalars.vals[li++];
				}
				array_add(&parts, cb_emit_convert(p, part, dt));
			}
		} else {
			ClValue sptr = cb_value_to_ptr(p, val);
			for (isize i = 0; i < n; i++) {
				Type *st = src_t->Tuple.variables[i]->type;
				Type *dt = dst_t->Tuple.variables[i]->type;
				i64 soff = type_offset_of(src_t, i);
				cbValue part = cb_load_from_ptr(p, soff == 0 ? sptr : cl_iadd(p->b, sptr, cl_iconst(p->b, CL_I64, soff)), st);
				array_add(&parts, cb_emit_convert(p, part, dt));
			}
		}
		cbFlatType dft = cb_flatten_type(dst_t);
		if (dft.ok) {
			if (dft.count == 1) return parts[0];
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = dst_type;
			out.scalars.count = dft.count;
			isize li = 0;
			for (isize i = 0; i < n; i++) {
				cbValue pv = parts[i];
				if (pv.kind == cbVal_Scalar) out.scalars.vals[li++] = pv.scalar;
				else if (pv.kind == cbVal_Scalars) {
					for (isize j = 0; j < pv.scalars.count; j++) out.scalars.vals[li++] = pv.scalars.vals[j];
				} else if (pv.kind == cbVal_Addr) {
					cbFlatType pft = cb_flatten_type(dst_t->Tuple.variables[i]->type);
					for (isize j = 0; j < pft.count; j++) {
						out.scalars.vals[li++] = cl_load(p->b, pft.leaves[j].cl_type, pv.addr, cast(i32)pft.leaves[j].byte_offset, CL_MEM_NORMAL);
					}
				}
			}
			return out;
		}
		i64 dsz = gb_max(1, type_size_of(dst_t));
		i64 dal = gb_max(1, type_align_of(dst_t));
		ClValue dptr = cb_alloc_temp_ptr(p, dsz, dal);
		cb_emit_memset_zero(p, dptr, dsz, dal);
		for (isize i = 0; i < n; i++) {
			Type *dt = dst_t->Tuple.variables[i]->type;
			i64 doff = type_offset_of(dst_t, i);
			cb_store_to_ptr(p, doff == 0 ? dptr : cl_iadd(p->b, dptr, cl_iconst(p->b, CL_I64, doff)), parts[i], dt);
		}
		return cbValue{cbVal_Addr, dst_type, {dptr}};
	}

	// V -> Union (including #shared_nil and nested union -> union / broadcast variants)
	if (dst_t->kind == Type_Union && (src_t == nullptr || !are_types_identical(src_t, dst_t))) {
		Type *vt = val.type != nullptr ? default_type(val.type) : nullptr;
		i64 tag_idx = vt != nullptr ? cb_union_variant_index(dst_t, vt) : -1;
		if (tag_idx < 0 && src_t != nullptr) {
			tag_idx = cb_union_variant_index(dst_t, src_t);
		}
		if (tag_idx < 0) {
			Type *cand = cb_find_broadcast_or_nested_union_variant(dst_t, vt != nullptr ? vt : src_t);
			if (cand != nullptr) {
				val = cb_emit_convert(p, val, cand);
				vt = cand;
				tag_idx = cb_union_variant_index(dst_t, cand);
			}
		}
		bool maybe_ptr = is_type_union_maybe_pointer(dst_t);
		if (maybe_ptr || tag_idx >= 0 || src_t == nullptr || src_t->kind != Type_Union) {
			i64 sz = gb_max(1, type_size_of(dst_t));
			i64 al = gb_max(1, type_align_of(dst_t));
			ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
			cb_emit_memset_zero(p, ptr, sz, al);
			if (maybe_ptr) {
				cb_store_to_ptr(p, ptr, val, val.type);
			} else {
				i64 ts = union_tag_size(dst_t);
				if (dst_t->Union.kind == UnionType_shared_nil && tag_idx >= 0 && ts > 0 && !p->in_global_init) {
					ClValue is_nil = cl_iconst(p->b, CL_I8, 0);
					if (src_t != nullptr && src_t->kind == Type_Union) {
						is_nil = cl_icmp(p->b, CL_ICC_EQ, cb_emit_union_tag_load(p, val, src_t), cl_iconst(p->b, CL_I64, 0));
					} else if (src_t != nullptr && (src_t->kind == Type_Slice || (src_t->kind == Type_Basic && (src_t->Basic.kind == Basic_string || src_t->Basic.kind == Basic_string16 || src_t->Basic.kind == Basic_any)))) {
						ClValue w0 = 0, w1 = 0;
						if (val.kind == cbVal_Scalars && val.scalars.count >= 2) {
							w0 = val.scalars.vals[0];
							w1 = val.scalars.vals[1];
						} else {
							ClValue vptr = cb_value_to_ptr(p, val);
							w0 = cl_load(p->b, CL_I64, vptr, 0, CL_MEM_NORMAL);
							w1 = cl_load(p->b, CL_I64, vptr, 8, CL_MEM_NORMAL);
						}
						is_nil = cl_icmp(p->b, CL_ICC_EQ, cl_bor(p->b, w0, w1), cl_iconst(p->b, CL_I64, 0));
					} else if (src_t != nullptr && (src_t->kind == Type_DynamicArray || src_t->kind == Type_Map)) {
						ClValue vptr = cb_value_to_ptr(p, val);
						ClValue d = cl_load(p->b, CL_I64, vptr, 0, CL_MEM_NORMAL);
						is_nil = cl_icmp(p->b, CL_ICC_EQ, d, cl_iconst(p->b, CL_I64, 0));
					} else if (src_t != nullptr && cb_scalar_cl_type(src_t) != CL_VOID) {
						ClValue sv = cb_as_scalar(p, val);
						u32 scl = cl_value_type(p->b, sv);
						ClValue zero = (scl == CL_I128) ? cl_iconst128(p->b, 0, 0) : cl_iconst(p->b, scl, 0);
						is_nil = cl_icmp(p->b, CL_ICC_EQ, sv, zero);
					}
					ClBlock not_nil_blk = cl_block_new(p->b);
					ClBlock done_blk = cl_block_new(p->b);
					cb_emit_brif(p, is_nil, done_blk, not_nil_blk);
					cb_start_block(p, not_nil_blk);
					cb_store_to_ptr(p, ptr, val, val.type);
					i64 toff = align_formula(dst_t->Union.variant_block_size, ts);
					cl_store(p->b, cl_iconst(p->b, cb_int_cl_type(ts), tag_idx), ptr, cast(i32)toff, CL_MEM_NORMAL);
					cb_emit_jump(p, done_blk);
					cb_start_block(p, done_blk);
				} else {
					cb_store_to_ptr(p, ptr, val, val.type);
					if (tag_idx >= 0 && ts > 0) {
						i64 toff = align_formula(dst_t->Union.variant_block_size, ts);
						cl_store(p->b, cl_iconst(p->b, cb_int_cl_type(ts), tag_idx), ptr, cast(i32)toff, CL_MEM_NORMAL);
					}
				}
			}
			cbValue out = {};
			out.kind = cbVal_Addr;
			out.type = dst_type;
			out.addr = ptr;
			return out;
		}
	}

	// #subtype / `using` implicit conversion (e.g. ^Chan(T) -> ^Raw_Chan, ^Derived -> ^Base)
	if (val.type != nullptr && is_type_typed(val.type) && is_type_typed(dst_type) &&
	    check_is_assignable_to_using_subtype(val.type, dst_type)) {
		bool st_is_ptr = is_type_pointer(val.type);
		Type *st = base_type(type_deref(type_deref(val.type)));
		if (st != nullptr && (st->kind == Type_Struct || st->kind == Type_Array)) {
			Selection sel = {};
			sel.index.allocator = temporary_allocator();
			if (lookup_subtype_polymorphic_selection(dst_type, val.type, &sel) && sel.entity != nullptr) {
				ClValue cur_ptr = st_is_ptr ? cb_as_scalar(p, val) : cb_value_to_ptr(p, val);
				Type *cur_t = st;
				for (isize k = 0; k < sel.index.count; k++) {
					isize fidx = sel.index[k];
					cur_t = base_type(cur_t);
					if (cur_t != nullptr && cur_t->kind == Type_Pointer) {
						cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
						cur_t = base_type(cur_t->Pointer.elem);
					}
					if (cur_t != nullptr && cur_t->kind == Type_Struct) {
						i64 off = type_offset_of(cur_t, fidx);
						if (off != 0) cur_ptr = cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, off));
						cur_t = cur_t->Struct.fields[fidx]->type;
					}
				}
				if (is_type_pointer(dst_type)) {
					if (cur_t != nullptr && (are_types_identical(cur_t, dst_type) || are_types_identical(base_type(cur_t), dst_t))) {
						return cb_scalar_value(cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL), dst_type);
					}
					return cb_scalar_value(cur_ptr, dst_type);
				}
				return cb_load_from_ptr(p, cur_ptr, dst_type);
			}
		}
	}

	// Scalar/Complex -> complex
	if (is_type_complex(dst_t)) {
		Type *et = (dst_t->Basic.kind == Basic_complex32) ? t_f16 : (dst_t->Basic.kind == Basic_complex64) ? t_f32 : t_f64;
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = dst_type;
		out.scalars.count = 2;
		if (src_t != nullptr && is_type_complex(src_t)) {
			if (val.kind == cbVal_Addr) val = cb_load_from_ptr(p, val.addr, src_t);
			Type *set = (src_t->Basic.kind == Basic_complex32) ? t_f16 : (src_t->Basic.kind == Basic_complex64) ? t_f32 : t_f64;
			out.scalars.vals[0] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(val.scalars.vals[0], set), et));
			out.scalars.vals[1] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(val.scalars.vals[1], set), et));
		} else {
			cbValue rv = cb_emit_convert(p, val, et);
			out.scalars.vals[0] = cb_as_scalar(p, rv);
			out.scalars.vals[1] = cb_zero_cl_value(p, cb_scalar_cl_type(et));
		}
		return out;
	}

	// Scalar/Complex/Quaternion -> quaternion (layout: [0]=x/i, [1]=y/j, [2]=z/k, [3]=w/real)
	if (is_type_quaternion(dst_t)) {
		Type *et = (dst_t->Basic.kind == Basic_quaternion64) ? t_f16 : (dst_t->Basic.kind == Basic_quaternion128) ? t_f32 : t_f64;
		u32 ecl = cb_scalar_cl_type(et);
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = dst_type;
		out.scalars.count = 4;
		if (src_t != nullptr && is_type_quaternion(src_t)) {
			if (val.kind == cbVal_Addr) val = cb_load_from_ptr(p, val.addr, src_t);
			Type *set = (src_t->Basic.kind == Basic_quaternion64) ? t_f16 : (src_t->Basic.kind == Basic_quaternion128) ? t_f32 : t_f64;
			for (int i = 0; i < 4; i++) out.scalars.vals[i] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(val.scalars.vals[i], set), et));
		} else if (src_t != nullptr && is_type_complex(src_t)) {
			if (val.kind == cbVal_Addr) val = cb_load_from_ptr(p, val.addr, src_t);
			Type *set = (src_t->Basic.kind == Basic_complex32) ? t_f16 : (src_t->Basic.kind == Basic_complex64) ? t_f32 : t_f64;
			out.scalars.vals[0] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(val.scalars.vals[1], set), et));
			out.scalars.vals[1] = cb_zero_cl_value(p, ecl);
			out.scalars.vals[2] = cb_zero_cl_value(p, ecl);
			out.scalars.vals[3] = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(val.scalars.vals[0], set), et));
		} else {
			out.scalars.vals[0] = cb_zero_cl_value(p, ecl);
			out.scalars.vals[1] = cb_zero_cl_value(p, ecl);
			out.scalars.vals[2] = cb_zero_cl_value(p, ecl);
			out.scalars.vals[3] = cb_as_scalar(p, cb_emit_convert(p, val, et));
		}
		return out;
	}

	// Scalar -> scaled identity Matrix
	if (dst_t->kind == Type_Matrix && (src_t == nullptr || src_t->kind != Type_Matrix)) {
		i64 sz = gb_max(1, type_size_of(dst_t)), al = gb_max(1, type_align_of(dst_t));
		ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, out_ptr, sz, al);
		cbValue sv = cb_emit_convert(p, val, dst_t->Matrix.elem);
		i64 n = gb_min(dst_t->Matrix.row_count, dst_t->Matrix.column_count);
		for (i64 i = 0; i < n; i++) cb_store_matrix_elem(p, out_ptr, dst_t, i, i, sv);
		return cbValue{cbVal_Addr, dst_type, {out_ptr}};
	}

	// Matrix -> Matrix (element conversion / square pad / column-major reshape)
	if (dst_t->kind == Type_Matrix && src_t != nullptr && src_t->kind == Type_Matrix) {
		i64 sz = gb_max(1, type_size_of(dst_t));
		i64 al = gb_max(1, type_align_of(dst_t));
		ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, out_ptr, sz, al);
		ClValue src_ptr = cb_value_to_ptr(p, val);
		i64 sr = src_t->Matrix.row_count, sc = src_t->Matrix.column_count;
		i64 dr = dst_t->Matrix.row_count, dc = dst_t->Matrix.column_count;
		if (dr == sr && dc == sc) {
			for (i64 r = 0; r < dr; r++) {
				for (i64 c = 0; c < dc; c++) {
					cbValue ev = cb_emit_convert(p, cb_emit_matrix_elem(p, src_ptr, src_t, r, c), dst_t->Matrix.elem);
					cb_store_matrix_elem(p, out_ptr, dst_t, r, c, ev);
				}
			}
		} else if (dr == dc && sr == sc) {
			i64 mr = gb_min(sr, dr), mc = gb_min(sc, dc);
			for (i64 r = 0; r < dr; r++) {
				for (i64 c = 0; c < dc; c++) {
					if (r < mr && c < mc) {
						cbValue ev = cb_emit_convert(p, cb_emit_matrix_elem(p, src_ptr, src_t, r, c), dst_t->Matrix.elem);
						cb_store_matrix_elem(p, out_ptr, dst_t, r, c, ev);
					} else if (r == c) {
						cb_store_matrix_elem(p, out_ptr, dst_t, r, r, cb_emit_convert(p, cb_scalar_value(cl_iconst(p->b, CL_I64, 1), t_int), dst_t->Matrix.elem));
					}
				}
			}
		} else if (dr * dc == sr * sc) {
			// Match LLVM backend: preserve column-major flat element order across reshape.
			i64 total = dr * dc;
			for (i64 k = 0; k < total; k++) {
				i64 srow = k % sr, scol = k / sr;
				i64 drow = k % dr, dcol = k / dr;
				cbValue ev = cb_emit_convert(p, cb_emit_matrix_elem(p, src_ptr, src_t, srow, scol), dst_t->Matrix.elem);
				cb_store_matrix_elem(p, out_ptr, dst_t, drow, dcol, ev);
			}
		}
		cbValue out = {};
		out.kind = cbVal_Addr;
		out.type = dst_type;
		out.addr = out_ptr;
		return out;
	}

	// Scalar -> SIMD broadcast (splat)
	if (dst_t->kind == Type_SimdVector && (src_t == nullptr || src_t->kind != Type_SimdVector)) {
		u32 vcl = cb_scalar_cl_type(dst_t);
		cbValue ev = cb_emit_convert(p, val, dst_t->SimdVector.elem);
		if (vcl != CL_VOID) {
			return cb_scalar_value(cl_splat(p->b, vcl, cb_as_scalar(p, ev)), dst_type);
		}
		i64 sz = gb_max(1, type_size_of(dst_t)), al = gb_max(1, type_align_of(dst_t));
		i64 esz = gb_max(1, type_size_of(dst_t->SimdVector.elem));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		for (i64 k = 0; k < dst_t->SimdVector.count; k++) {
			cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, dst_t->SimdVector.elem);
		}
		return cbValue{cbVal_Addr, dst_type, {ptr}};
	}

	// SIMD vector -> SIMD vector numeric conversion (cast)
	if (dst_t->kind == Type_SimdVector && src_t != nullptr && src_t->kind == Type_SimdVector) {
		Type *se = src_t->SimdVector.elem;
		Type *de = dst_t->SimdVector.elem;
		i64 scount = src_t->SimdVector.count;
		i64 dcount = dst_t->SimdVector.count;
		u32 svcl = cb_scalar_cl_type(src_t);
		u32 dvcl = cb_scalar_cl_type(dst_t);
		bool s_is_f = cb_is_float_type(se);
		bool d_is_f = cb_is_float_type(de);
		bool s_sig = cb_is_signed_type(se);
		bool d_sig = cb_is_signed_type(de);
		i64 s_esz = type_size_of(se);
		i64 d_esz = type_size_of(de);
		if (svcl != CL_VOID && dvcl != CL_VOID && scount == dcount && s_esz == d_esz && !cb_is_bool_type(de)) {
			ClValue sv = cb_as_scalar(p, val);
			if (svcl == dvcl) return cb_scalar_value(sv, dst_type);
			if (!s_is_f && !d_is_f) {
				// Same-width int <-> int vector (e.g. i32x4 <-> u32x4): bitcast
				return cb_scalar_value(cl_raw_bitcast(p->b, dvcl, sv), dst_type);
			}
			if (s_is_f && !d_is_f && (s_esz == 4 || s_esz == 8)) {
				ClValue out = d_sig ? cl_fcvt_to_sint_sat(p->b, dvcl, sv) : cl_fcvt_to_uint_sat(p->b, dvcl, sv);
				return cb_scalar_value(out, dst_type);
			}
			if (!s_is_f && d_is_f && (s_esz == 4 || s_esz == 8)) {
				ClValue out = s_sig ? cl_fcvt_from_sint(p->b, dvcl, sv) : cl_fcvt_from_uint(p->b, dvcl, sv);
				return cb_scalar_value(out, dst_type);
			}
		}
		// General lane-wise conversion fallback (handles widening/narrowing & >128-bit)
		ClValue sptr = cb_value_to_ptr(p, val);
		i64 dsz = gb_max(1, type_size_of(dst_t));
		i64 dal = gb_max(1, type_align_of(dst_t));
		ClValue dptr = cb_alloc_temp_ptr(p, dsz, dal);
		i64 n = scount < dcount ? scount : dcount;
		for (i64 i = 0; i < n; i++) {
			cbValue lv = cb_load_from_ptr(p, i == 0 ? sptr : cl_iadd(p->b, sptr, cl_iconst(p->b, CL_I64, i * s_esz)), se);
			cbValue cv = cb_emit_convert(p, lv, de);
			cb_store_to_ptr(p, i == 0 ? dptr : cl_iadd(p->b, dptr, cl_iconst(p->b, CL_I64, i * d_esz)), cv, de);
		}
		return cb_load_from_ptr(p, dptr, dst_type);
	}

	// Fixed-array -> fixed-array element-wise conversion (e.g. ([3]u8)(vec3f))
	// Skip when src broadcasts directly to dst's element (e.g. [4]f32 -> [4][4]f32).
	if (dst_t->kind == Type_Array && src_t != nullptr && src_t->kind == Type_Array &&
	    dst_t->Array.count == src_t->Array.count &&
	    !cb_can_broadcast_to_array_elem(dst_t->Array.elem, val.type)) {
		i64 n = dst_t->Array.count;
		Type *se = src_t->Array.elem;
		Type *de = dst_t->Array.elem;
		if (!are_types_identical(se, de)) {
			cbFlatType dft = cb_flatten_type(dst_t);
			cbFlatType sft = cb_flatten_type(src_t);
			if (dft.ok && sft.ok && sft.count == n && dft.count == n) {
				if (val.kind == cbVal_Addr) val = cb_load_from_ptr(p, val.addr, src_t);
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = dst_type;
				out.scalars.count = n;
				for (i64 i = 0; i < n; i++) {
					cbValue ev = cb_scalar_value(val.kind == cbVal_Scalars ? val.scalars.vals[i] : cb_as_scalar(p, val), se);
					out.scalars.vals[i] = cb_as_scalar(p, cb_emit_convert(p, ev, de));
				}
				return out;
			}
			ClValue sptr = cb_value_to_ptr(p, val);
			i64 dsz = gb_max(1, type_size_of(dst_t)), dal = gb_max(1, type_align_of(dst_t));
			i64 sesz = type_size_of(se), desz = type_size_of(de);
			ClValue dptr = cb_alloc_temp_ptr(p, dsz, dal);
			for (i64 i = 0; i < n; i++) {
				cbValue ev = cb_load_from_ptr(p, i == 0 ? sptr : cl_iadd(p->b, sptr, cl_iconst(p->b, CL_I64, i * sesz)), se);
				cb_store_to_ptr(p, i == 0 ? dptr : cl_iadd(p->b, dptr, cl_iconst(p->b, CL_I64, i * desz)), cb_emit_convert(p, ev, de), de);
			}
			return cbValue{cbVal_Addr, dst_type, {dptr}};
		}
	}

	// Closure-to-closure conversion preserves the {fn_ptr, env_ptr} fat pointer.
	if (src_t != nullptr && dst_t != nullptr &&
	    src_t->kind == Type_Proc && src_t->Proc.is_closure &&
	    dst_t->kind == Type_Proc && dst_t->Proc.is_closure) {
		cbValue out = val;
		out.type = dst_type;
		out.has_src_ptr = false;
		return out;
	}

	u32 s_cl = cb_scalar_cl_type(src_t);
	u32 d_cl = cb_scalar_cl_type(dst_t);

	// IEEE-754 f16 -> f32/f64 (branchless exact conversion)
	bool s_is_f16 = (src_t != nullptr && src_t->kind == Type_Basic &&
	                 (src_t->Basic.kind == Basic_f16 || src_t->Basic.kind == Basic_f16le || src_t->Basic.kind == Basic_f16be));
	if (s_is_f16 && (d_cl == CL_F32 || d_cl == CL_F64)) {
		ClValue h16 = cb_as_scalar(p, val);
		if (is_type_different_to_arch_endianness(src_t)) h16 = cl_bswap(p->b, h16);
		ClValue h32 = cl_uextend(p->b, CL_I32, h16);
		ClValue sign = cl_ishl(p->b, cl_band(p->b, h32, cl_iconst(p->b, CL_I32, 0x8000)), cl_iconst(p->b, CL_I32, 16));
		ClValue exp = cl_band(p->b, cl_ushr(p->b, h32, cl_iconst(p->b, CL_I32, 10)), cl_iconst(p->b, CL_I32, 0x1F));
		ClValue mant = cl_band(p->b, h32, cl_iconst(p->b, CL_I32, 0x3FF));
		ClValue mant_s = cl_ishl(p->b, mant, cl_iconst(p->b, CL_I32, 13));
		ClValue norm = cl_bor(p->b, cl_ishl(p->b, cl_iadd(p->b, exp, cl_iconst(p->b, CL_I32, 112)), cl_iconst(p->b, CL_I32, 23)), mant_s);
		ClValue inf_nan = cl_bor(p->b, cl_iconst(p->b, CL_I32, 0x7F800000), mant_s);
		ClValue bias = cl_iconst(p->b, CL_I32, 0x38800000);
		ClValue sub = cl_raw_bitcast(p->b, CL_I32, cl_fsub(p->b, cl_raw_bitcast(p->b, CL_F32, cl_bor(p->b, bias, mant_s)), cl_raw_bitcast(p->b, CL_F32, bias)));
		ClValue is_zero_exp = cl_icmp(p->b, CL_ICC_EQ, exp, cl_iconst(p->b, CL_I32, 0));
		ClValue is_max_exp = cl_icmp(p->b, CL_ICC_EQ, exp, cl_iconst(p->b, CL_I32, 31));
		ClValue mag = cl_select(p->b, is_zero_exp, sub, cl_select(p->b, is_max_exp, inf_nan, norm));
		ClValue f32v = cl_raw_bitcast(p->b, CL_F32, cl_bor(p->b, sign, mag));
		ClValue res = d_cl == CL_F64 ? cl_fpromote(p->b, CL_F64, f32v) : f32v;
		if (is_type_different_to_arch_endianness(dst_t)) {
			u32 icl = (d_cl == CL_F32) ? CL_I32 : CL_I64;
			res = cl_raw_bitcast(p->b, d_cl, cl_bswap(p->b, cl_raw_bitcast(p->b, icl, res)));
		}
		return cb_scalar_value(res, dst_type);
	}
	if (s_is_f16 && d_cl >= CL_I8 && d_cl <= CL_I128) {
		cbValue f32v = cb_emit_convert(p, val, t_f32);
		return cb_emit_convert(p, f32v, dst_type);
	}

	// IEEE-754 f32/f64 -> f16 (round-to-nearest-even branchless pack)
	bool d_is_f16 = (dst_t != nullptr && dst_t->kind == Type_Basic &&
	                 (dst_t->Basic.kind == Basic_f16 || dst_t->Basic.kind == Basic_f16le || dst_t->Basic.kind == Basic_f16be));
	if (d_is_f16 && (s_cl == CL_F32 || s_cl == CL_F64)) {
		ClValue sv = cb_as_scalar(p, val);
		if (is_type_different_to_arch_endianness(src_t)) {
			u32 icl = (s_cl == CL_F32) ? CL_I32 : CL_I64;
			sv = cl_raw_bitcast(p->b, s_cl, cl_bswap(p->b, cl_raw_bitcast(p->b, icl, sv)));
		}
		ClValue f32v = (s_cl == CL_F64) ? cl_fdemote(p->b, CL_F32, sv) : sv;
		ClValue bits = cl_raw_bitcast(p->b, CL_I32, f32v);
		ClValue sign = cl_ushr(p->b, cl_band(p->b, bits, cl_iconst(p->b, CL_I32, 0x80000000u)), cl_iconst(p->b, CL_I32, 16));
		ClValue absb = cl_band(p->b, bits, cl_iconst(p->b, CL_I32, 0x7FFFFFFF));
		ClValue is_nan = cl_icmp(p->b, CL_ICC_UGT, absb, cl_iconst(p->b, CL_I32, 0x7F800000));
		ClValue is_ovf = cl_icmp(p->b, CL_ICC_UGE, absb, cl_iconst(p->b, CL_I32, 0x477FF000));
		ClValue is_sub = cl_icmp(p->b, CL_ICC_ULT, absb, cl_iconst(p->b, CL_I32, 0x38800000));
		// Normal path: rebias exponent (127 -> 15) + RNE rounding
		ClValue norm_base = cl_isub(p->b, absb, cl_iconst(p->b, CL_I32, 0x38000000));
		ClValue norm_lsb = cl_band(p->b, cl_ushr(p->b, norm_base, cl_iconst(p->b, CL_I32, 13)), cl_iconst(p->b, CL_I32, 1));
		ClValue norm_r = cl_ushr(p->b, cl_iadd(p->b, norm_base, cl_iadd(p->b, cl_iconst(p->b, CL_I32, 0xFFF), norm_lsb)), cl_iconst(p->b, CL_I32, 13));
		// Subnormal path: scale by 2^-112 in f32 magic add
		ClValue magic_f = cl_raw_bitcast(p->b, CL_F32, cl_iconst(p->b, CL_I32, 0x3F000000)); // 0.5
		ClValue sub_f = cl_fadd(p->b, cl_raw_bitcast(p->b, CL_F32, absb), magic_f);
		ClValue sub_r = cl_isub(p->b, cl_raw_bitcast(p->b, CL_I32, sub_f), cl_iconst(p->b, CL_I32, 0x3F000000));
		ClValue h_mag = cl_select(p->b, is_nan, cl_iconst(p->b, CL_I32, 0x7E00),
		                cl_select(p->b, is_ovf, cl_iconst(p->b, CL_I32, 0x7C00),
		                cl_select(p->b, is_sub, sub_r, norm_r)));
		ClValue h16 = cl_ireduce(p->b, CL_I16, cl_bor(p->b, sign, h_mag));
		if (is_type_different_to_arch_endianness(dst_t)) h16 = cl_bswap(p->b, h16);
		return cb_scalar_value(h16, dst_type);
	}
	if (d_is_f16 && s_cl >= CL_I8 && s_cl <= CL_I128) {
		cbValue f32v = cb_emit_convert(p, val, t_f32);
		return cb_emit_convert(p, f32v, dst_type);
	}

	// Scalar <-> Scalar (with endianness byte-swap for non-native endian types)
	if (s_cl != CL_VOID && d_cl != CL_VOID) {
		bool s_swap = is_type_different_to_arch_endianness(src_t);
		bool d_swap = is_type_different_to_arch_endianness(dst_t);
		auto bswap_scalar = [&](ClValue v, u32 cl) -> ClValue {
			if (cb_cl_type_size(cl) < 2) return v;
			if (cl == CL_F32 || cl == CL_F64) {
				u32 icl = (cl == CL_F32) ? CL_I32 : CL_I64;
				return cl_raw_bitcast(p->b, cl, cl_bswap(p->b, cl_raw_bitcast(p->b, icl, v)));
			}
			return cl_bswap(p->b, v);
		};
		ClValue sv = cb_as_scalar(p, val);
		if (cb_is_bool_type(dst_t) && s_cl >= CL_I8 && s_cl <= CL_I128) {
			if (s_swap) sv = bswap_scalar(sv, s_cl);
			ClValue nz = cl_icmp(p->b, CL_ICC_NE, sv, cb_zero_cl_value(p, s_cl));
			return cb_scalar_value(cb_bool_to_type(p, nz, dst_type), dst_type);
		}
		if (s_cl == d_cl) {
			if (s_swap != d_swap) {
				sv = bswap_scalar(sv, s_cl);
			}
			return cb_scalar_value(sv, dst_type);
		}
		bool s_flt = (s_cl == CL_F32 || s_cl == CL_F64);
		bool d_flt = (d_cl == CL_F32 || d_cl == CL_F64);
		bool s_int = (s_cl >= CL_I8 && s_cl <= CL_I128);
		bool d_int = (d_cl >= CL_I8 && d_cl <= CL_I128);
		if (s_swap && (s_int || s_flt)) sv = bswap_scalar(sv, s_cl);
		if (s_int && d_int) {
			bool s_sig = cb_is_signed_type(src_t);
			bool d_sig = cb_is_signed_type(dst_t);
			ClValue out = cb_coerce_int(p, sv, s_cl, d_cl, s_sig);
			if (p->downcast_assert && val.type != nullptr && is_type_typed(val.type) && is_type_typed(dst_type)) {
				i64 s_bits = cb_cl_type_size(s_cl) * 8;
				i64 d_bits = cb_cl_type_size(d_cl) * 8;
				bool needs_check = (s_bits > d_bits) || (s_bits == d_bits && s_sig != d_sig) || (s_sig && !d_sig);
				if (needs_check) {
					ClValue ok = cl_iconst(p->b, CL_I8, 1);
					if (s_sig && d_sig) {
						ok = cl_icmp(p->b, CL_ICC_EQ, cl_sextend(p->b, s_cl, out), sv);
					} else if (!s_sig && !d_sig) {
						ok = cl_icmp(p->b, CL_ICC_EQ, cl_uextend(p->b, s_cl, out), sv);
					} else if (s_sig && !d_sig) {
						ClValue non_neg = cl_icmp(p->b, CL_ICC_SGE, sv, cl_iconst(p->b, s_cl, 0));
						ok = non_neg;
						if (s_bits > d_bits) {
							u64 dmax = (d_bits >= 64) ? ~0ull : ((1ull << d_bits) - 1ull);
							ClValue dmax_v = (s_cl == CL_I128) ? cl_iconst128(p->b, dmax, 0) : cl_iconst(p->b, s_cl, cast(i64)dmax);
							ok = cl_band(p->b, non_neg, cl_icmp(p->b, CL_ICC_ULE, sv, dmax_v));
						}
					} else { // !s_sig && d_sig
						if (s_bits >= d_bits) {
							u64 lo = (d_bits >= 128) ? ~0ull : ((d_bits >= 64) ? 0x7FFFFFFFFFFFFFFFull : ((1ull << (d_bits - 1)) - 1ull));
							u64 hi = (d_bits >= 128) ? 0x7FFFFFFFFFFFFFFFull : 0ull;
							ClValue dmax_v = (s_cl == CL_I128) ? cl_iconst128(p->b, lo, hi) : cl_iconst(p->b, s_cl, cast(i64)lo);
							ok = cl_icmp(p->b, CL_ICC_ULE, sv, dmax_v);
						}
					}
					ClBlock ok_blk = cl_block_new(p->b);
					ClBlock fail_blk = cl_block_new(p->b);
					cb_emit_brif(p, ok, ok_blk, fail_blk);
					cb_start_block(p, fail_blk);
					Entity *dc_fn = cb_find_runtime_proc(p->gen, p->has_context ? "downcast_assertion_check_with_context" : "downcast_assertion_check_contextless");
					if (dc_fn != nullptr) {
						TokenPos pos = p->curr_pos;
						String fpath = get_file_path_string(pos.file_id);
						ClDataId fdid = cb_intern_string_literal(p->gen, fpath);
						ClGlobalValue fgv = cl_import_data(p->gen->mod, p->func, fdid);
						ClFuncRef dref = cb_import_proc(p, dc_fn);
						cbProcSig *dsig = *map_get(&p->gen->proc_sigs, dc_fn);
						Array<ClValue> dargs = {};
						array_init(&dargs, temporary_allocator());
						array_add(&dargs, ok);
						array_add(&dargs, cl_symbol_value(p->b, CL_I64, fgv));
						array_add(&dargs, cl_iconst(p->b, CL_I64, fpath.len));
						array_add(&dargs, cl_iconst(p->b, CL_I32, pos.line));
						array_add(&dargs, cl_iconst(p->b, CL_I32, pos.column));
						if (!build_context.no_rtti) {
							u64 from_id = type_hash_canonical_type(default_type(val.type));
							u64 to_id = type_hash_canonical_type(default_type(dst_type));
							ClValue val_lo = (s_bits < 64) ? cl_uextend(p->b, CL_I64, sv) : ((s_bits > 64) ? cl_ireduce(p->b, CL_I64, sv) : sv);
							ClValue val_hi = (s_bits > 64) ? cl_ireduce(p->b, CL_I64, cl_ushr(p->b, sv, cl_iconst(p->b, CL_I32, 64))) : cl_iconst(p->b, CL_I64, 0);
							array_add(&dargs, cl_iconst(p->b, CL_I64, cast(i64)from_id));
							array_add(&dargs, cl_iconst(p->b, CL_I64, cast(i64)to_id));
							array_add(&dargs, val_lo);
							array_add(&dargs, val_hi);
						}
						if (dsig->has_context) array_add(&dargs, p->context_ptr);
						cl_call(p->b, dref, dargs.data, cast(size_t)dargs.count, nullptr, 0);
					}
					cl_trap(p->b, 2);
					p->block_terminated = true;
					cb_start_block(p, ok_blk);
				}
			}
			if (d_swap) out = bswap_scalar(out, d_cl);
			return cb_scalar_value(out, dst_type);
		}
		if (!s_int && !d_int && !s_flt && !d_flt && cb_cl_type_size(s_cl) == cb_cl_type_size(d_cl)) {
			return cb_scalar_value(cl_raw_bitcast(p->b, d_cl, sv), dst_type);
		}
		if (s_flt && d_flt) {
			ClValue out = (d_cl == CL_F64) ? cl_fpromote(p->b, CL_F64, sv) : cl_fdemote(p->b, CL_F32, sv);
			if (d_swap) out = bswap_scalar(out, d_cl);
			return cb_scalar_value(out, dst_type);
		}
		if (!s_flt && d_flt) {
			bool s_sig = cb_is_signed_type(src_t);
			if (s_cl == CL_I128) {
				if (Entity *rt_fn = cb_find_runtime_proc(p->gen, s_sig ? "floattidf" : "floattidf_unsigned")) {
					ClFuncRef fref = cb_import_proc(p, rt_fn);
					ClValue out64 = 0;
					cl_call(p->b, fref, &sv, 1, &out64, 1);
					ClValue out = (d_cl == CL_F32) ? cl_fdemote(p->b, CL_F32, out64) : out64;
					if (d_swap) out = bswap_scalar(out, d_cl);
					return cb_scalar_value(out, dst_type);
				}
				char const *fn = (d_cl == CL_F32)
					? (s_sig ? "__floattisf" : "__floatuntisf")
					: (s_sig ? "__floattidf" : "__floatuntidf");
				ClSig *csig = cl_sig_new(p->gen->default_cc);
				cl_sig_add_param(csig, CL_I128, CL_PURPOSE_NORMAL);
				cl_sig_add_return(csig, d_cl);
				char *err = nullptr;
				ClFuncId fid = cl_declare_func(p->gen->mod, fn, CL_LINKAGE_IMPORT, csig, &err);
				cl_sig_free(csig);
				ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
				ClValue out = 0;
				cl_call(p->b, fref, &sv, 1, &out, 1);
				if (d_swap) out = bswap_scalar(out, d_cl);
				return cb_scalar_value(out, dst_type);
			}
			ClValue wide = cb_coerce_int(p, sv, s_cl, cb_cl_type_size(s_cl) < 4 ? CL_I32 : s_cl, s_sig);
			ClValue out = s_sig ? cl_fcvt_from_sint(p->b, d_cl, wide) : cl_fcvt_from_uint(p->b, d_cl, wide);
			if (d_swap) out = bswap_scalar(out, d_cl);
			return cb_scalar_value(out, dst_type);
		}
		if (s_flt && !d_flt) {
			bool d_sig = cb_is_signed_type(dst_t);
			if (d_cl == CL_I128) {
				ClValue fv = (s_cl == CL_F32) ? cl_fpromote(p->b, CL_F64, sv) : sv;
				ClValue call_arg = sv;
				ClFuncRef fref = 0;
				Entity *rt_fn = cb_find_runtime_proc(p->gen, (s_cl == CL_F32)
					? (d_sig ? "fixsfti" : "fixunssfti")
					: (d_sig ? "fixdfti" : "fixunsdfti"));
				if (rt_fn == nullptr && s_cl == CL_F32) {
					rt_fn = cb_find_runtime_proc(p->gen, d_sig ? "fixdfti" : "fixunsdfti");
					if (rt_fn != nullptr) call_arg = fv;
				}
				if (rt_fn != nullptr) {
					fref = cb_import_proc(p, rt_fn);
				} else {
					char const *fn = (s_cl == CL_F32)
						? (d_sig ? "__fixsfti" : "__fixunssfti")
						: (d_sig ? "__fixdfti" : "__fixunsdfti");
					ClSig *csig = cl_sig_new(p->gen->default_cc);
					cl_sig_add_param(csig, s_cl, CL_PURPOSE_NORMAL);
					cl_sig_add_return(csig, CL_I128);
					char *err = nullptr;
					ClFuncId fid = cl_declare_func(p->gen->mod, fn, CL_LINKAGE_IMPORT, csig, &err);
					cl_sig_free(csig);
					fref = cl_import_func(p->gen->mod, p->func, fid);
				}

				// Saturate out-of-range and NaN inputs to match LLVM fptosi.sat / fptoui.sat.
				ClVar res_var = cl_declare_var(p->b, CL_I128);
				cl_def_var(p->b, res_var, cl_iconst128(p->b, 0, 0));
				ClBlock done_blk = cl_block_new(p->b);
				ClBlock call_blk = cl_block_new(p->b);
				ClBlock hi_blk = cl_block_new(p->b);
				if (d_sig) {
					f64 p127 = 0.0, n127 = 0.0;
					u64 p127_bits = 0x47E0000000000000ull; // 2^127
					u64 n127_bits = 0xC7E0000000000000ull; // -2^127
					gb_memmove(&p127, &p127_bits, 8);
					gb_memmove(&n127, &n127_bits, 8);
					ClBlock not_nan = cl_block_new(p->b);
					ClBlock chk_lo = cl_block_new(p->b);
					ClBlock lo_blk = cl_block_new(p->b);
					ClValue is_nan = cl_fcmp(p->b, CL_FCC_NE, fv, fv);
					cb_emit_brif(p, is_nan, done_blk, not_nan);
					cb_start_block(p, not_nan);
					ClValue is_hi = cl_fcmp(p->b, CL_FCC_GE, fv, cl_f64const(p->b, p127));
					cb_emit_brif(p, is_hi, hi_blk, chk_lo);
					cb_start_block(p, hi_blk);
					cl_def_var(p->b, res_var, cl_iconst128(p->b, ~0ull, 0x7FFFFFFFFFFFFFFFull));
					cb_emit_jump(p, done_blk);
					cb_start_block(p, chk_lo);
					ClValue is_lo = cl_fcmp(p->b, CL_FCC_LE, fv, cl_f64const(p->b, n127));
					cb_emit_brif(p, is_lo, lo_blk, call_blk);
					cb_start_block(p, lo_blk);
					cl_def_var(p->b, res_var, cl_iconst128(p->b, 0ull, 0x8000000000000000ull));
					cb_emit_jump(p, done_blk);
				} else {
					f64 p128 = 0.0;
					u64 p128_bits = 0x47F0000000000000ull; // 2^128
					gb_memmove(&p128, &p128_bits, 8);
					ClBlock chk_hi = cl_block_new(p->b);
					ClValue is_pos = cl_fcmp(p->b, CL_FCC_GT, fv, cl_f64const(p->b, 0.0));
					cb_emit_brif(p, is_pos, chk_hi, done_blk);
					cb_start_block(p, chk_hi);
					ClValue is_hi = cl_fcmp(p->b, CL_FCC_GE, fv, cl_f64const(p->b, p128));
					cb_emit_brif(p, is_hi, hi_blk, call_blk);
					cb_start_block(p, hi_blk);
					cl_def_var(p->b, res_var, cl_iconst128(p->b, ~0ull, ~0ull));
					cb_emit_jump(p, done_blk);
				}
				cb_start_block(p, call_blk);
				ClValue out = 0;
				cl_call(p->b, fref, &call_arg, 1, &out, 1);
				cl_def_var(p->b, res_var, out);
				cb_emit_jump(p, done_blk);
				cb_start_block(p, done_blk);
				ClValue res = cl_use_var(p->b, res_var);
				if (d_swap) res = bswap_scalar(res, d_cl);
				return cb_scalar_value(res, dst_type);
			}
			u32 tmp_cl = cb_cl_type_size(d_cl) < 4 ? CL_I32 : d_cl;
			ClValue tmp = d_sig ? cl_fcvt_to_sint_sat(p->b, tmp_cl, sv) : cl_fcvt_to_uint_sat(p->b, tmp_cl, sv);
			ClValue out = cb_coerce_int(p, tmp, tmp_cl, d_cl, d_sig);
			if (d_swap) out = bswap_scalar(out, d_cl);
			return cb_scalar_value(out, dst_type);
		}
	}

	// string <-> cstring and string16 <-> cstring16
	if (src_t && src_t->kind == Type_Basic &&
	    ((src_t->Basic.kind == Basic_string && dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_cstring) ||
	     (src_t->Basic.kind == Basic_string16 && dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_cstring16))) {
		return cb_scalar_value(val.scalars.vals[0], dst_type);
	}
	if (src_t && src_t->kind == Type_Basic &&
	    ((src_t->Basic.kind == Basic_cstring && dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_string) ||
	     (src_t->Basic.kind == Basic_cstring16 && dst_t->kind == Type_Basic && dst_t->Basic.kind == Basic_string16))) {
		bool is16 = (src_t->Basic.kind == Basic_cstring16);
		u32 ch_cl = is16 ? CL_I16 : CL_I8;
		ClValue ptr = cb_as_scalar(p, val);
		// Compute strlen/wcslen inline (nil cstring/cstring16 converts to empty string)
		ClVar i_var = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, i_var, cl_iconst(p->b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p->b);
		ClBlock body = cl_block_new(p->b);
		ClBlock done = cl_block_new(p->b);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, ptr, cl_iconst(p->b, CL_I64, 0)), hdr, done);
		cb_start_block(p, hdr);
		ClValue i = cl_use_var(p->b, i_var);
		ClValue byte_off = is16 ? cl_ishl(p->b, i, cl_iconst(p->b, CL_I32, 1)) : i;
		ClValue ch = cl_load(p->b, ch_cl, cl_iadd(p->b, ptr, byte_off), 0, CL_MEM_NORMAL);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_NE, ch, cl_iconst(p->b, ch_cl, 0)), body, done);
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

	// Scalar / element -> Fixed array broadcast (handles flat, nested, and non-flattenable arrays)
	if (dst_t->kind == Type_Array &&
	    ((s_cl != CL_VOID && (src_t == nullptr || (src_t->kind != Type_SimdVector && src_t->kind != Type_Pointer))) ||
	     cb_can_broadcast_to_array_elem(dst_t->Array.elem, val.type))) {
		cbValue ev = cb_emit_convert(p, val, dst_t->Array.elem);
		return cb_broadcast_elem_to_array(p, ev, dst_type);
	}

	// [N]T -> #soa[N]T and #soa[N]T -> [N]T conversions
	if (dst_t->kind == Type_Struct && dst_t->Struct.soa_kind == StructSoa_Fixed &&
	    src_t != nullptr && src_t->kind == Type_Array && dst_t->Struct.soa_count == src_t->Array.count) {
		i64 n = dst_t->Struct.soa_count;
		Type *elem_t = dst_t->Struct.soa_elem;
		i64 esz = type_size_of(elem_t);
		i64 sz = gb_max(1, type_size_of(dst_t)), al = gb_max(1, type_align_of(dst_t));
		ClValue dst_ptr = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memset_zero(p, dst_ptr, sz, al);
		ClValue src_ptr = cb_value_to_ptr(p, val);
		ClVar iv = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, iv, cl_iconst(p->b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p->b);
		ClBlock body = cl_block_new(p->b);
		ClBlock done = cl_block_new(p->b);
		cb_emit_jump(p, hdr);
		cb_start_block(p, hdr);
		ClValue i = cl_use_var(p->b, iv);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, i, cl_iconst(p->b, CL_I64, n)), body, done);
		cb_start_block(p, body);
		cbValue ev = cb_load_from_ptr(p, cl_iadd(p->b, src_ptr, cl_imul(p->b, i, cl_iconst(p->b, CL_I64, esz))), elem_t);
		cbAddr da = {};
		da.kind = cbAddr_SoaElem;
		da.type = elem_t;
		da.ptr = dst_ptr;
		da.soa_idx = i;
		da.soa_struct_type = dst_t;
		cb_store_addr(p, da, ev);
		cl_def_var(p->b, iv, cl_iadd(p->b, i, cl_iconst(p->b, CL_I64, 1)));
		cb_emit_jump(p, hdr);
		cb_start_block(p, done);
		return cbValue{cbVal_Addr, dst_type, {dst_ptr}};
	}
	if (dst_t->kind == Type_Array &&
	    src_t != nullptr && src_t->kind == Type_Struct && src_t->Struct.soa_kind == StructSoa_Fixed &&
	    src_t->Struct.soa_count == dst_t->Array.count) {
		i64 n = dst_t->Array.count;
		Type *elem_t = src_t->Struct.soa_elem;
		i64 esz = type_size_of(elem_t);
		i64 sz = gb_max(1, type_size_of(dst_t)), al = gb_max(1, type_align_of(dst_t));
		ClValue dst_ptr = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memset_zero(p, dst_ptr, sz, al);
		ClValue src_ptr = cb_value_to_ptr(p, val);
		ClVar iv = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, iv, cl_iconst(p->b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p->b);
		ClBlock body = cl_block_new(p->b);
		ClBlock done = cl_block_new(p->b);
		cb_emit_jump(p, hdr);
		cb_start_block(p, hdr);
		ClValue i = cl_use_var(p->b, iv);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, i, cl_iconst(p->b, CL_I64, n)), body, done);
		cb_start_block(p, body);
		cbAddr sa = {};
		sa.kind = cbAddr_SoaElem;
		sa.type = elem_t;
		sa.ptr = src_ptr;
		sa.soa_idx = i;
		sa.soa_struct_type = src_t;
		cbValue ev = cb_load_addr(p, sa);
		cb_store_to_ptr(p, cl_iadd(p->b, dst_ptr, cl_imul(p->b, i, cl_iconst(p->b, CL_I64, esz))), ev, elem_t);
		cl_def_var(p->b, iv, cl_iadd(p->b, i, cl_iconst(p->b, CL_I64, 1)));
		cb_emit_jump(p, hdr);
		cb_start_block(p, done);
		return cb_load_from_ptr(p, dst_ptr, dst_type);
	}

	// Same-layout transmute fallback (e.g. distinct or struct/array bitcast)
	if (src_t && is_type_typed(src_t) && is_type_typed(dst_t) && type_size_of(src_t) == type_size_of(dst_t)) {
		ClValue ptr = cb_value_to_ptr(p, val);
		return cb_load_from_ptr(p, ptr, dst_type);
	}

	val.type = dst_type;
	return val;
}

gb_internal cbValue cb_broadcast_elem_to_array(cbProcedure *p, cbValue elem_val, Type *arr_type) {
	Type *bt = base_type(arr_type);
	i64 n = bt->Array.count;
	Type *et = bt->Array.elem;
	cbFlatType ft = cb_flatten_type(arr_type);
	cbFlatType eft = cb_flatten_type(et);
	if (ft.ok && eft.ok && ft.count == n * eft.count) {
		cbValue ev = elem_val;
		if (ev.kind == cbVal_Addr) ev = cb_load_from_ptr(p, ev.addr, et);
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = arr_type;
		out.scalars.count = ft.count;
		if (eft.count == 1) {
			ClValue sv = cb_as_scalar(p, ev);
			for (i64 k = 0; k < n; k++) out.scalars.vals[k] = sv;
		} else {
			for (i64 k = 0; k < n; k++) {
				for (isize j = 0; j < eft.count; j++) {
					out.scalars.vals[k * eft.count + j] = (ev.kind == cbVal_Scalars) ? ev.scalars.vals[j] : cb_as_scalar(p, ev);
				}
			}
		}
		return out;
	}
	i64 sz = gb_max(1, type_size_of(arr_type)), al = gb_max(1, type_align_of(arr_type));
	i64 esz = type_size_of(et);
	ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
	for (i64 k = 0; k < n; k++) {
		ClValue dptr = (k == 0) ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz));
		cb_store_to_ptr(p, dptr, elem_val, et);
	}
	return cbValue{cbVal_Addr, arr_type, {ptr}};
}

gb_internal void cb_emit_bounds_check(cbProcedure *p, ClValue idx, ClValue len, Ast *node) {
	if (build_context.no_bounds_check || p->no_bounds_check_depth > 0) return;
	if (node != nullptr && (node->state_flags & StateFlag_no_bounds_check)) return;
	if (node != nullptr && (node->state_flags & StateFlag_bounds_check_proven)) return;
	ClValue u_ok = cl_icmp(p->b, CL_ICC_ULT, idx, len);
	ClBlock ok_blk = cl_block_new(p->b);
	ClBlock trap_blk = cl_block_new(p->b);
	cb_emit_brif(p, u_ok, ok_blk, trap_blk);
	cb_start_block(p, trap_blk);
	Entity *err_fn = cb_find_runtime_proc(p->gen, p->has_context ? "bounds_check_error_with_context" : "bounds_check_error_contextless");
	if (err_fn != nullptr && err_fn != p->entity && node != nullptr) {
		TokenPos pos = ast_token(node).pos;
		String fpath = get_file_path_string(pos.file_id);
		ClDataId fdid = cb_intern_string_literal(p->gen, fpath);
		ClGlobalValue fgv = cl_import_data(p->gen->mod, p->func, fdid);
		ClValue fptr = cl_symbol_value(p->b, CL_I64, fgv);
		ClValue flen = cl_iconst(p->b, CL_I64, fpath.len);
		ClFuncRef eref = cb_import_proc(p, err_fn);
		cbProcSig *esig = *map_get(&p->gen->proc_sigs, err_fn);
		Array<ClValue> eargs = {};
		array_init(&eargs, temporary_allocator());
		array_add(&eargs, fptr);
		array_add(&eargs, flen);
		array_add(&eargs, cl_iconst(p->b, CL_I32, pos.line));
		array_add(&eargs, cl_iconst(p->b, CL_I32, pos.column));
		array_add(&eargs, idx);
		array_add(&eargs, len);
		if (esig->has_context) array_add(&eargs, p->context_ptr);
		cl_call(p->b, eref, eargs.data, cast(size_t)eargs.count, nullptr, 0);
	}
	if (build_context.metrics.arch == TargetArch_arm64) {
		cl_debugtrap(p->b); // emits `brk #0` -> SIGTRAP, matching LLVM's `llvm.trap` on arm64
	}
	cl_trap(p->b, 2); // bounds check trap
	p->block_terminated = true;
	cb_start_block(p, ok_blk);
}

gb_internal cbAddr cb_emit_addr_inner(cbProcedure *p, Ast *expr);

gb_internal cbAddr cb_emit_addr(cbProcedure *p, Ast *expr) {
	if (expr != nullptr && (expr->state_flags & StateFlag_SelectorCallExpr)) {
		if (cbAddr *cached = map_get(&p->selector_addr_cache, expr)) {
			cbAddr out = *cached;
			map_remove(&p->selector_addr_cache, expr);
			return out;
		}
		cbAddr out = cb_emit_addr_inner(p, expr);
		map_set(&p->selector_addr_cache, expr, out);
		return out;
	}
	return cb_emit_addr_inner(p, expr);
}

gb_internal cbAddr cb_resolve_closure_capture_addr(cbProcedure *p, Entity *e) {
	cbAddr bad = {};
	if (e == nullptr || (e->flags & EntityFlag_Captured) == 0 || p->type == nullptr) {
		return bad;
	}
	Type *env_type = base_type(p->type)->Proc.env_type;
	if (env_type == nullptr) return bad;
	i64 foff = type_offset_of(env_type, e->Variable.field_index);
	ClValue fptr = foff == 0 ? p->closure_env_ptr : cl_iadd(p->b, p->closure_env_ptr, cl_iconst(p->b, CL_I64, foff));
	if ((e->flags & EntityFlag_CaptureByRef) != 0) {
		fptr = cl_load(p->b, CL_I64, fptr, 0, CL_MEM_NORMAL);
	}
	cbAddr a = {};
	a.kind = cbAddr_Mem;
	a.type = e->type;
	a.ptr = fptr;
	return a;
}

gb_internal cbAddr cb_soa_elem_select(cbProcedure *p, cbAddr base_addr, String fname) {
	cbAddr bad = {};
	Type *soa_t = base_type(base_addr.soa_struct_type);
	Type *elem_t = base_type(base_addr.type);
	if (elem_t->kind == Type_Struct) {
		Selection sel = lookup_field(elem_t, string_interner_insert(fname), false, true);
		if (sel.entity == nullptr || sel.index.count == 0) return bad;
		i32 column = base_addr.soa_col_offset;
		isize depth = 0;
		if (Type *split = soa_split_select(elem_t, sel, &depth, &column)) {
			cbAddr a = base_addr;
			a.type = split;
			a.soa_col_offset = column;
			return a;
		}
		Type *cur_t = elem_t;
		for (isize k = 0; k < depth; k++) {
			cur_t = base_type(cur_t);
			if (cur_t->kind == Type_Struct) cur_t = cur_t->Struct.fields[sel.index[k]]->type;
			else if (cur_t->kind == Type_Array) cur_t = cur_t->Array.elem;
		}
		ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, base_addr.ptr, column, base_addr.soa_idx, cur_t);
		for (isize k = depth; k < sel.index.count; k++) {
			cur_t = base_type(cur_t);
			i64 off = type_offset_of(cur_t, sel.index[k]);
			if (off != 0) fptr = cl_iadd(p->b, fptr, cl_iconst(p->b, CL_I64, off));
			if (cur_t->kind == Type_Struct) cur_t = cur_t->Struct.fields[sel.index[k]]->type;
			else if (cur_t->kind == Type_Array) cur_t = cur_t->Array.elem;
		}
		return cbAddr{cbAddr_Mem, sel.entity->type, nullptr, 0, 0, fptr, nullptr, 0, {}, 0, 0, nullptr, 0, nullptr, 0};
	} else if (elem_t->kind == Type_Array && fname.len == 1) {
		i32 fidx = -1;
		switch (fname.text[0]) {
		case 'x': case 'r': fidx = 0; break;
		case 'y': case 'g': fidx = 1; break;
		case 'z': case 'b': fidx = 2; break;
		case 'w': case 'a': fidx = 3; break;
		}
		if (fidx >= 0) {
			Type *ft = elem_t->Array.elem;
			ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, base_addr.ptr, base_addr.soa_col_offset + fidx, base_addr.soa_idx, ft);
			return cbAddr{cbAddr_Mem, ft, nullptr, 0, 0, fptr, nullptr, 0, {}, 0, 0, nullptr, 0, nullptr, 0};
		}
	}
	return bad;
}

gb_internal ClValue cb_emit_soa_sub_slice_ptr(cbProcedure *p, ClValue sp, Type *eff_bt, String fname, Type *res_t) {
	Type *elem_t = base_type(eff_bt->Struct.soa_elem);
	if (elem_t == nullptr || elem_t->kind != Type_Struct) return 0;
	Selection sel = lookup_field(elem_t, string_interner_insert(fname), false, true);
	if (sel.entity == nullptr || sel.index.count == 0) return 0;
	i32 col_start = 0;
	isize depth = 0;
	if (soa_split_select(elem_t, sel, &depth, &col_start) == nullptr) return 0;
	Type *sub_soa = base_type(res_t);
	isize sub_cols = soa_field_count(sub_soa);
	i64 sz = gb_max(1, type_size_of(sub_soa)), al = gb_max(1, type_align_of(sub_soa));
	ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
	bool inline_cols = cb_soa_has_inline_columns(eff_bt);
	for (isize k = 0; k < sub_cols; k++) {
		i64 src_off = type_offset_of(eff_bt, col_start + k);
		ClValue cptr = inline_cols
			? (src_off == 0 ? sp : cl_iadd(p->b, sp, cl_iconst(p->b, CL_I64, src_off)))
			: cl_load(p->b, CL_I64, sp, cast(i32)src_off, CL_MEM_NORMAL);
		cl_store(p->b, cptr, out_ptr, cast(i32)type_offset_of(sub_soa, k), CL_MEM_NORMAL);
	}
	ClValue len_v = (eff_bt->Struct.soa_kind == StructSoa_Fixed)
		? cl_iconst(p->b, CL_I64, eff_bt->Struct.soa_count)
		: cl_load(p->b, CL_I64, sp, cast(i32)type_offset_of(eff_bt, soa_field_count(eff_bt)), CL_MEM_NORMAL);
	cl_store(p->b, len_v, out_ptr, cast(i32)type_offset_of(sub_soa, sub_cols), CL_MEM_NORMAL);
	return out_ptr;
}

gb_internal cbAddr cb_resolve_using_addr(cbProcedure *p, Entity *e) {
	cbAddr bad = {};
	if (e == nullptr || e->kind != Entity_Variable || (e->flags & EntityFlag_Using) == 0 || e->using_parent == nullptr) {
		return bad;
	}
	Entity *parent = e->using_parent;
	cbAddr base_addr = {};
	if (cbLocal *ploc = cb_lookup_local(p, parent)) {
		base_addr = cb_local_to_addr(p, ploc);
	} else if ((parent->flags & EntityFlag_Using) != 0 && parent->using_parent != nullptr) {
		base_addr = cb_resolve_using_addr(p, parent);
	} else {
		ClGlobalValue gv = cb_import_global(p, parent);
		base_addr.kind = cbAddr_Mem;
		base_addr.type = parent->type;
		base_addr.ptr = entity_variable_cold(parent)->thread_local_model.len != 0
			? cl_tls_value(p->b, CL_I64, gv)
			: cl_symbol_value(p->b, CL_I64, gv);
	}
	Type *pt = parent->type != nullptr ? base_type(parent->type) : nullptr;
	if (pt != nullptr && pt->kind == Type_Pointer) {
		cbValue pv = cb_load_addr(p, base_addr);
		base_addr.kind = cbAddr_Mem;
		base_addr.type = pt->Pointer.elem;
		base_addr.ptr = cb_as_scalar(p, pv);
		pt = base_type(pt->Pointer.elem);
	}
	if (pt != nullptr && pt->kind == Type_SoaPointer) {
		cbValue pv = cb_load_addr(p, base_addr);
		ClValue sp = 0, idx = 0;
		if (pv.kind == cbVal_Scalars && pv.scalars.count >= 2) {
			sp = pv.scalars.vals[0];
			idx = pv.scalars.vals[1];
		} else {
			ClValue pptr = cb_value_to_ptr(p, pv);
			sp = cl_load(p->b, CL_I64, pptr, 0, CL_MEM_NORMAL);
			idx = cl_load(p->b, CL_I64, pptr, 8, CL_MEM_NORMAL);
		}
		Type *soa_t = base_type(pt->SoaPointer.elem);
		cbAddr sa = {};
		sa.kind = cbAddr_SoaElem;
		sa.type = soa_t->Struct.soa_elem;
		sa.ptr = sp;
		sa.soa_idx = idx;
		sa.soa_struct_type = soa_t;
		cbAddr res = cb_soa_elem_select(p, sa, e->token.string);
		if (res.kind != cbAddr_Invalid) return res;
	}
	if (pt == nullptr || pt->kind != Type_Struct) return bad;
	Selection sel = lookup_field(pt, entity_interned_name(e), false, true);
	if (sel.entity == nullptr) return bad;
	if (sel.is_bit_field) {
		Type *bf_t = pt;
		bool in_local = (base_addr.kind == cbAddr_LocalVars);
		i64 local_off = 0;
		ClValue cur_ptr = in_local ? 0 : base_addr.ptr;
		for (isize k = 0; k < sel.index.count - 1; k++) {
			bf_t = base_type(bf_t);
			if (bf_t->kind == Type_Pointer) {
				if (in_local) {
					ClValue bptr = cb_addr_to_ptr(p, base_addr);
					cur_ptr = cl_load(p->b, CL_I64, local_off == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, local_off)), 0, CL_MEM_NORMAL);
					in_local = false;
				} else {
					cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
				}
				bf_t = base_type(bf_t->Pointer.elem);
			}
			i64 step_off = type_offset_of(bf_t, sel.index[k]);
			if (in_local) local_off += step_off;
			else if (step_off != 0) cur_ptr = cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, step_off));
			if (bf_t->kind == Type_Struct) bf_t = bf_t->Struct.fields[sel.index[k]]->type;
			else if (bf_t->kind == Type_Array) bf_t = bf_t->Array.elem;
		}
		bf_t = base_type(bf_t);
		if (bf_t->kind == Type_BitField) {
			i32 bf_idx = sel.index[sel.index.count - 1];
			cbAddr *heap_base = permanent_alloc_item<cbAddr>();
			if (in_local) {
				heap_base->kind = cbAddr_Mem;
				heap_base->type = bf_t;
				ClValue bptr = cb_addr_to_ptr(p, base_addr);
				heap_base->ptr = local_off == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, local_off));
			} else {
				heap_base->kind = cbAddr_Mem;
				heap_base->type = bf_t;
				heap_base->ptr = cur_ptr;
			}
			cbAddr a = {};
			a.kind = cbAddr_BitField;
			a.type = e->type;
			a.base = heap_base;
			a.bf_bit_offset = bf_t->BitField.bit_offsets[bf_idx];
			a.bf_bit_size = bf_t->BitField.bit_sizes[bf_idx];
			a.bf_backing_type = bf_t->BitField.backing_type;
			return a;
		}
	}
	if (!sel.indirect) {
		i64 off = type_offset_of_from_selection(pt, sel);
		if (base_addr.kind == cbAddr_LocalVars) {
			cbFlatType eft = cb_flatten_type(e->type);
			if (eft.ok) {
				isize base_off = base_addr.local->flat.leaves[base_addr.leaf_start].byte_offset;
				for (isize li = base_addr.leaf_start; li < base_addr.leaf_start + base_addr.leaf_count; li++) {
					if (base_addr.local->flat.leaves[li].byte_offset == base_off + off) {
						cbAddr a = base_addr;
						a.type = e->type;
						a.leaf_start = li;
						a.leaf_count = eft.count;
						return a;
					}
				}
			}
		}
		cbAddr a = {};
		a.kind = cbAddr_Mem;
		a.type = e->type;
		ClValue bptr = base_addr.kind == cbAddr_LocalVars ? cb_addr_to_ptr(p, base_addr) : base_addr.ptr;
		a.ptr = off == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, off));
		return a;
	}
	Type *ft_cur = pt;
	ClValue cur_ptr = base_addr.kind == cbAddr_LocalVars ? cb_addr_to_ptr(p, base_addr) : base_addr.ptr;
	for (isize k = 0; k < sel.index.count; k++) {
		ft_cur = base_type(ft_cur);
		if (ft_cur->kind == Type_Pointer) {
			cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
			ft_cur = base_type(ft_cur->Pointer.elem);
		}
		i64 step_off = type_offset_of(ft_cur, sel.index[k]);
		if (step_off != 0) cur_ptr = cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, step_off));
		if (ft_cur->kind == Type_Struct) ft_cur = ft_cur->Struct.fields[sel.index[k]]->type;
		else if (ft_cur->kind == Type_Array) ft_cur = ft_cur->Array.elem;
	}
	cbAddr a = {};
	a.kind = cbAddr_Mem;
	a.type = e->type;
	a.ptr = cur_ptr;
	return a;
}

gb_internal cbAddr cb_emit_addr_inner(cbProcedure *p, Ast *expr) {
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
			if (!p->has_context) {
				i64 ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
				ClStackSlot ctx_slot = cl_create_stack_slot(p->b, cast(u32)ctx_sz, 3);
				ClValue local_ctx = cl_stack_addr(p->b, CL_I64, ctx_slot, 0);
				cb_emit_memset_zero(p, local_ctx, ctx_sz, 8);
				a.ptr = local_ctx;
				return a;
			}
			a.ptr = p->context_ptr;
			return a;
		}
		return bad;
	case Ast_Ident: {
		Entity *e = entity_of_node(expr);
		if (e == nullptr) return bad;
		if (e->kind == Entity_Variable) {
			if ((e->flags & EntityFlag_Captured) != 0) {
				cbAddr ca = cb_resolve_closure_capture_addr(p, e);
				if (ca.kind != cbAddr_Invalid) return ca;
			}
			if (cbLocal *loc = cb_lookup_local(p, e)) {
				return cb_local_to_addr(p, loc);
			}
			if ((e->flags & EntityFlag_Using) != 0 && e->using_parent != nullptr) {
				cbAddr ua = cb_resolve_using_addr(p, e);
				if (ua.kind != cbAddr_Invalid) return ua;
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
		if (e->kind == Entity_Constant && expr->tav.mode == Addressing_Constant && expr->tav.type != nullptr) {
			cbValue cv = cb_emit_const_value(p, expr->tav.value(), expr->tav.type);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = expr->tav.type;
			a.ptr = cb_value_to_ptr(p, cv);
			a.is_temp = true;
			return a;
		}
		return bad;
	}
	case Ast_DerefExpr: {
		cbValue pv = cb_emit_expr(p, expr->DerefExpr.expr);
		Type *pvt = pv.type != nullptr ? base_type(pv.type) : nullptr;
		if (pvt != nullptr && pvt->kind == Type_SoaPointer) {
			ClValue sp = 0, idx = 0;
			if (pv.kind == cbVal_Scalars && pv.scalars.count >= 2) {
				sp = pv.scalars.vals[0];
				idx = pv.scalars.vals[1];
			} else {
				ClValue pptr = cb_value_to_ptr(p, pv);
				sp = cl_load(p->b, CL_I64, pptr, 0, CL_MEM_NORMAL);
				idx = cl_load(p->b, CL_I64, pptr, 8, CL_MEM_NORMAL);
			}
			Type *soa_t = base_type(pvt->SoaPointer.elem);
			cbAddr a = {};
			a.kind = cbAddr_SoaElem;
			a.type = soa_t->Struct.soa_elem;
			a.ptr = sp;
			a.soa_idx = idx;
			a.soa_struct_type = soa_t;
			return a;
		}
		cbAddr a = {};
		a.kind = cbAddr_Mem;
		a.type = expr->tav.type;
		a.ptr = cb_as_scalar(p, pv);
		return a;
	}
	case Ast_SelectorExpr: {
		// Package-qualified global variable or constant (e.g. pkg.global_var / pkg.CONST_ARR)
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
				if (qe->kind == Entity_Constant && expr->tav.mode == Addressing_Constant && expr->tav.type != nullptr) {
					cbValue cv = cb_emit_const_value(p, expr->tav.value(), expr->tav.type);
					cbAddr a = {};
					a.kind = cbAddr_Mem;
					a.type = expr->tav.type;
					a.ptr = cb_value_to_ptr(p, cv);
					a.is_temp = true;
					return a;
				}
			}
		}
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt == nullptr) {
			if (Entity *be = entity_of_node(base_expr)) {
				if (be->type != nullptr) bt = base_type(be->type);
			}
		}
		if (bt == nullptr) {
			cb_errorf(p->gen, "cranelift: selector base has null type in %.*s (kind=%d)", LIT(p->name), cast(int)base_expr->kind);
			return bad;
		}

		cbAddr base_addr = {};
		if (bt->kind == Type_Pointer) {
			cbValue pv = cb_emit_expr(p, base_expr);
			Type *deref_t = bt->Pointer.elem;
			if (deref_t != nullptr && deref_t->kind == Type_Named && deref_t->Named.type_name->TypeName.objc_ivar != nullptr) {
				pv = cb_handle_objc_ivar_for_ptr(p, pv);
				deref_t = type_deref(pv.type);
			}
			base_addr.kind = cbAddr_Mem;
			base_addr.type = deref_t;
			base_addr.ptr = cb_as_scalar(p, pv);
			bt = base_type(deref_t);
		} else if (bt->kind == Type_SoaPointer) {
			cbValue pv = cb_emit_expr(p, base_expr);
			ClValue sp = 0, idx = 0;
			if (pv.kind == cbVal_Scalars && pv.scalars.count >= 2) {
				sp = pv.scalars.vals[0];
				idx = pv.scalars.vals[1];
			} else {
				ClValue pptr = cb_value_to_ptr(p, pv);
				sp = cl_load(p->b, CL_I64, pptr, 0, CL_MEM_NORMAL);
				idx = cl_load(p->b, CL_I64, pptr, 8, CL_MEM_NORMAL);
			}
			Type *soa_t = base_type(bt->SoaPointer.elem);
			base_addr = {};
			base_addr.kind = cbAddr_SoaElem;
			base_addr.type = soa_t->Struct.soa_elem;
			base_addr.ptr = sp;
			base_addr.soa_idx = idx;
			base_addr.soa_struct_type = soa_t;
			bt = base_type(soa_t->Struct.soa_elem);
		} else {
			base_addr = cb_emit_addr(p, base_expr);
		}

		// Vector swizzle lvalue (e.g. v.xy = ... or ptr.xz)
		if (expr->SelectorExpr.swizzle_count >= 2) {
			cbAddr *heap_base = permanent_alloc_item<cbAddr>();
			*heap_base = base_addr;
			cbAddr a = {};
			a.kind = cbAddr_Swizzle;
			a.type = expr->tav.type;
			a.base = heap_base;
			a.swizzle_count = expr->SelectorExpr.swizzle_count;
			for (u8 i = 0; i < a.swizzle_count; i++) {
				a.swizzle_indices[i] = (expr->SelectorExpr.swizzle_indices >> (i * 2)) & 3;
			}
			return a;
		}

		String fname = expr->SelectorExpr.selector->Ident.token.string;
		if (base_expr->kind == Ast_SliceExpr && expr->tav.type != nullptr && is_type_soa_slice(expr->tav.type) &&
		    bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
			ClValue sp = cb_value_to_ptr(p, cb_emit_expr(p, base_expr));
			ClValue sub_ptr = cb_emit_soa_sub_slice_ptr(p, sp, bt, expr->SelectorExpr.selector->Ident.token.string, expr->tav.type);
			if (sub_ptr != 0) {
				return cbAddr{cbAddr_Mem, expr->tav.type, nullptr, 0, 0, sub_ptr, nullptr, 0, {}, 0, 0, nullptr, 0, nullptr, 0};
			}
		}
		// Sub-SOA view selector returning #soa[]Sub (e.g. fixed.pos[1].z = 99, n.p.pos[0].x = 7)
		if (expr->tav.type != nullptr && is_type_soa_slice(expr->tav.type)) {
			if (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
				ClValue sp = cb_addr_to_ptr(p, base_addr);
				ClValue sub_ptr = cb_emit_soa_sub_slice_ptr(p, sp, bt, expr->SelectorExpr.selector->Ident.token.string, expr->tav.type);
				if (sub_ptr != 0) {
					return cbAddr{cbAddr_Mem, expr->tav.type, nullptr, 0, 0, sub_ptr, nullptr, 0, {}, 0, 0, nullptr, 0, nullptr, 0};
				}
			}
		}
		if (base_addr.kind == cbAddr_SoaElem) {
			cbAddr sa = cb_soa_elem_select(p, base_addr, fname);
			if (sa.kind != cbAddr_Invalid) return sa;
		}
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
				a.unaligned = base_addr.unaligned && (type_align_of(bt->Array.elem) > 1);
				a.is_temp = base_addr.is_temp;
				return a;
			}
		}
		if (bt->kind == Type_DynamicArray) {
			i64 off = -1;
			Type *ft = nullptr;
			if (fname == "data")      { off = 0;  ft = t_rawptr; }
			else if (fname == "len")  { off = 8;  ft = t_int; }
			else if (fname == "cap")  { off = 16; ft = t_int; }
			else if (fname == "allocator") { off = 24; ft = t_allocator; }
			if (off >= 0) {
				return cbAddr{cbAddr_Mem, ft, nullptr, 0, 0, off == 0 ? base_addr.ptr : cl_iadd(p->b, base_addr.ptr, cl_iconst(p->b, CL_I64, off)), nullptr, 0, {}, 0, 0, nullptr, 0, nullptr};
			}
		}
		if (bt->kind == Type_Map && fname == "allocator") {
			return cbAddr{cbAddr_Mem, t_allocator, nullptr, 0, 0, cl_iadd(p->b, base_addr.ptr, cl_iconst(p->b, CL_I64, 16)), nullptr, 0, {}, 0, 0, nullptr, 0, nullptr};
		}
		if (bt->kind == Type_Struct) {
			Selection sel = lookup_field(bt, string_interner_insert(fname), false, true);
			if (sel.entity != nullptr) {
				auto resolve_sel = [&](isize count, Type **out_type) -> cbAddr {
					if (!sel.indirect) {
						Selection sub = sel;
						sub.index.count = count;
						i64 off = count > 0 ? type_offset_of_from_selection(bt, sub) : 0;
						Type *ft_cur = bt;
						bool packed = base_addr.unaligned;
						for (isize k = 0; k < count; k++) {
							ft_cur = base_type(ft_cur);
							if (ft_cur->kind == Type_Struct && ft_cur->Struct.is_packed) packed = true;
							if (ft_cur->kind == Type_Struct) ft_cur = ft_cur->Struct.fields[sel.index[k]]->type;
							else if (ft_cur->kind == Type_Array) ft_cur = ft_cur->Array.elem;
						}
						if (out_type) *out_type = ft_cur;
						if (base_addr.kind == cbAddr_LocalVars) {
							cbFlatType eft = cb_flatten_type(ft_cur);
							if (eft.ok) {
								isize base_off = base_addr.local->flat.leaves[base_addr.leaf_start].byte_offset;
								for (isize li = base_addr.leaf_start; li < base_addr.leaf_start + base_addr.leaf_count; li++) {
									if (base_addr.local->flat.leaves[li].byte_offset == base_off + off) {
										cbAddr a = base_addr;
										a.type = ft_cur;
										a.leaf_start = li;
										a.leaf_count = eft.count;
										return a;
									}
								}
							}
						}
						cbAddr a = {};
						a.kind = cbAddr_Mem;
						a.type = ft_cur;
						ClValue bptr = base_addr.kind == cbAddr_LocalVars ? cb_addr_to_ptr(p, base_addr) : base_addr.ptr;
						a.ptr = off == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, off));
						a.unaligned = packed && (type_align_of(ft_cur) > 1);
						a.is_temp = base_addr.is_temp;
						return a;
					}
					Type *ft_cur = bt;
					bool in_local = (base_addr.kind == cbAddr_LocalVars);
					bool packed = base_addr.unaligned;
					bool is_temp = base_addr.is_temp;
					i64 local_off = 0;
					ClValue cur_ptr = in_local ? 0 : base_addr.ptr;
					for (isize k = 0; k < count; k++) {
						ft_cur = base_type(ft_cur);
						if (ft_cur->kind == Type_Pointer) {
							if (in_local) {
								isize base_off = base_addr.local->flat.leaves[base_addr.leaf_start].byte_offset;
								bool found_leaf = false;
								for (isize li = base_addr.leaf_start; li < base_addr.leaf_start + base_addr.leaf_count; li++) {
									if (base_addr.local->flat.leaves[li].byte_offset == base_off + local_off) {
										cur_ptr = cl_use_var(p->b, base_addr.local->vars[li]);
										found_leaf = true;
										break;
									}
								}
								if (!found_leaf) {
									ClValue bptr = cb_addr_to_ptr(p, base_addr);
									cur_ptr = cl_load(p->b, CL_I64, local_off == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, local_off)), 0, CL_MEM_NORMAL);
								}
								in_local = false;
							} else {
								cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
							}
							packed = false;
							is_temp = false;
							ft_cur = base_type(ft_cur->Pointer.elem);
						}
						if (ft_cur->kind == Type_Struct && ft_cur->Struct.is_packed) packed = true;
						i64 step_off = type_offset_of(ft_cur, sel.index[k]);
						if (in_local) {
							local_off += step_off;
						} else if (step_off != 0) {
							cur_ptr = cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, step_off));
						}
						if (ft_cur->kind == Type_Struct) ft_cur = ft_cur->Struct.fields[sel.index[k]]->type;
						else if (ft_cur->kind == Type_Array) ft_cur = ft_cur->Array.elem;
					}
					if (out_type) *out_type = ft_cur;
					if (in_local) {
						cbFlatType eft = cb_flatten_type(ft_cur);
						if (eft.ok) {
							isize base_off = base_addr.local->flat.leaves[base_addr.leaf_start].byte_offset;
							for (isize li = base_addr.leaf_start; li < base_addr.leaf_start + base_addr.leaf_count; li++) {
								if (base_addr.local->flat.leaves[li].byte_offset == base_off + local_off) {
									cbAddr a = base_addr;
									a.type = ft_cur;
									a.leaf_start = li;
									a.leaf_count = eft.count;
									return a;
								}
							}
						}
						ClValue bptr = cb_addr_to_ptr(p, base_addr);
						cur_ptr = local_off == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, local_off));
					}
					cbAddr a = {};
					a.kind = cbAddr_Mem;
					a.type = ft_cur;
					a.ptr = cur_ptr;
					a.unaligned = packed && (type_align_of(ft_cur) > 1);
					a.is_temp = is_temp;
					return a;
				};
				if (sel.is_bit_field) {
					Type *bf_t = nullptr;
					cbAddr resolved = resolve_sel(sel.index.count - 1, &bf_t);
					bf_t = base_type(bf_t);
					if (bf_t->kind == Type_BitField) {
						i32 bf_idx = sel.index[sel.index.count - 1];
						cbAddr *heap_base = permanent_alloc_item<cbAddr>();
						*heap_base = resolved;
						cbAddr a = {};
						a.kind = cbAddr_BitField;
						a.type = sel.entity->type;
						a.base = heap_base;
						a.bf_bit_offset = bf_t->BitField.bit_offsets[bf_idx];
						a.bf_bit_size = bf_t->BitField.bit_sizes[bf_idx];
						a.bf_backing_type = bf_t->BitField.backing_type;
						return a;
					}
				}
				cbAddr a = resolve_sel(sel.index.count, nullptr);
				a.type = sel.entity->type;
				return a;
			}
		}
		if (bt->kind == Type_Basic && (is_type_complex(bt) || is_type_quaternion(bt))) {
			bool is_quat = is_type_quaternion(bt);
			Type *et = is_quat
				? ((bt->Basic.kind == Basic_quaternion64) ? t_f16 : (bt->Basic.kind == Basic_quaternion128) ? t_f32 : t_f64)
				: ((bt->Basic.kind == Basic_complex32) ? t_f16 : (bt->Basic.kind == Basic_complex64) ? t_f32 : t_f64);
			if (is_quat && fname == "xyz") {
				if (base_addr.kind == cbAddr_LocalVars) {
					cbAddr a = base_addr;
					a.type = expr->tav.type;
					a.leaf_count = 3;
					return a;
				}
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = expr->tav.type;
				a.ptr = base_addr.ptr;
				return a;
			}
			i64 idx = -1;
			if (is_quat) {
				if (fname == "x" || fname == "i") idx = 0;
				else if (fname == "y" || fname == "j") idx = 1;
				else if (fname == "z" || fname == "k") idx = 2;
				else if (fname == "w" || fname == "real") idx = 3;
			} else {
				if (fname == "real" || fname == "x") idx = 0;
				else if (fname == "imag" || fname == "y") idx = 1;
			}
			if (idx >= 0) {
				if (base_addr.kind == cbAddr_LocalVars) {
					cbAddr a = base_addr;
					a.type = et;
					a.leaf_start += idx;
					a.leaf_count = 1;
					return a;
				}
				i64 esz = type_size_of(et);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = et;
				a.ptr = idx == 0 ? base_addr.ptr : cl_iadd(p->b, base_addr.ptr, cl_iconst(p->b, CL_I64, idx * esz));
				return a;
			}
		}
		if (bt->kind == Type_Basic && bt->Basic.kind == Basic_any) {
			if (fname == "data") {
				if (base_addr.kind == cbAddr_LocalVars && base_addr.leaf_count == 2) {
					cbAddr a = base_addr;
					a.type = t_rawptr;
					a.leaf_count = 1;
					return a;
				}
				return cbAddr{cbAddr_Mem, t_rawptr, nullptr, 0, 0, base_addr.ptr, nullptr, 0, {}, 0, 0, nullptr};
			}
			if (fname == "id") {
				if (base_addr.kind == cbAddr_LocalVars && base_addr.leaf_count == 2) {
					cbAddr a = base_addr;
					a.type = t_typeid;
					a.leaf_start += 1;
					a.leaf_count = 1;
					return a;
				}
				return cbAddr{cbAddr_Mem, t_typeid, nullptr, 0, 0, cl_iadd(p->b, base_addr.ptr, cl_iconst(p->b, CL_I64, 8)), nullptr, 0, {}, 0, 0, nullptr};
			}
		}
		if (bt->kind == Type_BitField) {
			for (isize i = 0; i < bt->BitField.fields.count; i++) {
				if (bt->BitField.fields[i]->token.string == fname) {
					cbAddr *heap_base = permanent_alloc_item<cbAddr>();
					*heap_base = base_addr;
					cbAddr a = {};
					a.kind = cbAddr_BitField;
					a.type = bt->BitField.fields[i]->type;
					a.base = heap_base;
					a.bf_bit_offset = bt->BitField.bit_offsets[i];
					a.bf_bit_size = bt->BitField.bit_sizes[i];
					a.bf_backing_type = bt->BitField.backing_type;
					return a;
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
			if (base_addr.kind == cbAddr_SoaElem) {
				Type *soa_t = base_type(base_addr.soa_struct_type);
				Type *ft = bt->Array.elem;
				if (idx_expr->tav.mode == Addressing_Constant) {
					i64 ci = exact_value_to_i64(idx_expr->tav.value());
					ClValue fptr = cb_soa_col_elem_ptr(p, soa_t, base_addr.ptr, base_addr.soa_col_offset + cast(i32)ci, base_addr.soa_idx, ft);
					return cbAddr{cbAddr_Mem, ft, nullptr, 0, 0, fptr, nullptr, 0, {}, 0, 0, nullptr, 0, nullptr, 0};
				}
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cb_emit_bounds_check(p, idx, cl_iconst(p->b, CL_I64, bt->Array.count), expr);
				ClValue fptr = 0;
				for (i64 k = 0; k < bt->Array.count; k++) {
					ClValue kp = cb_soa_col_elem_ptr(p, soa_t, base_addr.ptr, base_addr.soa_col_offset + cast(i32)k, base_addr.soa_idx, ft);
					fptr = (k == 0) ? kp : cl_select(p->b, cl_icmp(p->b, CL_ICC_EQ, idx, cl_iconst(p->b, CL_I64, k)), kp, fptr);
				}
				return cbAddr{cbAddr_Mem, ft, nullptr, 0, 0, fptr, nullptr, 0, {}, 0, 0, nullptr, 0, nullptr, 0};
			}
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
			ClValue idx = cb_value_to_i64(p, iv);
			cb_emit_bounds_check(p, idx, cl_iconst(p->b, CL_I64, bt->Array.count), expr);
			i64 elem_sz = type_size_of(bt->Array.elem);
			ClValue off = cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz));
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->Array.elem;
			a.ptr = cl_iadd(p->b, base_addr.ptr, off);
			a.unaligned = base_addr.unaligned && (type_align_of(bt->Array.elem) > 1);
			a.is_temp = base_addr.is_temp;
			return a;
		}
		if (bt->kind == Type_Slice) {
			cbValue sv = cb_emit_expr(p, base_expr);
			ClValue data_ptr = sv.scalars.vals[0];
			ClValue slice_len = sv.scalars.vals[1];
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_value_to_i64(p, iv);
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
			ClValue idx = cb_value_to_i64(p, iv);
			i64 elem_sz = type_size_of(bt->MultiPointer.elem);
			ClValue off = cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz));
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->MultiPointer.elem;
			a.ptr = cl_iadd(p->b, data_ptr, off);
			return a;
		}
		if (bt->kind == Type_Pointer) {
			Type *pt_elem = base_type(bt->Pointer.elem);
			if (pt_elem->kind == Type_Struct && pt_elem->Struct.soa_kind != StructSoa_None) {
				ClValue soa_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cbAddr a = {};
				a.kind = cbAddr_SoaElem;
				a.type = pt_elem->Struct.soa_elem;
				a.ptr = soa_ptr;
				a.soa_idx = idx;
				a.soa_struct_type = pt_elem;
				return a;
			}
			if (pt_elem->kind == Type_DynamicArray) {
				ClValue base_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				ClValue data_ptr = cl_load(p->b, CL_I64, base_ptr, 0, CL_MEM_NORMAL);
				ClValue arr_len  = cl_load(p->b, CL_I64, base_ptr, 8, CL_MEM_NORMAL);
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cb_emit_bounds_check(p, idx, arr_len, expr);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = pt_elem->DynamicArray.elem;
				a.ptr = cl_iadd(p->b, data_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, type_size_of(pt_elem->DynamicArray.elem))));
				return a;
			}
			if (pt_elem->kind == Type_Array) {
				ClValue data_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cb_emit_bounds_check(p, idx, cl_iconst(p->b, CL_I64, pt_elem->Array.count), expr);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = pt_elem->Array.elem;
				a.ptr = cl_iadd(p->b, data_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, type_size_of(pt_elem->Array.elem))));
				return a;
			}
			if (pt_elem->kind == Type_Map) {
				ClValue map_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				cbValue key = cb_emit_expr(p, idx_expr, pt_elem->Map.key);
				ClValue val_ptr = cb_emit_map_get_ptr(p, map_ptr, pt_elem, key);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = pt_elem->Map.value;
				a.ptr = val_ptr;
				return a;
			}
			if (pt_elem->kind == Type_EnumeratedArray) {
				ClValue base_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				i64 minv = exact_value_to_i64(*pt_elem->EnumeratedArray.min_value);
				cbValue iv = cb_emit_expr(p, idx_expr);
				ClValue idx = cl_isub(p->b, cb_value_to_i64(p, iv), cl_iconst(p->b, CL_I64, minv));
				cb_emit_bounds_check(p, idx, cl_iconst(p->b, CL_I64, pt_elem->EnumeratedArray.count), expr);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = pt_elem->EnumeratedArray.elem;
				a.ptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, type_size_of(pt_elem->EnumeratedArray.elem))));
				return a;
			}
			if (pt_elem->kind == Type_FixedCapacityDynamicArray) {
				ClValue base_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				ClValue arr_len = cl_load(p->b, CL_I64, base_ptr, cast(i32)type_offset_of(pt_elem, 1), CL_MEM_NORMAL);
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cb_emit_bounds_check(p, idx, arr_len, expr);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = pt_elem->FixedCapacityDynamicArray.elem;
				a.ptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, type_size_of(pt_elem->FixedCapacityDynamicArray.elem))));
				return a;
			}
			if (pt_elem->kind == Type_Slice) {
				ClValue base_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				ClValue data_ptr = cl_load(p->b, CL_I64, base_ptr, 0, CL_MEM_NORMAL);
				ClValue slice_len = cl_load(p->b, CL_I64, base_ptr, 8, CL_MEM_NORMAL);
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cb_emit_bounds_check(p, idx, slice_len, expr);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = pt_elem->Slice.elem;
				a.ptr = cl_iadd(p->b, data_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, type_size_of(pt_elem->Slice.elem))));
				return a;
			}
			if (pt_elem->kind == Type_Basic && (pt_elem->Basic.kind == Basic_string || pt_elem->Basic.kind == Basic_string16)) {
				bool is16 = (pt_elem->Basic.kind == Basic_string16);
				ClValue base_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
				ClValue data_ptr = cl_load(p->b, CL_I64, base_ptr, 0, CL_MEM_NORMAL);
				ClValue str_len = cl_load(p->b, CL_I64, base_ptr, 8, CL_MEM_NORMAL);
				cbValue iv = cb_emit_expr(p, idx_expr, t_int);
				ClValue idx = cb_value_to_i64(p, iv);
				cb_emit_bounds_check(p, idx, str_len, expr);
				cbAddr a = {};
				a.kind = cbAddr_Mem;
				a.type = is16 ? t_u16 : t_u8;
				a.ptr = cl_iadd(p->b, data_ptr, is16 ? cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, 2)) : idx);
				return a;
			}
		}
		if (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_value_to_i64(p, iv);
			cbAddr a = {};
			a.kind = cbAddr_SoaElem;
			a.type = bt->Struct.soa_elem;
			a.ptr = cb_addr_to_ptr(p, base_addr);
			a.soa_idx = idx;
			a.soa_struct_type = bt;
			return a;
		}
		if (bt->kind == Type_DynamicArray) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			ClValue base_ptr = cb_addr_to_ptr(p, base_addr);
			ClValue data_ptr = cl_load(p->b, CL_I64, base_ptr, 0, CL_MEM_NORMAL);
			ClValue arr_len  = cl_load(p->b, CL_I64, base_ptr, 8, CL_MEM_NORMAL);
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_value_to_i64(p, iv);
			cb_emit_bounds_check(p, idx, arr_len, expr);
			i64 elem_sz = type_size_of(bt->DynamicArray.elem);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->DynamicArray.elem;
			a.ptr = cl_iadd(p->b, data_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz)));
			return a;
		}
		if (bt->kind == Type_FixedCapacityDynamicArray) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			ClValue base_ptr = cb_addr_to_ptr(p, base_addr);
			i64 loff = type_offset_of(bt, 1);
			ClValue arr_len = cl_load(p->b, CL_I64, base_ptr, cast(i32)loff, CL_MEM_NORMAL);
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_value_to_i64(p, iv);
			cb_emit_bounds_check(p, idx, arr_len, expr);
			i64 elem_sz = type_size_of(bt->FixedCapacityDynamicArray.elem);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->FixedCapacityDynamicArray.elem;
			a.ptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz)));
			return a;
		}
		if (bt->kind == Type_EnumeratedArray) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			ClValue base_ptr = cb_addr_to_ptr(p, base_addr);
			i64 minv = exact_value_to_i64(*bt->EnumeratedArray.min_value);
			cbValue iv = cb_emit_expr(p, idx_expr);
			ClValue idx = cl_isub(p->b, cb_value_to_i64(p, iv), cl_iconst(p->b, CL_I64, minv));
			cb_emit_bounds_check(p, idx, cl_iconst(p->b, CL_I64, bt->EnumeratedArray.count), expr);
			i64 elem_sz = type_size_of(bt->EnumeratedArray.elem);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->EnumeratedArray.elem;
			a.ptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, elem_sz)));
			return a;
		}
		if (bt->kind == Type_Map) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			ClValue map_ptr = cb_addr_to_ptr(p, base_addr);
			cbValue key = cb_emit_expr(p, idx_expr, bt->Map.key);
			ClValue val_ptr = cb_emit_map_get_ptr(p, map_ptr, bt, key);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->Map.value;
			a.ptr = val_ptr;
			return a;
		}
		if (bt->kind == Type_Basic && (bt->Basic.kind == Basic_string || bt->Basic.kind == Basic_string16)) {
			bool is16 = (bt->Basic.kind == Basic_string16);
			cbValue sv = cb_emit_expr(p, base_expr);
			ClValue data_ptr = sv.scalars.vals[0];
			ClValue str_len = sv.scalars.vals[1];
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue idx = cb_value_to_i64(p, iv);
			cb_emit_bounds_check(p, idx, str_len, expr);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = is16 ? t_u16 : t_u8;
			a.ptr = cl_iadd(p->b, data_ptr, is16 ? cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, 2)) : idx);
			return a;
		}
		if (bt->kind == Type_Matrix) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			ClValue base_ptr = cb_addr_to_ptr(p, base_addr);
			cbValue iv = cb_emit_expr(p, idx_expr, t_int);
			ClValue col = cb_value_to_i64(p, iv);
			i64 stride = bt->Matrix.stride_in_bytes > 0 ? bt->Matrix.stride_in_bytes : (bt->Matrix.row_count * type_size_of(bt->Matrix.elem));
			Type *col_type = expr->tav.type != nullptr ? expr->tav.type : alloc_type_array(bt->Matrix.elem, bt->Matrix.row_count);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = col_type;
			a.ptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, col, cl_iconst(p->b, CL_I64, stride)));
			return a;
		}
		cb_errorf(p->gen, "cranelift: unhandled index expr in %.*s (bt_kind=%d)", LIT(p->name), cast(int)bt->kind);
		return bad;
	}
	case Ast_MatrixIndexExpr: {
		Ast *base_expr = expr->MatrixIndexExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt != nullptr && bt->kind == Type_Matrix) {
			cbAddr base_addr = cb_emit_addr(p, base_expr);
			ClValue base_ptr = cb_addr_to_ptr(p, base_addr);
			cbValue rv = cb_emit_expr(p, expr->MatrixIndexExpr.row_index, t_int);
			cbValue cv = cb_emit_expr(p, expr->MatrixIndexExpr.column_index, t_int);
			ClValue r = cb_value_to_i64(p, rv);
			ClValue c = cb_value_to_i64(p, cv);
			cb_emit_bounds_check(p, r, cl_iconst(p->b, CL_I64, bt->Matrix.row_count), expr);
			cb_emit_bounds_check(p, c, cl_iconst(p->b, CL_I64, bt->Matrix.column_count), expr);
			i64 stride = matrix_type_stride_in_elems(bt);
			i64 esz = type_size_of(bt->Matrix.elem);
			ClValue idx = bt->Matrix.is_row_major
				? cl_iadd(p->b, cl_imul(p->b, r, cl_iconst(p->b, CL_I64, stride)), c)
				: cl_iadd(p->b, cl_imul(p->b, c, cl_iconst(p->b, CL_I64, stride)), r);
			cbAddr a = {};
			a.kind = cbAddr_Mem;
			a.type = bt->Matrix.elem;
			a.ptr = cl_iadd(p->b, base_ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, esz)));
			return a;
		}
		return bad;
	}
	case Ast_CallExpr: {
		Ast *pe = unparen_expr(expr->CallExpr.proc);
		Entity *ce = entity_of_node(pe);
		if (ce != nullptr && ce->kind == Entity_Builtin && cast(BuiltinProcId)ce->Builtin.id == BuiltinProc_swizzle &&
		    expr->CallExpr.args.count >= 2 && expr->CallExpr.args.count - 1 <= 16) {
			cbAddr *heap_base = permanent_alloc_item<cbAddr>();
			*heap_base = cb_emit_addr(p, expr->CallExpr.args[0]);
			cbAddr a = {};
			a.kind = cbAddr_Swizzle;
			a.type = expr->tav.type;
			a.base = heap_base;
			a.swizzle_count = cast(u8)(expr->CallExpr.args.count - 1);
			for (isize i = 1; i < expr->CallExpr.args.count; i++) {
				a.swizzle_indices[i - 1] = cast(u8)exact_value_to_i64(expr->CallExpr.args[i]->tav.value());
			}
			return a;
		}
		break;
	}
	case Ast_TypeAssertion: {
		Ast *src_expr = expr->TypeAssertion.expr;
		Type *src_raw = src_expr != nullptr && src_expr->tav.type != nullptr ? base_type(src_expr->tav.type) : nullptr;
		ClValue base_ptr = cl_iconst(p->b, CL_I64, 0);
		Type *st = nullptr;
		if (src_raw != nullptr && src_raw->kind == Type_Pointer) {
			base_ptr = cb_as_scalar(p, cb_emit_expr(p, src_expr));
			st = base_type(src_raw->Pointer.elem);
		} else {
			cbAddr sa = cb_emit_addr(p, src_expr);
			base_ptr = cb_addr_to_ptr(p, sa);
			st = base_type(sa.type != nullptr ? sa.type : (src_expr != nullptr ? src_expr->tav.type : nullptr));
		}
		Type *target_t = expr->TypeAssertion.type != nullptr && expr->TypeAssertion.type->tav.type != nullptr
			? expr->TypeAssertion.type->tav.type
			: expr->tav.type;
		if (target_t == nullptr || (base_type(target_t) != nullptr && base_type(target_t)->kind == Type_Tuple)) {
			target_t = expr->tav.type;
		}
		ClValue ok = cl_iconst(p->b, CL_I8, 0);
		ClValue data_ptr = cl_iconst(p->b, CL_I64, 0);
		if (st != nullptr && st->kind == Type_Basic && st->Basic.kind == Basic_any) {
			data_ptr = cl_load(p->b, CL_I64, base_ptr, 0, CL_MEM_NORMAL);
			ClValue any_id = cl_load(p->b, CL_I64, base_ptr, 8, CL_MEM_NORMAL);
			u64 want_id = type_hash_canonical_type(default_type(target_t));
			ok = cl_icmp(p->b, CL_ICC_EQ, any_id, cl_iconst(p->b, CL_I64, cast(i64)want_id));
		} else if (st != nullptr && st->kind == Type_Union) {
			data_ptr = base_ptr;
			if (is_type_union_maybe_pointer(st)) {
				u32 pcl = cb_scalar_cl_type(st);
				if (pcl == CL_VOID) pcl = CL_I64;
				ClValue pv = cl_load(p->b, pcl, base_ptr, 0, CL_MEM_NORMAL);
				ok = cl_icmp(p->b, CL_ICC_NE, pv, cl_iconst(p->b, pcl, 0));
			} else {
				i64 want_tag = cb_union_variant_index(st, target_t);
				ClValue got_tag = cb_emit_union_tag_load(p, cbValue{cbVal_Addr, st, {base_ptr}}, st);
				ok = cl_icmp(p->b, CL_ICC_EQ, got_tag, cl_iconst(p->b, CL_I64, want_tag));
			}
		}
		ClBlock ok_blk = cl_block_new(p->b);
		ClBlock trap_blk = cl_block_new(p->b);
		cb_emit_brif(p, ok, ok_blk, trap_blk);
		cb_start_block(p, trap_blk);
		cl_trap(p->b, 3); // failed type assertion
		p->block_terminated = true;
		cb_start_block(p, ok_blk);
		cbAddr a = {};
		a.kind = cbAddr_Mem;
		a.type = target_t;
		a.ptr = data_ptr;
		return a;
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
	a.is_temp = true;
	return a;
}

gb_internal u32 cb_atomic_int_cl_type(Type *t, u32 *out_scalar_cl) {
	u32 scl = cb_scalar_cl_type(t);
	if (out_scalar_cl != nullptr) *out_scalar_cl = scl;
	if (scl == CL_F32) return CL_I32;
	if (scl == CL_F64) return CL_I64;
	if (scl == CL_I8 || scl == CL_I16 || scl == CL_I32 || scl == CL_I64 || scl == CL_I128) return scl;
	i64 sz = t != nullptr ? type_size_of(t) : 0;
	switch (sz) {
	case 1:  return CL_I8;
	case 2:  return CL_I16;
	case 4:  return CL_I32;
	case 8:  return CL_I64;
	case 16: return CL_I128;
	default: return CL_I64;
	}
}

gb_internal ClValue cb_to_atomic_int(cbProcedure *p, cbValue val, Type *vt, u32 int_cl) {
	if (cb_scalar_cl_type(vt) != CL_VOID) {
		ClValue s = cb_as_scalar(p, val);
		u32 scl = cl_value_type(p->b, s);
		if (scl == CL_F32 || scl == CL_F64) return cl_bitcast(p->b, int_cl, s);
		if (scl != int_cl) return cb_coerce_int(p, s, scl, int_cl, false);
		return s;
	}
	ClValue ptr = cb_value_to_ptr(p, val);
	return cl_load(p->b, int_cl, ptr, 0, CL_MEM_NORMAL);
}

gb_internal cbValue cb_from_atomic_int(cbProcedure *p, ClValue raw, Type *vt, u32 int_cl) {
	u32 scl = cb_scalar_cl_type(vt);
	if (scl == CL_F32 || scl == CL_F64) return cb_scalar_value(cl_bitcast(p->b, scl, raw), vt);
	if (scl != CL_VOID) return cb_scalar_value(raw, vt);
	i64 sz = gb_max(1, type_size_of(vt));
	i64 al = gb_max(1, type_align_of(vt));
	ClValue tmp = cb_alloc_temp_ptr(p, sz, al);
	cl_store(p->b, raw, tmp, 0, CL_MEM_NORMAL);
	return cb_load_from_ptr(p, tmp, vt);
}

gb_internal ClValue cb_emit_sat_int_scalar(cbProcedure *p, u32 cl, bool is_sig, bool is_add, ClValue a, ClValue b) {
	ClValue zero = (cl == CL_I128) ? cl_iconst128(p->b, 0ull, 0ull) : cl_iconst(p->b, cl, 0);
	ClValue res = is_add ? cl_iadd(p->b, a, b) : cl_isub(p->b, a, b);
	if (!is_sig) {
		if (is_add) {
			ClValue ov = cl_icmp(p->b, CL_ICC_ULT, res, a);
			ClValue max_v = (cl == CL_I128) ? cl_iconst128(p->b, ~0ull, ~0ull) : cl_iconst(p->b, cl, -1);
			return cl_select(p->b, ov, max_v, res);
		}
		ClValue under = cl_icmp(p->b, CL_ICC_UGT, res, a);
		return cl_select(p->b, under, zero, res);
	}
	i64 bits = 64;
	switch (cl) {
	case CL_I8:   bits = 8; break;
	case CL_I16:  bits = 16; break;
	case CL_I32:  bits = 32; break;
	case CL_I64:  bits = 64; break;
	case CL_I128: bits = 128; break;
	}
	ClValue smax = (cl == CL_I128)
		? cl_iconst128(p->b, ~0ull, (1ull << 63) - 1ull)
		: cl_iconst(p->b, cl, cast(i64)((1ull << (bits - 1)) - 1ull));
	ClValue smin = (cl == CL_I128)
		? cl_iconst128(p->b, 0ull, 1ull << 63)
		: cl_iconst(p->b, cl, bits == 64 ? cast(i64)(1ull << 63) : -(1ll << (bits - 1)));
	ClValue ov_bits = is_add
		? cl_band(p->b, cl_bxor(p->b, a, res), cl_bxor(p->b, b, res))
		: cl_band(p->b, cl_bxor(p->b, a, b), cl_bxor(p->b, a, res));
	ClValue ov = cl_icmp(p->b, CL_ICC_SLT, ov_bits, zero);
	ClValue sat = cl_select(p->b, cl_icmp(p->b, CL_ICC_SLT, a, zero), smin, smax);
	return cl_select(p->b, ov, sat, res);
}

gb_internal ClValue cb_emit_sat_int_vec(cbProcedure *p, u32 vcl, u32 ecl, i64 lane_bits, bool is_sig, bool is_add, ClValue a, ClValue b) {
	if (!is_sig) {
		if (is_add) {
			return cl_iadd(p->b, a, cl_umin(p->b, b, cl_bnot(p->b, a)));
		}
		return cl_isub(p->b, cl_umax(p->b, a, b), b);
	}
	ClValue res = is_add ? cl_iadd(p->b, a, b) : cl_isub(p->b, a, b);
	ClValue ov_bits = is_add
		? cl_band(p->b, cl_bxor(p->b, a, res), cl_bxor(p->b, b, res))
		: cl_band(p->b, cl_bxor(p->b, a, b), cl_bxor(p->b, a, res));
	ClValue sh = cl_iconst(p->b, CL_I32, lane_bits - 1);
	ClValue ov_mask = cl_sshr(p->b, ov_bits, sh);
	ClValue sign_a = cl_sshr(p->b, a, sh);
	ClValue smax_v = cl_splat(p->b, vcl, cl_iconst(p->b, ecl, cast(i64)((1ull << (lane_bits - 1)) - 1ull)));
	ClValue sat_v = cl_bxor(p->b, sign_a, smax_v);
	return cl_bitselect(p->b, ov_mask, sat_v, res);
}

gb_internal ClValue cb_emit_fma_scalar(cbProcedure *p, Type *et, ClValue a, ClValue b, ClValue c) {
	if (type_size_of(et) == 2) {
		ClValue a32 = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(a, et), t_f32));
		ClValue b32 = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(b, et), t_f32));
		ClValue c32 = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(c, et), t_f32));
		ClValue r32 = cl_fma(p->b, a32, b32, c32);
		return cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(r32, t_f32), et));
	}
	return cl_fma(p->b, a, b, c);
}

gb_internal ClValue cb_emit_sqrt_scalar(cbProcedure *p, Type *et, ClValue a) {
	if (type_size_of(et) == 2) {
		ClValue a32 = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(a, et), t_f32));
		ClValue r32 = cl_sqrt(p->b, a32);
		return cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(r32, t_f32), et));
	}
	return cl_sqrt(p->b, a);
}

gb_internal ClValue cb_emit_unary_bit_scalar(cbProcedure *p, BuiltinProcId id, u32 cl, ClValue x) {
	switch (id) {
	case BuiltinProc_count_ones:           return cl_popcnt(p->b, x);
	case BuiltinProc_count_zeros:          return cl_popcnt(p->b, cl_bnot(p->b, x));
	case BuiltinProc_count_leading_zeros:  return cl_clz(p->b, x);
	case BuiltinProc_count_trailing_zeros: return cl_ctz(p->b, x);
	case BuiltinProc_reverse_bits:         return cl_bitrev(p->b, x);
	case BuiltinProc_byte_swap:            return (cl == CL_I8) ? x : cl_bswap(p->b, x);
	}
	return x;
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
		bool is_ptr = (bt->kind == Type_Pointer);
		ClValue ptr_val = 0;
		if (is_ptr) {
			ptr_val = cb_as_scalar(p, av);
			bt = base_type(bt->Pointer.elem);
			if (bt == nullptr) break;
		}
		if (bt->kind == Type_Array) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->Array.count), res_t);
		if (bt->kind == Type_SimdVector) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->SimdVector.count), res_t);
		if (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
			if (bt->Struct.soa_kind == StructSoa_Fixed) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->Struct.soa_count), res_t);
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			isize nf = soa_field_count(bt);
			i64 loff = type_offset_of(bt, nf);
			return cb_scalar_value(cl_load(p->b, CL_I64, cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, loff)), 0, CL_MEM_NORMAL), res_t);
		}
		if (bt->kind == Type_Slice || (bt->kind == Type_Basic && (bt->Basic.kind == Basic_string || bt->Basic.kind == Basic_string16))) {
			if (is_ptr) return cb_scalar_value(cl_load(p->b, CL_I64, ptr_val, 8, CL_MEM_NORMAL), res_t);
			return cb_scalar_value(av.scalars.vals[1], res_t);
		}
		if (bt->kind == Type_Basic && (bt->Basic.kind == Basic_cstring || bt->Basic.kind == Basic_cstring16)) {
			ClValue cptr = is_ptr ? cl_load(p->b, CL_I64, ptr_val, 0, CL_MEM_NORMAL) : cb_as_scalar(p, av);
			bool is_c16 = (bt->Basic.kind == Basic_cstring16);
			Entity *len_proc = cb_find_runtime_proc(p->gen, is_c16 ? "cstring16_len" : "cstring_len");
			if (len_proc != nullptr) {
				ClFuncRef lref = cb_import_proc(p, len_proc);
				ClValue largs[1] = {cptr};
				ClValue lres = 0;
				cl_call(p->b, lref, largs, 1, &lres, 1);
				return cb_scalar_value(lres, res_t);
			}
			// Fallback NUL scan if runtime helper is unreachable.
			ClBlock loop_blk = cl_block_new(p->b);
			ClBlock step_blk = cl_block_new(p->b);
			ClBlock done_blk = cl_block_new(p->b);
			ClVar iv = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, iv, cl_iconst(p->b, CL_I64, 0));
			ClValue is_nil = cl_icmp(p->b, CL_ICC_EQ, cptr, cl_iconst(p->b, CL_I64, 0));
			cb_emit_brif(p, is_nil, done_blk, loop_blk);
			cb_start_block(p, loop_blk);
			ClValue cur = cl_use_var(p->b, iv);
			ClValue elem_off = is_c16 ? cl_ishl(p->b, cur, cl_iconst(p->b, CL_I32, 1)) : cur;
			ClValue ch = cl_load(p->b, is_c16 ? CL_I16 : CL_I8, cl_iadd(p->b, cptr, elem_off), 0, CL_MEM_NORMAL);
			ClValue is_nul = cl_icmp(p->b, CL_ICC_EQ, ch, cl_iconst(p->b, is_c16 ? CL_I16 : CL_I8, 0));
			cb_emit_brif(p, is_nul, done_blk, step_blk);
			cb_start_block(p, step_blk);
			cl_def_var(p->b, iv, cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, 1)));
			cb_emit_jump(p, loop_blk);
			cb_start_block(p, done_blk);
			return cb_scalar_value(cl_use_var(p->b, iv), res_t);
		}
		if (bt->kind == Type_DynamicArray) {
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			return cb_scalar_value(cl_load(p->b, CL_I64, ptr, 8, CL_MEM_NORMAL), res_t);
		}
		if (bt->kind == Type_FixedCapacityDynamicArray) {
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			i64 loff = type_offset_of(bt, 1);
			return cb_scalar_value(cl_load(p->b, CL_I64, ptr, cast(i32)loff, CL_MEM_NORMAL), res_t);
		}
		if (bt->kind == Type_Map) {
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			return cb_scalar_value(cl_load(p->b, CL_I64, ptr, 8, CL_MEM_NORMAL), res_t);
		}
		return cb_scalar_value(cl_iconst(p->b, CL_I64, 0), res_t);
	}
	case BuiltinProc_cap: {
		if (args.count != 1) break;
		cbValue av = cb_emit_expr(p, args[0]);
		Type *bt = av.type != nullptr ? base_type(av.type) : nullptr;
		if (bt == nullptr) break;
		bool is_ptr = (bt->kind == Type_Pointer);
		ClValue ptr_val = 0;
		if (is_ptr) {
			ptr_val = cb_as_scalar(p, av);
			bt = base_type(bt->Pointer.elem);
			if (bt == nullptr) break;
		}
		if (bt->kind == Type_Array) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->Array.count), res_t);
		if (bt->kind == Type_SimdVector) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->SimdVector.count), res_t);
		if (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
			if (cb_soa_has_inline_columns(bt)) return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->Struct.soa_count), res_t);
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			isize nf = soa_field_count(bt);
			i64 coff = type_offset_of(bt, bt->Struct.soa_kind == StructSoa_Dynamic ? nf + 1 : nf);
			return cb_scalar_value(cl_load(p->b, CL_I64, cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, coff)), 0, CL_MEM_NORMAL), res_t);
		}
		if (bt->kind == Type_Slice) {
			if (is_ptr) return cb_scalar_value(cl_load(p->b, CL_I64, ptr_val, 8, CL_MEM_NORMAL), res_t);
			return cb_scalar_value(av.scalars.vals[1], res_t);
		}
		if (bt->kind == Type_DynamicArray) {
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			return cb_scalar_value(cl_load(p->b, CL_I64, ptr, 16, CL_MEM_NORMAL), res_t);
		}
		if (bt->kind == Type_FixedCapacityDynamicArray) {
			return cb_scalar_value(cl_iconst(p->b, CL_I64, bt->FixedCapacityDynamicArray.capacity), res_t);
		}
		if (bt->kind == Type_Map) {
			ClValue ptr = is_ptr ? ptr_val : cb_value_to_ptr(p, av);
			ClValue data = cl_load(p->b, CL_I64, ptr, 0, CL_MEM_NORMAL);
			ClValue log2 = cl_band(p->b, data, cl_iconst(p->b, CL_I64, 63));
			ClValue nz = cl_icmp(p->b, CL_ICC_NE, data, cl_iconst(p->b, CL_I64, 0));
			return cb_scalar_value(cl_select(p->b, nz, cl_ishl(p->b, cl_iconst(p->b, CL_I64, 1), log2), cl_iconst(p->b, CL_I64, 0)), res_t);
		}
		return cb_scalar_value(cl_iconst(p->b, CL_I64, 0), res_t);
	}
	case BuiltinProc_raw_data: {
		if (args.count != 1) break;
		Ast *a = args[0];
		Type *bt = a->tav.type != nullptr ? base_type(a->tav.type) : nullptr;
		if (bt && bt->kind == Type_Pointer) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, a));
			Type *pe = base_type(bt->Pointer.elem);
			if (pe && (pe->kind == Type_Array || pe->kind == Type_FixedCapacityDynamicArray)) {
				return cb_scalar_value(ptr, res_t);
			}
			if (pe && (pe->kind == Type_DynamicArray || pe->kind == Type_Slice ||
			           (pe->kind == Type_Basic && (pe->Basic.kind == Basic_string || pe->Basic.kind == Basic_string16)))) {
				return cb_scalar_value(cl_load(p->b, CL_I64, ptr, 0, CL_MEM_NORMAL), res_t);
			}
			return cb_scalar_value(ptr, res_t);
		}
		if (bt && (bt->kind == Type_Array || bt->kind == Type_FixedCapacityDynamicArray)) {
			return cb_scalar_value(cb_addr_to_ptr(p, cb_emit_addr(p, a)), res_t);
		}
		if (bt && bt->kind == Type_DynamicArray) {
			ClValue ptr = cb_addr_to_ptr(p, cb_emit_addr(p, a));
			return cb_scalar_value(cl_load(p->b, CL_I64, ptr, 0, CL_MEM_NORMAL), res_t);
		}
		cbValue av = cb_emit_expr(p, a);
		if (bt && (bt->kind == Type_Slice || (bt->kind == Type_Basic && (bt->Basic.kind == Basic_string || bt->Basic.kind == Basic_string16)))) {
			return cb_scalar_value(av.scalars.vals[0], res_t);
		}
		return cb_scalar_value(cb_as_scalar(p, av), res_t);
	}
	case BuiltinProc_abs: {
		if (args.count != 1) break;
		Type *rbt = res_t != nullptr ? base_type(res_t) : nullptr;
		if (rbt != nullptr && (rbt->kind == Type_Array || rbt->kind == Type_EnumeratedArray)) {
			Type *et = rbt->kind == Type_Array ? rbt->Array.elem : rbt->EnumeratedArray.elem;
			i64 n = rbt->kind == Type_Array ? rbt->Array.count : rbt->EnumeratedArray.count;
			cbValue x = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			if (!is_flt && !is_sig) return x;
			if (x.kind == cbVal_Scalars && x.scalars.count == n) {
				for (i64 k = 0; k < n; k++) {
					x.scalars.vals[k] = is_flt ? cl_fabs(p->b, x.scalars.vals[k]) : cl_iabs(p->b, x.scalars.vals[k]);
				}
				return x;
			}
			ClValue xptr = cb_value_to_ptr(p, x);
			i64 esz = type_size_of(et);
			u32 ecl = cb_scalar_cl_type(et);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
			for (i64 k = 0; k < n; k++) {
				ClValue v = cl_load(p->b, ecl, xptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				cl_store(p->b, is_flt ? cl_fabs(p->b, v) : cl_iabs(p->b, v), rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, res_t);
		}
		cbValue raw = cb_emit_expr(p, args[0]);
		Type *abt = raw.type != nullptr ? base_type(raw.type) : nullptr;
		if (abt != nullptr && (is_type_complex(abt) || is_type_quaternion(abt))) {
			if (raw.kind == cbVal_Addr) raw = cb_load_from_ptr(p, raw.addr, abt);
			bool is_quat = is_type_quaternion(abt);
			Type *set = is_quat
				? (abt->Basic.kind == Basic_quaternion64 ? t_f16 : abt->Basic.kind == Basic_quaternion128 ? t_f32 : t_f64)
				: (abt->Basic.kind == Basic_complex32 ? t_f16 : abt->Basic.kind == Basic_complex64 ? t_f32 : t_f64);
			Type *calc_t = (set == t_f16) ? t_f32 : set;
			int n = is_quat ? 4 : 2;
			ClValue sum = cb_zero_cl_value(p, cb_scalar_cl_type(calc_t));
			for (int i = 0; i < n; i++) {
				ClValue c = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(raw.scalars.vals[i], set), calc_t));
				ClValue sq = cl_fmul(p->b, c, c);
				sum = (i == 0) ? sq : cl_fadd(p->b, sum, sq);
			}
			return cb_emit_convert(p, cb_scalar_value(cl_sqrt(p->b, sum), calc_t), res_t);
		}
		cbValue x = cb_emit_convert(p, raw, res_t);
		if (rbt != nullptr && rbt->kind == Type_Basic) {
			switch (rbt->Basic.kind) {
			case Basic_f16:
			case Basic_f16le:
				return cb_scalar_value(cl_band(p->b, cb_as_scalar(p, x), cl_iconst(p->b, CL_I16, 0x7FFF)), res_t);
			case Basic_f16be:
				return cb_scalar_value(cl_band(p->b, cb_as_scalar(p, x), cl_iconst(p->b, CL_I16, 0xFF7F)), res_t);
			case Basic_f32be: {
				cbValue nf = cb_emit_convert(p, x, t_f32);
				return cb_emit_convert(p, cb_scalar_value(cl_fabs(p->b, cb_as_scalar(p, nf)), t_f32), res_t);
			}
			case Basic_f64be: {
				cbValue nf = cb_emit_convert(p, x, t_f64);
				return cb_emit_convert(p, cb_scalar_value(cl_fabs(p->b, cb_as_scalar(p, nf)), t_f64), res_t);
			}
			default: break;
			}
		}
		ClValue xv = cb_as_scalar(p, x);
		if (cb_is_float_type(res_t)) return cb_scalar_value(cl_fabs(p->b, xv), res_t);
		if (cb_is_signed_type(res_t)) return cb_scalar_value(cl_iabs(p->b, xv), res_t);
		return x;
	}
	case BuiltinProc_min: {
		if (args.count < 1) break;
		Type *bt = res_t != nullptr ? base_type(res_t) : nullptr;
		if (bt != nullptr && (bt->kind == Type_Array || bt->kind == Type_EnumeratedArray)) {
			Type *et = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
			i64 n = bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count;
			cbValue acc = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
			for (isize i = 1; i < args.count; i++) {
				cbValue cur = cb_emit_convert(p, cb_emit_expr(p, args[i], res_t), res_t);
				if (acc.kind == cbVal_Scalars && cur.kind == cbVal_Scalars && acc.scalars.count == n && cur.scalars.count == n) {
					for (i64 k = 0; k < n; k++) {
						ClValue a = acc.scalars.vals[k], b = cur.scalars.vals[k];
						u32 acl = cl_value_type(p->b, a);
						bool is_flt = (acl == CL_F32 || acl == CL_F64);
						acc.scalars.vals[k] = is_flt ? cl_fmin(p->b, a, b) : (cb_is_signed_type(et) ? cl_smin(p->b, a, b) : cl_umin(p->b, a, b));
					}
				} else {
					ClValue aptr = cb_value_to_ptr(p, acc), bptr = cb_value_to_ptr(p, cur);
					i64 esz = type_size_of(et);
					u32 ecl = cb_scalar_cl_type(et);
					ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
					bool is_flt = cb_is_float_type(et), is_sig = cb_is_signed_type(et);
					for (i64 k = 0; k < n; k++) {
						ClValue a = cl_load(p->b, ecl, aptr, cast(i32)(k * esz), CL_MEM_NORMAL);
						ClValue b = cl_load(p->b, ecl, bptr, cast(i32)(k * esz), CL_MEM_NORMAL);
						cl_store(p->b, is_flt ? cl_fmin(p->b, a, b) : (is_sig ? cl_smin(p->b, a, b) : cl_umin(p->b, a, b)), rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
					}
					acc = cb_load_from_ptr(p, rptr, res_t);
				}
			}
			return acc;
		}
		cbValue acc = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
		for (isize i = 1; i < args.count; i++) {
			cbValue cur = cb_emit_convert(p, cb_emit_expr(p, args[i], res_t), res_t);
			ClValue a = cb_as_scalar(p, acc), b = cb_as_scalar(p, cur);
			u32 acl = cl_value_type(p->b, a);
			u32 bcl = cl_value_type(p->b, b);
			bool is_flt = (acl == CL_F32 || acl == CL_F64 || acl == CL_F32X4 || acl == CL_F64X2);
			if (acl != CL_VOID && bcl != CL_VOID && acl != bcl) {
				b = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(b, cur.type), acc.type));
			}
			if (acl == CL_F32 || acl == CL_F64) {
				ClValue a_nan = cl_fcmp(p->b, CL_FCC_UNO, a, a);
				ClValue b_nan = cl_fcmp(p->b, CL_FCC_UNO, b, b);
				ClValue m = cl_fmin(p->b, a, b);
				acc = cb_scalar_value(cl_select(p->b, a_nan, b, cl_select(p->b, b_nan, a, m)), res_t);
			} else if (is_flt) acc = cb_scalar_value(cl_fmin(p->b, a, b), res_t);
			else if (cb_is_signed_type(res_t)) acc = cb_scalar_value(cl_smin(p->b, a, b), res_t);
			else acc = cb_scalar_value(cl_umin(p->b, a, b), res_t);
		}
		return acc;
	}
	case BuiltinProc_max: {
		if (args.count < 1) break;
		Type *bt = res_t != nullptr ? base_type(res_t) : nullptr;
		if (bt != nullptr && (bt->kind == Type_Array || bt->kind == Type_EnumeratedArray)) {
			Type *et = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
			i64 n = bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count;
			cbValue acc = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
			for (isize i = 1; i < args.count; i++) {
				cbValue cur = cb_emit_convert(p, cb_emit_expr(p, args[i], res_t), res_t);
				if (acc.kind == cbVal_Scalars && cur.kind == cbVal_Scalars && acc.scalars.count == n && cur.scalars.count == n) {
					for (i64 k = 0; k < n; k++) {
						ClValue a = acc.scalars.vals[k], b = cur.scalars.vals[k];
						u32 acl = cl_value_type(p->b, a);
						bool is_flt = (acl == CL_F32 || acl == CL_F64);
						acc.scalars.vals[k] = is_flt ? cl_fmax(p->b, a, b) : (cb_is_signed_type(et) ? cl_smax(p->b, a, b) : cl_umax(p->b, a, b));
					}
				} else {
					ClValue aptr = cb_value_to_ptr(p, acc), bptr = cb_value_to_ptr(p, cur);
					i64 esz = type_size_of(et);
					u32 ecl = cb_scalar_cl_type(et);
					ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
					bool is_flt = cb_is_float_type(et), is_sig = cb_is_signed_type(et);
					for (i64 k = 0; k < n; k++) {
						ClValue a = cl_load(p->b, ecl, aptr, cast(i32)(k * esz), CL_MEM_NORMAL);
						ClValue b = cl_load(p->b, ecl, bptr, cast(i32)(k * esz), CL_MEM_NORMAL);
						cl_store(p->b, is_flt ? cl_fmax(p->b, a, b) : (is_sig ? cl_smax(p->b, a, b) : cl_umax(p->b, a, b)), rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
					}
					acc = cb_load_from_ptr(p, rptr, res_t);
				}
			}
			return acc;
		}
		cbValue acc = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
		for (isize i = 1; i < args.count; i++) {
			cbValue cur = cb_emit_convert(p, cb_emit_expr(p, args[i], res_t), res_t);
			ClValue a = cb_as_scalar(p, acc), b = cb_as_scalar(p, cur);
			u32 acl = cl_value_type(p->b, a);
			u32 bcl = cl_value_type(p->b, b);
			bool is_flt = (acl == CL_F32 || acl == CL_F64 || acl == CL_F32X4 || acl == CL_F64X2);
			if (acl != CL_VOID && bcl != CL_VOID && acl != bcl) {
				b = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(b, cur.type), acc.type));
			}
			if (acl == CL_F32 || acl == CL_F64) {
				ClValue a_nan = cl_fcmp(p->b, CL_FCC_UNO, a, a);
				ClValue b_nan = cl_fcmp(p->b, CL_FCC_UNO, b, b);
				ClValue m = cl_fmax(p->b, a, b);
				acc = cb_scalar_value(cl_select(p->b, a_nan, b, cl_select(p->b, b_nan, a, m)), res_t);
			} else if (is_flt) acc = cb_scalar_value(cl_fmax(p->b, a, b), res_t);
			else if (cb_is_signed_type(res_t)) acc = cb_scalar_value(cl_smax(p->b, a, b), res_t);
			else acc = cb_scalar_value(cl_umax(p->b, a, b), res_t);
		}
		return acc;
	}
	case BuiltinProc_clamp: {
		if (args.count != 3) break;
		Type *bt = res_t != nullptr ? base_type(res_t) : nullptr;
		if (bt != nullptr && (bt->kind == Type_Array || bt->kind == Type_EnumeratedArray)) {
			Type *et = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
			i64 n = bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count;
			cbValue vv  = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
			cbValue lov = cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t);
			cbValue hiv = cb_emit_convert(p, cb_emit_expr(p, args[2], res_t), res_t);
			if (vv.kind == cbVal_Scalars && lov.kind == cbVal_Scalars && hiv.kind == cbVal_Scalars && vv.scalars.count == n) {
				for (i64 k = 0; k < n; k++) {
					ClValue v = vv.scalars.vals[k], lo = lov.scalars.vals[k], hi = hiv.scalars.vals[k];
					u32 vcl = cl_value_type(p->b, v);
					bool is_flt = (vcl == CL_F32 || vcl == CL_F64);
					vv.scalars.vals[k] = is_flt ? cl_fmin(p->b, cl_fmax(p->b, v, lo), hi) : (cb_is_signed_type(et) ? cl_smin(p->b, cl_smax(p->b, v, lo), hi) : cl_umin(p->b, cl_umax(p->b, v, lo), hi));
				}
				return vv;
			}
			ClValue vptr = cb_value_to_ptr(p, vv), lptr = cb_value_to_ptr(p, lov), hptr = cb_value_to_ptr(p, hiv);
			i64 esz = type_size_of(et);
			u32 ecl = cb_scalar_cl_type(et);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
			bool is_flt = cb_is_float_type(et), is_sig = cb_is_signed_type(et);
			for (i64 k = 0; k < n; k++) {
				ClValue v = cl_load(p->b, ecl, vptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				ClValue lo = cl_load(p->b, ecl, lptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				ClValue hi = cl_load(p->b, ecl, hptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				ClValue cv = is_flt ? cl_fmin(p->b, cl_fmax(p->b, v, lo), hi) : (is_sig ? cl_smin(p->b, cl_smax(p->b, v, lo), hi) : cl_umin(p->b, cl_umax(p->b, v, lo), hi));
				cl_store(p->b, cv, rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, res_t);
		}
		cbValue vv  = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
		cbValue lov = cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t);
		cbValue hiv = cb_emit_convert(p, cb_emit_expr(p, args[2], res_t), res_t);
		ClValue v  = cb_as_scalar(p, vv);
		ClValue lo = cb_as_scalar(p, lov);
		ClValue hi = cb_as_scalar(p, hiv);
		u32 vcl = cl_value_type(p->b, v);
		if (vcl != CL_VOID && cl_value_type(p->b, lo) != vcl) lo = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(lo, lov.type), vv.type));
		if (vcl != CL_VOID && cl_value_type(p->b, hi) != vcl) hi = cb_as_scalar(p, cb_emit_convert(p, cb_scalar_value(hi, hiv.type), vv.type));
		bool is_flt = (vcl == CL_F32 || vcl == CL_F64 || vcl == CL_F32X4 || vcl == CL_F64X2);
		if (is_flt) return cb_scalar_value(cl_fmin(p->b, cl_fmax(p->b, v, lo), hi), res_t);
		if (cb_is_signed_type(res_t)) return cb_scalar_value(cl_smin(p->b, cl_smax(p->b, v, lo), hi), res_t);
		return cb_scalar_value(cl_umin(p->b, cl_umax(p->b, v, lo), hi), res_t);
	}
	case BuiltinProc_swizzle: {
		if (args.count < 2) break;
		cbValue vec = cb_emit_expr(p, args[0]);
		Type *rbt = res_t != nullptr ? base_type(res_t) : nullptr;
		Type *et = (rbt != nullptr && rbt->kind == Type_Array) ? rbt->Array.elem
		         : (rbt != nullptr && rbt->kind == Type_SimdVector) ? rbt->SimdVector.elem
		         : nullptr;
		Type *vbt = vec.type != nullptr ? base_type(vec.type) : nullptr;
		Type *src_et = (vbt != nullptr && vbt->kind == Type_Array) ? vbt->Array.elem
		             : (vbt != nullptr && vbt->kind == Type_SimdVector) ? vbt->SimdVector.elem
		             : et;
		if (et == nullptr) et = src_et;
		i64 count = args.count - 1;
		cbFlatType rft = cb_flatten_type(res_t);
		bool is_simd_res = (rbt != nullptr && rbt->kind == Type_SimdVector);
		bool use_mem = (!rft.ok || count > CB_MAX_SROA_LEAVES || is_simd_res || vec.kind != cbVal_Scalars);
		if (use_mem) {
			i64 sz = gb_max(1, type_size_of(res_t)), al = gb_max(1, type_align_of(res_t));
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue vptr = (vec.kind == cbVal_Scalars) ? 0 : cb_value_to_ptr(p, vec);
			ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
			for (isize i = 1; i < args.count; i++) {
				i64 lane = exact_value_to_i64(args[i]->tav.value());
				ClValue lv = (vec.kind == cbVal_Scalars)
					? vec.scalars.vals[lane]
					: cl_load(p->b, ecl, vptr, cast(i32)(lane * esz), CL_MEM_NORMAL);
				cl_store(p->b, lv, out_ptr, cast(i32)((i - 1) * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, out_ptr, res_t);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = res_t;
		out.scalars.count = count;
		for (isize i = 1; i < args.count; i++) {
			i64 lane = exact_value_to_i64(args[i]->tav.value());
			out.scalars.vals[i - 1] = vec.scalars.vals[lane];
		}
		return out;
	}
	case BuiltinProc_unreachable: {
		cl_trap(p->b, 4);
		p->block_terminated = true;
		return cb_empty_value(res_t);
	}
	case BuiltinProc_type_info_of: {
		if (args.count != 1) break;
		Type *at = args[0]->tav.type;
		ClValue tid = 0;
		if (at != nullptr && base_type(at)->kind == Type_Basic && base_type(at)->Basic.kind == Basic_typeid) {
			tid = cb_as_scalar(p, cb_emit_expr(p, args[0]));
		} else {
			Type *qt = default_type(at != nullptr ? at : t_rawptr);
			u64 h = type_hash_canonical_type(qt);
			tid = cl_iconst(p->b, CL_I64, cast(i64)h);
		}
		Entity *ti_proc = cb_find_runtime_proc(p->gen, "__type_info_of");
		if (ti_proc != nullptr) {
			ClFuncRef tref = cb_import_proc(p, ti_proc);
			ClValue out = 0;
			cl_call(p->b, tref, &tid, 1, &out, 1);
			return cb_scalar_value(out, res_t);
		}
		return cb_zero_value(p, res_t);
	}
	case BuiltinProc_typeid_of: {
		if (args.count != 1) break;
		Type *qt = default_type(args[0]->tav.type);
		u64 h = type_hash_canonical_type(qt);
		return cb_scalar_value(cl_iconst(p->b, CL_I64, cast(i64)h), res_t);
	}
	case BuiltinProc_type_map_info: {
		if (args.count != 1) break;
		ClDataId did = cb_get_map_info_data(p->gen, args[0]->tav.type);
		ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
		return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), res_t);
	}
	case BuiltinProc_type_map_cell_info: {
		if (args.count != 1) break;
		ClDataId did = cb_get_map_cell_info_data(p->gen, args[0]->tav.type);
		ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
		return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), res_t);
	}
	case BuiltinProc_type_equal_proc: {
		if (args.count != 1) break;
		ClFuncId fid = cb_get_equal_proc_id(p->gen, args[0]->tav.type);
		ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
		return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), res_t);
	}
	case BuiltinProc_type_hasher_proc: {
		if (args.count != 1) break;
		ClFuncId fid = cb_get_hasher_proc_id(p->gen, args[0]->tav.type);
		ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
		return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), res_t);
	}
	case BuiltinProc_type_fixed_capacity_dynamic_array_len_offset:
	case BuiltinProc_type_union_tag_offset:
	case BuiltinProc_offset_of:
	case BuiltinProc_offset_of_by_string:
	case BuiltinProc_has_target_feature:
		if (call_node->tav.mode == Addressing_Constant) {
			return cb_emit_const_value(p, call_node->tav.value(), res_t);
		}
		return cb_scalar_value(cl_iconst(p->b, CL_I64, 0), res_t);
	case BuiltinProc_quaternion: {
		Type *qt = base_type(res_t);
		Type *et = (qt->Basic.kind == Basic_quaternion128) ? t_f32 : t_f64;
		u32 ecl = cb_scalar_cl_type(et);
		ClValue comps[4] = {cb_zero_cl_value(p, ecl), cb_zero_cl_value(p, ecl), cb_zero_cl_value(p, ecl), cb_zero_cl_value(p, ecl)};
		isize pos = 0;
		for (Ast *arg : args) {
			if (arg->kind == Ast_FieldValue) {
				String fname = arg->FieldValue.field->Ident.token.string;
				int slot = -1;
				if (fname == "imag" || fname == "x") slot = 0;
				else if (fname == "jmag" || fname == "y") slot = 1;
				else if (fname == "kmag" || fname == "z") slot = 2;
				else if (fname == "real" || fname == "w") slot = 3;
				if (slot >= 0) comps[slot] = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, arg->FieldValue.value, et), et));
			} else {
				// Positional order: (w, x, y, z) -> Odin internal [x, y, z, w]
				int map[4] = {3, 0, 1, 2};
				if (pos < 4) comps[map[pos]] = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, arg, et), et));
				pos++;
			}
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = res_t;
		out.scalars.count = 4;
		for (int i = 0; i < 4; i++) out.scalars.vals[i] = comps[i];
		return out;
	}
	case BuiltinProc_type_soa_field_sizes: {
		if (args.count != 1) break;
		Type *soa_t = base_type(args[0]->tav.type);
		if (soa_t != nullptr && soa_t->kind == Type_Pointer) soa_t = base_type(soa_t->Pointer.elem);
		if (soa_t != nullptr && soa_t->kind == Type_Struct && soa_t->Struct.soa_kind != StructSoa_None) {
			u64 key = type_hash_canonical_type(default_type(soa_t));
			ClDataId did = CL_INVALID_ID;
			if (ClDataId *found = map_get(&p->gen->soa_field_sizes_ids, key)) {
				did = *found;
			} else {
				isize meta = 0;
				switch (soa_t->Struct.soa_kind) {
				case StructSoa_Fixed:                meta = 0; break;
				case StructSoa_FixedCapacityDynamic: meta = 1; break;
				case StructSoa_Slice:                meta = 1; break;
				case StructSoa_Dynamic:              meta = 3; break;
				default:                             meta = 0; break;
				}
				isize nf = soa_t->Struct.fields.count - meta;
				if (nf < 0) nf = 0;
				i64 *sizes = gb_alloc_array(temporary_allocator(), i64, gb_max(1, nf));
				for (isize k = 0; k < nf; k++) {
					Type *cft = base_type(soa_t->Struct.fields[k]->type);
					Type *elem_ft = nullptr;
					if (cft->kind == Type_Array) elem_ft = cft->Array.elem;
					else if (cft->kind == Type_MultiPointer) elem_ft = cft->MultiPointer.elem;
					else if (cft->kind == Type_Slice) elem_ft = cft->Slice.elem;
					else elem_ft = cft;
					sizes[k] = type_size_of(elem_ft);
				}
				did = cb_intern_rodata_blob(p->gen, sizes, gb_max(1, nf) * 8, 8, nullptr, 0, ".soafs.");
				map_set(&p->gen->soa_field_sizes_ids, key, did);
			}
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), res_t);
		}
		return cb_zero_value(p, res_t);
	}
	case BuiltinProc_soa_copy_from_slice: {
		if (args.count != 3) break;
		cbValue pv = cb_emit_expr(p, args[0]);
		ClValue soa_ptr = cb_as_scalar(p, pv);
		Type *soa_t = base_type(type_deref(pv.type));
		Type *elem_t = base_type(soa_t->Struct.soa_elem);
		cbValue off_v = cb_emit_expr(p, args[1], t_int);
		ClValue dst_off = cb_value_to_i64(p, off_v);
		cbValue src_s = cb_emit_expr(p, args[2]);
		ClValue src_ptr = src_s.scalars.vals[0];
		ClValue src_len = src_s.scalars.vals[1];
		i64 elem_sz = type_size_of(elem_t);

		ClVar iv = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, iv, cl_iconst(p->b, CL_I64, 0));
		ClBlock hdr = cl_block_new(p->b);
		ClBlock body = cl_block_new(p->b);
		ClBlock done = cl_block_new(p->b);
		cb_emit_jump(p, hdr);
		cb_start_block(p, hdr);
		ClValue i = cl_use_var(p->b, iv);
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_SLT, i, src_len), body, done);
		cb_start_block(p, body);
		ClValue se_ptr = cl_iadd(p->b, src_ptr, cl_imul(p->b, i, cl_iconst(p->b, CL_I64, elem_sz)));
		ClValue di = cl_iadd(p->b, dst_off, i);
		i32 col = 0;
		cb_soa_store_elem_rec(p, soa_t, soa_ptr, di, &col, se_ptr, elem_t);
		cl_def_var(p->b, iv, cl_iadd(p->b, i, cl_iconst(p->b, CL_I64, 1)));
		cb_emit_jump(p, hdr);
		cb_start_block(p, done);
		return cb_empty_value(res_t);
	}
	case BuiltinProc_soa_zip: {
		Type *soa_t = base_type(res_t);
		Type *elem_t = base_type(soa_t->Struct.soa_elem);
		isize ncols = soa_field_count(soa_t);
		i64 sz = gb_max(1, type_size_of(soa_t)), al = gb_max(1, type_align_of(soa_t));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		ClValue op = cl_stack_addr(p->b, CL_I64, slot, 0);
		cb_emit_memset_zero(p, op, sz, al);
		ClValue min_len = 0;
		bool has_min = false;
		for (isize i = 0; i < args.count; i++) {
			Ast *arg = args[i];
			isize fidx = i;
			Ast *val_expr = arg;
			if (arg->kind == Ast_FieldValue) {
				String fname = arg->FieldValue.field->Ident.token.string;
				val_expr = arg->FieldValue.value;
				if (elem_t->kind == Type_Struct) {
					Selection sel = lookup_field(elem_t, string_interner_insert(fname), false, true);
					if (sel.entity != nullptr && sel.index.count > 0) fidx = sel.index[0];
				}
			}
			cbValue sv = cb_emit_expr(p, val_expr);
			i32 col_start = soa_split_column_offset(elem_t, cast(i32)fidx);
			ClValue slen = 0;
			if (elem_t->kind == Type_Struct && is_soa_split_field(elem_t->Struct.fields[fidx])) {
				Type *sub_soa = base_type(sv.type);
				i32 sub_cols = cast(i32)soa_field_count(sub_soa);
				ClValue svp = cb_value_to_ptr(p, sv);
				for (i32 k = 0; k < sub_cols; k++) {
					ClValue cptr = cl_load(p->b, CL_I64, svp, cast(i32)type_offset_of(sub_soa, k), CL_MEM_NORMAL);
					cl_store(p->b, cptr, op, cast(i32)type_offset_of(soa_t, col_start + k), CL_MEM_NORMAL);
				}
				slen = cl_load(p->b, CL_I64, svp, cast(i32)type_offset_of(sub_soa, sub_cols), CL_MEM_NORMAL);
			} else {
				ClValue dptr = sv.scalars.vals[0];
				slen = sv.scalars.vals[1];
				cl_store(p->b, dptr, op, cast(i32)type_offset_of(soa_t, col_start), CL_MEM_NORMAL);
			}
			if (!has_min) { min_len = slen; has_min = true; }
			else min_len = cl_smin(p->b, min_len, slen);
		}
		if (has_min) {
			i64 loff = type_offset_of(soa_t, ncols);
			cl_store(p->b, min_len, op, cast(i32)loff, CL_MEM_NORMAL);
		}
		return cbValue{cbVal_Addr, res_t, {op}};
	}
	case BuiltinProc_soa_unzip: {
		if (args.count != 1) break;
		cbValue sv = cb_emit_expr(p, args[0]);
		Type *soa_t = base_type(sv.type);
		Type *elem_t = base_type(soa_t->Struct.soa_elem);
		isize nf = elem_t->kind == Type_Struct ? elem_t->Struct.fields.count : elem_t->Array.count;
		isize ncols = soa_field_count(soa_t);
		ClValue sp = cb_value_to_ptr(p, sv);
		ClValue slen = cl_load(p->b, CL_I64, sp, cast(i32)type_offset_of(soa_t, ncols), CL_MEM_NORMAL);
		Type *res_bt = base_type(res_t);
		i64 sz = gb_max(1, type_size_of(res_t)), al = gb_max(1, type_align_of(res_t));
		ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
		ClValue op = cl_stack_addr(p->b, CL_I64, slot, 0);
		i32 col = 0;
		for (isize k = 0; k < nf; k++) {
			i64 doff = (res_bt->kind == Type_Tuple) ? type_offset_of(res_bt, k) : 0;
			if (elem_t->kind == Type_Struct && is_soa_split_field(elem_t->Struct.fields[k])) {
				i32 sub = soa_split_column_count(elem_t->Struct.fields[k]->type);
				for (i32 j = 0; j < sub; j++) {
					ClValue fp = cl_load(p->b, CL_I64, sp, cast(i32)type_offset_of(soa_t, col + j), CL_MEM_NORMAL);
					cl_store(p->b, fp, op, cast(i32)(doff + j * 8), CL_MEM_NORMAL);
				}
				cl_store(p->b, slen, op, cast(i32)(doff + sub * 8), CL_MEM_NORMAL);
				col += sub;
			} else {
				ClValue fp = cl_load(p->b, CL_I64, sp, cast(i32)type_offset_of(soa_t, col), CL_MEM_NORMAL);
				cl_store(p->b, fp, op, cast(i32)doff, CL_MEM_NORMAL);
				cl_store(p->b, slen, op, cast(i32)(doff + 8), CL_MEM_NORMAL);
				col += 1;
			}
		}
		return cb_load_from_ptr(p, op, res_t);
	}
	case BuiltinProc_complex:
		if (args.count == 2) {
			Type *et = (base_type(res_t)->Basic.kind == Basic_complex64) ? t_f32 : t_f64;
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = res_t;
			out.scalars.count = 2;
			out.scalars.vals[0] = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], et), et));
			out.scalars.vals[1] = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], et), et));
			return out;
		}
		break;
	case BuiltinProc_real:
		if (args.count == 1) {
			cbValue av = cb_emit_expr(p, args[0]);
			Type *bt = base_type(av.type);
			return cb_scalar_value(is_type_quaternion(bt) ? av.scalars.vals[3] : av.scalars.vals[0], res_t);
		}
		break;
	case BuiltinProc_imag:
		if (args.count == 1) {
			cbValue av = cb_emit_expr(p, args[0]);
			Type *bt = base_type(av.type);
			return cb_scalar_value(is_type_quaternion(bt) ? av.scalars.vals[0] : av.scalars.vals[1], res_t);
		}
		break;
	case BuiltinProc_jmag:
		if (args.count == 1) return cb_scalar_value(cb_emit_expr(p, args[0]).scalars.vals[1], res_t);
		break;
	case BuiltinProc_kmag:
		if (args.count == 1) return cb_scalar_value(cb_emit_expr(p, args[0]).scalars.vals[2], res_t);
		break;
	case BuiltinProc_conj:
		if (args.count == 1) {
			cbValue av = cb_emit_expr(p, args[0]);
			Type *bt = base_type(av.type);
			cbValue out = av;
			out.has_src_ptr = false;
			if (is_type_quaternion(bt)) {
				out.scalars.vals[0] = cl_fneg(p->b, out.scalars.vals[0]);
				out.scalars.vals[1] = cl_fneg(p->b, out.scalars.vals[1]);
				out.scalars.vals[2] = cl_fneg(p->b, out.scalars.vals[2]);
			} else {
				out.scalars.vals[1] = cl_fneg(p->b, out.scalars.vals[1]);
			}
			return out;
		}
		break;
	case BuiltinProc_transpose:
		if (args.count == 1) {
			cbValue av = cb_emit_expr(p, args[0]);
			Type *mt = base_type(av.type);
			Type *rt = base_type(res_t);
			ClValue ap = cb_value_to_ptr(p, av);
			i64 sz = gb_max(1, type_size_of(rt)), al = gb_max(1, type_align_of(rt));
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
			ClValue op = cl_stack_addr(p->b, CL_I64, slot, 0);
			cb_emit_memset_zero(p, op, sz, al);
			for (i64 r = 0; r < mt->Matrix.row_count; r++) {
				for (i64 c = 0; c < mt->Matrix.column_count; c++) {
					cb_store_matrix_elem(p, op, rt, c, r, cb_emit_matrix_elem(p, ap, mt, r, c));
				}
			}
			return cbValue{cbVal_Addr, res_t, {op}};
		}
		break;
	case BuiltinProc_hadamard_product:
		if (args.count == 2) {
			cbValue av = cb_emit_expr(p, args[0]);
			cbValue bv = cb_emit_expr(p, args[1]);
			Type *mt = base_type(res_t);
			ClValue ap = cb_value_to_ptr(p, av), bp = cb_value_to_ptr(p, bv);
			i64 sz = gb_max(1, type_size_of(mt)), al = gb_max(1, type_align_of(mt));
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
			ClValue op = cl_stack_addr(p->b, CL_I64, slot, 0);
			cb_emit_memset_zero(p, op, sz, al);
			for (i64 r = 0; r < mt->Matrix.row_count; r++) {
				for (i64 c = 0; c < mt->Matrix.column_count; c++) {
					cbValue x = cb_emit_matrix_elem(p, ap, base_type(av.type), r, c);
					cbValue y = cb_emit_matrix_elem(p, bp, base_type(bv.type), r, c);
					cb_store_matrix_elem(p, op, mt, r, c, cb_emit_binary_op(p, Token_Mul, x, y, mt->Matrix.elem));
				}
			}
			return cbValue{cbVal_Addr, res_t, {op}};
		}
		break;
	case BuiltinProc_matrix_flatten:
		if (args.count == 1) {
			cbValue av = cb_emit_expr(p, args[0]);
			Type *mt = base_type(av.type);
			Type *et = mt->Matrix.elem;
			ClValue ap = cb_value_to_ptr(p, av);
			i64 sz = gb_max(1, type_size_of(res_t)), al = gb_max(1, type_align_of(res_t));
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
			ClValue op = cl_stack_addr(p->b, CL_I64, slot, 0);
			i64 esz = type_size_of(et);
			i64 idx = 0;
			for (i64 c = 0; c < mt->Matrix.column_count; c++) {
				for (i64 r = 0; r < mt->Matrix.row_count; r++) {
					cb_store_to_ptr(p, cl_iadd(p->b, op, cl_iconst(p->b, CL_I64, idx * esz)), cb_emit_matrix_elem(p, ap, mt, r, c), et);
					idx++;
				}
			}
			return cb_load_from_ptr(p, op, res_t);
		}
		break;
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
		return cb_empty_value(res_t);
	case BuiltinProc_alloca: {
		if (args.count == 2) {
			Ast *sz_ast = args[0];
			Ast *al_ast = args[1];
			bool const_sz = (sz_ast != nullptr && sz_ast->tav.mode == Addressing_Constant);
			bool const_al = (al_ast != nullptr && al_ast->tav.mode == Addressing_Constant);
			i64 const_al_val = const_al ? gb_max(1, exact_value_to_i64(al_ast->tav.value())) : 16;
			if (const_sz && const_al) {
				i64 sz = gb_max(1, exact_value_to_i64(sz_ast->tav.value()));
				ClValue ptr = cb_alloc_temp_ptr(p, sz, const_al_val);
				return cb_scalar_value(ptr, res_t);
			}
			// Dynamic alloca: push onto the procedure's intrusive free list so it lives until proc exit.
			if (!p->has_dyn_alloca) {
				cb_errorf(p->gen, "cranelift: internal error: dynamic alloca missed in pre-pass");
				return cb_zero_value(p, res_t);
			}
			ClValue zero64 = cl_iconst(p->b, CL_I64, 0);
			ClValue sz_val = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, sz_ast, t_int), t_int));
			ClValue sz_nonneg = cl_select(p->b, cl_icmp(p->b, CL_ICC_SGT, sz_val, zero64), sz_val, zero64);
			bool needs_overalign = !const_al || const_al_val > 16;
			ClValue al_val = 0;
			ClValue alloc_sz = 0;
			if (!needs_overalign) {
				alloc_sz = cl_iadd(p->b, sz_nonneg, cl_iconst(p->b, CL_I64, 16));
			} else {
				ClValue al_raw = const_al
					? cl_iconst(p->b, CL_I64, const_al_val)
					: cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, al_ast, t_int), t_int));
				ClValue one64 = cl_iconst(p->b, CL_I64, 1);
				al_val = cl_select(p->b, cl_icmp(p->b, CL_ICC_SGT, al_raw, one64), al_raw, one64);
				alloc_sz = cl_iadd(p->b, sz_nonneg, cl_iadd(p->b, al_val, cl_iconst(p->b, CL_I64, 8)));
			}
			u32 malloc_params[1] = {CL_I64};
			ClValue raw = cb_objc_call_runtime(p, "malloc", malloc_params, &alloc_sz, 1, CL_I64);
			ClValue is_nonnull = cl_icmp(p->b, CL_ICC_NE, raw, zero64);
			ClBlock push_blk = cl_block_new(p->b);
			ClBlock done_blk = cl_block_new(p->b);
			cb_emit_brif(p, is_nonnull, push_blk, done_blk);
			cb_start_block(p, push_blk);
			ClValue head_ptr = cl_stack_addr(p->b, CL_I64, p->alloca_head_slot, 0);
			ClValue prev = cl_load(p->b, CL_I64, head_ptr, 0, CL_MEM_NORMAL);
			cl_store(p->b, prev, raw, 0, CL_MEM_NORMAL);
			cl_store(p->b, raw, head_ptr, 0, CL_MEM_NORMAL);
			cb_emit_jump(p, done_blk);
			cb_start_block(p, done_blk);
			ClValue nonnull_ptr = 0;
			if (!needs_overalign) {
				nonnull_ptr = cl_iadd(p->b, raw, cl_iconst(p->b, CL_I64, 16));
			} else {
				ClValue al_m1 = cl_isub(p->b, al_val, cl_iconst(p->b, CL_I64, 1));
				ClValue base = cl_iadd(p->b, raw, cl_iconst(p->b, CL_I64, 8));
				nonnull_ptr = cl_band(p->b, cl_iadd(p->b, base, al_m1), cl_bnot(p->b, al_m1));
			}
			ClValue user_ptr = cl_select(p->b, is_nonnull, nonnull_ptr, zero64);
			return cb_scalar_value(user_ptr, res_t);
		}
		break;
	}
	case BuiltinProc_outer_product: {
		if (args.count == 2) {
			Type *mt = base_type(res_t);
			if (mt != nullptr && mt->kind == Type_Matrix) {
				i64 rows = mt->Matrix.row_count;
				i64 cols = mt->Matrix.column_count;
				Type *et = mt->Matrix.elem;
				i64 sz = gb_max(1, type_size_of(res_t));
				i64 al = gb_max(1, type_align_of(res_t));
				ClValue mptr = cb_alloc_temp_ptr(p, sz, al);
				cb_emit_memset_zero(p, mptr, sz, al);
				cbValue av = cb_emit_expr(p, args[0]);
				cbValue bv = cb_emit_expr(p, args[1]);
				ClValue aptr = cb_value_to_ptr(p, av);
				ClValue bptr = cb_value_to_ptr(p, bv);
				i64 esz = type_size_of(et);
				for (i64 c = 0; c < cols; c++) {
					cbValue bval = cb_load_from_ptr(p, c == 0 ? bptr : cl_iadd(p->b, bptr, cl_iconst(p->b, CL_I64, c * esz)), et);
					for (i64 r = 0; r < rows; r++) {
						cbValue aval = cb_load_from_ptr(p, r == 0 ? aptr : cl_iadd(p->b, aptr, cl_iconst(p->b, CL_I64, r * esz)), et);
						cbValue prod = cb_emit_binary_op(p, Token_Mul, aval, bval, et);
						cb_store_matrix_elem(p, mptr, mt, r, c, prod);
					}
				}
				return cbValue{cbVal_Addr, res_t, {mptr}};
			}
		}
		break;
	}
	case BuiltinProc_prefetch_read_instruction:
	case BuiltinProc_prefetch_read_data:
	case BuiltinProc_prefetch_write_instruction:
	case BuiltinProc_prefetch_write_data:
		return cb_empty_value(res_t);
	case BuiltinProc_sqrt:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			cbValue xv = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			if (bt->kind != Type_SimdVector) {
				return cb_scalar_value(cb_emit_sqrt_scalar(p, vt, cb_as_scalar(p, xv)), vt);
			}
			Type *et = bt->SimdVector.elem;
			i64 lanes = bt->SimdVector.count;
			u32 vcl = cb_scalar_cl_type(vt);
			if (vcl == CL_F32X4 || vcl == CL_F64X2) {
				return cb_scalar_value(cl_sqrt(p->b, cb_as_scalar(p, xv)), vt);
			}
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue xptr = cb_value_to_ptr(p, xv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				i32 off = cast(i32)(i * esz);
				ClValue lx = cl_load(p->b, ecl, xptr, off, CL_MEM_NORMAL);
				cl_store(p->b, cb_emit_sqrt_scalar(p, et, lx), rptr, off, CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_fused_mul_add:
		if (args.count == 3) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			cbValue cv = cb_emit_convert(p, cb_emit_expr(p, args[2], vt), vt);
			if (bt->kind != Type_SimdVector) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				ClValue c = cb_as_scalar(p, cv);
				return cb_scalar_value(cb_emit_fma_scalar(p, vt, a, b, c), vt);
			}
			Type *et = bt->SimdVector.elem;
			i64 lanes = bt->SimdVector.count;
			u32 vcl = cb_scalar_cl_type(vt);
			if (vcl == CL_F32X4 || vcl == CL_F64X2) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				ClValue c = cb_as_scalar(p, cv);
				if (build_context.metrics.arch == TargetArch_arm64) {
					return cb_scalar_value(cl_fma(p->b, a, b, c), vt);
				}
				ClValue out = cb_zero_cl_value(p, vcl);
				for (i64 i = 0; i < lanes; i++) {
					ClValue la = cl_extractlane(p->b, a, cast(u8)i);
					ClValue lb = cl_extractlane(p->b, b, cast(u8)i);
					ClValue lc = cl_extractlane(p->b, c, cast(u8)i);
					out = cl_insertlane(p->b, out, cl_fma(p->b, la, lb, lc), cast(u8)i);
				}
				return cb_scalar_value(out, vt);
			}
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			ClValue cptr = cb_value_to_ptr(p, cv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				i32 off = cast(i32)(i * esz);
				ClValue la = cl_load(p->b, ecl, aptr, off, CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, ecl, bptr, off, CL_MEM_NORMAL);
				ClValue lc = cl_load(p->b, ecl, cptr, off, CL_MEM_NORMAL);
				cl_store(p->b, cb_emit_fma_scalar(p, et, la, lb, lc), rptr, off, CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_count_ones:
	case BuiltinProc_count_zeros:
	case BuiltinProc_count_leading_zeros:
	case BuiltinProc_count_trailing_zeros:
	case BuiltinProc_reverse_bits:
	case BuiltinProc_byte_swap:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			if (bt->kind != Type_SimdVector) {
				u32 cl = cb_scalar_cl_type(vt);
				return cb_scalar_value(cb_emit_unary_bit_scalar(p, id, cl, cb_as_scalar(p, av)), vt);
			}
			Type *et = bt->SimdVector.elem;
			i64 lanes = bt->SimdVector.count;
			u32 vcl = cb_scalar_cl_type(vt);
			u32 ecl = cb_scalar_cl_type(et);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue out = cb_zero_cl_value(p, vcl);
				for (i64 i = 0; i < lanes; i++) {
					ClValue la = cl_extractlane(p->b, a, cast(u8)i);
					ClValue lr = cb_emit_unary_bit_scalar(p, id, ecl, la);
					out = cl_insertlane(p->b, out, lr, cast(u8)i);
				}
				return cb_scalar_value(out, vt);
			}
			i64 esz = gb_max(1, type_size_of(et));
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				i32 off = cast(i32)(i * esz);
				ClValue la = cl_load(p->b, ecl, aptr, off, CL_MEM_NORMAL);
				cl_store(p->b, cb_emit_unary_bit_scalar(p, id, ecl, la), rptr, off, CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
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
				ClValue q = cb_emit_int_divrem(p, res, a, is_sig, false);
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
			bool is_add = (id == BuiltinProc_saturating_add);
			ClValue a = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t));
			ClValue b = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], res_t), res_t));
			return cb_scalar_value(cb_emit_sat_int_scalar(p, cl, is_sig, is_add, a, b), res_t);
		}
		break;
	case BuiltinProc_mem_copy:
	case BuiltinProc_mem_copy_non_overlapping:
		if (args.count == 3) {
			ClValue dst = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			ClValue src = cb_as_scalar(p, cb_emit_expr(p, args[1]));
			cbValue lv = cb_emit_expr(p, args[2], t_int);
			ClValue len = cb_value_to_i64(p, lv);
			cl_call_memcpy(p->b, p->gen->mod, dst, src, len, 1, 1);
			return cb_empty_value(res_t);
		}
		break;
	case BuiltinProc_mem_zero:
	case BuiltinProc_mem_zero_volatile:
		if (args.count == 2) {
			ClValue dst = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			cbValue lv = cb_emit_expr(p, args[1], t_int);
			ClValue len = cb_value_to_i64(p, lv);
			cl_call_memset(p->b, p->gen->mod, dst, cl_iconst(p->b, CL_I8, 0), len, 1);
			return cb_empty_value(res_t);
		}
		break;
	case BuiltinProc_expand_values:
		if (args.count == 1) {
			cbValue val = cb_emit_expr(p, args[0]);
			if (val.kind == cbVal_Addr) {
				return cb_load_from_ptr(p, val.addr, res_t);
			}
			val.type = res_t;
			return val;
		}
		break;
	case BuiltinProc_ptr_offset:
		if (args.count == 2) {
			cbValue pv = cb_emit_expr(p, args[0]);
			cbValue iv = cb_emit_expr(p, args[1], t_int);
			Type *bt = base_type(pv.type);
			Type *et = bt->kind == Type_MultiPointer ? bt->MultiPointer.elem : (bt->kind == Type_Pointer ? bt->Pointer.elem : t_u8);
			i64 esz = gb_max(1, type_size_of(et));
			ClValue idx = cb_value_to_i64(p, iv);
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
	case BuiltinProc_assume:
		return cb_empty_value(res_t);
	case BuiltinProc_expect:
	case BuiltinProc_likely:
	case BuiltinProc_unlikely:
		if (args.count >= 1) return cb_emit_expr(p, args[0], res_t);
		break;
	case BuiltinProc_atomic_thread_fence:
	case BuiltinProc_atomic_signal_fence:
		cl_fence(p->b);
		return cb_empty_value(res_t);
	case BuiltinProc_read_cycle_counter: {
		char const *fn = (build_context.metrics.arch == TargetArch_amd64) ? "cl_x86_rdtsc" : "mach_absolute_time";
		ClSig *sig = cl_sig_new(p->gen->default_cc);
		cl_sig_add_return(sig, CL_I64);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(p->gen->mod, fn, CL_LINKAGE_IMPORT, sig, &err);
		cl_sig_free(sig);
		if (fid == CL_INVALID_ID) {
			cb_report_error("cl_declare_func(read_cycle_counter) failed", err);
			return cb_scalar_value(cl_iconst(p->b, CL_I64, 0), res_t);
		}
		ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
		ClValue out = 0;
		cl_call(p->b, fref, nullptr, 0, &out, 1);
		return cb_scalar_value(out, res_t);
	}
	case BuiltinProc_read_cycle_counter_frequency:
		return cb_scalar_value(cl_iconst(p->b, CL_I64, build_context.metrics.arch == TargetArch_amd64 ? 0 : 24000000), res_t);
	case BuiltinProc_x86_cpuid: {
		if (args.count < 2) break;
		ClValue ax = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], t_u32), t_u32));
		ClValue cx = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], t_u32), t_u32));
		ClStackSlot out_slot = cl_create_stack_slot(p->b, 16, 2);
		ClValue out_ptr = cl_stack_addr(p->b, CL_I64, out_slot, 0);
		ClSig *sig = cl_sig_new(p->gen->default_cc);
		cl_sig_add_param(sig, CL_I32, CL_PURPOSE_NORMAL);
		cl_sig_add_param(sig, CL_I32, CL_PURPOSE_NORMAL);
		cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(p->gen->mod, "cl_x86_cpuid", CL_LINKAGE_IMPORT, sig, &err);
		cl_sig_free(sig);
		if (fid != CL_INVALID_ID) {
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			ClValue cargs[3] = {ax, cx, out_ptr};
			cl_call(p->b, fref, cargs, 3, nullptr, 0);
		}
		return cb_load_from_ptr(p, out_ptr, res_t);
	}
	case BuiltinProc_x86_xgetbv: {
		if (args.count < 1) break;
		ClValue cx = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], t_u32), t_u32));
		ClSig *sig = cl_sig_new(p->gen->default_cc);
		cl_sig_add_param(sig, CL_I32, CL_PURPOSE_NORMAL);
		cl_sig_add_return(sig, CL_I64);
		char *err = nullptr;
		ClFuncId fid = cl_declare_func(p->gen->mod, "cl_x86_xgetbv", CL_LINKAGE_IMPORT, sig, &err);
		cl_sig_free(sig);
		ClValue val64 = cl_iconst(p->b, CL_I64, 0);
		if (fid != CL_INVALID_ID) {
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			cl_call(p->b, fref, &cx, 1, &val64, 1);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = res_t;
		out.scalars.count = 2;
		out.scalars.vals[0] = cl_ireduce(p->b, CL_I32, val64);
		out.scalars.vals[1] = cl_ireduce(p->b, CL_I32, cl_ushr(p->b, val64, cl_iconst(p->b, CL_I32, 32)));
		return out;
	}
	case BuiltinProc_syscall: {
		if (args.count < 1) break;
		if (build_context.metrics.os == TargetOs_linux && build_context.metrics.arch == TargetArch_amd64) {
			if (args.count > 7) break;
			ClValue cargs[7] = {};
			for (isize i = 0; i < 7; i++) {
				if (i < args.count) {
					cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[i], t_uintptr), t_uintptr);
					if (p->block_terminated) return cb_empty_value(res_t);
					ClValue sv = cb_as_scalar(p, av);
					u32 acl = cl_value_type(p->b, sv);
					cargs[i] = (acl != CL_VOID) ? cb_coerce_int(p, sv, acl, CL_I64, false) : cl_iconst(p->b, CL_I64, 0);
				} else {
					cargs[i] = cl_iconst(p->b, CL_I64, 0);
				}
			}
			ClSig *sig = cl_sig_new(p->gen->default_cc);
			for (isize i = 0; i < 7; i++) {
				cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
			}
			cl_sig_add_return(sig, CL_I64);
			char *err = nullptr;
			ClFuncId fid = cl_declare_func(p->gen->mod, "cl_linux_x64_syscall", CL_LINKAGE_IMPORT, sig, &err);
			cl_sig_free(sig);
			if (fid == CL_INVALID_ID) {
				cb_report_error("cl_declare_func(cl_linux_x64_syscall) failed", err);
				p->gen->had_error = true;
				return cb_scalar_value(cl_iconst(p->b, CL_I64, -1), res_t);
			}
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			ClValue res = cl_iconst(p->b, CL_I64, -1);
			cl_call(p->b, fref, cargs, 7, &res, 1);
			u32 r_cl = cb_scalar_cl_type(res_t);
			if (r_cl != CL_VOID && r_cl != CL_I64) res = cb_coerce_int(p, res, CL_I64, r_cl, cb_is_signed_type(res_t));
			return cb_scalar_value(res, res_t);
		}
		if (cb_is_darwin_arm64()) {
			// Declare libSystem syscall(int number, ...) with a fixed base sig and call indirectly
			// using Apple ARM64 padded vararg convention so different arg counts never clash.
			ClSig *base_sig = cl_sig_new(p->gen->default_cc);
			cl_sig_add_param(base_sig, CL_I32, CL_PURPOSE_NORMAL);
			cl_sig_add_return(base_sig, CL_I64);
			char *err = nullptr;
			ClFuncId fid = cl_declare_func(p->gen->mod, "syscall", CL_LINKAGE_IMPORT, base_sig, &err);
			cl_sig_free(base_sig);
			if (fid == CL_INVALID_ID) {
				cb_report_error("cl_declare_func(syscall) failed", err);
				return cb_scalar_value(cl_iconst(p->b, CL_I64, -1), res_t);
			}
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			ClValue fn_ptr = cl_func_addr(p->b, CL_I64, fref);

			cbValue nv = cb_emit_expr(p, args[0], t_uintptr);
			ClValue n64 = cb_coerce_int(p, cb_as_scalar(p, nv), cb_scalar_cl_type(nv.type), CL_I64, false);
			ClValue num_i32 = cl_ireduce(p->b, CL_I32, cl_band(p->b, n64, cl_iconst(p->b, CL_I64, 0xFFFFFF)));

			ClSig *csig = cl_sig_new(p->gen->default_cc);
			cl_sig_add_param(csig, CL_I32, CL_PURPOSE_NORMAL);
			cl_sig_add_return(csig, CL_I64);
			Array<ClValue> call_args = {};
			array_init(&call_args, temporary_allocator());
			array_add(&call_args, num_i32);

			if (args.count > 1) {
				for (isize g = 1; g < 8; g++) {
					cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
					array_add(&call_args, cl_iconst(p->b, CL_I64, 0));
				}
				for (isize f = 0; f < 8; f++) {
					cl_sig_add_param(csig, CL_F64, CL_PURPOSE_NORMAL);
					array_add(&call_args, cl_f64const(p->b, 0.0));
				}
				for (isize i = 1; i < args.count; i++) {
					cbValue av = cb_emit_expr(p, args[i], t_uintptr);
					u32 acl = cl_value_type(p->b, cb_as_scalar(p, av));
					ClValue v64 = (acl != CL_VOID) ? cb_coerce_int(p, cb_as_scalar(p, av), acl, CL_I64, false) : cl_iconst(p->b, CL_I64, 0);
					cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
					array_add(&call_args, v64);
				}
			}

			ClSigRef sig_ref = cl_import_sig(p->func, csig);
			cl_sig_free(csig);
			ClValue res = cl_iconst(p->b, CL_I64, -1);
			cl_call_indirect(p->b, sig_ref, fn_ptr, call_args.data, cast(size_t)call_args.count, &res, 1);
			u32 r_cl = cb_scalar_cl_type(res_t);
			if (r_cl != CL_VOID && r_cl != CL_I64) res = cb_coerce_int(p, res, CL_I64, r_cl, cb_is_signed_type(res_t));
			return cb_scalar_value(res, res_t);
		}
		cb_errorf(p->gen, "cranelift: syscall is unsupported on this target");
		return cb_scalar_value(cl_iconst(p->b, CL_I64, -1), res_t);
	}
	case BuiltinProc_atomic_load:
	case BuiltinProc_atomic_load_explicit:
		if (args.count >= 1) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			u32 int_cl = cb_atomic_int_cl_type(res_t, nullptr);
			ClValue raw = cl_atomic_load(p->b, int_cl, ptr, CL_MEM_NORMAL);
			return cb_from_atomic_int(p, raw, res_t, int_cl);
		}
		break;
	case BuiltinProc_atomic_store:
	case BuiltinProc_atomic_store_explicit:
		if (args.count >= 2) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			Type *pt = args[0]->tav.type != nullptr ? base_type(args[0]->tav.type) : nullptr;
			Type *vt = (pt != nullptr && pt->kind == Type_Pointer) ? pt->Pointer.elem : args[1]->tav.type;
			cbValue val = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			u32 int_cl = cb_atomic_int_cl_type(vt, nullptr);
			ClValue raw = cb_to_atomic_int(p, val, vt, int_cl);
			cl_atomic_store(p->b, raw, ptr, CL_MEM_NORMAL);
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
			u32 scl = CL_VOID;
			u32 int_cl = cb_atomic_int_cl_type(res_t, &scl);
			if ((scl == CL_F32 || scl == CL_F64) && (op == CL_ATOMIC_ADD || op == CL_ATOMIC_SUB)) {
				ClValue rhs_f = cb_as_scalar(p, val);
				ClValue init_i = cl_atomic_load(p->b, int_cl, ptr, CL_MEM_NORMAL);
				ClVar cur_var = cl_declare_var(p->b, int_cl);
				ClVar prev_var = cl_declare_var(p->b, int_cl);
				cl_def_var(p->b, cur_var, init_i);
				ClBlock loop_blk = cl_block_new(p->b);
				ClBlock done_blk = cl_block_new(p->b);
				cb_emit_jump(p, loop_blk);
				cb_start_block(p, loop_blk);
				ClValue cur_i = cl_use_var(p->b, cur_var);
				ClValue cur_f = cl_bitcast(p->b, scl, cur_i);
				ClValue next_f = (op == CL_ATOMIC_ADD) ? cl_fadd(p->b, cur_f, rhs_f) : cl_fsub(p->b, cur_f, rhs_f);
				ClValue next_i = cl_bitcast(p->b, int_cl, next_f);
				ClValue prev_i = cl_atomic_cas(p->b, ptr, cur_i, next_i, CL_MEM_NORMAL);
				cl_def_var(p->b, prev_var, prev_i);
				cl_def_var(p->b, cur_var, prev_i);
				ClValue eq = cl_icmp(p->b, CL_ICC_EQ, prev_i, cur_i);
				cb_emit_brif(p, eq, done_blk, loop_blk);
				cb_start_block(p, done_blk);
				return cb_scalar_value(cl_bitcast(p->b, scl, cl_use_var(p->b, prev_var)), res_t);
			}
			ClValue iv = cb_to_atomic_int(p, val, res_t, int_cl);
			ClValue raw = cl_atomic_rmw(p->b, int_cl, op, ptr, iv, CL_MEM_NORMAL);
			return cb_from_atomic_int(p, raw, res_t, int_cl);
		}
		break;
	case BuiltinProc_atomic_compare_exchange_strong:
	case BuiltinProc_atomic_compare_exchange_strong_explicit:
	case BuiltinProc_atomic_compare_exchange_weak:
	case BuiltinProc_atomic_compare_exchange_weak_explicit:
		if (args.count >= 3) {
			ClValue ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
			Type *pt = args[0]->tav.type != nullptr ? base_type(args[0]->tav.type) : nullptr;
			Type *vt = (pt != nullptr && pt->kind == Type_Pointer) ? pt->Pointer.elem : args[1]->tav.type;
			u32 int_cl = cb_atomic_int_cl_type(vt, nullptr);
			ClValue exp_i = cb_to_atomic_int(p, cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt), vt, int_cl);
			ClValue des_i = cb_to_atomic_int(p, cb_emit_convert(p, cb_emit_expr(p, args[2], vt), vt), vt, int_cl);
			ClValue old_i = cl_atomic_cas(p->b, ptr, exp_i, des_i, CL_MEM_NORMAL);
			ClValue ok = cl_icmp(p->b, CL_ICC_EQ, old_i, exp_i);
			cbValue old_val = cb_from_atomic_int(p, old_i, vt, int_cl);
			if (old_val.kind == cbVal_Scalar) {
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = res_t;
				out.scalars.count = 2;
				out.scalars.vals[0] = old_val.scalar;
				out.scalars.vals[1] = ok;
				return out;
			}
			i64 rsz = gb_max(1, type_size_of(res_t));
			i64 ral = gb_max(1, type_align_of(res_t));
			ClValue out_ptr = cb_alloc_temp_ptr(p, rsz, ral);
			cb_emit_memset_zero(p, out_ptr, rsz, ral);
			i64 off0 = type_offset_of(res_t, 0);
			i64 off1 = type_offset_of(res_t, 1);
			cb_store_to_ptr(p, off0 == 0 ? out_ptr : cl_iadd(p->b, out_ptr, cl_iconst(p->b, CL_I64, off0)), old_val, vt);
			cl_store(p->b, ok, off1 == 0 ? out_ptr : cl_iadd(p->b, out_ptr, cl_iconst(p->b, CL_I64, off1)), 0, CL_MEM_NORMAL);
			return cbValue{cbVal_Addr, res_t, {out_ptr}};
		}
		break;
	case BuiltinProc_simd_saturating_add:
	case BuiltinProc_simd_saturating_sub:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 esz = gb_max(1, type_size_of(et));
			bool is_sig = cb_is_signed_type(et);
			bool is_add = (id == BuiltinProc_simd_saturating_add);
			u32 vcl = cb_scalar_cl_type(vt);
			u32 ecl = cb_scalar_cl_type(et);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				return cb_scalar_value(cb_emit_sat_int_vec(p, vcl, ecl, esz * 8, is_sig, is_add, a, b), vt);
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				i32 off = cast(i32)(i * esz);
				ClValue la = cl_load(p->b, ecl, aptr, off, CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, ecl, bptr, off, CL_MEM_NORMAL);
				cl_store(p->b, cb_emit_sat_int_scalar(p, ecl, is_sig, is_add, la, lb), rptr, off, CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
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
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				if (id == BuiltinProc_simd_add) return cb_scalar_value(is_flt ? cl_fadd(p->b, a, b) : cl_iadd(p->b, a, b), vt);
				if (id == BuiltinProc_simd_sub) return cb_scalar_value(is_flt ? cl_fsub(p->b, a, b) : cl_isub(p->b, a, b), vt);
				if (id == BuiltinProc_simd_mul) return cb_scalar_value(is_flt ? cl_fmul(p->b, a, b) : cl_imul(p->b, a, b), vt);
				if (is_flt) return cb_scalar_value(cl_fdiv(p->b, a, b), vt);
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
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, ecl, bptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lr = la;
				if (id == BuiltinProc_simd_add) lr = is_flt ? cl_fadd(p->b, la, lb) : cl_iadd(p->b, la, lb);
				else if (id == BuiltinProc_simd_sub) lr = is_flt ? cl_fsub(p->b, la, lb) : cl_isub(p->b, la, lb);
				else if (id == BuiltinProc_simd_mul) lr = is_flt ? cl_fmul(p->b, la, lb) : cl_imul(p->b, la, lb);
				else lr = is_flt ? cl_fdiv(p->b, la, lb) : (is_sig ? cl_sdiv(p->b, la, lb) : cl_udiv(p->b, la, lb));
				cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_bit_and:
	case BuiltinProc_simd_bit_or:
	case BuiltinProc_simd_bit_xor:
	case BuiltinProc_simd_bit_and_not:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				if (id == BuiltinProc_simd_bit_and) return cb_scalar_value(cl_band(p->b, a, b), vt);
				if (id == BuiltinProc_simd_bit_or)  return cb_scalar_value(cl_bor(p->b, a, b), vt);
				if (id == BuiltinProc_simd_bit_xor) return cb_scalar_value(cl_bxor(p->b, a, b), vt);
				return cb_scalar_value(cl_band(p->b, a, cl_bnot(p->b, b)), vt);
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, ecl, bptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lr = (id == BuiltinProc_simd_bit_and) ? cl_band(p->b, la, lb)
				           : (id == BuiltinProc_simd_bit_or)  ? cl_bor(p->b, la, lb)
				           : (id == BuiltinProc_simd_bit_xor) ? cl_bxor(p->b, la, lb)
				           : cl_band(p->b, la, cl_bnot(p->b, lb));
				cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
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
			cbValue av_v = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);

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
				ClValue a = cb_as_scalar(p, av_v);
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
			cbValue bv_m = cb_emit_expr(p, args[1]);
			Type *b_t = bv_m.type != nullptr ? bv_m.type : args[1]->tav.type;
			u32 bvcl = cb_scalar_cl_type(b_t);
			if (vcl != CL_VOID && bvcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av_v);
				ClValue b = cb_as_scalar(p, bv_m);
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
			Type *b_et = (b_t && base_type(b_t)->kind == Type_SimdVector) ? base_type(b_t)->SimdVector.elem : et;
			i64 b_esz = gb_max(1, type_size_of(b_et));
			u32 b_ecl = cb_scalar_cl_type(b_et);
			i64 esz = gb_max(1, type_size_of(et));
			ClValue aptr = cb_value_to_ptr(p, av_v);
			ClValue bptr = cb_value_to_ptr(p, bv_m);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, b_ecl, bptr, cast(i32)(i * b_esz), CL_MEM_NORMAL);
				if (is_masked) {
					ClValue sh = cl_band(p->b, lb, cl_iconst(p->b, b_ecl, lane_bits - 1));
					ClValue lr = is_shl ? cl_ishl(p->b, la, sh) : (is_sig ? cl_sshr(p->b, la, sh) : cl_ushr(p->b, la, sh));
					cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				} else {
					ClValue oob = cl_icmp(p->b, CL_ICC_UGE, lb, cl_iconst(p->b, b_ecl, lane_bits));
					ClValue clamped = cl_select(p->b, oob, cl_iconst(p->b, b_ecl, is_sig && !is_shl ? lane_bits - 1 : 0), lb);
					ClValue shifted = is_shl ? cl_ishl(p->b, la, clamped) : (is_sig ? cl_sshr(p->b, la, clamped) : cl_ushr(p->b, la, clamped));
					ClValue lr = (!is_shl && is_sig) ? shifted : cl_select(p->b, oob, cl_iconst(p->b, ecl, 0), shifted);
					cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				}
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_min:
	case BuiltinProc_simd_max:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				if (cb_is_float_type(et)) return cb_scalar_value(id == BuiltinProc_simd_min ? cl_fmin(p->b, a, b) : cl_fmax(p->b, a, b), vt);
				if (cb_is_signed_type(et)) return cb_scalar_value(id == BuiltinProc_simd_min ? cl_smin(p->b, a, b) : cl_smax(p->b, a, b), vt);
				return cb_scalar_value(id == BuiltinProc_simd_min ? cl_umin(p->b, a, b) : cl_umax(p->b, a, b), vt);
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, ecl, bptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lr = is_flt ? (id == BuiltinProc_simd_min ? cl_fmin(p->b, la, lb) : cl_fmax(p->b, la, lb))
				           : is_sig ? (id == BuiltinProc_simd_min ? cl_smin(p->b, la, lb) : cl_smax(p->b, la, lb))
				           : (id == BuiltinProc_simd_min ? cl_umin(p->b, la, lb) : cl_umax(p->b, la, lb));
				cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_neg:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				return cb_scalar_value(cb_is_float_type(et) ? cl_fneg(p->b, a) : cl_ineg(p->b, a), vt);
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			bool is_flt = cb_is_float_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				cl_store(p->b, is_flt ? cl_fneg(p->b, la) : cl_ineg(p->b, la), rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_abs:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			if (!is_flt && !is_sig) {
				return av;
			}
			u32 vcl = cb_scalar_cl_type(vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				return cb_scalar_value(is_flt ? cl_fabs(p->b, a) : cl_iabs(p->b, a), vt);
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				cl_store(p->b, is_flt ? cl_fabs(p->b, la) : cl_iabs(p->b, la), rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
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
			u32 vcl = cb_scalar_cl_type(at);
			cbValue av = cb_emit_expr(p, args[0], at);
			cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], at), at);
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			u32 fcc = CL_FCC_EQ;
			u32 icc = CL_ICC_EQ;
			switch (id) {
			case BuiltinProc_simd_lanes_eq: fcc = CL_FCC_EQ; icc = CL_ICC_EQ; break;
			case BuiltinProc_simd_lanes_ne: fcc = CL_FCC_NE; icc = CL_ICC_NE; break;
			case BuiltinProc_simd_lanes_lt: fcc = CL_FCC_LT; icc = is_sig ? CL_ICC_SLT : CL_ICC_ULT; break;
			case BuiltinProc_simd_lanes_le: fcc = CL_FCC_LE; icc = is_sig ? CL_ICC_SLE : CL_ICC_ULE; break;
			case BuiltinProc_simd_lanes_gt: fcc = CL_FCC_GT; icc = is_sig ? CL_ICC_SGT : CL_ICC_UGT; break;
			case BuiltinProc_simd_lanes_ge: fcc = CL_FCC_GE; icc = is_sig ? CL_ICC_SGE : CL_ICC_UGE; break;
			}
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue b = cb_as_scalar(p, bv);
				return cb_scalar_value(is_flt ? cl_fcmp(p->b, fcc, a, b) : cl_icmp(p->b, icc, a, b), res_t);
			}
			Type *rbt = base_type(res_t);
			Type *ret_et = (rbt && rbt->kind == Type_SimdVector) ? rbt->SimdVector.elem : et;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 esz = gb_max(1, type_size_of(et));
			i64 res_esz = gb_max(1, type_size_of(ret_et));
			u32 ecl = cb_scalar_cl_type(et);
			u32 res_ecl = cb_scalar_cl_type(ret_et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lb = cl_load(p->b, ecl, bptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue cmp = is_flt ? cl_fcmp(p->b, fcc, la, lb) : cl_icmp(p->b, icc, la, lb);
				ClValue mask = cl_select(p->b, cmp, cl_iconst(p->b, res_ecl, -1), cl_iconst(p->b, res_ecl, 0));
				cl_store(p->b, mask, rptr, cast(i32)(i * res_esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, res_t);
		}
		break;
	case BuiltinProc___entry_point: {
		Entity *ep = p->gen->info->entry_point;
		if (ep != nullptr && ep->kind == Entity_Procedure) {
			ClFuncRef ep_ref = cb_import_proc(p, ep);
			cbProcSig *esig = *map_get(&p->gen->proc_sigs, ep);
			if (esig->has_context) {
				ClValue cptr = p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0);
				cl_call(p->b, ep_ref, &cptr, 1, nullptr, 0);
			} else {
				cl_call(p->b, ep_ref, nullptr, 0, nullptr, 0);
			}
		}
		return cb_empty_value(res_t);
	}
	case BuiltinProc_simd_select:
		if (args.count == 3) {
			Type *vt = res_t != nullptr ? res_t : args[1]->tav.type;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue cv = cb_emit_expr(p, args[0]);
			cbValue tv = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			cbValue fv = cb_emit_convert(p, cb_emit_expr(p, args[2], vt), vt);
			Type *ct = cv.type != nullptr ? cv.type : args[0]->tav.type;
			u32 cvcl = cb_scalar_cl_type(ct);
			if (vcl != CL_VOID && cvcl != CL_VOID) {
				u32 int_vcl = cb_scalar_cl_type(alloc_type_simd_vector(base_type(vt)->SimdVector.count,
					type_size_of(base_type(vt)->SimdVector.elem) == 1 ? t_u8 :
					type_size_of(base_type(vt)->SimdVector.elem) == 2 ? t_u16 :
					type_size_of(base_type(vt)->SimdVector.elem) == 4 ? t_u32 : t_u64));
				// Only use the 128-bit vector bitselect path when the condition vector has matching
				// lane width (and therefore 128-bit Cranelift vector type); narrower/wider masks like
				// #simd[4]bool or #simd[4]u8 fall through to the lane-wise path below.
				if (cvcl == int_vcl) {
					ClValue cond = cb_as_scalar(p, cv);
					ClValue tval = cb_as_scalar(p, tv);
					ClValue fval = cb_as_scalar(p, fv);
					u32 t_cl = cl_value_type(p->b, tval);
					u32 c_cl = cl_value_type(p->b, cond);
					if (c_cl != int_vcl) cond = cl_raw_bitcast(p->b, int_vcl, cond);
					ClValue mask = cl_icmp(p->b, CL_ICC_NE, cond, cb_zero_cl_value(p, int_vcl));
					if (cl_value_type(p->b, mask) != t_cl) mask = cl_raw_bitcast(p->b, t_cl, mask);
					return cb_scalar_value(cl_bitselect(p->b, mask, tval, fval), res_t);
				}
			}
			Type *bt = base_type(vt);
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			Type *cet = (ct && base_type(ct)->kind == Type_SimdVector) ? base_type(ct)->SimdVector.elem : et;
			i64 esz = gb_max(1, type_size_of(et));
			i64 cesz = gb_max(1, type_size_of(cet));
			u32 ecl = cb_scalar_cl_type(et);
			u32 cecl = cb_scalar_cl_type(cet);
			ClValue cptr = cb_value_to_ptr(p, cv);
			ClValue tptr = cb_value_to_ptr(p, tv);
			ClValue fptr = cb_value_to_ptr(p, fv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue lc = cl_load(p->b, cecl, cptr, cast(i32)(i * cesz), CL_MEM_NORMAL);
				ClValue lt = cl_load(p->b, ecl, tptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lf = cl_load(p->b, ecl, fptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue nz = cl_icmp(p->b, CL_ICC_NE, lc, cb_zero_cl_value(p, cecl));
				cl_store(p->b, cl_select(p->b, nz, lt, lf), rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, res_t);
		}
		break;
	case BuiltinProc_simd_indices: {
		Type *vt = res_t != nullptr ? res_t : (args.count > 0 ? args[0]->tav.type : nullptr);
		Type *bt = base_type(vt);
		if (bt == nullptr || bt->kind != Type_SimdVector) {
			return cb_zero_value(p, vt);
		}
		i64 lanes = bt->SimdVector.count;
		Type *et = bt->SimdVector.elem;
		i64 esz = gb_max(1, type_size_of(et));
		bool is_f16_elem = is_type_float(et) && type_size_of(et) == 2;
		ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
		for (i64 i = 0; i < lanes; i++) {
			cbValue lane_v = is_f16_elem
				? cb_emit_convert(p, cb_scalar_value(cl_f32const(p->b, cast(f32)i), t_f32), et)
				: cb_emit_const_value(p, exact_value_i64(i), et);
			ClValue dst = (i == 0) ? rptr : cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, i * esz));
			cb_store_to_ptr(p, dst, lane_v, et);
		}
		return cb_load_from_ptr(p, rptr, vt);
	}
	case BuiltinProc_simd_interleave:
		if (args.count >= 1) {
			Type *out_t = base_type(res_t);
			Type *in_t = base_type(args[0]->tav.type);
			if (out_t != nullptr && out_t->kind == Type_SimdVector && in_t != nullptr && in_t->kind == Type_SimdVector) {
				i64 n_vecs = args.count;
				i64 in_lanes = in_t->SimdVector.count;
				Type *elem_t = out_t->SimdVector.elem;
				i64 esz = gb_max(1, type_size_of(elem_t));
				i64 out_sz = gb_max(1, type_size_of(out_t));
				i64 out_al = gb_max(1, type_align_of(out_t));
				ClValue out_ptr = cb_alloc_temp_ptr(p, out_sz, out_al);
				for (i64 k = 0; k < n_vecs; k++) {
					cbValue kv = cb_emit_expr(p, args[k], in_t);
					ClValue kptr = cb_value_to_ptr(p, kv);
					for (i64 i = 0; i < in_lanes; i++) {
						cbValue lv = cb_load_from_ptr(p, i == 0 ? kptr : cl_iadd(p->b, kptr, cl_iconst(p->b, CL_I64, i * esz)), elem_t);
						i64 dst_lane = i * n_vecs + k;
						cb_store_to_ptr(p, dst_lane == 0 ? out_ptr : cl_iadd(p->b, out_ptr, cl_iconst(p->b, CL_I64, dst_lane * esz)), lv, elem_t);
					}
				}
				return cb_load_from_ptr(p, out_ptr, res_t);
			}
		}
		break;
	case BuiltinProc_simd_deinterleave:
		if (args.count == 2) {
			Type *in_t = base_type(args[0]->tav.type);
			Type *rt = base_type(res_t);
			i64 n_vecs = exact_value_to_i64(args[1]->tav.value());
			if (in_t != nullptr && in_t->kind == Type_SimdVector && rt != nullptr && rt->kind == Type_Tuple && n_vecs >= 1) {
				i64 out_lanes = in_t->SimdVector.count / n_vecs;
				Type *elem_t = in_t->SimdVector.elem;
				i64 esz = gb_max(1, type_size_of(elem_t));
				cbValue inv = cb_emit_expr(p, args[0], in_t);
				ClValue in_ptr = cb_value_to_ptr(p, inv);
				cbValue tuple_out = {};
				tuple_out.kind = cbVal_Scalars;
				tuple_out.type = res_t;
				tuple_out.scalars.count = 0;
				bool all_scalar = (n_vecs <= CB_MAX_SROA_LEAVES);
				for (i64 k = 0; k < n_vecs; k++) {
					Type *ot = rt->Tuple.variables[k]->type;
					if (cb_scalar_cl_type(ot) == CL_VOID) {
						all_scalar = false;
						break;
					}
				}
				if (all_scalar) {
					for (i64 k = 0; k < n_vecs; k++) {
						Type *ot = rt->Tuple.variables[k]->type;
						ClValue vec = cb_zero_cl_value(p, cb_scalar_cl_type(ot));
						for (i64 i = 0; i < out_lanes; i++) {
							i64 src_lane = i * n_vecs + k;
							cbValue lv = cb_load_from_ptr(p, src_lane == 0 ? in_ptr : cl_iadd(p->b, in_ptr, cl_iconst(p->b, CL_I64, src_lane * esz)), elem_t);
							vec = cl_insertlane(p->b, vec, cb_as_scalar(p, lv), cast(u8)i);
						}
						tuple_out.scalars.vals[tuple_out.scalars.count++] = vec;
					}
					return tuple_out;
				}
				i64 rsz = gb_max(1, type_size_of(res_t));
				i64 ral = gb_max(1, type_align_of(res_t));
				ClValue rptr = cb_alloc_temp_ptr(p, rsz, ral);
				for (i64 k = 0; k < n_vecs; k++) {
					i64 foff = type_offset_of(rt, k);
					ClValue optr = foff == 0 ? rptr : cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, foff));
					for (i64 i = 0; i < out_lanes; i++) {
						i64 src_lane = i * n_vecs + k;
						cbValue lv = cb_load_from_ptr(p, src_lane == 0 ? in_ptr : cl_iadd(p->b, in_ptr, cl_iconst(p->b, CL_I64, src_lane * esz)), elem_t);
						cb_store_to_ptr(p, i == 0 ? optr : cl_iadd(p->b, optr, cl_iconst(p->b, CL_I64, i * esz)), lv, elem_t);
					}
				}
				return cbValue{cbVal_Addr, res_t, {rptr}};
			}
		}
		break;
	case BuiltinProc_simd_extract_msbs:
		if (args.count == 1) {
			Type *vt = args[0]->tav.type;
			Type *vbt = vt != nullptr ? base_type(vt) : nullptr;
			cbValue vv = cb_emit_expr(p, args[0], vt);
			u32 dst_cl = cb_scalar_cl_type(res_t);
			if (dst_cl == CL_VOID) dst_cl = CL_I32;
			u32 vcl = cb_scalar_cl_type(vbt);
			if (vcl >= CL_I8X16 && vcl <= CL_F64X2) {
				ClValue v = cb_as_scalar(p, vv);
				ClValue bits = cl_vhigh_bits(p->b, dst_cl, v);
				return cb_scalar_value(bits, res_t);
			}
			// Non-128-bit SIMD vectors (e.g. #simd[8]u8, #simd[32]u8, #simd[16]u16):
			// extract the MSB of each lane (top byte on little-endian) and pack into dst_cl.
			if (vbt != nullptr && vbt->kind == Type_SimdVector) {
				ClValue ptr = cb_value_to_ptr(p, vv);
				i64 n = vbt->SimdVector.count;
				i64 esz = gb_max(1, type_size_of(vbt->SimdVector.elem));
				ClValue acc = cl_iconst(p->b, dst_cl, 0);
				for (i64 lane = 0; lane < n; lane++) {
					ClValue top_byte = cl_load(p->b, CL_I8, ptr, cast(i32)(lane * esz + (esz - 1)), CL_MEM_NORMAL);
					ClValue msb = cl_ushr(p->b, top_byte, cl_iconst(p->b, CL_I8, 7));
					ClValue bit = (dst_cl == CL_I8) ? msb : cl_uextend(p->b, dst_cl, msb);
					if (lane > 0) {
						bit = cl_ishl(p->b, bit, cl_iconst(p->b, dst_cl, lane));
					}
					acc = cl_bor(p->b, acc, bit);
				}
				return cb_scalar_value(acc, res_t);
			}
			ClValue v = cb_as_scalar(p, vv);
			ClValue bits = cl_vhigh_bits(p->b, dst_cl, v);
			return cb_scalar_value(bits, res_t);
		}
		break;
	case BuiltinProc_simd_extract:
		if (args.count == 2) {
			Type *vt = args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = (bt && bt->kind == Type_SimdVector) ? bt->SimdVector.elem : res_t;
			bool is_const_lane = (args[1]->tav.mode == Addressing_Constant);
			if (is_const_lane) {
				i64 lane = exact_value_to_i64(args[1]->tav.value());
				cbValue vv = cb_emit_expr(p, args[0], vt);
				u32 vcl = cb_scalar_cl_type(vt);
				if (vcl != CL_VOID) {
					ClValue sv = cb_as_scalar(p, vv);
					if (cl_value_type(p->b, sv) == vcl) {
						return cb_scalar_value(cl_extractlane(p->b, sv, cast(u8)lane), res_t);
					}
				}
				i64 esz = gb_max(1, type_size_of(et));
				ClValue ptr = cb_value_to_ptr(p, vv);
				return cb_load_from_ptr(p, lane == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, lane * esz)), res_t);
			}
			cbValue vv = cb_emit_expr(p, args[0], vt);
			cbValue iv = cb_emit_expr(p, args[1], t_int);
			ClValue idx = cb_value_to_i64(p, iv);
			i64 esz = gb_max(1, type_size_of(et));
			ClValue ptr = cb_value_to_ptr(p, vv);
			return cb_load_from_ptr(p, cl_iadd(p->b, ptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, esz))), res_t);
		}
		break;
	case BuiltinProc_simd_replace:
		if (args.count == 3) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = (bt && bt->kind == Type_SimdVector) ? bt->SimdVector.elem : args[2]->tav.type;
			bool is_const_lane = (args[1]->tav.mode == Addressing_Constant);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			if (is_const_lane) {
				i64 lane = exact_value_to_i64(args[1]->tav.value());
				cbValue val_v = cb_emit_convert(p, cb_emit_expr(p, args[2], et), et);
				u32 vcl = cb_scalar_cl_type(vt);
				if (vcl != CL_VOID) {
					ClValue sv = cb_as_scalar(p, vv);
					if (cl_value_type(p->b, sv) == vcl) {
						return cb_scalar_value(cl_insertlane(p->b, sv, cb_as_scalar(p, val_v), cast(u8)lane), res_t);
					}
				}
				i64 sz = gb_max(1, type_size_of(vt)), al = gb_max(1, type_align_of(vt));
				i64 esz = gb_max(1, type_size_of(et));
				ClValue rptr = cb_alloc_temp_ptr(p, sz, al);
				cb_store_to_ptr(p, rptr, vv, vt);
				cb_store_to_ptr(p, lane == 0 ? rptr : cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, lane * esz)), val_v, et);
				return cb_load_from_ptr(p, rptr, res_t);
			}
			cbValue iv = cb_emit_expr(p, args[1], t_int);
			ClValue idx = cb_value_to_i64(p, iv);
			cbValue val_v = cb_emit_convert(p, cb_emit_expr(p, args[2], et), et);
			i64 sz = gb_max(1, type_size_of(vt)), al = gb_max(1, type_align_of(vt));
			i64 esz = gb_max(1, type_size_of(et));
			ClValue rptr = cb_alloc_temp_ptr(p, sz, al);
			cb_store_to_ptr(p, rptr, vv, vt);
			cb_store_to_ptr(p, cl_iadd(p->b, rptr, cl_imul(p->b, idx, cl_iconst(p->b, CL_I64, esz))), val_v, et);
			return cb_load_from_ptr(p, rptr, res_t);
		}
		break;
	case BuiltinProc_simd_shuffle:
		if (args.count >= 2) {
			Type *in_t = base_type(args[0]->tav.type);
			Type *out_t = base_type(res_t);
			if (in_t != nullptr && out_t != nullptr && in_t->kind == Type_SimdVector && out_t->kind == Type_SimdVector) {
				i64 in_count = in_t->SimdVector.count;
				i64 out_count = out_t->SimdVector.count;
				Type *et = out_t->SimdVector.elem;
				i64 esz = gb_max(1, type_size_of(et));
				u32 in_cl = cb_scalar_cl_type(in_t);
				u32 out_cl = cb_scalar_cl_type(out_t);
				if (in_cl != CL_VOID && out_cl != CL_VOID && in_count == out_count && args.count == 2 + out_count) {
					ClValue a = cb_as_scalar(p, cb_emit_expr(p, args[0], in_t));
					ClValue b = (args[1] == args[0]) ? a : cb_as_scalar(p, cb_emit_expr(p, args[1], in_t));
					u8 lanes[16] = {};
					bool ok = true;
					for (i64 k = 0; k < out_count; k++) {
						i64 idx = exact_value_to_i64(args[2 + k]->tav.value());
						if (idx < 0 || idx >= 2 * in_count) { ok = false; break; }
						for (i64 j = 0; j < esz; j++) {
							lanes[k * esz + j] = cast(u8)(idx * esz + j);
						}
					}
					if (ok) {
						ClValue ab = (in_cl == CL_I8X16) ? a : cl_raw_bitcast(p->b, CL_I8X16, a);
						ClValue bb = (args[1] == args[0]) ? ab : ((in_cl == CL_I8X16) ? b : cl_raw_bitcast(p->b, CL_I8X16, b));
						ClValue r = cl_shuffle(p->b, ab, bb, lanes);
						if (out_cl != CL_I8X16) r = cl_raw_bitcast(p->b, out_cl, r);
						return cb_scalar_value(r, res_t);
					}
				}
				// General fallback for >128-bit or cross-width SIMD shuffles.
				cbValue av = cb_emit_expr(p, args[0], in_t);
				ClValue aptr = cb_value_to_ptr(p, av);
				ClValue bptr = (args[1] == args[0]) ? aptr : cb_value_to_ptr(p, cb_emit_expr(p, args[1], in_t));
				i64 rsz = gb_max(1, type_size_of(out_t));
				i64 ral = gb_max(1, type_align_of(out_t));
				ClStackSlot rslot = cl_create_stack_slot(p->b, cast(u32)rsz, cb_align_shift(ral));
				ClValue rptr = cl_stack_addr(p->b, CL_I64, rslot, 0);
				u32 elem_cl = cb_scalar_cl_type(et);
				for (i64 k = 0; k < out_count && 2 + k < args.count; k++) {
					i64 idx = exact_value_to_i64(args[2 + k]->tav.value());
					bool from_b = (idx >= in_count);
					i64 src_lane = from_b ? (idx - in_count) : idx;
					ClValue sptr = from_b ? bptr : aptr;
					if (src_lane < 0 || src_lane >= in_count) {
						if (elem_cl != CL_VOID) cl_store(p->b, cb_zero_cl_value(p, elem_cl), rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
						continue;
					}
					if (elem_cl != CL_VOID) {
						ClValue lv = cl_load(p->b, elem_cl, sptr, cast(i32)(src_lane * esz), CL_MEM_NORMAL);
						cl_store(p->b, lv, rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
					} else {
						ClValue d = cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, k * esz));
						ClValue s = cl_iadd(p->b, sptr, cl_iconst(p->b, CL_I64, src_lane * esz));
						cl_call_memcpy(p->b, p->gen->mod, d, s, cl_iconst(p->b, CL_I64, esz), 1, 1);
					}
				}
				return cb_load_from_ptr(p, rptr, res_t);
			}
		}
		break;
	case BuiltinProc_simd_runtime_swizzle:
		if (args.count == 2) {
			Type *vt = base_type(args[0]->tav.type);
			if (vt != nullptr && vt->kind == Type_SimdVector) {
				i64 count = vt->SimdVector.count;
				Type *et = vt->SimdVector.elem;
				i64 esz = gb_max(1, type_size_of(et));
				u32 vcl = cb_scalar_cl_type(vt);
				if (vcl == CL_I8X16 && esz == 1 && count == 16) {
					ClValue tbl = cb_as_scalar(p, cb_emit_expr(p, args[0], args[0]->tav.type));
					ClValue idx = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], args[0]->tav.type), args[0]->tav.type));
					return cb_scalar_value(cl_swizzle(p->b, tbl, idx), res_t);
				}
				cbValue tbl_v = cb_emit_expr(p, args[0], args[0]->tav.type);
				cbValue idx_v = cb_emit_convert(p, cb_emit_expr(p, args[1], args[0]->tav.type), args[0]->tav.type);
				ClValue tptr = cb_value_to_ptr(p, tbl_v);
				ClValue iptr = cb_value_to_ptr(p, idx_v);
				i64 vsz = gb_max(1, type_size_of(vt));
				i64 val_al = gb_max(1, type_align_of(vt));
				ClValue rptr = cb_alloc_temp_ptr(p, vsz, val_al);
				u32 ecl = cb_scalar_cl_type(et);
				if (ecl != CL_VOID) {
					for (i64 k = 0; k < count; k++) {
						ClValue raw_idx = cl_load(p->b, ecl, iptr, cast(i32)(k * esz), CL_MEM_NORMAL);
						ClValue idx64 = cb_coerce_int(p, raw_idx, ecl, CL_I64, false);
						ClValue in_range = cl_icmp(p->b, CL_ICC_ULT, idx64, cl_iconst(p->b, CL_I64, count));
						ClValue safe_idx = cl_select(p->b, in_range, idx64, cl_iconst(p->b, CL_I64, 0));
						ClValue loaded = cl_load(p->b, ecl, cl_iadd(p->b, tptr, cl_imul(p->b, safe_idx, cl_iconst(p->b, CL_I64, esz))), 0, CL_MEM_NORMAL);
						ClValue out_e = cl_select(p->b, in_range, loaded, cl_iconst(p->b, ecl, 0));
						cl_store(p->b, out_e, rptr, cast(i32)(k * esz), CL_MEM_NORMAL);
					}
				}
				return cb_load_from_ptr(p, rptr, res_t);
			}
		}
		break;
	case BuiltinProc_simd_mul_widen:
		if (args.count == 2) {
			Type *src_vt = base_type(args[0]->tav.type);
			Type *dst_vt = base_type(res_t);
			if (src_vt != nullptr && dst_vt != nullptr && src_vt->kind == Type_SimdVector && dst_vt->kind == Type_SimdVector) {
				i64 lanes = src_vt->SimdVector.count;
				Type *src_et = src_vt->SimdVector.elem;
				Type *dst_et = dst_vt->SimdVector.elem;
				i64 src_esz = gb_max(1, type_size_of(src_et));
				i64 dst_esz = gb_max(1, type_size_of(dst_et));
				u32 src_cl = cb_scalar_cl_type(src_et);
				u32 dst_cl = cb_scalar_cl_type(dst_et);
				bool is_sig = cb_is_signed_type(src_et);
				cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], args[0]->tav.type), args[0]->tav.type);
				cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[1], args[0]->tav.type), args[0]->tav.type);
				ClValue aptr = cb_value_to_ptr(p, av);
				ClValue bptr = cb_value_to_ptr(p, bv);
				ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
				for (i64 i = 0; i < lanes; i++) {
					ClValue la = cl_load(p->b, src_cl, aptr, cast(i32)(i * src_esz), CL_MEM_NORMAL);
					ClValue lb = cl_load(p->b, src_cl, bptr, cast(i32)(i * src_esz), CL_MEM_NORMAL);
					ClValue wa = is_sig ? cl_sextend(p->b, dst_cl, la) : cl_uextend(p->b, dst_cl, la);
					ClValue wb = is_sig ? cl_sextend(p->b, dst_cl, lb) : cl_uextend(p->b, dst_cl, lb);
					cl_store(p->b, cl_imul(p->b, wa, wb), rptr, cast(i32)(i * dst_esz), CL_MEM_NORMAL);
				}
				return cb_load_from_ptr(p, rptr, res_t);
			}
		}
		break;
	case BuiltinProc_simd_madd_widen:
		if (args.count == 3) {
			Type *src_vt = base_type(args[1]->tav.type);
			Type *dst_vt = base_type(res_t);
			if (src_vt != nullptr && dst_vt != nullptr && src_vt->kind == Type_SimdVector && dst_vt->kind == Type_SimdVector) {
				i64 lanes = src_vt->SimdVector.count;
				Type *src_et = src_vt->SimdVector.elem;
				Type *dst_et = dst_vt->SimdVector.elem;
				i64 src_esz = gb_max(1, type_size_of(src_et));
				i64 dst_esz = gb_max(1, type_size_of(dst_et));
				u32 src_cl = cb_scalar_cl_type(src_et);
				u32 dst_cl = cb_scalar_cl_type(dst_et);
				bool is_sig = cb_is_signed_type(src_et);
				cbValue accv = cb_emit_convert(p, cb_emit_expr(p, args[0], res_t), res_t);
				cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[1], args[1]->tav.type), args[1]->tav.type);
				cbValue bv = cb_emit_convert(p, cb_emit_expr(p, args[2], args[1]->tav.type), args[1]->tav.type);
				ClValue accptr = cb_value_to_ptr(p, accv);
				ClValue aptr = cb_value_to_ptr(p, av);
				ClValue bptr = cb_value_to_ptr(p, bv);
				ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
				for (i64 i = 0; i < lanes; i++) {
					ClValue lacc = cl_load(p->b, dst_cl, accptr, cast(i32)(i * dst_esz), CL_MEM_NORMAL);
					ClValue la = cl_load(p->b, src_cl, aptr, cast(i32)(i * src_esz), CL_MEM_NORMAL);
					ClValue lb = cl_load(p->b, src_cl, bptr, cast(i32)(i * src_esz), CL_MEM_NORMAL);
					ClValue wa = is_sig ? cl_sextend(p->b, dst_cl, la) : cl_uextend(p->b, dst_cl, la);
					ClValue wb = is_sig ? cl_sextend(p->b, dst_cl, lb) : cl_uextend(p->b, dst_cl, lb);
					cl_store(p->b, cl_iadd(p->b, lacc, cl_imul(p->b, wa, wb)), rptr, cast(i32)(i * dst_esz), CL_MEM_NORMAL);
				}
				return cb_load_from_ptr(p, rptr, res_t);
			}
		}
		break;
	case BuiltinProc_simd_shr_round:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			if (bt != nullptr && bt->kind == Type_SimdVector) {
				i64 lanes = bt->SimdVector.count;
				Type *et = bt->SimdVector.elem;
				i64 esz = gb_max(1, type_size_of(et));
				u32 vcl = cb_scalar_cl_type(vt);
				u32 ecl = cb_scalar_cl_type(et);
				bool is_sig = cb_is_signed_type(et);
				u64 shift = exact_value_to_u64(exact_value_to_integer(args[1]->tav.value()));
				ClValue sh_c = cl_iconst(p->b, CL_I32, cast(i64)shift);
				ClValue sh_m1_c = cl_iconst(p->b, CL_I32, cast(i64)(shift - 1));
				cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
				if (vcl != CL_VOID) {
					ClValue a = cb_as_scalar(p, av);
					ClValue shifted = is_sig ? cl_sshr(p->b, a, sh_c) : cl_ushr(p->b, a, sh_c);
					ClValue round_src = (shift > 1) ? (is_sig ? cl_sshr(p->b, a, sh_m1_c) : cl_ushr(p->b, a, sh_m1_c)) : a;
					ClValue one_v = cl_splat(p->b, vcl, cl_iconst(p->b, ecl, 1));
					ClValue out = cl_iadd(p->b, shifted, cl_band(p->b, round_src, one_v));
					return cb_scalar_value(out, vt);
				}
				ClValue aptr = cb_value_to_ptr(p, av);
				ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
				ClValue one_s = cl_iconst(p->b, ecl, 1);
				for (i64 i = 0; i < lanes; i++) {
					ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
					ClValue shifted = is_sig ? cl_sshr(p->b, la, sh_c) : cl_ushr(p->b, la, sh_c);
					ClValue round_src = (shift > 1) ? (is_sig ? cl_sshr(p->b, la, sh_m1_c) : cl_ushr(p->b, la, sh_m1_c)) : la;
					ClValue out = cl_iadd(p->b, shifted, cl_band(p->b, round_src, one_s));
					cl_store(p->b, out, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				}
				return cb_load_from_ptr(p, rptr, vt);
			}
		}
		break;
	case BuiltinProc_simd_narrow_sat:
		if (args.count == 2) {
			Type *src_vt = base_type(args[0]->tav.type);
			Type *dst_vt = base_type(res_t);
			if (src_vt != nullptr && dst_vt != nullptr && src_vt->kind == Type_SimdVector && dst_vt->kind == Type_SimdVector) {
				i64 lanes = src_vt->SimdVector.count;
				Type *src_et = src_vt->SimdVector.elem;
				Type *dst_et = dst_vt->SimdVector.elem;
				i64 src_esz = gb_max(1, type_size_of(src_et));
				i64 dst_esz = gb_max(1, type_size_of(dst_et));
				u32 src_cl = cb_scalar_cl_type(src_et);
				u32 dst_cl = cb_scalar_cl_type(dst_et);
				bool src_sig = cb_is_signed_type(src_et);
				bool dst_sig = cb_is_signed_type(dst_et);
				i64 dst_bits = dst_esz * 8;
				i64 min_val = (src_sig && dst_sig) ? -(1LL << (dst_bits - 1)) : 0;
				u64 max_val = (src_sig && dst_sig) ? ((1ULL << (dst_bits - 1)) - 1ULL) : ((1ULL << dst_bits) - 1ULL);
				ClValue lo_c = cl_iconst(p->b, src_cl, min_val);
				ClValue hi_c = cl_iconst(p->b, src_cl, cast(i64)max_val);
				cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], args[0]->tav.type), args[0]->tav.type);
				ClValue aptr = cb_value_to_ptr(p, av);
				ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(res_t)), gb_max(1, type_align_of(res_t)));
				for (i64 i = 0; i < lanes; i++) {
					ClValue lv = cl_load(p->b, src_cl, aptr, cast(i32)(i * src_esz), CL_MEM_NORMAL);
					ClValue clamped = src_sig
						? cl_smin(p->b, cl_smax(p->b, lv, lo_c), hi_c)
						: cl_umin(p->b, lv, hi_c);
					cl_store(p->b, cl_ireduce(p->b, dst_cl, clamped), rptr, cast(i32)(i * dst_esz), CL_MEM_NORMAL);
				}
				return cb_load_from_ptr(p, rptr, res_t);
			}
		}
		break;
	case BuiltinProc_simd_table_lookup:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			ClValue tbl = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt));
			ClValue idx = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt));
			return cb_scalar_value(cl_swizzle(p->b, tbl, idx), vt);
		}
		break;
	case BuiltinProc_simd_clamp:
		if (args.count == 3) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv  = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			cbValue lov = cb_emit_convert(p, cb_emit_expr(p, args[1], vt), vt);
			cbValue hiv = cb_emit_convert(p, cb_emit_expr(p, args[2], vt), vt);
			if (vcl != CL_VOID) {
				ClValue v  = cb_as_scalar(p, vv);
				ClValue lo = cb_as_scalar(p, lov);
				ClValue hi = cb_as_scalar(p, hiv);
				if (cb_is_float_type(et)) {
					return cb_scalar_value(cl_fmin(p->b, cl_fmax(p->b, v, lo), hi), vt);
				}
				if (cb_is_signed_type(et)) {
					return cb_scalar_value(cl_smin(p->b, cl_smax(p->b, v, lo), hi), vt);
				}
				return cb_scalar_value(cl_umin(p->b, cl_umax(p->b, v, lo), hi), vt);
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			ClValue vptr  = cb_value_to_ptr(p, vv);
			ClValue loptr = cb_value_to_ptr(p, lov);
			ClValue hiptr = cb_value_to_ptr(p, hiv);
			ClValue rptr  = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue lv  = cl_load(p->b, ecl, vptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue llo = cl_load(p->b, ecl, loptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lhi = cl_load(p->b, ecl, hiptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lr = is_flt ? cl_fmin(p->b, cl_fmax(p->b, lv, llo), lhi)
				           : is_sig ? cl_smin(p->b, cl_smax(p->b, lv, llo), lhi)
				           : cl_umin(p->b, cl_umax(p->b, lv, llo), lhi);
				cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_ceil:
	case BuiltinProc_simd_floor:
	case BuiltinProc_simd_trunc:
	case BuiltinProc_simd_nearest:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, args[0], vt), vt);
			if (vcl != CL_VOID) {
				ClValue a = cb_as_scalar(p, av);
				ClValue r = a;
				switch (id) {
				case BuiltinProc_simd_ceil:    r = cl_ceil(p->b, a); break;
				case BuiltinProc_simd_floor:   r = cl_floor(p->b, a); break;
				case BuiltinProc_simd_trunc:   r = cl_trunc(p->b, a); break;
				case BuiltinProc_simd_nearest: r = cl_nearest(p->b, a); break;
				}
				return cb_scalar_value(r, vt);
			}
			Type *bt = base_type(vt);
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue la = cl_load(p->b, ecl, aptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				ClValue lr = la;
				switch (id) {
				case BuiltinProc_simd_ceil:    lr = cl_ceil(p->b, la); break;
				case BuiltinProc_simd_floor:   lr = cl_floor(p->b, la); break;
				case BuiltinProc_simd_trunc:   lr = cl_trunc(p->b, la); break;
				case BuiltinProc_simd_nearest: lr = cl_nearest(p->b, la); break;
				}
				cl_store(p->b, lr, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_reduce_any:
		if (args.count == 1) {
			Type *vt = args[0]->tav.type;
			Type *bt = base_type(vt);
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			if (vcl != CL_VOID) {
				ClValue sv = cb_as_scalar(p, vv);
				if (cl_value_type(p->b, sv) == vcl) {
					return cb_scalar_value(cl_vany_true(p->b, sv), res_t);
				}
			}
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue ptr = cb_value_to_ptr(p, vv);
			ClValue acc = cl_iconst(p->b, CL_I8, 0);
			for (i64 i = 0; i < lanes; i++) {
				ClValue cur = cl_load(p->b, ecl, ptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				acc = cl_bor(p->b, acc, cl_icmp(p->b, CL_ICC_NE, cur, cl_iconst(p->b, ecl, 0)));
			}
			return cb_scalar_value(acc, res_t);
		}
		break;
	case BuiltinProc_simd_reduce_all:
		if (args.count == 1) {
			Type *vt = args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			bool use_vec = (vcl != CL_VOID);
			ClValue sv = use_vec ? cb_as_scalar(p, vv) : 0;
			if (use_vec && cl_value_type(p->b, sv) != vcl) use_vec = false;
			ClValue ptr = use_vec ? 0 : cb_value_to_ptr(p, vv);
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue acc = cl_iconst(p->b, CL_I8, 1);
			for (i64 i = 0; i < lanes; i++) {
				ClValue cur = use_vec ? cl_extractlane(p->b, sv, cast(u8)i) : cl_load(p->b, ecl, ptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				u32 lcl = cl_value_type(p->b, cur);
				ClValue nz = cl_icmp(p->b, CL_ICC_NE, cur, cl_iconst(p->b, lcl, 0));
				acc = cl_band(p->b, acc, nz);
			}
			return cb_scalar_value(acc, res_t);
		}
		break;
	case BuiltinProc_simd_reduce_add_ordered:
	case BuiltinProc_simd_reduce_add_bisect:
	case BuiltinProc_simd_reduce_add_pairs:
	case BuiltinProc_simd_reduce_mul_ordered:
	case BuiltinProc_simd_reduce_mul_bisect:
	case BuiltinProc_simd_reduce_mul_pairs:
		if (args.count == 1) {
			Type *vt = args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : res_t;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			bool use_vec = (vcl != CL_VOID);
			ClValue sv = use_vec ? cb_as_scalar(p, vv) : 0;
			if (use_vec && cl_value_type(p->b, sv) != vcl) use_vec = false;
			ClValue ptr = use_vec ? 0 : cb_value_to_ptr(p, vv);
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			bool is_flt = cb_is_float_type(et);
			bool is_add = (id == BuiltinProc_simd_reduce_add_ordered ||
			               id == BuiltinProc_simd_reduce_add_bisect ||
			               id == BuiltinProc_simd_reduce_add_pairs);
			ClValue acc = use_vec ? cl_extractlane(p->b, sv, 0) : cl_load(p->b, ecl, ptr, 0, CL_MEM_NORMAL);
			for (i64 i = 1; i < lanes; i++) {
				ClValue cur = use_vec ? cl_extractlane(p->b, sv, cast(u8)i) : cl_load(p->b, ecl, ptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				if (is_add) acc = is_flt ? cl_fadd(p->b, acc, cur) : cl_iadd(p->b, acc, cur);
				else        acc = is_flt ? cl_fmul(p->b, acc, cur) : cl_imul(p->b, acc, cur);
			}
			return cb_scalar_value(acc, res_t);
		}
		break;
	case BuiltinProc_simd_extract_lsbs:
		if (args.count == 1) {
			Type *vt = args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			u32 dst_cl = cb_scalar_cl_type(res_t);
			if (dst_cl == CL_VOID) dst_cl = CL_I32;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			bool use_vec = (vcl != CL_VOID);
			ClValue sv = use_vec ? cb_as_scalar(p, vv) : 0;
			if (use_vec && cl_value_type(p->b, sv) != vcl) use_vec = false;
			ClValue ptr = use_vec ? 0 : cb_value_to_ptr(p, vv);
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue out = cl_iconst(p->b, dst_cl, 0);
			for (i64 i = 0; i < lanes; i++) {
				ClValue lane = use_vec ? cl_extractlane(p->b, sv, cast(u8)i) : cl_load(p->b, ecl, ptr, cast(i32)(i * esz), CL_MEM_NORMAL);
				u32 lcl = cl_value_type(p->b, lane);
				ClValue bit = cb_coerce_int(p, cl_band(p->b, lane, cl_iconst(p->b, lcl, 1)), lcl, dst_cl, false);
				if (i > 0) bit = cl_ishl(p->b, bit, cl_iconst(p->b, dst_cl, i));
				out = cl_bor(p->b, out, bit);
			}
			return cb_scalar_value(out, res_t);
		}
		break;
	case BuiltinProc_simd_lanes_reverse:
		if (args.count == 1) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			if (vcl != CL_VOID) {
				ClValue sv = cb_as_scalar(p, vv);
				if (cl_value_type(p->b, sv) == vcl) {
					ClValue out = cb_zero_cl_value(p, vcl);
					for (i64 i = 0; i < lanes; i++) {
						out = cl_insertlane(p->b, out, cl_extractlane(p->b, sv, cast(u8)(lanes - 1 - i)), cast(u8)i);
					}
					return cb_scalar_value(out, vt);
				}
			}
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue sptr = cb_value_to_ptr(p, vv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				ClValue lv = cl_load(p->b, ecl, sptr, cast(i32)((lanes - 1 - i) * esz), CL_MEM_NORMAL);
				cl_store(p->b, lv, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_lanes_rotate_left:
	case BuiltinProc_simd_lanes_rotate_right:
		if (args.count == 2) {
			Type *vt = res_t != nullptr ? res_t : args[0]->tav.type;
			Type *bt = base_type(vt);
			Type *et = bt->kind == Type_SimdVector ? bt->SimdVector.elem : vt;
			i64 lanes = bt->kind == Type_SimdVector ? bt->SimdVector.count : 1;
			i64 rot = exact_value_to_i64(args[1]->tav.value());
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			if (vcl != CL_VOID) {
				ClValue sv = cb_as_scalar(p, vv);
				if (cl_value_type(p->b, sv) == vcl) {
					ClValue out = cb_zero_cl_value(p, vcl);
					for (i64 i = 0; i < lanes; i++) {
						i64 src = (id == BuiltinProc_simd_lanes_rotate_left)
							? ((i + rot) % lanes + lanes) % lanes
							: ((i - rot) % lanes + lanes) % lanes;
						out = cl_insertlane(p->b, out, cl_extractlane(p->b, sv, cast(u8)src), cast(u8)i);
					}
					return cb_scalar_value(out, vt);
				}
			}
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue sptr = cb_value_to_ptr(p, vv);
			ClValue rptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(vt)), gb_max(1, type_align_of(vt)));
			for (i64 i = 0; i < lanes; i++) {
				i64 src = (id == BuiltinProc_simd_lanes_rotate_left)
					? ((i + rot) % lanes + lanes) % lanes
					: ((i - rot) % lanes + lanes) % lanes;
				ClValue lv = cl_load(p->b, ecl, sptr, cast(i32)(src * esz), CL_MEM_NORMAL);
				cl_store(p->b, lv, rptr, cast(i32)(i * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, rptr, vt);
		}
		break;
	case BuiltinProc_simd_approx_recip:
	case BuiltinProc_simd_approx_recip_sqrt: {
		if (args.count != 1) break;
		Type *vt = base_type(res_t);
		if (vt != nullptr && vt->kind == Type_SimdVector) {
			i64 lanes = vt->SimdVector.count;
			Type *et = vt->SimdVector.elem;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			bool is_rsqrt = (id == BuiltinProc_simd_approx_recip_sqrt);
			cbValue vv = cb_emit_expr(p, args[0], res_t);
			ClValue vptr = cb_value_to_ptr(p, vv);
			i64 sz = gb_max(1, type_size_of(vt)), al = gb_max(1, type_align_of(vt));
			ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
			ClValue one = (ecl == CL_F64) ? cl_f64const(p->b, 1.0) : cl_f32const(p->b, 1.0f);
			for (i64 k = 0; k < lanes; k++) {
				ClValue x = cl_load(p->b, ecl, vptr, cast(i32)(k * esz), CL_MEM_NORMAL);
				ClValue denom = is_rsqrt ? cl_sqrt(p->b, x) : x;
				ClValue r = cl_fdiv(p->b, one, denom);
				cl_store(p->b, r, out_ptr, cast(i32)(k * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, out_ptr, res_t);
		}
		break;
	}
	case BuiltinProc_simd_pairwise_add:
	case BuiltinProc_simd_pairwise_sub: {
		if (args.count != 2) break;
		Type *vt = base_type(res_t);
		if (vt != nullptr && vt->kind == Type_SimdVector) {
			i64 lanes = vt->SimdVector.count;
			Type *et = vt->SimdVector.elem;
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			bool is_flt = cb_is_float_type(et);
			bool is_add = (id == BuiltinProc_simd_pairwise_add);
			cbValue av = cb_emit_expr(p, args[0], res_t);
			cbValue bv = cb_emit_expr(p, args[1], res_t);
			ClValue aptr = cb_value_to_ptr(p, av);
			ClValue bptr = cb_value_to_ptr(p, bv);
			i64 sz = gb_max(1, type_size_of(vt)), al = gb_max(1, type_align_of(vt));
			ClValue out_ptr = cb_alloc_temp_ptr(p, sz, al);
			i64 half = lanes / 2;
			for (i64 k = 0; k < lanes; k++) {
				ClValue sptr = (k < half) ? aptr : bptr;
				i64 idx = (k < half) ? (k * 2) : ((k - half) * 2);
				ClValue l0 = cl_load(p->b, ecl, sptr, cast(i32)(idx * esz), CL_MEM_NORMAL);
				ClValue l1 = cl_load(p->b, ecl, sptr, cast(i32)((idx + 1) * esz), CL_MEM_NORMAL);
				ClValue r = is_flt
					? (is_add ? cl_fadd(p->b, l0, l1) : cl_fsub(p->b, l0, l1))
					: (is_add ? cl_iadd(p->b, l0, l1) : cl_isub(p->b, l0, l1));
				cl_store(p->b, r, out_ptr, cast(i32)(k * esz), CL_MEM_NORMAL);
			}
			return cb_load_from_ptr(p, out_ptr, res_t);
		}
		break;
	}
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
			u32 vcl = cb_scalar_cl_type(vt);
			cbValue vv = cb_emit_expr(p, args[0], vt);
			bool use_vec = (vcl != CL_VOID);
			ClValue sv = use_vec ? cb_as_scalar(p, vv) : 0;
			if (use_vec && cl_value_type(p->b, sv) != vcl) use_vec = false;
			ClValue ptr = use_vec ? 0 : cb_value_to_ptr(p, vv);
			i64 esz = gb_max(1, type_size_of(et));
			u32 ecl = cb_scalar_cl_type(et);
			ClValue acc = use_vec ? cl_extractlane(p->b, sv, 0) : cl_load(p->b, ecl, ptr, 0, CL_MEM_NORMAL);
			bool is_flt = cb_is_float_type(et);
			bool is_sig = cb_is_signed_type(et);
			for (i64 i = 1; i < lanes; i++) {
				ClValue cur = use_vec ? cl_extractlane(p->b, sv, cast(u8)i) : cl_load(p->b, ecl, ptr, cast(i32)(i * esz), CL_MEM_NORMAL);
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
	case BuiltinProc_stack_pointer: {
		return cb_scalar_value(cl_get_stack_pointer(p->b, CL_I64), res_t);
	}
	case BuiltinProc_frame_address: {
		i64 level = (args.count >= 1) ? exact_value_to_i64(args[0]->tav.value()) : 0;
		ClValue fp = cl_get_frame_pointer(p->b, CL_I64);
		for (i64 k = 0; k < level; k++) {
			ClBlock non_nil = cl_block_new(p->b);
			ClBlock done = cl_block_new(p->b);
			ClVar fp_v = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, fp_v, cl_iconst(p->b, CL_I64, 0));
			cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, fp, cl_iconst(p->b, CL_I64, 0)), done, non_nil);
			cb_start_block(p, non_nil);
			cl_def_var(p->b, fp_v, cl_load(p->b, CL_I64, fp, 0, CL_MEM_NORMAL));
			cb_emit_jump(p, done);
			cb_start_block(p, done);
			fp = cl_use_var(p->b, fp_v);
		}
		return cb_scalar_value(fp, res_t);
	}
	case BuiltinProc_return_address: {
		i64 level = (args.count >= 1) ? exact_value_to_i64(args[0]->tav.value()) : 0;
		if (level == 0) {
			return cb_scalar_value(cl_get_return_address(p->b, CL_I64), res_t);
		}
		ClValue fp = cl_get_frame_pointer(p->b, CL_I64);
		for (i64 k = 0; k < level; k++) {
			ClBlock non_nil = cl_block_new(p->b);
			ClBlock done = cl_block_new(p->b);
			ClVar fp_v = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, fp_v, cl_iconst(p->b, CL_I64, 0));
			cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, fp, cl_iconst(p->b, CL_I64, 0)), done, non_nil);
			cb_start_block(p, non_nil);
			cl_def_var(p->b, fp_v, cl_load(p->b, CL_I64, fp, 0, CL_MEM_NORMAL));
			cb_emit_jump(p, done);
			cb_start_block(p, done);
			fp = cl_use_var(p->b, fp_v);
		}
		ClBlock non_nil = cl_block_new(p->b);
		ClBlock done = cl_block_new(p->b);
		ClVar ra_v = cl_declare_var(p->b, CL_I64);
		cl_def_var(p->b, ra_v, cl_iconst(p->b, CL_I64, 0));
		cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, fp, cl_iconst(p->b, CL_I64, 0)), done, non_nil);
		cb_start_block(p, non_nil);
		cl_def_var(p->b, ra_v, cl_load(p->b, CL_I64, fp, 8, CL_MEM_NORMAL));
		cb_emit_jump(p, done);
		cb_start_block(p, done);
		return cb_scalar_value(cl_use_var(p->b, ra_v), res_t);
	}
	case BuiltinProc_address_of_return_address: {
		ClValue fp = cl_get_frame_pointer(p->b, CL_I64);
		return cb_scalar_value(cl_iadd(p->b, fp, cl_iconst(p->b, CL_I64, 8)), res_t);
	}
	case BuiltinProc_c_va_start: {
		if (args.count < 1) break;
		ClValue list_ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
		isize fixed_gprs = 0, fixed_fprs = 0, fixed_stack_bytes = 0;
		for (isize i = 0; i < p->sig.params.count; i++) {
			cbAbiArg const &pa = p->sig.params[i];
			if (pa.kind == cbAbi_Ignore) continue;
			for (isize j = 0; j < pa.cl_count; j++) {
				u32 ct = pa.cl_types[j];
				if (ct == CL_F32 || ct == CL_F64) {
					if (fixed_fprs < 8) fixed_fprs++;
					else fixed_stack_bytes += 8;
				} else {
					if (fixed_gprs < 8) fixed_gprs++;
					else fixed_stack_bytes += 8;
				}
			}
		}
		ClValue fp = cl_get_frame_pointer(p->b, CL_I64);
		ClValue ap = cl_iadd(p->b, fp, cl_iconst(p->b, CL_I64, 16 + fixed_stack_bytes));
		cl_store(p->b, ap, list_ptr, 0, CL_MEM_NORMAL);
		return cb_empty_value(res_t);
	}
	case BuiltinProc_c_va_end: {
		if (args.count >= 1) (void)cb_emit_expr(p, args[0]);
		return cb_empty_value(res_t);
	}
	case BuiltinProc_c_va_copy: {
		if (args.count < 2) break;
		ClValue dst = cb_as_scalar(p, cb_emit_expr(p, args[0]));
		ClValue src = cb_as_scalar(p, cb_emit_expr(p, args[1]));
		cl_store(p->b, cl_load(p->b, CL_I64, src, 0, CL_MEM_NORMAL), dst, 0, CL_MEM_NORMAL);
		return cb_empty_value(res_t);
	}
	case BuiltinProc_c_va_arg: {
		if (args.count < 2) break;
		ClValue list_ptr = cb_as_scalar(p, cb_emit_expr(p, args[0]));
		Type *type = args[1]->tav.type;
		Type *ct = core_type(type);
		Type *arg_type = (ct != nullptr && ct->kind == Type_BitSet) ? bit_set_to_int(ct) : type;
		Type *promoted = c_vararg_promote_type(arg_type);
		ClValue cur = cl_load(p->b, CL_I64, list_ptr, 0, CL_MEM_NORMAL);
		i64 al = gb_max(8, type_align_of(promoted));
		if (al > 8) {
			cur = cl_band(p->b, cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, al - 1)), cl_iconst(p->b, CL_I64, ~(al - 1)));
		}
		cbValue val = cb_load_from_ptr(p, cur, promoted);
		i64 step = align_formula(gb_max(8, type_size_of(promoted)), 8);
		cl_store(p->b, cl_iadd(p->b, cur, cl_iconst(p->b, CL_I64, step)), list_ptr, 0, CL_MEM_NORMAL);
		val = cb_emit_convert(p, val, arg_type);
		if (type != arg_type) val.type = type;
		return val;
	}
	case BuiltinProc_closure_clone: {
		if (args.count < 2) break;
		cbValue x = cb_emit_expr(p, args[0]);
		Type *ct = base_type(x.type);
		ClValue fn_ptr = 0, env_ptr = 0;
		if (x.kind == cbVal_Scalars && x.scalars.count >= 2) {
			fn_ptr = x.scalars.vals[0];
			env_ptr = x.scalars.vals[1];
		} else {
			ClValue xp = cb_value_to_ptr(p, x);
			fn_ptr = cl_load(p->b, CL_I64, xp, 0, CL_MEM_NORMAL);
			env_ptr = cl_load(p->b, CL_I64, xp, 8, CL_MEM_NORMAL);
		}
		Type *env_type = (ct != nullptr && ct->kind == Type_Proc) ? ct->Proc.env_type : nullptr;
		if (env_type == nullptr) {
			return x;
		}
		i64 sz = type_size_of(env_type);
		if (sz == 0) {
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = res_t != nullptr ? res_t : x.type;
			out.scalars.count = 2;
			out.scalars.vals[0] = fn_ptr;
			out.scalars.vals[1] = cl_iconst(p->b, CL_I64, 0);
			return out;
		}
		i64 al = gb_max(1, type_align_of(env_type));
		cbValue alloc_v = cb_emit_convert(p, cb_emit_expr(p, args[1], t_allocator), t_allocator);
		ClValue new_env = cl_iconst(p->b, CL_I64, 0);
		if (Entity *ma = cb_find_runtime_proc(p->gen, "mem_alloc_bytes")) {
			ClFuncRef mref = cb_import_proc(p, ma);
			cbProcSig *msig = *map_get(&p->gen->proc_sigs, ma);
			ClValue m_sret = 0;
			Array<ClValue> margs = {};
			array_init(&margs, temporary_allocator());
			if (msig->has_sret) {
				i64 msz = gb_max(1, type_size_of(msig->ret.type));
				ClStackSlot ms = cl_create_stack_slot(p->b, cast(u32)msz, 3);
				m_sret = cl_stack_addr(p->b, CL_I64, ms, 0);
				array_add(&margs, m_sret);
			}
			array_add(&margs, cl_iconst(p->b, CL_I64, sz));
			array_add(&margs, cl_iconst(p->b, CL_I64, al));
			cb_pack_value_for_abi(p, alloc_v, msig->params[2], &margs);
			cbValue locv = cb_emit_source_code_location(p, p->name, ast_token(call_node).pos);
			cb_pack_value_for_abi(p, locv, msig->params[3], &margs);
			if (msig->has_context) array_add(&margs, p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0));
			ClValue raw[CB_MAX_ODIN_DIRECT_LEAVES] = {};
			size_t nr = cl_call(p->b, mref, margs.data, cast(size_t)margs.count, raw, CB_MAX_ODIN_DIRECT_LEAVES);
			cbValue res = cb_unpack_value_from_abi(p, msig->ret, raw, cast(isize)nr, m_sret);
			new_env = (res.kind == cbVal_Scalars) ? res.scalars.vals[0]
			        : (res.kind == cbVal_Addr) ? cl_load(p->b, CL_I64, res.addr, 0, CL_MEM_NORMAL)
			        : cb_as_scalar(p, res);
			cb_emit_memcpy(p, new_env, env_ptr, sz, al, 1);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = res_t != nullptr ? res_t : x.type;
		out.scalars.count = 2;
		out.scalars.vals[0] = fn_ptr;
		out.scalars.vals[1] = new_env;
		return out;
	}
	case BuiltinProc_closure_free: {
		if (args.count < 2) break;
		cbValue x = cb_emit_expr(p, args[0]);
		Type *ct = base_type(x.type);
		ClValue env_ptr = (x.kind == cbVal_Scalars && x.scalars.count >= 2)
			? x.scalars.vals[1]
			: cl_load(p->b, CL_I64, cb_value_to_ptr(p, x), 8, CL_MEM_NORMAL);
		Type *env_type = (ct != nullptr && ct->kind == Type_Proc) ? ct->Proc.env_type : nullptr;
		if (env_type == nullptr || type_size_of(env_type) != 0) {
			cbValue alloc_v = cb_emit_convert(p, cb_emit_expr(p, args[1], t_allocator), t_allocator);
			if (Entity *mf = cb_find_runtime_proc(p->gen, "mem_free")) {
				ClFuncRef mref = cb_import_proc(p, mf);
				cbProcSig *msig = *map_get(&p->gen->proc_sigs, mf);
				Array<ClValue> margs = {};
				array_init(&margs, temporary_allocator());
				array_add(&margs, env_ptr);
				cb_pack_value_for_abi(p, alloc_v, msig->params[1], &margs);
				cbValue locv = cb_emit_source_code_location(p, p->name, ast_token(call_node).pos);
				cb_pack_value_for_abi(p, locv, msig->params[2], &margs);
				if (msig->has_context) array_add(&margs, p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0));
				ClValue raw[CB_MAX_ODIN_DIRECT_LEAVES] = {};
				(void)cl_call(p->b, mref, margs.data, cast(size_t)margs.count, raw, CB_MAX_ODIN_DIRECT_LEAVES);
			}
		}
		return cb_empty_value(res_t);
	}
	case BuiltinProc_constant_utf16_cstring: {
		if (args.count >= 1 && args[0] != nullptr && args[0]->tav.mode == Addressing_Constant &&
		    args[0]->tav.value().kind == ExactValue_String) {
			String value = args[0]->tav.value().value_string;
			isize max_len = value.len * 2 + 1;
			u16 *buf = gb_alloc_array(temporary_allocator(), u16, max_len);
			isize n = 0;
			while (value.len > 0) {
				Rune r = 0;
				isize w = gb_utf8_decode(value.text, value.len, &r);
				value.text += w;
				value.len  -= w;
				if ((0 <= r && r < 0xd800) || (0xe000 <= r && r < 0x10000)) {
					buf[n++] = cast(u16)r;
				} else if (0x10000 <= r && r <= 0x10ffff) {
					Rune rp = r - 0x10000;
					buf[n++] = cast(u16)(0xd800 + ((rp >> 10) & 0x3ff));
					buf[n++] = cast(u16)(0xdc00 + (rp & 0x3ff));
				} else {
					buf[n++] = 0xfffd;
				}
			}
			String16 s16 = {buf, n};
			ClDataId did = cb_intern_string16_literal(p->gen, s16);
			ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, did);
			return cb_scalar_value(cl_symbol_value(p->b, CL_I64, gv), res_t);
		}
		return cb_zero_value(p, res_t);
	}
	case BuiltinProc_objc_find_selector:
		return cb_handle_objc_find_selector(p, call_node);
	case BuiltinProc_objc_register_selector:
		return cb_handle_objc_register_selector(p, call_node);
	case BuiltinProc_objc_find_class:
		return cb_handle_objc_find_class(p, call_node);
	case BuiltinProc_objc_register_class:
		return cb_handle_objc_register_class(p, call_node);
	case BuiltinProc_objc_super:
		return cb_handle_objc_super(p, call_node);
	case BuiltinProc_objc_ivar_get:
		return cb_handle_objc_ivar_get(p, call_node);
	case BuiltinProc_objc_send:
		return cb_handle_objc_send(p, call_node);
	case BuiltinProc_fixed_point_mul:
	case BuiltinProc_fixed_point_div:
	case BuiltinProc_fixed_point_mul_sat:
	case BuiltinProc_fixed_point_div_sat: {
		if (args.count < 3) break;
		Type *platform_type = integer_endian_type_to_platform_type(res_t);
		ClValue xv = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[0]), platform_type));
		ClValue yv = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, args[1]), platform_type));
		i64 scale = exact_value_to_i64(args[2]->tav.value());
		bool is_signed = !is_type_unsigned(platform_type);
		bool is_sat = (id == BuiltinProc_fixed_point_mul_sat || id == BuiltinProc_fixed_point_div_sat);
		bool is_div = (id == BuiltinProc_fixed_point_div || id == BuiltinProc_fixed_point_div_sat);
		ClValue rv = cb_emit_fixed_point(p, call_node, xv, yv, platform_type, scale, is_signed, is_sat, is_div);
		return cb_emit_convert(p, cb_scalar_value(rv, platform_type), res_t);
	}
	case BuiltinProc_valgrind_client_request: {
		if (args.count < 7) break;
		cbValue vals[7] = {};
		for (isize i = 0; i < 7; i++) {
			vals[i] = cb_emit_convert(p, cb_emit_expr(p, args[i], t_uintptr), t_uintptr);
			if (p->block_terminated) return cb_empty_value(res_t);
		}
		if (!build_context.ODIN_VALGRIND_SUPPORT) {
			return cb_emit_convert(p, vals[0], res_t);
		}
		if (cb_is_sysv_x64()) {
			ClStackSlot slot = cl_create_stack_slot(p->b, 6 * 8, 3);
			for (isize i = 0; i < 6; i++) {
				ClValue v = cb_as_scalar(p, vals[i + 1]);
				u32 vcl = cl_value_type(p->b, v);
				if (vcl != CL_I64) v = cb_coerce_int(p, v, vcl, CL_I64, false);
				cl_stack_store(p->b, v, slot, cast(i32)(i * 8));
			}
			ClValue arr_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
			ClValue def_val = cb_as_scalar(p, vals[0]);
			u32 dcl = cl_value_type(p->b, def_val);
			if (dcl != CL_I64) def_val = cb_coerce_int(p, def_val, dcl, CL_I64, false);
			ClSig *sig = cl_sig_new(p->gen->default_cc);
			cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
			cl_sig_add_param(sig, CL_I64, CL_PURPOSE_NORMAL);
			cl_sig_add_return(sig, CL_I64);
			char *err = nullptr;
			ClFuncId fid = cl_declare_func(p->gen->mod, "cl_x86_valgrind_client_request", CL_LINKAGE_IMPORT, sig, &err);
			cl_sig_free(sig);
			if (fid == CL_INVALID_ID) {
				cb_report_error("cl_declare_func(cl_x86_valgrind_client_request) failed", err);
				p->gen->had_error = true;
				return cb_emit_convert(p, vals[0], res_t);
			}
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			ClValue cargs[2] = {def_val, arr_ptr};
			ClValue res = def_val;
			cl_call(p->b, fref, cargs, 2, &res, 1);
			u32 r_cl = cb_scalar_cl_type(res_t);
			if (r_cl != CL_VOID && r_cl != CL_I64) res = cb_coerce_int(p, res, CL_I64, r_cl, cb_is_signed_type(res_t));
			return cb_scalar_value(res, res_t);
		}
		cb_errorf(p->gen, "cranelift: valgrind_client_request with ODIN_VALGRIND_SUPPORT is unsupported on this target");
		return cb_emit_convert(p, vals[0], res_t);
	}
	case BuiltinProc_objc_block:
		return cb_handle_objc_block(p, call_node);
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

	ClSig *csig = cl_sig_new(ps->cl_cc);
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
		if (cb_is_darwin_arm64()) {
			for (isize g = fixed_gprs; g < 8; g++) {
				cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
				array_add(&call_args, cl_iconst(p->b, CL_I64, 0));
			}
			for (isize f = fixed_fprs; f < 8; f++) {
				cl_sig_add_param(csig, CL_F64, CL_PURPOSE_NORMAL);
				array_add(&call_args, cl_f64const(p->b, 0.0));
			}
		}
		for (isize i = fixed_count; i < call_node->CallExpr.args.count; i++) {
			cbValue av = cb_emit_expr(p, call_node->CallExpr.args[i]);
			Type *at = av.type != nullptr ? base_type(av.type) : t_int;
			if (is_type_float(at)) {
				av = cb_emit_convert(p, av, t_f64);
				if (cb_is_win64()) {
					// Win64 variadic callees home integer registers (rcx..r9) to shadow space and read va_arg from there.
					cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
					array_add(&call_args, cl_bitcast(p->b, CL_I64, cb_as_scalar(p, av)));
				} else {
					cl_sig_add_param(csig, CL_F64, CL_PURPOSE_NORMAL);
					array_add(&call_args, cb_as_scalar(p, av));
				}
			} else if (at->kind == Type_BitSet) {
				Type *it = bit_set_to_int(at);
				u32 sc = cb_scalar_cl_type(it);
				cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
				array_add(&call_args, cb_coerce_int(p, cb_as_scalar(p, av), sc, CL_I64, false));
			} else {
				u32 sc = cb_scalar_cl_type(at);
				if (sc != CL_VOID) {
					cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
					array_add(&call_args, cb_coerce_int(p, cb_as_scalar(p, av), sc, CL_I64, cb_is_signed_type(at)));
				} else if (cb_is_win64()) {
					i64 sz = gb_max(1, type_size_of(at));
					i64 al = gb_max(1, type_align_of(at));
					if (sz == 1 || sz == 2 || sz == 4 || sz == 8) {
						ClValue tmp = cb_alloc_temp_ptr(p, 8, 8);
						cb_emit_memset_zero(p, tmp, 8, 8);
						cb_store_to_ptr(p, tmp, av, at);
						cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
						array_add(&call_args, cl_load(p->b, CL_I64, tmp, 0, CL_MEM_NORMAL));
					} else {
						ClValue tmp = cb_alloc_temp_ptr(p, sz, al);
						cb_store_to_ptr(p, tmp, av, at);
						cl_sig_add_param(csig, CL_I64, CL_PURPOSE_NORMAL);
						array_add(&call_args, tmp);
					}
				} else {
					gbString ts = type_to_string(at);
					cb_errorf(p->gen, "cranelift: unsupported #c_vararg argument type '%s' (arg %td)", ts, i);
					gb_string_free(ts);
				}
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

gb_internal bool cb_expr_may_have_side_effects(Ast *expr) {
	if (expr == nullptr) return false;
	expr = unparen_expr(expr);
	switch (expr->kind) {
	case Ast_Ident:
	case Ast_BasicLit:
	case Ast_Implicit:
	case Ast_BasicDirective:
	case Ast_Uninit:
		return false;
	case Ast_SelectorExpr:
		return cb_expr_may_have_side_effects(expr->SelectorExpr.expr);
	case Ast_IndexExpr:
		return cb_expr_may_have_side_effects(expr->IndexExpr.expr) ||
		       cb_expr_may_have_side_effects(expr->IndexExpr.index);
	case Ast_DerefExpr:
		return cb_expr_may_have_side_effects(expr->DerefExpr.expr);
	case Ast_UnaryExpr:
		return cb_expr_may_have_side_effects(expr->UnaryExpr.expr);
	case Ast_BinaryExpr:
		return cb_expr_may_have_side_effects(expr->BinaryExpr.left) ||
		       cb_expr_may_have_side_effects(expr->BinaryExpr.right);
	case Ast_TypeCast:
		return cb_expr_may_have_side_effects(expr->TypeCast.expr);
	case Ast_AutoCast:
		return cb_expr_may_have_side_effects(expr->AutoCast.expr);
	case Ast_FieldValue:
		return cb_expr_may_have_side_effects(expr->FieldValue.value);
	case Ast_SliceExpr:
		return cb_expr_may_have_side_effects(expr->SliceExpr.expr) ||
		       cb_expr_may_have_side_effects(expr->SliceExpr.low) ||
		       cb_expr_may_have_side_effects(expr->SliceExpr.high);
	default:
		return true;
	}
}

gb_internal cbValue cb_snapshot_if_addr(cbProcedure *p, cbValue v) {
	if (v.kind == cbVal_Addr && v.type != nullptr && !cb_is_zero_sized(v.type)) {
		i64 sz = gb_max(1, type_size_of(v.type));
		i64 al = gb_max(1, type_align_of(v.type));
		ClValue snap = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memcpy(p, snap, v.addr, sz, al, al);
		v.addr = snap;
	}
	return v;
}

gb_internal cbValue cb_trim_optional_return(cbProcedure *p, cbValue val, Type *call_type, Ast *call_node = nullptr, Type *callee_type = nullptr) {
	if (call_type == nullptr || val.type == nullptr) return val;
	Type *ct = base_type(cb_unwrap_single_tuple(call_type));
	Type *vt = base_type(val.type);
	if (vt->kind != Type_Tuple) return val;

	bool is_opt_drop = (ct->kind != Type_Tuple && vt->Tuple.variables.count >= 2) ||
	                   (ct->kind == Type_Tuple && vt->Tuple.variables.count == ct->Tuple.variables.count + 1);
	Type *proc_bt = callee_type != nullptr ? base_type(callee_type) : nullptr;
	bool proc_is_opt = (proc_bt != nullptr && proc_bt->kind == Type_Proc && proc_bt->Proc.optional_ok);
	if (is_opt_drop && proc_is_opt && !build_context.no_type_assert &&
	    !(call_node != nullptr && (call_node->state_flags & StateFlag_no_type_assert))) {
		isize last_idx = vt->Tuple.variables.count - 1;
		Type *last_t = vt->Tuple.variables[last_idx]->type;
		ClValue last_v = 0;
		if (val.kind == cbVal_Scalars) {
			last_v = val.scalars.vals[val.scalars.count - 1];
		} else if (val.kind == cbVal_Addr) {
			cbValue lv = cb_load_from_ptr(p, cl_iadd(p->b, val.addr, cl_iconst(p->b, CL_I64, type_offset_of(vt, last_idx))), last_t);
			last_v = cb_as_scalar(p, lv);
		} else if (val.kind == cbVal_Scalar) {
			last_v = val.scalar;
		}
		ClValue ok = cb_is_bool_type(last_t)
			? cb_ensure_i1_bool(p, last_v, last_t)
			: cl_icmp(p->b, CL_ICC_EQ, last_v, cl_iconst(p->b, cl_value_type(p->b, last_v), 0));
		ClBlock ok_blk = cl_block_new(p->b);
		ClBlock fail_blk = cl_block_new(p->b);
		cb_emit_brif(p, ok, ok_blk, fail_blk);
		cb_start_block(p, fail_blk);
		Entity *ov_fn = cb_find_runtime_proc(p->gen, p->has_context ? "optional_value_check_with_context" : "optional_value_check_contextless");
		if (ov_fn != nullptr) {
			TokenPos pos = call_node != nullptr ? ast_token(call_node).pos : p->curr_pos;
			String fpath = get_file_path_string(pos.file_id);
			ClDataId fdid = cb_intern_string_literal(p->gen, fpath);
			ClGlobalValue fgv = cl_import_data(p->gen->mod, p->func, fdid);
			ClFuncRef oref = cb_import_proc(p, ov_fn);
			cbProcSig *osig = *map_get(&p->gen->proc_sigs, ov_fn);
			Array<ClValue> oargs = {};
			array_init(&oargs, temporary_allocator());
			array_add(&oargs, ok);
			array_add(&oargs, cl_symbol_value(p->b, CL_I64, fgv));
			array_add(&oargs, cl_iconst(p->b, CL_I64, fpath.len));
			array_add(&oargs, cl_iconst(p->b, CL_I32, pos.line));
			array_add(&oargs, cl_iconst(p->b, CL_I32, pos.column));
			if (osig->has_context) array_add(&oargs, p->context_ptr);
			cl_call(p->b, oref, oargs.data, cast(size_t)oargs.count, nullptr, 0);
		}
		cl_trap(p->b, 3);
		p->block_terminated = true;
		cb_start_block(p, ok_blk);
	}

	// Case 1: #optional_allocator_error / #optional_ok where caller consumes only first value
	if (ct->kind != Type_Tuple && vt->Tuple.variables.count >= 1) {
		Type *first_t = vt->Tuple.variables[0]->type;
		if (val.kind == cbVal_Scalars) {
			cbFlatType fft = cb_flatten_type(first_t);
			if (fft.ok && fft.count <= val.scalars.count) {
				if (fft.count == 1) {
					return cb_scalar_value(val.scalars.vals[0], call_type);
				}
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = call_type;
				out.scalars.count = fft.count;
				for (isize i = 0; i < fft.count; i++) out.scalars.vals[i] = val.scalars.vals[i];
				return out;
			}
		} else if (val.kind == cbVal_Addr) {
			return cb_load_from_ptr(p, val.addr, call_type);
		}
	}

	// Case 2: multi-return where trailing error/ok element is discarded
	if (ct->kind == Type_Tuple && vt->Tuple.variables.count == ct->Tuple.variables.count + 1) {
		if (val.kind == cbVal_Scalars) {
			cbFlatType cft = cb_flatten_type(call_type);
			if (cft.ok && cft.count <= val.scalars.count) {
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = call_type;
				out.scalars.count = cft.count;
				for (isize i = 0; i < cft.count; i++) out.scalars.vals[i] = val.scalars.vals[i];
				return out;
			}
		} else if (val.kind == cbVal_Addr) {
			return cb_load_from_ptr(p, val.addr, call_type);
		}
	}

	return val;
}

gb_internal cbValue cb_emit_param_value(cbProcedure *p, Type *param_type, ParameterValue *pv, Ast *call_node) {
	if (pv == nullptr) {
		return cb_zero_value(p, param_type);
	}
	switch (pv->kind) {
	case ParameterValue_Constant:
		if (pv->proc_entity != nullptr && is_type_proc(param_type)) {
			ClFuncRef fref = cb_import_proc(p, pv->proc_entity);
			return cb_scalar_value(cl_func_addr(p->b, CL_I64, fref), param_type);
		}
		return cb_emit_const_value(p, pv->value, param_type);
	case ParameterValue_Nil:
		return cb_zero_value(p, param_type);
	case ParameterValue_Location: {
		TokenPos pos = call_node != nullptr ? ast_token(call_node).pos : TokenPos{};
		return cb_emit_source_code_location(p, p->name, pos);
	}
	case ParameterValue_Expression:
		return cb_emit_const_value(p, exact_value_string(str_lit("<expr>")), param_type);
	case ParameterValue_Value:
		if (pv->runtime.expr != nullptr) {
			return cb_emit_convert(p, cb_emit_expr(p, pv->runtime.expr, param_type), param_type);
		}
		return cb_zero_value(p, param_type);
	default:
		return cb_zero_value(p, param_type);
	}
}

gb_internal cbValue cb_emit_load_directory(cbProcedure *p, Ast *key_node, Type *res_t) {
	Type *out_t = res_t != nullptr ? res_t : t_load_directory_file_slice;
	LoadDirectoryCache **found = map_get(&p->gen->info->load_directory_map, key_node);
	if (found == nullptr || *found == nullptr) {
		return cb_zero_value(p, out_t);
	}
	LoadDirectoryCache *cache = *found;
	isize count = cache->files.count;
	if (count == 0) {
		return cb_zero_value(p, out_t);
	}
	i64 elem_sz = type_size_of(t_load_directory_file);
	i64 elem_al = gb_max(1, type_align_of(t_load_directory_file));
	i64 name_off = type_offset_of(t_load_directory_file, 0);
	i64 data_off = type_offset_of(t_load_directory_file, 1);
	u8 *buf = gb_alloc_array(temporary_allocator(), u8, count * elem_sz);
	gb_zero_size(buf, count * elem_sz);
	Array<ClDataReloc> relocs = {};
	array_init(&relocs, temporary_allocator());
	for (isize i = 0; i < count; i++) {
		LoadFileCache *file = cache->files[i];
		i64 base = i * elem_sz;
		String file_name = filename_without_directory(file->path);
		if (file_name.len > 0) {
			ClDataId ndid = cb_intern_rodata_blob(p->gen, file_name.text, file_name.len, 1, nullptr, 0, ".ldn.");
			ClDataReloc r = {cast(u32)(base + name_off), CL_RELOC_DATA, ndid, 0};
			array_add(&relocs, r);
			i64 nlen = file_name.len;
			gb_memmove(buf + base + name_off + 8, &nlen, 8);
		}
		if (file->data.len > 0) {
			ClDataId ddid = cb_intern_rodata_blob(p->gen, file->data.text, file->data.len, 1, nullptr, 0, ".ldd.");
			ClDataReloc r = {cast(u32)(base + data_off), CL_RELOC_DATA, ddid, 0};
			array_add(&relocs, r);
			i64 dlen = file->data.len;
			gb_memmove(buf + base + data_off + 8, &dlen, 8);
		}
	}
	ClDataId arr_id = cb_intern_rodata_blob(p->gen, buf, count * elem_sz, elem_al, relocs.data, relocs.count, ".ldarr.");
	ClGlobalValue gv = cl_import_data(p->gen->mod, p->func, arr_id);
	ClValue ptr = cl_symbol_value(p->b, CL_I64, gv);
	cbValue out = {};
	out.kind = cbVal_Scalars;
	out.type = out_t;
	out.scalars.count = 2;
	out.scalars.vals[0] = ptr;
	out.scalars.vals[1] = cl_iconst(p->b, CL_I64, count);
	return out;
}

gb_internal void cb_unpack_tuple_value(cbProcedure *p, cbValue mv, Array<cbValue> *out) {
	Type *rt = mv.type != nullptr ? base_type(mv.type) : nullptr;
	if (rt == nullptr || rt->kind != Type_Tuple) {
		array_add(out, mv);
		return;
	}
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
	for (isize i = 0; i < rt->Tuple.variables.count; i++) {
		array_add(out, cb_zero_value(p, rt->Tuple.variables[i]->type));
	}
}

gb_internal cbValue cb_emit_call(cbProcedure *p, Ast *call_node, Type *type_hint) {
	gb_unused(type_hint);
	Ast *proc_expr = unparen_expr(call_node->CallExpr.proc);

	if (proc_expr != nullptr && proc_expr->kind == Ast_BasicDirective) {
		String dname = proc_expr->BasicDirective.name.string;
		if (dname == "load_directory") {
			return cb_emit_load_directory(p, call_node, call_node->tav.type);
		}
		if (dname == "location") {
			String procedure = p->entity != nullptr ? p->entity->token.string : p->name;
			TokenPos pos = ast_token(proc_expr).pos;
			if (call_node->CallExpr.args.count > 0) {
				Ast *ident = unselector_expr(call_node->CallExpr.args[0]);
				if (ident != nullptr && ident->kind == Ast_Ident) {
					Entity *e = entity_of_node(ident);
					if (e != nullptr) {
						DeclInfo *parent_proc_decl = e->parent_proc_decl.load(std::memory_order_relaxed);
						if (parent_proc_decl != nullptr && parent_proc_decl->entity != nullptr) {
							procedure = parent_proc_decl->entity.load()->token.string;
						} else {
							procedure = str_lit("");
						}
						pos = e->token.pos;
					}
				}
			}
			return cb_emit_source_code_location(p, procedure, pos);
		}
	}

	// Odin parses type conversions like i32(x), f64(y), cstring("..."), f32(i) as Ast_CallExpr with Addressing_Type or Entity_TypeName.
	Entity *maybe_type = entity_of_node(proc_expr);
	if (call_node->CallExpr.args.count == 1 &&
	    proc_expr != nullptr &&
	    (proc_expr->tav.mode == Addressing_Type || (maybe_type != nullptr && maybe_type->kind == Entity_TypeName))) {
		Type *dst_t = call_node->tav.type != nullptr ? call_node->tav.type : (proc_expr->tav.type != nullptr ? proc_expr->tav.type : maybe_type->type);
		return cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[0], dst_t), dst_t);
	}

	Entity *callee = entity_of_node(proc_expr);

	if (callee != nullptr && callee->kind == Entity_Procedure && (callee->flags & EntityFlag_Disabled) != 0) {
		return cb_empty_value(call_node->tav.type);
	}

	// Builtin procedures
	if (callee != nullptr && callee->kind == Entity_Builtin) {
		return cb_emit_builtin_call(p, call_node, cast(BuiltinProcId)callee->Builtin.id);
	}

	// Lower llvm.pow.f16 foreign intrinsic via powf(f32, f32) -> f16
	if (callee != nullptr && callee->kind == Entity_Procedure && callee->Procedure.is_foreign && call_node->CallExpr.args.count == 2) {
		EntityProcedureCold const *pcold = entity_procedure_cold(callee);
		String lname = (pcold != nullptr && pcold->link_name.len != 0) ? pcold->link_name : callee->token.string;
		if (lname == "llvm.pow.f16") {
			ClValue a32 = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[0]), t_f32));
			ClValue b32 = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, call_node->CallExpr.args[1]), t_f32));
			ClSig *csig = cl_sig_new(p->gen->default_cc);
			cl_sig_add_param(csig, CL_F32, CL_PURPOSE_NORMAL);
			cl_sig_add_param(csig, CL_F32, CL_PURPOSE_NORMAL);
			cl_sig_add_return(csig, CL_F32);
			char *err = nullptr;
			ClFuncId fid = cl_declare_func(p->gen->mod, "powf", CL_LINKAGE_IMPORT, csig, &err);
			cl_sig_free(csig);
			ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
			ClValue cargs[2] = {a32, b32};
			ClValue r32 = cl_f32const(p->b, 0.0f);
			cl_call(p->b, fref, cargs, 2, &r32, 1);
			return cb_emit_convert(p, cb_scalar_value(r32, t_f32), call_node->tav.type != nullptr ? call_node->tav.type : t_f16);
		}
	}

	// Darwin Objective-C auto-send for imported/implemented ObjC methods
	if (callee != nullptr && callee->kind == Entity_Procedure) {
		if (ObjcMsgData *msg = map_get(&p->gen->info->objc_msgSend_types, call_node)) {
			return cb_handle_objc_auto_send(p, call_node, callee, *msg);
		}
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
	if (bt->Proc.calling_convention == ProcCC_InlineAsm) {
		if (callee != nullptr && callee->pkg != nullptr && callee->pkg->kind == Package_Runtime &&
		    callee->token.string == "_udiv128by64_amd64" && call_node->CallExpr.args.count == 3) {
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
		cb_errorf(p->gen, "cranelift: inline assembly is not supported in %.*s", LIT(p->name));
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
	// Keep `bt`/`param_tup` as the stripped runtime signature matching `ps->params`, while mapping
	// call-site args against `proc_entity_full_type(callee)` so `$T`/`$const` params do not shift args.
	TypeTuple *param_tup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;
	isize param_count = param_tup != nullptr ? param_tup->variables.count : 0;
	Type *full_proc_type = is_direct ? proc_entity_full_type(callee) : proc_expr->tav.type;
	Type *full_bt = full_proc_type != nullptr ? base_type(full_proc_type) : nullptr;
	TypeTuple *full_tup = (full_bt != nullptr && full_bt->kind == Type_Proc && full_bt->Proc.params != nullptr) ? &full_bt->Proc.params->Tuple : param_tup;
	isize full_count = full_tup != nullptr ? full_tup->variables.count : 0;
	isize *full_to_rt = gb_alloc_array(temporary_allocator(), isize, gb_max(1, full_count));
	if (full_tup == param_tup || full_count == param_count) {
		for (isize i = 0; i < full_count; i++) full_to_rt[i] = i;
	} else {
		isize ri = 0;
		for (isize fi = 0; fi < full_count; fi++) {
			if (full_tup->variables[fi]->kind == Entity_Variable && ri < param_count) {
				full_to_rt[fi] = ri++;
			} else {
				full_to_rt[fi] = -1;
			}
		}
	}

	Array<cbValue> arg_vals = {};
	array_init(&arg_vals, temporary_allocator());
	array_resize(&arg_vals, param_count);
	bool *arg_set = gb_alloc_array(temporary_allocator(), bool, gb_max(1, param_count));
	gb_zero_size(arg_set, gb_max(1, param_count) * sizeof(bool));

	bool has_ellipsis_param = bt->Proc.variadic;
	isize var_start = has_ellipsis_param ? cast(isize)bt->Proc.variadic_index : param_count;
	isize full_var_start = (has_ellipsis_param && full_bt != nullptr && full_bt->kind == Type_Proc && full_bt->Proc.variadic) ? cast(isize)full_bt->Proc.variadic_index : full_count;
	Array<Ast *> var_arg_exprs = {};
	array_init(&var_arg_exprs, temporary_allocator());

	isize full_pos_idx = 0;
	for (isize arg_i = 0; arg_i < call_node->CallExpr.args.count; arg_i++) {
		Ast *arg = call_node->CallExpr.args[arg_i];
		bool later_may_mutate = false;
		for (isize k = arg_i + 1; k < call_node->CallExpr.args.count; k++) {
			if (cb_expr_may_have_side_effects(call_node->CallExpr.args[k])) {
				later_may_mutate = true;
				break;
			}
		}
		if (arg->kind == Ast_FieldValue) {
			String name = arg->FieldValue.field->Ident.token.string;
			for (isize fi = 0; fi < full_count; fi++) {
				if (full_tup->variables[fi]->token.string == name) {
					isize ri = full_to_rt[fi];
					if (ri >= 0) {
						Type *pt = param_tup->variables[ri]->type;
						cbValue av = cb_emit_convert(p, cb_emit_expr(p, arg->FieldValue.value, pt), pt);
						if (later_may_mutate) av = cb_snapshot_if_addr(p, av);
						arg_vals[ri] = av;
						arg_set[ri] = true;
					}
					break;
				}
			}
		} else if (full_pos_idx < full_var_start) {
			Type *arg_bt = arg->tav.type != nullptr ? base_type(arg->tav.type) : nullptr;
			if (arg_bt != nullptr && arg_bt->kind == Type_Tuple && arg_bt->Tuple.variables.count > 1) {
				cbValue mv = cb_emit_expr(p, arg);
				Array<cbValue> parts = {};
				array_init(&parts, temporary_allocator());
				cb_unpack_tuple_value(p, mv, &parts);
				for (isize pi = 0; pi < parts.count && full_pos_idx < full_var_start; pi++) {
					Entity *fe = full_tup->variables[full_pos_idx];
					isize ri = full_to_rt[full_pos_idx];
					full_pos_idx++;
					if (ri < 0) continue;
					if (fe->kind == Entity_TypeName || fe->kind == Entity_Constant) {
						arg_vals[ri] = cb_zero_value(p, fe->type);
						arg_set[ri] = true;
						continue;
					}
					cbValue av = cb_emit_convert(p, parts[pi], fe->type);
					if (later_may_mutate) av = cb_snapshot_if_addr(p, av);
					arg_vals[ri] = av;
					arg_set[ri] = true;
				}
				continue;
			}
			Entity *fe = full_tup->variables[full_pos_idx];
			isize ri = full_to_rt[full_pos_idx];
			full_pos_idx++;
			if (ri < 0) {
				continue;
			}
			if (fe->kind == Entity_TypeName || fe->kind == Entity_Constant) {
				arg_vals[ri] = cb_zero_value(p, fe->type);
				arg_set[ri] = true;
				continue;
			}
			Type *pt = fe->type;
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, arg, pt), pt);
			if (later_may_mutate) av = cb_snapshot_if_addr(p, av);
			arg_vals[ri] = av;
			arg_set[ri] = true;
		} else if (has_ellipsis_param) {
			array_add(&var_arg_exprs, arg);
		}
	}

	// Default parameter values for omitted arguments (including defaults after `..T`, e.g. fmt.println)
	for (isize i = 0; i < param_count; i++) {
		if (!arg_set[i] && (!has_ellipsis_param || i != var_start)) {
			Entity *pe = param_tup->variables[i];
			arg_vals[i] = cb_emit_param_value(p, pe->type, pe->Variable.param_value, call_node);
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
			Array<cbValue> expanded = {};
			array_init(&expanded, temporary_allocator());
			for (isize i = 0; i < var_arg_exprs.count; i++) {
				cbValue raw = cb_emit_expr(p, var_arg_exprs[i], elem_t);
				Type *rt = raw.type != nullptr ? base_type(raw.type) : nullptr;
				if (rt != nullptr && rt->kind == Type_Tuple) {
					if (raw.kind == cbVal_Scalars) {
						isize li = 0;
						for (isize j = 0; j < rt->Tuple.variables.count; j++) {
							Type *ft = rt->Tuple.variables[j]->type;
							cbFlatType fft = cb_flatten_type(ft);
							cbValue part = {};
							if (fft.count == 0) {
								part = cb_empty_value(ft);
							} else if (fft.count == 1) {
								part = cb_scalar_value(raw.scalars.vals[li++], ft);
							} else {
								part.kind = cbVal_Scalars;
								part.type = ft;
								part.scalars.count = fft.count;
								for (isize k = 0; k < fft.count; k++) part.scalars.vals[k] = raw.scalars.vals[li++];
							}
							array_add(&expanded, cb_emit_convert(p, part, elem_t));
						}
					} else if (raw.kind == cbVal_Addr) {
						i64 off = 0;
						for (isize j = 0; j < rt->Tuple.variables.count; j++) {
							Type *ft = rt->Tuple.variables[j]->type;
							i64 fa = gb_max(1, type_align_of(ft));
							off = align_formula_isize(off, fa);
							cbValue part = cb_load_from_ptr(p, off == 0 ? raw.addr : cl_iadd(p->b, raw.addr, cl_iconst(p->b, CL_I64, off)), ft);
							array_add(&expanded, cb_emit_convert(p, part, elem_t));
							off += type_size_of(ft);
						}
					}
				} else {
					array_add(&expanded, cb_snapshot_if_addr(p, cb_emit_convert(p, raw, elem_t)));
				}
			}
			i64 esz = type_size_of(elem_t);
			i64 al = gb_max(1, type_align_of(elem_t));
			i64 total = esz * expanded.count;
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)gb_max(1, total), cb_align_shift(al));
			ClValue base_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
			for (isize i = 0; i < expanded.count; i++) {
				ClValue ep = i == 0 ? base_ptr : cl_iadd(p->b, base_ptr, cl_iconst(p->b, CL_I64, i * esz));
				cb_store_to_ptr(p, ep, expanded[i], elem_t);
			}
			cbValue sv = {};
			sv.kind = cbVal_Scalars;
			sv.type = slice_t;
			sv.scalars.count = 2;
			sv.scalars.vals[0] = base_ptr;
			sv.scalars.vals[1] = cl_iconst(p->b, CL_I64, expanded.count);
			arg_vals[var_start] = sv;
		}
	}

	// Snapshot addr-backed arguments BEFORE calling `callee` if it has a deferred_in/in_out procedure,
	// so mutations inside `callee` or later in the caller scope cannot clobber the deferred call's args.
	Array<cbValue> deferred_in_vals = {};
	bool has_deferred_proc = is_direct && entity_has_deferred_procedure(callee);
	if (has_deferred_proc) {
		DeferredProcedure dp = entity_procedure_cold(callee)->deferred_procedure;
		bool by_ptr = (dp.kind == DeferredProcedure_in_by_ptr ||
		               dp.kind == DeferredProcedure_out_by_ptr ||
		               dp.kind == DeferredProcedure_in_out_by_ptr);
		bool want_in = (dp.kind == DeferredProcedure_in ||
		                dp.kind == DeferredProcedure_in_out ||
		                dp.kind == DeferredProcedure_in_by_ptr ||
		                dp.kind == DeferredProcedure_in_out_by_ptr);
		if (want_in && !by_ptr) {
			array_init(&deferred_in_vals, temporary_allocator());
			for (isize i = 0; i < arg_vals.count; i++) {
				cbValue av = arg_vals[i];
				if (av.kind == cbVal_Addr && av.type != nullptr) {
					i64 sz = gb_max(1, type_size_of(av.type));
					i64 al = gb_max(1, type_align_of(av.type));
					ClValue tmp = cb_alloc_temp_ptr(p, sz, al);
					cb_emit_memcpy(p, tmp, av.addr, sz, al, al);
					av.addr = tmp;
				}
				array_add(&deferred_in_vals, av);
			}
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
		if (!ps->sret_after_first_arg) {
			array_add(&call_args, sret_ptr);
		}
	}

	for (isize i = 0; i < ps->params.count; i++) {
		cb_pack_value_for_abi(p, arg_vals[i], ps->params[i], &call_args);
		if (i == 0 && ps->has_sret && ps->sret_after_first_arg) {
			array_add(&call_args, sret_ptr);
		}
	}

	ClValue closure_fn_ptr = 0;
	if (!is_direct && ps->is_closure) {
		cbValue cv = cb_emit_expr(p, proc_expr);
		ClValue env_ptr = 0;
		if (cv.kind == cbVal_Scalars && cv.scalars.count >= 2) {
			closure_fn_ptr = cv.scalars.vals[0];
			env_ptr = cv.scalars.vals[1];
		} else {
			ClValue cp = cb_value_to_ptr(p, cv);
			closure_fn_ptr = cl_load(p->b, CL_I64, cp, 0, CL_MEM_NORMAL);
			env_ptr = cl_load(p->b, CL_I64, cp, 8, CL_MEM_NORMAL);
		}
		array_add(&call_args, env_ptr);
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
		ClValue fn_ptr = ps->is_closure ? closure_fn_ptr : cb_as_scalar(p, cb_emit_expr(p, proc_expr));
		ClSigRef sig_ref = cl_import_sig(p->func, ps->cl_sig);
		nres = cl_call_indirect(p->b, sig_ref, fn_ptr, call_args.data, cast(size_t)call_args.count, raw_res, CB_MAX_ODIN_DIRECT_LEAVES);
	}
	// Clear any leftover StateFlag_SelectorCallExpr entries after both args and proc_expr have been
	// evaluated so a subsequent AST expansion (#force_inline, defer, #unroll) never reuses a
	// non-dominating SSA value from an earlier expansion.
	if (call_node->CallExpr.args.count > 0 && call_node->CallExpr.args[0] != nullptr) {
		Ast *a0 = call_node->CallExpr.args[0];
		if (a0->state_flags & StateFlag_SelectorCallExpr) {
			map_remove(&p->selector_val_cache, a0);
			map_remove(&p->selector_addr_cache, a0);
		} else if (a0->kind == Ast_UnaryExpr && a0->UnaryExpr.expr != nullptr &&
		           (a0->UnaryExpr.expr->state_flags & StateFlag_SelectorCallExpr)) {
			map_remove(&p->selector_val_cache, a0->UnaryExpr.expr);
			map_remove(&p->selector_addr_cache, a0->UnaryExpr.expr);
		}
	}
	if (proc_expr != nullptr && proc_expr->kind == Ast_SelectorExpr && proc_expr->SelectorExpr.expr != nullptr &&
	    (proc_expr->SelectorExpr.expr->state_flags & StateFlag_SelectorCallExpr)) {
		map_remove(&p->selector_val_cache, proc_expr->SelectorExpr.expr);
		map_remove(&p->selector_addr_cache, proc_expr->SelectorExpr.expr);
	}

	if (bt->Proc.diverging) {
		cl_trap(p->b, 5);
		p->block_terminated = true;
		return cb_empty_value(call_node->tav.type);
	}

	cbValue ret_val = cb_trim_optional_return(p, cb_unpack_value_from_abi(p, ps->ret, raw_res, cast(isize)nres, sret_ptr), call_node->tav.type, call_node, bt);
	if (ps->has_sret && !has_deferred_proc && ret_val.kind == cbVal_Addr && ret_val.addr == sret_ptr) {
		ret_val.owns_slot = true;
	}

	if (has_deferred_proc) {
		DeferredProcedure dp = entity_procedure_cold(callee)->deferred_procedure;
		Entity *dp_ent = dp.entity;
		if (dp_ent != nullptr && dp_ent->kind == Entity_Procedure) {
			(void)cb_declare_proc(p->gen, dp_ent);
			cbProcSig *dsig = *map_get(&p->gen->proc_sigs, dp_ent);
			Array<ClValue> dargs = {};
			array_init(&dargs, temporary_allocator());
			isize di = 0;
			bool by_ptr = (dp.kind == DeferredProcedure_in_by_ptr ||
			               dp.kind == DeferredProcedure_out_by_ptr ||
			               dp.kind == DeferredProcedure_in_out_by_ptr);
			bool want_in = (dp.kind == DeferredProcedure_in ||
			                dp.kind == DeferredProcedure_in_out ||
			                dp.kind == DeferredProcedure_in_by_ptr ||
			                dp.kind == DeferredProcedure_in_out_by_ptr);
			bool want_out = (dp.kind == DeferredProcedure_out ||
			                 dp.kind == DeferredProcedure_in_out ||
			                 dp.kind == DeferredProcedure_out_by_ptr ||
			                 dp.kind == DeferredProcedure_in_out_by_ptr);
			if (dsig->has_sret) {
				i64 ssz = gb_max(1, type_size_of(dsig->ret.type));
				ClStackSlot ss = cl_create_stack_slot(p->b, cast(u32)ssz, 3);
				array_add(&dargs, cl_stack_addr(p->b, CL_I64, ss, 0));
			}
			if (want_in) {
				Array<cbValue> const &in_src = (deferred_in_vals.count > 0) ? deferred_in_vals : arg_vals;
				for (isize i = 0; i < in_src.count && di < dsig->params.count; i++, di++) {
					if (by_ptr) {
						ClValue ptr = cb_value_to_ptr(p, in_src[i]);
						array_add(&dargs, ptr);
					} else {
						cb_pack_value_for_abi(p, in_src[i], dsig->params[di], &dargs);
					}
				}
			}
			if (want_out && di < dsig->params.count) {
				cbValue out_src = ret_val;
				if (!by_ptr && out_src.kind == cbVal_Addr && out_src.type != nullptr) {
					i64 sz = gb_max(1, type_size_of(out_src.type));
					i64 al = gb_max(1, type_align_of(out_src.type));
					ClValue tmp = cb_alloc_temp_ptr(p, sz, al);
					cb_emit_memcpy(p, tmp, out_src.addr, sz, al, al);
					out_src.addr = tmp;
				}
				Type *out_bt = out_src.type != nullptr ? base_type(out_src.type) : nullptr;
				if (out_bt != nullptr && out_bt->kind == Type_Tuple) {
					if (out_src.kind == cbVal_Scalars) {
						isize li = 0;
						for (isize i = 0; i < out_bt->Tuple.variables.count && di < dsig->params.count; i++, di++) {
							Type *ft = out_bt->Tuple.variables[i]->type;
							cbFlatType fft = cb_flatten_type(ft);
							cbValue part = {};
							if (fft.count == 0) part = cb_empty_value(ft);
							else if (fft.count == 1) part = cb_scalar_value(out_src.scalars.vals[li++], ft);
							else {
								part.kind = cbVal_Scalars;
								part.type = ft;
								part.scalars.count = fft.count;
								for (isize k = 0; k < fft.count; k++) part.scalars.vals[k] = out_src.scalars.vals[li++];
							}
							if (by_ptr) array_add(&dargs, cb_value_to_ptr(p, part));
							else cb_pack_value_for_abi(p, part, dsig->params[di], &dargs);
						}
					} else if (out_src.kind == cbVal_Addr) {
						i64 off = 0;
						for (isize i = 0; i < out_bt->Tuple.variables.count && di < dsig->params.count; i++, di++) {
							Type *ft = out_bt->Tuple.variables[i]->type;
							off = align_formula_isize(off, gb_max(1, type_align_of(ft)));
							ClValue fp = off == 0 ? out_src.addr : cl_iadd(p->b, out_src.addr, cl_iconst(p->b, CL_I64, off));
							if (by_ptr) array_add(&dargs, fp);
							else cb_pack_value_for_abi(p, cb_load_from_ptr(p, fp, ft), dsig->params[di], &dargs);
							off += type_size_of(ft);
						}
					}
				} else {
					if (by_ptr) array_add(&dargs, cb_value_to_ptr(p, out_src));
					else cb_pack_value_for_abi(p, out_src, dsig->params[di], &dargs);
				}
			}
			cbDefer d = {};
			d.scope_depth = p->scope_depth;
			d.inline_depth = p->inline_frames.count;
			d.deferred_proc = dp_ent;
			d.deferred_arg_count = dargs.count;
			d.deferred_arg_vars = dargs.count > 0 ? permanent_alloc_array<ClVar>(dargs.count) : nullptr;
			d.saved_has_context = p->has_context;
			d.saved_context_ptr = p->context_ptr;
			for (isize i = 0; i < dargs.count; i++) {
				u32 ty = cl_value_type(p->b, dargs[i]);
				if (ty == CL_VOID) ty = CL_I64;
				d.deferred_arg_vars[i] = cl_declare_var(p->b, ty);
				cl_def_var(p->b, d.deferred_arg_vars[i], dargs[i]);
			}
			array_add(&p->defers, d);
		}
	}

	return ret_val;
}

gb_internal bool cb_try_inline_call(cbProcedure *p, Ast *call_node, Entity *callee, cbValue *out_val) {
	if (!cb_should_inline(p, call_node, callee)) return false;

	DeclInfo *decl = decl_info_of_entity(callee);
	Ast *pl = decl->proc_lit;
	Type *bt = base_type(callee->type);
	TypeTuple *param_tup = bt->Proc.params != nullptr ? &bt->Proc.params->Tuple : nullptr;
	isize param_count = param_tup != nullptr ? param_tup->variables.count : 0;

	// Skip variadic calls in AST inliner for simplicity
	if (bt->Proc.variadic) {
		return false;
	}

	if (p->gen->multi != nullptr) {
		cb_record_inlined_dep(p->gen, callee);
	}

	// Evaluate call arguments in caller scope first (mapping against full poly signature if specialized)
	Type *full_proc_type = proc_entity_full_type(callee);
	Type *full_bt = full_proc_type != nullptr ? base_type(full_proc_type) : nullptr;
	TypeTuple *full_tup = (full_bt != nullptr && full_bt->kind == Type_Proc && full_bt->Proc.params != nullptr) ? &full_bt->Proc.params->Tuple : param_tup;
	isize full_count = full_tup != nullptr ? full_tup->variables.count : 0;
	isize *full_to_rt = gb_alloc_array(temporary_allocator(), isize, gb_max(1, full_count));
	if (full_tup == param_tup || full_count == param_count) {
		for (isize i = 0; i < full_count; i++) full_to_rt[i] = i;
	} else {
		isize ri = 0;
		for (isize fi = 0; fi < full_count; fi++) {
			if (full_tup->variables[fi]->kind == Entity_Variable && ri < param_count) {
				full_to_rt[fi] = ri++;
			} else {
				full_to_rt[fi] = -1;
			}
		}
	}

	Array<cbValue> arg_vals = {};
	array_init(&arg_vals, temporary_allocator());
	array_resize(&arg_vals, param_count);
	bool *arg_set = gb_alloc_array(temporary_allocator(), bool, gb_max(1, param_count));
	gb_zero_size(arg_set, gb_max(1, param_count) * sizeof(bool));

	isize full_pos_idx = 0;
	for (isize arg_i = 0; arg_i < call_node->CallExpr.args.count; arg_i++) {
		Ast *arg = call_node->CallExpr.args[arg_i];
		bool later_may_mutate = false;
		for (isize k = arg_i + 1; k < call_node->CallExpr.args.count; k++) {
			if (cb_expr_may_have_side_effects(call_node->CallExpr.args[k])) {
				later_may_mutate = true;
				break;
			}
		}
		if (arg->kind == Ast_FieldValue) {
			String name = arg->FieldValue.field->Ident.token.string;
			for (isize fi = 0; fi < full_count; fi++) {
				if (full_tup->variables[fi]->token.string == name) {
					isize ri = full_to_rt[fi];
					if (ri >= 0) {
						Type *pt = param_tup->variables[ri]->type;
						cbValue av = cb_emit_convert(p, cb_emit_expr(p, arg->FieldValue.value, pt), pt);
						if (later_may_mutate) av = cb_snapshot_if_addr(p, av);
						arg_vals[ri] = av;
						arg_set[ri] = true;
					}
					break;
				}
			}
		} else if (full_pos_idx < full_count) {
			Type *arg_bt = arg->tav.type != nullptr ? base_type(arg->tav.type) : nullptr;
			if (arg_bt != nullptr && arg_bt->kind == Type_Tuple && arg_bt->Tuple.variables.count > 1) {
				cbValue mv = cb_emit_expr(p, arg);
				Array<cbValue> parts = {};
				array_init(&parts, temporary_allocator());
				cb_unpack_tuple_value(p, mv, &parts);
				for (isize pi = 0; pi < parts.count && full_pos_idx < full_count; pi++) {
					Entity *fe = full_tup->variables[full_pos_idx];
					isize ri = full_to_rt[full_pos_idx];
					full_pos_idx++;
					if (ri < 0) continue;
					if (fe->kind == Entity_TypeName || fe->kind == Entity_Constant) {
						arg_vals[ri] = cb_zero_value(p, fe->type);
						arg_set[ri] = true;
						continue;
					}
					cbValue av = cb_emit_convert(p, parts[pi], fe->type);
					if (later_may_mutate) av = cb_snapshot_if_addr(p, av);
					arg_vals[ri] = av;
					arg_set[ri] = true;
				}
				continue;
			}
			Entity *fe = full_tup->variables[full_pos_idx];
			isize ri = full_to_rt[full_pos_idx];
			full_pos_idx++;
			if (ri < 0) {
				continue;
			}
			if (fe->kind == Entity_TypeName || fe->kind == Entity_Constant) {
				arg_vals[ri] = cb_zero_value(p, fe->type);
				arg_set[ri] = true;
				continue;
			}
			Type *pt = fe->type;
			cbValue av = cb_emit_convert(p, cb_emit_expr(p, arg, pt), pt);
			if (later_may_mutate) av = cb_snapshot_if_addr(p, av);
			arg_vals[ri] = av;
			arg_set[ri] = true;
		}
	}
	for (isize i = 0; i < param_count; i++) {
		if (!arg_set[i]) {
			Entity *pe = param_tup->variables[i];
			arg_vals[i] = cb_emit_param_value(p, pe->type, pe->Variable.param_value, call_node);
		}
	}

	// Collect addr-taken inside callee body (into caller's set; fresh cbLocals isolate shadowed entities)
	bool prev_mut_ctx = p->mutates_context;
	bool prev_has_dyn_alloca = p->has_dyn_alloca;
	p->mutates_context = false;
	cb_collect_addr_taken(p, pl->ProcLit.body, callee->type);
	bool callee_mut_ctx = p->mutates_context;
	p->mutates_context = prev_mut_ctx;
	p->has_dyn_alloca = prev_has_dyn_alloca;

	cbInlineFrame frame = {};
	frame.callee = callee;
	frame.ret_type = cb_unwrap_single_tuple(bt->Proc.results);
	frame.return_block = cl_block_new(p->b);
	frame.defer_depth = p->defers.count;
	frame.loop_depth = p->loops.count;
	frame.has_prev_context = p->has_context;
	frame.prev_context = p->context_ptr;
	frame.prev_ctx_is_param = p->context_is_param;
	frame.prev_ctx_copy_defer_count = p->context_copy_defer_count;
	array_init(&frame.named_results, temporary_allocator());
	map_init(&frame.saved_locals);
	p->context_is_param = true;
	gb_unused(callee_mut_ctx);

	if (frame.ret_type != nullptr && !cb_is_zero_sized(frame.ret_type)) {
		frame.ret_local = cb_create_local(p, nullptr, frame.ret_type);
	}

	// Save & rebind parameter entities to fresh SROA locals
	for (isize i = 0; i < param_count; i++) {
		Entity *pe = param_tup->variables[i];
		if (pe->kind != Entity_Variable) continue;
		if (cbLocal *old = cb_lookup_local(p, pe)) {
			map_set(&frame.saved_locals, pe, old);
		} else {
			map_set(&frame.saved_locals, pe, cast(cbLocal *)nullptr);
		}
		// Large immutable addr-backed params can be referenced directly instead of allocating a
		// duplicate stack slot on every inlined call site.
		if (arg_vals[i].kind == cbVal_Addr && type_size_of(pe->type) > 64) {
			cbLocal *loc = permanent_alloc_item<cbLocal>();
			loc->kind = cbLocal_Ref;
			loc->type = pe->type;
			loc->vars[0] = cl_declare_var(p->b, CL_I64);
			cl_def_var(p->b, loc->vars[0], arg_vals[i].addr);
			map_set(&p->locals, pe, loc);
		} else {
			cbLocal *loc = cb_create_local(p, pe, pe->type);
			cb_store_addr(p, cb_local_to_addr(p, loc), arg_vals[i]);
		}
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
			ParameterValue pv = entity_variable_param_value(re);
			if (pv.kind != ParameterValue_Invalid) {
				cbValue init = cb_emit_param_value(p, re->type, &pv, nullptr);
				cb_store_addr(p, cb_local_to_addr(p, rl), init);
			}
			array_add(&frame.named_results, rl);
		}
	}

	array_add(&p->inline_frames, frame);
	array_add(&p->inline_stack, callee);
	bool prev_inl_dca = p->downcast_assert;
	if (pl->ProcLit.tags & ProcTag_no_downcast_assert) p->downcast_assert = false;
	else if (pl->ProcLit.tags & ProcTag_downcast_assert) p->downcast_assert = true;

	cb_emit_stmt(p, pl->ProcLit.body);
	p->downcast_assert = prev_inl_dca;

	// Fallthrough off end of inlined body
	if (!cb_curr_block_terminated(p)) {
		cbInlineFrame &cur = p->inline_frames[p->inline_frames.count - 1];
		if (cur.ret_local != nullptr && cur.named_results.count > 0) {
			cbValue rval = cb_pack_named_results(p, cur.ret_type, &cur.named_results);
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
	p->context_is_param = popped.prev_ctx_is_param;
	p->context_copy_defer_count = popped.prev_ctx_copy_defer_count;

	cb_start_block(p, popped.return_block);
	if (popped.ret_local != nullptr) {
		*out_val = cb_trim_optional_return(p, cb_load_addr(p, cb_local_to_addr(p, popped.ret_local)), call_node->tav.type, call_node, bt);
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

	// bit_set literal -> OR shifted bits into backing integer
	if (bt->kind == Type_BitSet) {
		u32 bcl = cb_scalar_cl_type(bt);
		if (bcl != CL_VOID) {
			ClValue acc = cl_iconst(p->b, bcl, 0);
			for (Ast *elem : expr->CompoundLit.elems) {
				if (elem->kind == Ast_BinaryExpr &&
				    (elem->BinaryExpr.op.kind == Token_RangeFull || elem->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(elem->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(elem->BinaryExpr.right->tav.value());
					if (elem->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					u64 lo_mask = 0, hi_mask = 0;
					for (i64 v = lo; v <= hi; v++) {
						i64 bit = v - bt->BitSet.lower;
						if (bit >= 0 && bit < 64) lo_mask |= (1ull << bit);
						else if (bit >= 64 && bit < 128) hi_mask |= (1ull << (bit - 64));
					}
					ClValue mval = (bcl == CL_I128)
						? cl_iconst128(p->b, lo_mask, hi_mask)
						: cl_iconst(p->b, bcl, cast(i64)lo_mask);
					acc = cl_bor(p->b, acc, mval);
				} else {
					cbValue ev = cb_emit_expr(p, elem);
					ClValue v = cb_value_to_i64(p, ev);
					ClValue bit_idx = cl_isub(p->b, v, cl_iconst(p->b, CL_I64, bt->BitSet.lower));
					ClValue sh = cl_ireduce(p->b, bcl == CL_I8 ? CL_I8 : CL_I32, bit_idx);
					acc = cl_bor(p->b, acc, cl_ishl(p->b, cl_iconst(p->b, bcl, 1), sh));
				}
			}
			return cb_scalar_value(acc, t);
		}
		// Array-backed bit_set literal
		Type *ut = base_type(bt->BitSet.underlying);
		Type *wt = ut->Array.elem;
		u32 wcl = cb_scalar_cl_type(wt);
		i64 wsz = type_size_of(wt);
		i64 wbits = wsz * 8;
		i64 total_bits = bt->BitSet.upper - bt->BitSet.lower + 1;
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memset_zero(p, ptr, sz, al);
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_BinaryExpr &&
			    (elem->BinaryExpr.op.kind == Token_RangeFull || elem->BinaryExpr.op.kind == Token_RangeHalf)) {
				i64 lo = exact_value_to_i64(elem->BinaryExpr.left->tav.value());
				i64 hi = exact_value_to_i64(elem->BinaryExpr.right->tav.value());
				if (elem->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
				for (i64 v = lo; v <= hi; v++) {
					i64 bit = v - bt->BitSet.lower;
					if (bit >= 0 && bit < total_bits) {
						i64 wi = bit / wbits, bi = bit % wbits;
						ClValue wval = cl_load(p->b, wcl, ptr, cast(i32)(wi * wsz), CL_MEM_NORMAL);
						ClValue m = (wcl == CL_I128)
							? cl_iconst128(p->b, bi < 64 ? (1ull << bi) : 0ull, bi >= 64 ? (1ull << (bi - 64)) : 0ull)
							: cl_iconst(p->b, wcl, cast(i64)(1ull << bi));
						cl_store(p->b, cl_bor(p->b, wval, m), ptr, cast(i32)(wi * wsz), CL_MEM_NORMAL);
					}
				}
			} else {
				cbValue ev = cb_emit_expr(p, elem);
				ClValue v = cb_value_to_i64(p, ev);
				ClValue bit_idx = cl_isub(p->b, v, cl_iconst(p->b, CL_I64, bt->BitSet.lower));
				ClValue in_range = cl_icmp(p->b, CL_ICC_ULT, bit_idx, cl_iconst(p->b, CL_I64, total_bits));
				ClBlock set_blk = cl_block_new(p->b);
				ClBlock next_blk = cl_block_new(p->b);
				cb_emit_brif(p, in_range, set_blk, next_blk);
				cb_start_block(p, set_blk);
				ClValue wi = cl_udiv(p->b, bit_idx, cl_iconst(p->b, CL_I64, wbits));
				ClValue bi = cl_urem(p->b, bit_idx, cl_iconst(p->b, CL_I64, wbits));
				ClValue wptr = cl_iadd(p->b, ptr, cl_imul(p->b, wi, cl_iconst(p->b, CL_I64, wsz)));
				ClValue wval = cl_load(p->b, wcl, wptr, 0, CL_MEM_NORMAL);
				ClValue sh = cl_ireduce(p->b, wcl == CL_I8 ? CL_I8 : CL_I32, bi);
				cl_store(p->b, cl_bor(p->b, wval, cl_ishl(p->b, cl_iconst(p->b, wcl, 1), sh)), wptr, 0, CL_MEM_NORMAL);
				cb_emit_jump(p, next_blk);
				cb_start_block(p, next_blk);
			}
		}
		return cbValue{cbVal_Addr, t, {ptr}};
	}

	// bit_field literal -> pack masked fields into backing integer
	if (bt->kind == Type_BitField) {
		u32 bcl = cb_scalar_cl_type(bt->BitField.backing_type);
		if (bcl != CL_VOID) {
			ClValue acc = cl_iconst(p->b, bcl, 0);
			for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
				Ast *elem = expr->CompoundLit.elems[i];
				isize fi = i;
				Ast *vexpr = elem;
				if (elem->kind == Ast_FieldValue) {
					String fname = elem->FieldValue.field->Ident.token.string;
					vexpr = elem->FieldValue.value;
					fi = -1;
					for (isize k = 0; k < bt->BitField.fields.count; k++) {
						if (bt->BitField.fields[k]->token.string == fname) { fi = k; break; }
					}
				}
				if (fi < 0 || fi >= bt->BitField.fields.count) continue;
				cbValue fv = cb_emit_expr(p, vexpr, bt->BitField.fields[fi]->type);
				ClValue rv = cb_as_scalar(p, fv);
				u32 fcl = cl_value_type(p->b, rv);
				if (fcl != CL_VOID && fcl != bcl) rv = cb_coerce_int(p, rv, fcl, bcl, false);
				i64 bsz = bt->BitField.bit_sizes[fi];
				i64 boff = bt->BitField.bit_offsets[fi];
				u64 mask = bsz >= 64 ? ~0ull : ((1ull << bsz) - 1ull);
				if (bsz < 64) rv = cl_band(p->b, rv, cl_iconst(p->b, bcl, cast(i64)mask));
				if (boff > 0) rv = cl_ishl(p->b, rv, cl_iconst(p->b, bcl, boff));
				acc = cl_bor(p->b, acc, rv);
			}
			return cb_scalar_value(acc, t);
		}
		// Array-backed bit_field (e.g. bit_field [2]u16 { ... })
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, ptr, sz, al);
		cbAddr *base = permanent_alloc_item<cbAddr>();
		*base = {};
		base->kind = cbAddr_Mem;
		base->type = bt->BitField.backing_type;
		base->ptr = ptr;
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			isize fi = i;
			Ast *vexpr = elem;
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				vexpr = elem->FieldValue.value;
				fi = -1;
				for (isize k = 0; k < bt->BitField.fields.count; k++) {
					if (bt->BitField.fields[k]->token.string == fname) { fi = k; break; }
				}
			}
			if (fi < 0 || fi >= bt->BitField.fields.count) continue;
			Type *ft = bt->BitField.fields[fi]->type;
			cbValue fv = cb_emit_convert(p, cb_emit_expr(p, vexpr, ft), ft);
			cbAddr fa = {};
			fa.kind = cbAddr_BitField;
			fa.type = ft;
			fa.base = base;
			fa.bf_backing_type = bt->BitField.backing_type;
			fa.bf_bit_offset = bt->BitField.bit_offsets[fi];
			fa.bf_bit_size = bt->BitField.bit_sizes[fi];
			cb_store_addr(p, fa, fv);
		}
		return cbValue{cbVal_Addr, t, {ptr}};
	}

	// #soa fixed array and #soa slice compound literals
	if (bt->kind == Type_Struct && (bt->Struct.soa_kind == StructSoa_Fixed || bt->Struct.soa_kind == StructSoa_Slice)) {
		Type *elem_t = base_type(bt->Struct.soa_elem);
		isize nf = soa_field_count(bt);
		i64 n = 0;
		if (bt->Struct.soa_kind == StructSoa_Fixed) {
			n = bt->Struct.soa_count;
		} else {
			i64 next_idx = 0;
			for (Ast *elem : expr->CompoundLit.elems) {
				if (elem->kind == Ast_FieldValue) {
					Ast *fe = elem->FieldValue.field;
					if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
						i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
						if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
						if (hi + 1 > n) n = hi + 1;
						next_idx = hi + 1;
					} else {
						i64 k = exact_value_to_i64(fe->tav.value());
						if (k + 1 > n) n = k + 1;
						next_idx = k + 1;
					}
				} else {
					if (next_idx + 1 > n) n = next_idx + 1;
					next_idx++;
				}
			}
		}
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, ptr, sz, al);
		ClValue *col_ptrs = gb_alloc_array(temporary_allocator(), ClValue, gb_max(1, nf));
		for (isize k = 0; k < nf; k++) {
			Type *cft = base_type(bt->Struct.fields[k]->type);
			Type *ft = (cft->kind == Type_Array) ? cft->Array.elem : (cft->kind == Type_MultiPointer ? cft->MultiPointer.elem : cft);
			i64 soff = type_offset_of(bt, k);
			if (bt->Struct.soa_kind == StructSoa_Fixed) {
				col_ptrs[k] = soff == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, soff));
			} else {
				i64 fsz = gb_max(1, type_size_of(ft)), fal = gb_max(1, type_align_of(ft));
				ClValue cptr = cb_alloc_temp_ptr(p, gb_max(1, n * fsz), fal);
				if (!p->in_global_init) cb_emit_memset_zero(p, cptr, n * fsz, fal);
				cl_store(p->b, cptr, ptr, cast(i32)soff, CL_MEM_NORMAL);
				col_ptrs[k] = cptr;
			}
		}
		if (bt->Struct.soa_kind == StructSoa_Slice) {
			i64 loff = type_offset_of(bt, nf);
			cl_store(p->b, cl_iconst(p->b, CL_I64, n), ptr, cast(i32)loff, CL_MEM_NORMAL);
		}
		auto store_elem = [&](i64 idx, cbValue ev) {
			ClValue src_ptr = cb_value_to_ptr(p, ev);
			i32 col = 0;
			cb_soa_store_elem_rec(p, bt, ptr, cl_iconst(p->b, CL_I64, idx), &col, src_ptr, elem_t);
		};
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, elem_t), elem_t);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < n; k++) store_elem(k, ev);
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k >= 0 && k < n) store_elem(k, ev);
					idx = k + 1;
				}
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, elem_t), elem_t);
				if (idx < n) store_elem(idx, ev);
				idx++;
			}
		}
		return cbValue{cbVal_Addr, t, {ptr}};
	}

	// Matrix literal (handles both scalar elements and column/row vector elements)
	if (bt->kind == Type_Matrix) {
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, ptr, sz, al);
		i64 rows = bt->Matrix.row_count;
		i64 cols = bt->Matrix.column_count;
		i64 total = rows * cols;
		bool is_rm = bt->Matrix.is_row_major;
		i64 vec_len = is_rm ? cols : rows;
		i64 esz = type_size_of(bt->Matrix.elem);
		i64 elem_idx = 0;
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			Ast *vexpr = elem->kind == Ast_FieldValue ? elem->FieldValue.value : elem;
			Type *vt = vexpr->tav.type != nullptr ? base_type(vexpr->tav.type) : nullptr;
			if (vt != nullptr && vt->kind == Type_Array) {
				Type *vec_t = alloc_type_array(bt->Matrix.elem, vec_len);
				cbValue vv = cb_emit_convert(p, cb_emit_expr(p, vexpr, vec_t), vec_t);
				for (i64 k = 0; k < vec_len; k++) {
					cbValue cv = (vv.kind == cbVal_Scalars && k < vv.scalars.count)
						? cb_scalar_value(vv.scalars.vals[k], bt->Matrix.elem)
						: cb_load_from_ptr(p, k == 0 ? cb_value_to_ptr(p, vv) : cl_iadd(p->b, cb_value_to_ptr(p, vv), cl_iconst(p->b, CL_I64, k * esz)), bt->Matrix.elem);
					cb_store_matrix_elem(p, ptr, bt, is_rm ? i : k, is_rm ? k : i, cv);
				}
				elem_idx += vec_len;
			} else if (vt != nullptr && vt->kind == Type_Tuple) {
				cbValue tv = cb_emit_expr(p, vexpr);
				isize tn = vt->Tuple.variables.count;
				i64 toff = 0;
				isize li = 0;
				for (isize k = 0; k < tn; k++) {
					Type *ft = vt->Tuple.variables[k]->type;
					cbValue ev = {};
					if (tv.kind == cbVal_Scalars) {
						ev = cb_scalar_value(tv.scalars.vals[li++], ft);
					} else if (tv.kind == cbVal_Addr) {
						toff = align_formula_isize(toff, gb_max(1, type_align_of(ft)));
						ev = cb_load_from_ptr(p, toff == 0 ? tv.addr : cl_iadd(p->b, tv.addr, cl_iconst(p->b, CL_I64, toff)), ft);
						toff += type_size_of(ft);
					}
					if (elem_idx < total) {
						cb_store_matrix_elem(p, ptr, bt, elem_idx / cols, elem_idx % cols, cb_emit_convert(p, ev, bt->Matrix.elem));
					}
					elem_idx++;
				}
			} else if (elem_idx < total) {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, vexpr, bt->Matrix.elem), bt->Matrix.elem);
				cb_store_matrix_elem(p, ptr, bt, elem_idx / cols, elem_idx % cols, ev);
				elem_idx++;
			}
		}
		return cbValue{cbVal_Addr, t, {ptr}};
	}

	// Enumerated array literal
	if (bt->kind == Type_EnumeratedArray) {
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, ptr, sz, al);
		i64 esz = type_size_of(bt->EnumeratedArray.elem);
		i64 minv = exact_value_to_i64(*bt->EnumeratedArray.min_value);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, bt->EnumeratedArray.elem), bt->EnumeratedArray.elem);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value()) - minv;
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value()) - minv;
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < bt->EnumeratedArray.count; k++) {
						if (k >= 0) cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, bt->EnumeratedArray.elem);
					}
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value()) - minv;
					cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, bt->EnumeratedArray.elem);
					idx = k + 1;
				}
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, bt->EnumeratedArray.elem), bt->EnumeratedArray.elem);
				cb_store_to_ptr(p, idx == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, idx * esz)), ev, bt->EnumeratedArray.elem);
				idx++;
			}
		}
		return cbValue{cbVal_Addr, t, {ptr}};
	}

	// SIMD vector literal -> splat / insertlane for 128-bit, stack store for non-128-bit
	if (bt->kind == Type_SimdVector) {
		u32 vcl = cb_scalar_cl_type(t);
		Type *elem_t = bt->SimdVector.elem;
		if (vcl != CL_VOID) {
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
				} else if (elem->tav.type != nullptr && base_type(elem->tav.type)->kind == Type_Tuple) {
					Type *vt = base_type(elem->tav.type);
					cbValue tv = cb_emit_expr(p, elem);
					isize tn = vt->Tuple.variables.count;
					i64 toff = 0;
					isize li = 0;
					for (isize k = 0; k < tn; k++) {
						Type *ft = vt->Tuple.variables[k]->type;
						cbValue ev = {};
						if (tv.kind == cbVal_Scalars) {
							ev = cb_scalar_value(tv.scalars.vals[li++], ft);
						} else if (tv.kind == cbVal_Addr) {
							toff = align_formula_isize(toff, gb_max(1, type_align_of(ft)));
							ev = cb_load_from_ptr(p, toff == 0 ? tv.addr : cl_iadd(p->b, tv.addr, cl_iconst(p->b, CL_I64, toff)), ft);
							toff += type_size_of(ft);
						}
						if (idx < bt->SimdVector.count) {
							vec = cl_insertlane(p->b, vec, cb_as_scalar(p, cb_emit_convert(p, ev, elem_t)), cast(u8)idx);
						}
						idx++;
					}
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
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		i64 esz = type_size_of(elem_t);
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		if (!p->in_global_init) cb_emit_memset_zero(p, ptr, sz, al);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, elem_t), elem_t);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < bt->SimdVector.count; k++) {
						if (k >= 0) cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
					}
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k >= 0 && k < bt->SimdVector.count) {
						cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
					}
					idx = k + 1;
				}
			} else if (elem->tav.type != nullptr && base_type(elem->tav.type)->kind == Type_Tuple) {
				Type *vt = base_type(elem->tav.type);
				cbValue tv = cb_emit_expr(p, elem);
				isize tn = vt->Tuple.variables.count;
				i64 toff = 0;
				isize li = 0;
				for (isize k = 0; k < tn; k++) {
					Type *ft = vt->Tuple.variables[k]->type;
					cbValue ev = {};
					if (tv.kind == cbVal_Scalars) {
						ev = cb_scalar_value(tv.scalars.vals[li++], ft);
					} else if (tv.kind == cbVal_Addr) {
						toff = align_formula_isize(toff, gb_max(1, type_align_of(ft)));
						ev = cb_load_from_ptr(p, toff == 0 ? tv.addr : cl_iadd(p->b, tv.addr, cl_iconst(p->b, CL_I64, toff)), ft);
						toff += type_size_of(ft);
					}
					if (idx < bt->SimdVector.count) {
						cb_store_to_ptr(p, idx == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, idx * esz)), cb_emit_convert(p, ev, elem_t), elem_t);
					}
					idx++;
				}
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, elem_t), elem_t);
				if (idx < bt->SimdVector.count) {
					cb_store_to_ptr(p, idx == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, idx * esz)), ev, elem_t);
				}
				idx++;
			}
		}
		return cbValue{cbVal_Addr, t, {ptr}};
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
		auto set_flat_elem = [&](i64 slot, cbValue ev) {
			if (slot < 0 || slot >= bt->Array.count) return;
			if (eft.count == 1) out.scalars.vals[slot] = cb_as_scalar(p, ev);
			else if (ev.kind == cbVal_Scalars) {
				for (isize j = 0; j < eft.count; j++) out.scalars.vals[slot * eft.count + j] = ev.scalars.vals[j];
			} else if (ev.kind == cbVal_Addr) {
				for (isize j = 0; j < eft.count; j++) {
					out.scalars.vals[slot * eft.count + j] = cl_load(p->b, eft.leaves[j].cl_type, ev.addr, cast(i32)eft.leaves[j].byte_offset, CL_MEM_NORMAL);
				}
			}
		};
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, bt->Array.elem), bt->Array.elem);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi; k++) set_flat_elem(k, ev);
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					set_flat_elem(k, ev);
					idx = k + 1;
				}
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, bt->Array.elem), bt->Array.elem);
				set_flat_elem(idx, ev);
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
				if (elem->FieldValue.field->kind != Ast_Ident) {
					cb_errorf(p->gen, "cranelift: comp-lit field is not Ident (kind=%d) in %.*s", cast(int)elem->FieldValue.field->kind, LIT(p->name));
					continue;
				}
				String fname = elem->FieldValue.field->Ident.token.string;
				Selection sel = lookup_field(bt, string_interner_insert(fname), false, true);
				if (sel.entity == nullptr) {
					cb_errorf(p->gen, "cranelift: comp-lit field '%.*s' not found in %.*s", LIT(fname), LIT(p->name));
					continue;
				}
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
					} else if (fv.kind == cbVal_Addr) {
						for (isize j = 0; j < fft.count; j++) {
							out.scalars.vals[li + j] = cl_load(p->b, fft.leaves[j].cl_type, fv.addr, cast(i32)fft.leaves[j].byte_offset, CL_MEM_NORMAL);
						}
					}
					break;
				}
			}
		}
		return out;
	}

	// Slice literal -> stack-backed array + {ptr, len} (supports ranged FieldValues like `5..=9 = 54`)
	if (bt->kind == Type_Slice) {
		Type *elem_t = bt->Slice.elem;
		i64 n = 0;
		i64 next_idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					if (hi + 1 > n) n = hi + 1;
					next_idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k + 1 > n) n = k + 1;
					next_idx = k + 1;
				}
			} else {
				if (next_idx + 1 > n) n = next_idx + 1;
				next_idx++;
			}
		}
		i64 esz = type_size_of(elem_t);
		i64 al = gb_max(1, type_align_of(elem_t));
		ClValue ptr = cb_alloc_temp_ptr(p, gb_max(1, esz * n), al);
		cb_emit_memset_zero(p, ptr, esz * n, al);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, elem_t), elem_t);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi; k++) {
						cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
					}
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
					idx = k + 1;
				}
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, elem_t), elem_t);
				cb_store_to_ptr(p, idx == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, idx * esz)), ev, elem_t);
				idx++;
			}
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = 2;
		out.scalars.vals[0] = ptr;
		out.scalars.vals[1] = cl_iconst(p->b, CL_I64, n);
		return out;
	}

	// Map literal -> zeroed Raw_Map + __dynamic_map_set per entry
	if (bt->kind == Type_Map) {
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue mptr = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memset_zero(p, mptr, sz, al);
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				cbValue kv = cb_emit_expr(p, elem->FieldValue.field, bt->Map.key);
				cbValue vv = cb_emit_expr(p, elem->FieldValue.value, bt->Map.value);
				cb_emit_map_set(p, mptr, bt, kv, vv, elem);
			}
		}
		return cbValue{cbVal_Addr, t, {mptr}};
	}

	// Fixed-capacity dynamic array literal `[dynamic; N]T{...}`
	if (bt->kind == Type_FixedCapacityDynamicArray) {
		Type *elem_t = bt->FixedCapacityDynamicArray.elem;
		i64 cap = bt->FixedCapacityDynamicArray.capacity;
		i64 esz = gb_max(1, type_size_of(elem_t));
		i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
		ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
		cb_emit_memset_zero(p, ptr, sz, al);
		i64 max_len = 0;
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, elem_t), elem_t);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < cap; k++) {
						cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
						if (k + 1 > max_len) max_len = k + 1;
					}
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k >= 0 && k < cap) {
						cb_store_to_ptr(p, k == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
						if (k + 1 > max_len) max_len = k + 1;
					}
					idx = k + 1;
				}
			} else {
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, elem_t), elem_t);
				if (idx < cap) {
					cb_store_to_ptr(p, idx == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, idx * esz)), ev, elem_t);
					if (idx + 1 > max_len) max_len = idx + 1;
				}
				idx++;
			}
		}
		i64 loff = type_offset_of(bt, 1);
		cl_store(p->b, cl_iconst(p->b, CL_I64, max_len), ptr, cast(i32)loff, CL_MEM_NORMAL);
		return cbValue{cbVal_Addr, t, {ptr}};
	}

	// Dynamic array literal `[dynamic]T{...}` -> heap-alloc via runtime.mem_alloc_bytes
	if (bt->kind == Type_DynamicArray) {
		Type *elem_t = bt->DynamicArray.elem;
		i64 n = 0;
		i64 next_idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					if (hi + 1 > n) n = hi + 1;
					next_idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k + 1 > n) n = k + 1;
					next_idx = k + 1;
				}
			} else {
				if (next_idx + 1 > n) n = next_idx + 1;
				next_idx++;
			}
		}
		i64 esz = gb_max(1, type_size_of(elem_t));
		i64 al = gb_max(1, type_align_of(elem_t));
		i64 sz = gb_max(1, type_size_of(t)), dal = gb_max(1, type_align_of(t));
		ClValue dptr = cb_alloc_temp_ptr(p, sz, dal);
		if (!p->in_global_init) cb_emit_memset_zero(p, dptr, sz, dal);
		ClValue alloc_proc = p->has_context ? cl_load(p->b, CL_I64, p->context_ptr, 0, CL_MEM_NORMAL) : cl_iconst(p->b, CL_I64, 0);
		ClValue alloc_data = p->has_context ? cl_load(p->b, CL_I64, p->context_ptr, 8, CL_MEM_NORMAL) : cl_iconst(p->b, CL_I64, 0);
		cl_store(p->b, alloc_proc, dptr, 24, CL_MEM_NORMAL);
		cl_store(p->b, alloc_data, dptr, 32, CL_MEM_NORMAL);
		if (n > 0) {
			Entity *ma = cb_find_runtime_proc(p->gen, "mem_alloc_bytes");
			if (ma != nullptr) {
				ClFuncRef mref = cb_import_proc(p, ma);
				cbProcSig *msig = *map_get(&p->gen->proc_sigs, ma);
				ClValue m_sret = 0;
				Array<ClValue> margs = {};
				array_init(&margs, temporary_allocator());
				if (msig->has_sret) {
					i64 msz = gb_max(1, type_size_of(msig->ret.type));
					ClStackSlot ms = cl_create_stack_slot(p->b, cast(u32)msz, 3);
					m_sret = cl_stack_addr(p->b, CL_I64, ms, 0);
					array_add(&margs, m_sret);
				}
				array_add(&margs, cl_iconst(p->b, CL_I64, n * esz));
				array_add(&margs, cl_iconst(p->b, CL_I64, al));
				array_add(&margs, alloc_proc);
				array_add(&margs, alloc_data);
				cbValue locv = cb_emit_source_code_location(p, p->name, ast_token(expr).pos);
				cb_pack_value_for_abi(p, locv, msig->params[3], &margs);
				if (msig->has_context) array_add(&margs, p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0));
				ClValue raw[CB_MAX_ODIN_DIRECT_LEAVES] = {};
				size_t nr = cl_call(p->b, mref, margs.data, cast(size_t)margs.count, raw, CB_MAX_ODIN_DIRECT_LEAVES);
				cbValue res = cb_unpack_value_from_abi(p, msig->ret, raw, cast(isize)nr, m_sret);
				ClValue buf_ptr = (res.kind == cbVal_Scalars) ? res.scalars.vals[0] : (res.kind == cbVal_Addr ? cl_load(p->b, CL_I64, res.addr, 0, CL_MEM_NORMAL) : cb_as_scalar(p, res));
				cl_store(p->b, buf_ptr, dptr, 0, CL_MEM_NORMAL);
				cl_store(p->b, cl_iconst(p->b, CL_I64, n), dptr, 8, CL_MEM_NORMAL);
				cl_store(p->b, cl_iconst(p->b, CL_I64, n), dptr, 16, CL_MEM_NORMAL);
				i64 idx = 0;
				for (Ast *elem : expr->CompoundLit.elems) {
					if (elem->kind == Ast_FieldValue) {
						Ast *fe = elem->FieldValue.field;
						cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, elem_t), elem_t);
						if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
							i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
							i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
							if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
							for (i64 k = lo; k <= hi; k++) {
								cb_store_to_ptr(p, k == 0 ? buf_ptr : cl_iadd(p->b, buf_ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
							}
							idx = hi + 1;
						} else {
							i64 k = exact_value_to_i64(fe->tav.value());
							cb_store_to_ptr(p, k == 0 ? buf_ptr : cl_iadd(p->b, buf_ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, elem_t);
							idx = k + 1;
						}
					} else {
						cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem, elem_t), elem_t);
						cb_store_to_ptr(p, idx == 0 ? buf_ptr : cl_iadd(p->b, buf_ptr, cl_iconst(p->b, CL_I64, idx * esz)), ev, elem_t);
						idx++;
					}
				}
			}
		}
		return cbValue{cbVal_Addr, t, {dptr}};
	}

	// `any{data, id}` / `any{data = ..., id = ...}`
	if (bt->kind == Type_Basic && bt->Basic.kind == Basic_any) {
		ClValue data_v = cl_iconst(p->b, CL_I64, 0);
		ClValue id_v = cl_iconst(p->b, CL_I64, 0);
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				if (fname == "data") data_v = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, t_rawptr), t_rawptr));
				else if (fname == "id") id_v = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, t_typeid), t_typeid));
			} else if (i == 0) {
				data_v = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, elem, t_rawptr), t_rawptr));
			} else if (i == 1) {
				id_v = cb_as_scalar(p, cb_emit_convert(p, cb_emit_expr(p, elem, t_typeid), t_typeid));
			}
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = 2;
		out.scalars.vals[0] = data_v;
		out.scalars.vals[1] = id_v;
		return out;
	}

	// Fallback: stack slot (or static data during global init) for large structs/arrays
	i64 sz = gb_max(1, type_size_of(t));
	i64 al = gb_max(1, type_align_of(t));
	ClValue ptr = cb_alloc_temp_ptr(p, sz, al);
	cb_emit_memset_zero(p, ptr, sz, al);
	if (bt->kind == Type_Array) {
		i64 esz = type_size_of(bt->Array.elem);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				cbValue ev = cb_emit_convert(p, cb_emit_expr(p, elem->FieldValue.value, bt->Array.elem), bt->Array.elem);
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					for (i64 k = lo; k <= hi && k < bt->Array.count; k++) {
						cb_store_to_ptr(p, cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, bt->Array.elem);
					}
					idx = hi + 1;
				} else {
					i64 k = exact_value_to_i64(fe->tav.value());
					cb_store_to_ptr(p, cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, k * esz)), ev, bt->Array.elem);
					idx = k + 1;
				}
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
				if (elem->FieldValue.field->kind != Ast_Ident) {
					cb_errorf(p->gen, "cranelift: comp-lit field is not Ident (kind=%d) in %.*s", cast(int)elem->FieldValue.field->kind, LIT(p->name));
					continue;
				}
				String fname = elem->FieldValue.field->Ident.token.string;
				Selection sel = lookup_field(bt, string_interner_insert(fname), false, true);
				if (sel.entity == nullptr) {
					cb_errorf(p->gen, "cranelift: comp-lit field '%.*s' not found in %.*s", LIT(fname), LIT(p->name));
					continue;
				}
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

gb_internal cbValue cb_emit_expr_inner(cbProcedure *p, Ast *expr, Type *type_hint);

gb_internal cbValue cb_emit_expr(cbProcedure *p, Ast *expr, Type *type_hint) {
	if (p->block_terminated) return cb_empty_value(type_hint);
	if (expr != nullptr && (expr->state_flags & StateFlag_SelectorCallExpr)) {
		if (cbValue *cached = map_get(&p->selector_val_cache, expr)) {
			cbValue out = *cached;
			map_remove(&p->selector_val_cache, expr);
			return out;
		}
		cbValue out = cb_emit_expr_inner(p, expr, type_hint);
		map_set(&p->selector_val_cache, expr, out);
		return out;
	}
	return cb_emit_expr_inner(p, expr, type_hint);
}

gb_internal bool cb_is_empty_string_constant(Ast *expr) {
	if (expr != nullptr && expr->tav.value().kind == ExactValue_String && is_type_string(expr->tav.type)) {
		return expr->tav.value().value_string.len == 0;
	}
	return false;
}

gb_internal cbValue cb_emit_expr_inner(cbProcedure *p, Ast *expr, Type *type_hint) {
	if (expr == nullptr) return cb_empty_value(type_hint);
	TokenPos epos = ast_token(expr).pos;
	if (epos.line > 0) p->curr_pos = epos;
	Type *t = expr->tav.type != nullptr ? expr->tav.type : type_hint;
	if (t != nullptr && is_type_untyped(t)) {
		t = (type_hint != nullptr && is_type_typed(type_hint)) ? type_hint : default_type(t);
	}

	if (expr->tav.value().kind == ExactValue_Typeid ||
	    (expr->tav.mode == Addressing_Constant && expr->tav.value().kind != ExactValue_Invalid)) {
		return cb_emit_const_value(p, expr->tav.value(), t);
	}
	if (expr->tav.mode == Addressing_Type || is_ast_type(expr)) {
		Type *tt = t;
		if (expr->kind == Ast_HelperType && expr->HelperType.type != nullptr && expr->HelperType.type->tav.type != nullptr) {
			tt = expr->HelperType.type->tav.type;
		} else if (expr->tav.type != nullptr && is_type_typed(expr->tav.type)) {
			tt = expr->tav.type;
		}
		u64 h = tt != nullptr && is_type_typed(tt) ? type_hash_canonical_type(default_type(tt)) : 0;
		return cb_scalar_value(cl_iconst(p->b, CL_I64, cast(i64)h), t_typeid);
	}

	switch (expr->kind) {
	case Ast_ParenExpr:
		return cb_emit_expr(p, expr->ParenExpr.expr, type_hint);

	case Ast_Implicit:
		if (expr->Implicit.kind == Token_context) {
			ClValue ptr = p->has_context ? p->context_ptr : cl_iconst(p->b, CL_I64, 0);
			return cb_load_lvalue_from_ptr(p, ptr, t != nullptr ? t : t_context);
		}
		return cb_empty_value(t);

	case Ast_Uninit:
		return cb_empty_value(t);

	case Ast_BasicLit:
		return cb_emit_const_value(p, expr->tav.value(), t);

	case Ast_SelectorCallExpr:
		GB_ASSERT(expr->SelectorCallExpr.modified_call);
		return cb_emit_call(p, expr->SelectorCallExpr.call, type_hint);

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
			if ((e->flags & EntityFlag_Captured) != 0) {
				cbAddr ca = cb_resolve_closure_capture_addr(p, e);
				if (ca.kind != cbAddr_Invalid) return cb_load_addr(p, ca);
			}
			if (cbLocal *loc = cb_lookup_local(p, e)) {
				return cb_load_addr(p, cb_local_to_addr(p, loc));
			}
			if ((e->flags & EntityFlag_Using) != 0 && e->using_parent != nullptr) {
				if (t != nullptr && base_type(t)->kind == Type_Slice) {
					Entity *parent = e->using_parent;
					Type *raw_pt = parent->type != nullptr ? base_type(parent->type) : nullptr;
					bool p_is_ptr = (raw_pt != nullptr && raw_pt->kind == Type_Pointer);
					Type *sbt = p_is_ptr ? base_type(raw_pt->Pointer.elem) : raw_pt;
					if (sbt != nullptr && sbt->kind == Type_Struct &&
					    (sbt->Struct.soa_kind == StructSoa_Slice || sbt->Struct.soa_kind == StructSoa_Dynamic || sbt->Struct.soa_kind == StructSoa_FixedCapacityDynamic)) {
						ClValue sp = 0;
						if (cbLocal *ploc = cb_lookup_local(p, parent)) {
							sp = p_is_ptr ? cb_as_scalar(p, cb_load_addr(p, cb_local_to_addr(p, ploc))) : cb_addr_to_ptr(p, cb_local_to_addr(p, ploc));
						} else if ((parent->flags & EntityFlag_Using) != 0 && parent->using_parent != nullptr) {
							cbAddr ua = cb_resolve_using_addr(p, parent);
							sp = p_is_ptr ? cb_as_scalar(p, cb_load_addr(p, ua)) : cb_addr_to_ptr(p, ua);
						} else {
							ClGlobalValue gv = cb_import_global(p, parent);
							ClValue gptr = cl_symbol_value(p->b, CL_I64, gv);
							sp = p_is_ptr ? cl_load(p->b, CL_I64, gptr, 0, CL_MEM_NORMAL) : gptr;
						}
						Selection csel = lookup_field(sbt, entity_interned_name(e), false, true);
						if (csel.entity != nullptr) {
							i64 coff = type_offset_of_from_selection(sbt, csel);
							i64 loff = type_offset_of(sbt, soa_field_count(sbt));
							ClValue col_ptr = cb_soa_has_inline_columns(sbt)
								? (coff == 0 ? sp : cl_iadd(p->b, sp, cl_iconst(p->b, CL_I64, coff)))
								: cl_load(p->b, CL_I64, sp, cast(i32)coff, CL_MEM_NORMAL);
							ClValue slen = cl_load(p->b, CL_I64, sp, cast(i32)loff, CL_MEM_NORMAL);
							cbValue out = {};
							out.kind = cbVal_Scalars;
							out.type = t;
							out.scalars.count = 2;
							out.scalars.vals[0] = col_ptr;
							out.scalars.vals[1] = slen;
							return out;
						}
					}
				}
				cbAddr ua = cb_resolve_using_addr(p, e);
				if (ua.kind != cbAddr_Invalid) return cb_load_addr(p, ua);
			}
			ClGlobalValue gv = cb_import_global(p, e);
			ClValue ptr = entity_variable_cold(e)->thread_local_model.len != 0
				? cl_tls_value(p->b, CL_I64, gv)
				: cl_symbol_value(p->b, CL_I64, gv);
			return cb_load_lvalue_from_ptr(p, ptr, e->type);
		}
		break;
	}

	case Ast_UnaryExpr: {
		TokenKind op = expr->UnaryExpr.op.kind;
		if (op == Token_And) {
			Ast *ue = unparen_expr(expr->UnaryExpr.expr);
			if (ue != nullptr && ue->kind == Ast_TypeAssertion &&
			    t != nullptr && base_type(t)->kind == Type_Tuple && base_type(t)->Tuple.variables.count == 2) {
				Type *tup = base_type(t);
				Type *ptr_t = tup->Tuple.variables[0]->type;
				Type *ok_t = tup->Tuple.variables[1]->type;
				Type *target_t = ue->TypeAssertion.type != nullptr && ue->TypeAssertion.type->tav.type != nullptr
					? ue->TypeAssertion.type->tav.type
					: ue->tav.type;
				if (target_t == nullptr) target_t = type_deref(ptr_t);
				Ast *src_expr = ue->TypeAssertion.expr;
				Type *src_raw = src_expr != nullptr && src_expr->tav.type != nullptr ? base_type(src_expr->tav.type) : nullptr;
				ClValue base_ptr = cl_iconst(p->b, CL_I64, 0);
				Type *st = nullptr;
				if (src_raw != nullptr && src_raw->kind == Type_Pointer) {
					base_ptr = cb_as_scalar(p, cb_emit_expr(p, src_expr));
					st = base_type(src_raw->Pointer.elem);
				} else {
					cbAddr sa = cb_emit_addr(p, src_expr);
					base_ptr = cb_addr_to_ptr(p, sa);
					st = base_type(sa.type != nullptr ? sa.type : (src_expr != nullptr ? src_expr->tav.type : nullptr));
				}
				ClValue ok = cl_iconst(p->b, CL_I8, 0);
				ClValue data_ptr = cl_iconst(p->b, CL_I64, 0);
				if (st != nullptr && st->kind == Type_Basic && st->Basic.kind == Basic_any) {
					data_ptr = cl_load(p->b, CL_I64, base_ptr, 0, CL_MEM_NORMAL);
					ClValue any_id = cl_load(p->b, CL_I64, base_ptr, 8, CL_MEM_NORMAL);
					u64 want_id = type_hash_canonical_type(default_type(target_t));
					ok = cl_icmp(p->b, CL_ICC_EQ, any_id, cl_iconst(p->b, CL_I64, cast(i64)want_id));
				} else if (st != nullptr && st->kind == Type_Union) {
					data_ptr = base_ptr;
					if (is_type_union_maybe_pointer(st)) {
						u32 pcl = cb_scalar_cl_type(st);
						if (pcl == CL_VOID) pcl = CL_I64;
						ClValue pv = cl_load(p->b, pcl, base_ptr, 0, CL_MEM_NORMAL);
						ok = cl_icmp(p->b, CL_ICC_NE, pv, cl_iconst(p->b, pcl, 0));
					} else {
						i64 want_tag = cb_union_variant_index(st, target_t);
						ClValue got_tag = cb_emit_union_tag_load(p, cbValue{cbVal_Addr, st, {base_ptr}}, st);
						ok = cl_icmp(p->b, CL_ICC_EQ, got_tag, cl_iconst(p->b, CL_I64, want_tag));
					}
				}
				ClValue res_ptr = cl_select(p->b, ok, data_ptr, cl_iconst(p->b, CL_I64, 0));
				ClValue ok_v = cb_bool_to_type(p, ok, ok_t);
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = t;
				out.scalars.count = 2;
				out.scalars.vals[0] = res_ptr;
				out.scalars.vals[1] = ok_v;
				return out;
			}
			if (ue != nullptr && ue->kind == Ast_IndexExpr &&
			    t != nullptr && base_type(t)->kind == Type_Tuple && base_type(t)->Tuple.variables.count == 2) {
				Ast *base_expr = ue->IndexExpr.expr;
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
					ClValue map_ptr = map_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, base_expr)) : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
					cbValue key = cb_emit_expr(p, ue->IndexExpr.index, mbt->Map.key);
					ClValue val_ptr = cb_emit_map_get_ptr(p, map_ptr, mbt, key);
					ClValue ok = cl_icmp(p->b, CL_ICC_NE, val_ptr, cl_iconst(p->b, CL_I64, 0));
					Type *ok_t = base_type(t)->Tuple.variables[1]->type;
					cbValue out = {};
					out.kind = cbVal_Scalars;
					out.type = t;
					out.scalars.count = 2;
					out.scalars.vals[0] = val_ptr;
					out.scalars.vals[1] = cb_bool_to_type(p, ok, ok_t);
					return out;
				}
			}
			if (cb_is_context_root(expr->UnaryExpr.expr)) {
				cb_ensure_writable_context(p);
			}
			cbAddr a = cb_emit_addr(p, expr->UnaryExpr.expr);
			if (a.kind == cbAddr_SoaElem && t != nullptr && base_type(t)->kind == Type_SoaPointer) {
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = t;
				out.scalars.count = 2;
				out.scalars.vals[0] = a.ptr;
				out.scalars.vals[1] = a.soa_idx;
				return out;
			}
			return cb_scalar_value(cb_addr_to_ptr(p, a), t);
		}
		cbValue operand = cb_emit_expr(p, expr->UnaryExpr.expr, t);
		if (op == Token_Add) return operand;
		if (op == Token_Sub) {
			if (operand.type && is_type_complex(base_type(operand.type))) {
				Type *ct = base_type(operand.type);
				if (operand.kind == cbVal_Addr) operand = cb_load_from_ptr(p, operand.addr, ct);
				bool is_f16 = (ct->Basic.kind == Basic_complex32);
				ClValue sign_f16 = is_f16 ? cl_iconst(p->b, CL_I16, cast(i64)0x8000) : 0;
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = t;
				out.scalars.count = 2;
				for (int i = 0; i < 2; i++) {
					out.scalars.vals[i] = is_f16
						? cl_bxor(p->b, operand.scalars.vals[i], sign_f16)
						: cl_fneg(p->b, operand.scalars.vals[i]);
				}
				return out;
			}
			if (operand.type && is_type_quaternion(base_type(operand.type))) {
				Type *qt = base_type(operand.type);
				if (operand.kind == cbVal_Addr) operand = cb_load_from_ptr(p, operand.addr, qt);
				bool is_f16 = (qt->Basic.kind == Basic_quaternion64);
				ClValue sign_f16 = is_f16 ? cl_iconst(p->b, CL_I16, cast(i64)0x8000) : 0;
				cbValue out = {};
				out.kind = cbVal_Scalars;
				out.type = t;
				out.scalars.count = 4;
				for (int i = 0; i < 4; i++) {
					out.scalars.vals[i] = is_f16
						? cl_bxor(p->b, operand.scalars.vals[i], sign_f16)
						: cl_fneg(p->b, operand.scalars.vals[i]);
				}
				return out;
			}
			if (operand.type && base_type(operand.type)->kind == Type_Matrix) {
				return cb_emit_binary_op(p, Token_Sub, cb_zero_value(p, operand.type), operand, t);
			}
			if (operand.type && base_type(operand.type)->kind == Type_Array) {
				Type *at = base_type(operand.type);
				Type *et = at->Array.elem;
				if (operand.kind == cbVal_Scalars && cb_scalar_cl_type(et) != CL_VOID) {
					cbValue out = operand;
					out.has_src_ptr = false;
					for (isize i = 0; i < out.scalars.count; i++) {
						out.scalars.vals[i] = cb_is_float_type(et) ? cl_fneg(p->b, out.scalars.vals[i]) : cl_ineg(p->b, out.scalars.vals[i]);
					}
					return out;
				}
				return cb_emit_binary_op(p, Token_Sub, cb_zero_value(p, operand.type), operand, t);
			}
			if (operand.type && base_type(operand.type)->kind == Type_SimdVector) {
				Type *vt = base_type(operand.type);
				Type *et = vt->SimdVector.elem;
				i64 lanes = vt->SimdVector.count;
				u32 vcl = cb_scalar_cl_type(vt);
				bool is_flt = cb_is_float_type(et);
				bool is_f16 = is_flt && type_size_of(et) == 2;
				if (vcl != CL_VOID) {
					ClValue v = cb_as_scalar(p, operand);
					if (is_f16) {
						return cb_scalar_value(cl_bxor(p->b, v, cl_splat(p->b, CL_I16X8, cl_iconst(p->b, CL_I16, cast(i64)0x8000))), t);
					}
					return cb_scalar_value(is_flt ? cl_fneg(p->b, v) : cl_ineg(p->b, v), t);
				}
				i64 esz = gb_max(1, type_size_of(et));
				u32 ecl = cb_scalar_cl_type(et);
				ClValue sptr = cb_value_to_ptr(p, operand);
				ClValue dptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(t)), gb_max(1, type_align_of(t)));
				ClValue sign_f16 = is_f16 ? cl_iconst(p->b, CL_I16, cast(i64)0x8000) : 0;
				for (i64 i = 0; i < lanes; i++) {
					i32 off = cast(i32)(i * esz);
					ClValue la = cl_load(p->b, ecl, sptr, off, CL_MEM_NORMAL);
					ClValue lr = is_f16 ? cl_bxor(p->b, la, sign_f16) : (is_flt ? cl_fneg(p->b, la) : cl_ineg(p->b, la));
					cl_store(p->b, lr, dptr, off, CL_MEM_NORMAL);
				}
				return cb_load_from_ptr(p, dptr, t);
			}
			ClValue v = cb_as_scalar(p, operand);
			if (operand.type && cb_is_float_type(operand.type) && type_size_of(operand.type) == 2) {
				return cb_scalar_value(cl_bxor(p->b, v, cl_iconst(p->b, CL_I16, cast(i64)0x8000)), t);
			}
			u32 vcl = cl_value_type(p->b, v);
			bool is_flt = (vcl == CL_F32 || vcl == CL_F64 || vcl == CL_F32X4 || vcl == CL_F64X2);
			return cb_scalar_value(is_flt ? cl_fneg(p->b, v) : cl_ineg(p->b, v), t);
		}
		if (op == Token_Xor) {
			if (operand.type && base_type(operand.type)->kind == Type_BitSet) {
				Type *bs = base_type(operand.type);
				i64 total_bits = bs->BitSet.upper - bs->BitSet.lower + 1;
				u32 bcl = cb_scalar_cl_type(bs);
				if (bcl != CL_VOID) {
					ClValue inv = cl_bnot(p->b, cb_as_scalar(p, operand));
					i64 wbits = cb_cl_type_size(bcl) * 8;
					if (total_bits > 0 && total_bits < wbits) {
						u64 lo_m = (total_bits >= 64) ? ~0ull : ((1ull << total_bits) - 1ull);
						u64 hi_m = (total_bits <= 64) ? 0ull : ((total_bits >= 128) ? ~0ull : ((1ull << (total_bits - 64)) - 1ull));
						ClValue mask = (bcl == CL_I128) ? cl_iconst128(p->b, lo_m, hi_m) : cl_iconst(p->b, bcl, cast(i64)lo_m);
						inv = cl_band(p->b, inv, mask);
					}
					return cb_scalar_value(inv, t);
				}
				Type *ut = base_type(bs->BitSet.underlying);
				i64 wcount = ut->Array.count;
				Type *wt = ut->Array.elem;
				u32 wcl = cb_scalar_cl_type(wt);
				i64 wsz = type_size_of(wt);
				i64 wbits = wsz * 8;
				ClValue sptr = cb_value_to_ptr(p, operand);
				ClValue dptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(t)), gb_max(1, type_align_of(t)));
				for (i64 w = 0; w < wcount; w++) {
					ClValue wval = cl_bnot(p->b, cl_load(p->b, wcl, sptr, cast(i32)(w * wsz), CL_MEM_NORMAL));
					i64 rem = total_bits - w * wbits;
					if (rem <= 0) {
						wval = cl_iconst(p->b, wcl, 0);
					} else if (rem < wbits) {
						u64 lo_m = (rem >= 64) ? ~0ull : ((1ull << rem) - 1ull);
						u64 hi_m = (rem <= 64) ? 0ull : ((rem >= 128) ? ~0ull : ((1ull << (rem - 64)) - 1ull));
						ClValue mask = (wcl == CL_I128) ? cl_iconst128(p->b, lo_m, hi_m) : cl_iconst(p->b, wcl, cast(i64)lo_m);
						wval = cl_band(p->b, wval, mask);
					}
					cl_store(p->b, wval, dptr, cast(i32)(w * wsz), CL_MEM_NORMAL);
				}
				return cbValue{cbVal_Addr, t, {dptr}};
			}
			if (operand.type && base_type(operand.type)->kind == Type_Array) {
				Type *at = base_type(operand.type);
				Type *et = at->Array.elem;
				if (operand.kind == cbVal_Scalars && cb_scalar_cl_type(et) != CL_VOID) {
					cbValue out = operand;
					out.has_src_ptr = false;
					for (isize i = 0; i < out.scalars.count; i++) {
						out.scalars.vals[i] = cl_bnot(p->b, out.scalars.vals[i]);
					}
					return out;
				}
				i64 n = at->Array.count;
				i64 esz = type_size_of(et);
				ClValue sptr = cb_value_to_ptr(p, operand);
				ClValue dptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(t)), gb_max(1, type_align_of(t)));
				for (i64 k = 0; k < n; k++) {
					cbValue ev = cb_load_from_ptr(p, k == 0 ? sptr : cl_iadd(p->b, sptr, cl_iconst(p->b, CL_I64, k * esz)), et);
					cb_store_to_ptr(p, k == 0 ? dptr : cl_iadd(p->b, dptr, cl_iconst(p->b, CL_I64, k * esz)), cb_scalar_value(cl_bnot(p->b, cb_as_scalar(p, ev)), et), et);
				}
				return cbValue{cbVal_Addr, t, {dptr}};
			}
			if (operand.type && base_type(operand.type)->kind == Type_SimdVector && cb_scalar_cl_type(operand.type) == CL_VOID) {
				Type *vt = base_type(operand.type);
				Type *et = vt->SimdVector.elem;
				i64 lanes = vt->SimdVector.count;
				i64 esz = gb_max(1, type_size_of(et));
				u32 ecl = cb_scalar_cl_type(et);
				ClValue sptr = cb_value_to_ptr(p, operand);
				ClValue dptr = cb_alloc_temp_ptr(p, gb_max(1, type_size_of(t)), gb_max(1, type_align_of(t)));
				for (i64 i = 0; i < lanes; i++) {
					i32 off = cast(i32)(i * esz);
					ClValue la = cl_load(p->b, ecl, sptr, off, CL_MEM_NORMAL);
					cl_store(p->b, cl_bnot(p->b, la), dptr, off, CL_MEM_NORMAL);
				}
				return cb_load_from_ptr(p, dptr, t);
			}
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
			Type *tbt = t != nullptr ? base_type(t) : nullptr;
			if (tbt != nullptr && (tbt->kind == Type_Array || tbt->kind == Type_EnumeratedArray || tbt->kind == Type_Union)) {
				return cb_emit_convert(p, cb_scalar_value(cl_use_var(p->b, res_var), t_bool), t);
			}
			return cb_scalar_value(cb_bool_to_type(p, cl_use_var(p->b, res_var), t), t);
		}
		if (op == Token_CmpEq || op == Token_NotEq) {
			Ast *other = nullptr;
			if (cb_is_empty_string_constant(expr->BinaryExpr.right) &&
			    expr->BinaryExpr.left->tav.type != nullptr &&
			    is_type_string(expr->BinaryExpr.left->tav.type) &&
			    !is_type_union(expr->BinaryExpr.left->tav.type)) {
				other = expr->BinaryExpr.left;
			} else if (cb_is_empty_string_constant(expr->BinaryExpr.left) &&
			           expr->BinaryExpr.right->tav.type != nullptr &&
			           is_type_string(expr->BinaryExpr.right->tav.type) &&
			           !is_type_union(expr->BinaryExpr.right->tav.type)) {
				other = expr->BinaryExpr.right;
			}
			if (other != nullptr) {
				cbValue sv = cb_emit_expr(p, other);
				Type *sbt = base_type(sv.type);
				ClValue is_empty = 0;
				if (is_type_cstring(sbt) || is_type_cstring16(sbt)) {
					ClValue ptr = cb_as_scalar(p, sv);
					ClVar res_v = cl_declare_var(p->b, CL_I8);
					cl_def_var(p->b, res_v, cl_iconst(p->b, CL_I8, 1));
					ClBlock non_nil = cl_block_new(p->b);
					ClBlock done = cl_block_new(p->b);
					cb_emit_brif(p, cl_icmp(p->b, CL_ICC_EQ, ptr, cl_iconst(p->b, CL_I64, 0)), done, non_nil);
					cb_start_block(p, non_nil);
					u32 cty = is_type_cstring16(sbt) ? CL_I16 : CL_I8;
					ClValue first = cl_load(p->b, cty, ptr, 0, CL_MEM_NORMAL);
					cl_def_var(p->b, res_v, cl_icmp(p->b, CL_ICC_EQ, first, cl_iconst(p->b, cty, 0)));
					cb_emit_jump(p, done);
					cb_start_block(p, done);
					is_empty = cl_use_var(p->b, res_v);
				} else {
					ClValue slen = (sv.kind == cbVal_Addr) ? cl_load(p->b, CL_I64, sv.addr, 8, CL_MEM_NORMAL) : sv.scalars.vals[1];
					is_empty = cl_icmp(p->b, CL_ICC_EQ, slen, cl_iconst(p->b, CL_I64, 0));
				}
				ClValue out_b = (op == Token_CmpEq) ? is_empty : cl_bxor(p->b, is_empty, cl_iconst(p->b, CL_I8, 1));
				if (t != nullptr && base_type(t)->kind == Type_Union) {
					return cb_emit_convert(p, cb_scalar_value(out_b, t_bool), t);
				}
				return cb_scalar_value(cb_bool_to_type(p, out_b, t), t);
			}
		}
		cbValue lhs = cb_emit_expr(p, expr->BinaryExpr.left);
		if (cb_expr_may_have_side_effects(expr->BinaryExpr.right)) {
			lhs = cb_snapshot_if_addr(p, lhs);
		}
		cbValue rhs = cb_emit_expr(p, expr->BinaryExpr.right);
		Type *res_t = t;
		if (res_t != nullptr && base_type(res_t)->kind == Type_Union) {
			if (op == Token_CmpEq || op == Token_NotEq || op == Token_Lt || op == Token_LtEq || op == Token_Gt || op == Token_GtEq) {
				res_t = t_bool;
			} else {
				res_t = lhs.type;
			}
		}
		cbValue bres = cb_emit_binary_op(p, op, lhs, rhs, res_t);
		return (t != nullptr && base_type(t)->kind == Type_Union) ? cb_emit_convert(p, bres, t) : bres;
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
		Type *pvt = pv.type != nullptr ? base_type(pv.type) : nullptr;
		if (pvt != nullptr && pvt->kind == Type_SoaPointer) {
			ClValue sp = 0, idx = 0;
			if (pv.kind == cbVal_Scalars && pv.scalars.count >= 2) {
				sp = pv.scalars.vals[0];
				idx = pv.scalars.vals[1];
			} else {
				ClValue pptr = cb_value_to_ptr(p, pv);
				sp = cl_load(p->b, CL_I64, pptr, 0, CL_MEM_NORMAL);
				idx = cl_load(p->b, CL_I64, pptr, 8, CL_MEM_NORMAL);
			}
			Type *soa_t = base_type(pvt->SoaPointer.elem);
			cbAddr a = {};
			a.kind = cbAddr_SoaElem;
			a.type = soa_t->Struct.soa_elem;
			a.ptr = sp;
			a.soa_idx = idx;
			a.soa_struct_type = soa_t;
			return cb_load_addr(p, a);
		}
		return cb_load_lvalue_from_ptr(p, cb_as_scalar(p, pv), t);
	}

	case Ast_SelectorExpr: {
		// Package-qualified entity (pkg.proc, pkg.const, pkg.var)
		Entity *sel_base_ent = entity_of_node(expr->SelectorExpr.expr);
		bool is_pkg_qual = (sel_base_ent != nullptr && sel_base_ent->kind == Entity_ImportName);
		if (Entity *qe = entity_of_node(expr)) {
			if (qe->kind == Entity_Constant) {
				return cb_emit_const_value(p, qe->Constant.value, t);
			}
			if (qe->kind == Entity_TypeName) {
				u64 h = type_hash_canonical_type(default_type(qe->type));
				return cb_scalar_value(cl_iconst(p->b, CL_I64, cast(i64)h), t_typeid);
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
				return cb_load_lvalue_from_ptr(p, ptr, qe->type);
			}
		}
		// Handle swizzle on rvalue too (e.g. (a + b).xy or ptr.xz)
		if (expr->SelectorExpr.swizzle_count >= 2) {
			cbValue base = cb_emit_expr(p, expr->SelectorExpr.expr);
			Type *bt = base_type(expr->SelectorExpr.expr->tav.type);
			if (bt != nullptr && bt->kind == Type_Pointer) {
				base = cb_load_from_ptr(p, cb_as_scalar(p, base), bt->Pointer.elem);
				bt = base_type(bt->Pointer.elem);
			}
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = t;
			out.scalars.count = expr->SelectorExpr.swizzle_count;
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
		// #soa[]Sub view selector (e.g. fixed.pos, slice[1:4].pos, pd.pos, capacity.pos, n.p, n.p.pos)
		if (t != nullptr && is_type_soa_slice(t)) {
			Ast *sbase = expr->SelectorExpr.expr;
			Type *raw_bt = sbase->tav.type != nullptr ? base_type(sbase->tav.type) : nullptr;
			if (raw_bt != nullptr) {
				bool s_is_ptr = (raw_bt->kind == Type_Pointer);
				Type *eff_bt = s_is_ptr ? base_type(raw_bt->Pointer.elem) : raw_bt;
				String fname = expr->SelectorExpr.selector->Ident.token.string;
				if (eff_bt != nullptr && eff_bt->kind == Type_Struct && eff_bt->Struct.soa_kind != StructSoa_None) {
					ClValue sp = s_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, sbase))
						: (sbase->kind == Ast_SliceExpr || sbase->kind == Ast_SelectorExpr && is_type_soa_slice(sbase->tav.type))
							? cb_value_to_ptr(p, cb_emit_expr(p, sbase))
							: cb_addr_to_ptr(p, cb_emit_addr(p, sbase));
					ClValue sub_ptr = cb_emit_soa_sub_slice_ptr(p, sp, eff_bt, fname, t);
					if (sub_ptr != 0) {
						return cb_load_from_ptr(p, sub_ptr, t);
					}
				}
			}
		}
		// #soa[]T / #soa[dynamic]T column slice selector (e.g. d.x, pd.y, h.x via `using ps: #soa[]P`)
		if (t != nullptr && base_type(t)->kind == Type_Slice) {
			Ast *sbase = expr->SelectorExpr.expr;
			Type *raw_bt = sbase->tav.type != nullptr ? base_type(sbase->tav.type) : nullptr;
			if (raw_bt != nullptr) {
				bool s_is_ptr = (raw_bt->kind == Type_Pointer);
				Type *eff_bt = s_is_ptr ? base_type(raw_bt->Pointer.elem) : raw_bt;
				String fname = expr->SelectorExpr.selector->Ident.token.string;
				if (eff_bt != nullptr && eff_bt->kind == Type_Struct) {
					if (eff_bt->Struct.soa_kind == StructSoa_Slice || eff_bt->Struct.soa_kind == StructSoa_Dynamic || eff_bt->Struct.soa_kind == StructSoa_FixedCapacityDynamic) {
						Selection csel = lookup_field(eff_bt, string_interner_insert(fname), false, true);
						if (csel.entity != nullptr && !csel.indirect) {
							ClValue sp = s_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, sbase)) : cb_addr_to_ptr(p, cb_emit_addr(p, sbase));
							i64 coff = type_offset_of_from_selection(eff_bt, csel);
							i64 loff = type_offset_of(eff_bt, soa_field_count(eff_bt));
							cbValue out = {};
							out.kind = cbVal_Scalars;
							out.type = t;
							out.scalars.count = 2;
							out.scalars.vals[0] = cb_soa_has_inline_columns(eff_bt)
								? (coff == 0 ? sp : cl_iadd(p->b, sp, cl_iconst(p->b, CL_I64, coff)))
								: cl_load(p->b, CL_I64, sp, cast(i32)coff, CL_MEM_NORMAL);
							out.scalars.vals[1] = cl_load(p->b, CL_I64, sp, cast(i32)loff, CL_MEM_NORMAL);
							return out;
						}
					} else if (eff_bt->Struct.soa_kind == StructSoa_None) {
						Selection csel = lookup_field(eff_bt, string_interner_insert(fname), false, true);
						if (csel.entity != nullptr && csel.index.count >= 2) {
							Selection psub = csel;
							psub.index.count -= 1;
							Type *cur_t = eff_bt;
							for (isize k = 0; k < psub.index.count; k++) {
								cur_t = base_type(cur_t);
								if (cur_t->kind == Type_Pointer) cur_t = base_type(cur_t->Pointer.elem);
								if (cur_t->kind == Type_Struct) cur_t = cur_t->Struct.fields[psub.index[k]]->type;
							}
							Type *soa_bt = base_type(cur_t);
							bool embedded_ptr = (soa_bt != nullptr && soa_bt->kind == Type_Pointer);
							if (embedded_ptr) soa_bt = base_type(soa_bt->Pointer.elem);
							if (soa_bt != nullptr && soa_bt->kind == Type_Struct &&
							    (soa_bt->Struct.soa_kind == StructSoa_Slice || soa_bt->Struct.soa_kind == StructSoa_Dynamic || soa_bt->Struct.soa_kind == StructSoa_FixedCapacityDynamic)) {
								ClValue cur_ptr = s_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, sbase)) : cb_addr_to_ptr(p, cb_emit_addr(p, sbase));
								Type *walk_t = eff_bt;
								for (isize k = 0; k < psub.index.count; k++) {
									walk_t = base_type(walk_t);
									if (walk_t->kind == Type_Pointer) {
										cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
										walk_t = base_type(walk_t->Pointer.elem);
									}
									i64 off = type_offset_of(walk_t, psub.index[k]);
									if (off != 0) cur_ptr = cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, off));
									walk_t = walk_t->Struct.fields[psub.index[k]]->type;
								}
								if (embedded_ptr) cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
								i64 col_idx = csel.index[csel.index.count - 1];
								i64 coff = type_offset_of(soa_bt, col_idx);
								i64 loff = type_offset_of(soa_bt, soa_field_count(soa_bt));
								cbValue out = {};
								out.kind = cbVal_Scalars;
								out.type = t;
								out.scalars.count = 2;
								out.scalars.vals[0] = cb_soa_has_inline_columns(soa_bt)
									? (coff == 0 ? cur_ptr : cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, coff)))
									: cl_load(p->b, CL_I64, cur_ptr, cast(i32)coff, CL_MEM_NORMAL);
								out.scalars.vals[1] = cl_load(p->b, CL_I64, cur_ptr, cast(i32)loff, CL_MEM_NORMAL);
								return out;
							}
						}
					}
				}
			}
		}
		// Single field on rvalue scalar aggregate (e.g. get_vec().x)
		Ast *base_expr = expr->SelectorExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		if (bt && bt->kind != Type_Pointer && base_expr->kind != Ast_Ident && expr->tav.mode != Addressing_Variable) {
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
				if (idx >= 0) {
					cbFlatType eft = cb_flatten_type(bt->Array.elem);
					if (eft.ok && eft.count >= 1 && (idx + 1) * eft.count <= bv.scalars.count) {
						if (eft.count == 1) return cb_scalar_value(bv.scalars.vals[idx], t);
						cbValue out = {};
						out.kind = cbVal_Scalars;
						out.type = t;
						out.scalars.count = eft.count;
						for (isize k = 0; k < eft.count; k++) out.scalars.vals[k] = bv.scalars.vals[idx * eft.count + k];
						return out;
					}
				}
			}
			ClValue ptr = cb_value_to_ptr(p, bv);
			String fname = expr->SelectorExpr.selector->Ident.token.string;
			if (bt->kind == Type_Struct) {
				Selection sel = lookup_field(bt, string_interner_insert(fname), false, true);
				if (sel.entity != nullptr && !sel.is_bit_field) {
					if (!sel.indirect) {
						i64 off = type_offset_of_from_selection(bt, sel);
						return cb_load_from_ptr(p, off == 0 ? ptr : cl_iadd(p->b, ptr, cl_iconst(p->b, CL_I64, off)), t);
					}
					Type *ft_cur = bt;
					ClValue cur_ptr = ptr;
					for (isize k = 0; k < sel.index.count; k++) {
						ft_cur = base_type(ft_cur);
						if (ft_cur->kind == Type_Pointer) {
							cur_ptr = cl_load(p->b, CL_I64, cur_ptr, 0, CL_MEM_NORMAL);
							ft_cur = base_type(ft_cur->Pointer.elem);
						}
						i64 step_off = type_offset_of(ft_cur, sel.index[k]);
						if (step_off != 0) cur_ptr = cl_iadd(p->b, cur_ptr, cl_iconst(p->b, CL_I64, step_off));
						if (ft_cur->kind == Type_Struct) ft_cur = ft_cur->Struct.fields[sel.index[k]]->type;
						else if (ft_cur->kind == Type_Array) ft_cur = ft_cur->Array.elem;
					}
					return cb_load_from_ptr(p, cur_ptr, t);
				}
			}
		}
		return cb_load_addr(p, cb_emit_addr(p, expr));
	}

	case Ast_IndexExpr: {
		Ast *base_expr = expr->IndexExpr.expr;
		Type *bt = base_expr->tav.type != nullptr ? base_type(base_expr->tav.type) : nullptr;
		bool idx_is_ptr = (bt != nullptr && bt->kind == Type_Pointer);
		Type *eff_bt = idx_is_ptr ? base_type(bt->Pointer.elem) : bt;
		if (eff_bt && eff_bt->kind == Type_Map) {
			ClValue map_ptr = idx_is_ptr ? cb_as_scalar(p, cb_emit_expr(p, base_expr)) : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			cbValue key = cb_emit_expr(p, expr->IndexExpr.index, eff_bt->Map.key);
			ClValue val_ptr = cb_emit_map_get_ptr(p, map_ptr, eff_bt, key);
			ClValue ok = cl_icmp(p->b, CL_ICC_NE, val_ptr, cl_iconst(p->b, CL_I64, 0));
			Type *val_t = eff_bt->Map.value;
			cbLocal *val_loc = cb_create_local(p, nullptr, val_t);
			cb_store_addr(p, cb_local_to_addr(p, val_loc), cb_zero_value(p, val_t));
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock end_blk = cl_block_new(p->b);
			cb_emit_brif(p, ok, ok_blk, end_blk);
			cb_start_block(p, ok_blk);
			cb_store_addr(p, cb_local_to_addr(p, val_loc), cb_load_from_ptr(p, val_ptr, val_t));
			cb_emit_jump(p, end_blk);
			cb_start_block(p, end_blk);
			cbValue loaded = cb_load_addr(p, cb_local_to_addr(p, val_loc));
			if (t != nullptr && base_type(t)->kind == Type_Tuple && base_type(t)->Tuple.variables.count == 2) {
				cbFlatType vft = cb_flatten_type(val_t);
				cbValue out = {};
				if (vft.ok && vft.count + 1 <= CB_MAX_SROA_LEAVES) {
					out.kind = cbVal_Scalars;
					out.type = t;
					if (vft.count == 0) {
						out.kind = cbVal_Scalar;
						out.scalar = ok;
					} else if (vft.count == 1) {
						out.scalars.count = 2;
						out.scalars.vals[0] = cb_as_scalar(p, loaded);
						out.scalars.vals[1] = ok;
					} else {
						out.scalars.count = vft.count + 1;
						for (isize i = 0; i < vft.count; i++) out.scalars.vals[i] = loaded.scalars.vals[i];
						out.scalars.vals[vft.count] = ok;
					}
					return out;
				}
				i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
				ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
				ClValue ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
				cb_store_to_ptr(p, ptr, loaded, val_t);
				cl_store(p->b, ok, ptr, cast(i32)type_size_of(val_t), CL_MEM_NORMAL);
				return cbValue{cbVal_Addr, t, {ptr}};
			}
			return loaded;
		}
		if (bt && bt->kind == Type_Array && expr->IndexExpr.index->tav.mode == Addressing_Constant && base_expr->kind != Ast_Ident && expr->tav.mode != Addressing_Variable) {
			cbValue bv = cb_emit_expr(p, base_expr);
			if (bv.kind == cbVal_Scalars) {
				i64 ci = exact_value_to_i64(expr->IndexExpr.index->tav.value());
				cbFlatType eft = cb_flatten_type(bt->Array.elem);
				if (eft.ok && eft.count >= 1 && (ci + 1) * eft.count <= bv.scalars.count) {
					if (eft.count == 1) {
						return cb_scalar_value(bv.scalars.vals[ci], t);
					}
					cbValue out = {};
					out.kind = cbVal_Scalars;
					out.type = t;
					out.scalars.count = eft.count;
					for (isize k = 0; k < eft.count; k++) {
						out.scalars.vals[k] = bv.scalars.vals[ci * eft.count + k];
					}
					return out;
				}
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
		bool slice_is_ptr = (bt->kind == Type_Pointer);
		ClValue slice_base_ptr = 0;
		if (slice_is_ptr) {
			slice_base_ptr = cb_as_scalar(p, cb_emit_expr(p, base_expr));
			bt = base_type(bt->Pointer.elem);
		}
		if (bt->kind == Type_Struct && bt->Struct.soa_kind != StructSoa_None) {
			ClValue soa_ptr = slice_is_ptr ? slice_base_ptr : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			isize nf = soa_field_count(bt);
			ClValue total_len_soa = (bt->Struct.soa_kind == StructSoa_Fixed)
				? cl_iconst(p->b, CL_I64, bt->Struct.soa_count)
				: cl_load(p->b, CL_I64, cl_iadd(p->b, soa_ptr, cl_iconst(p->b, CL_I64, type_offset_of(bt, nf))), 0, CL_MEM_NORMAL);
			ClValue lo = cl_iconst(p->b, CL_I64, 0);
			if (expr->SliceExpr.low != nullptr) {
				cbValue lv = cb_emit_expr(p, expr->SliceExpr.low, t_int);
				lo = cb_value_to_i64(p, lv);
			}
			ClValue hi = total_len_soa;
			if (expr->SliceExpr.high != nullptr) {
				cbValue hv = cb_emit_expr(p, expr->SliceExpr.high, t_int);
				hi = cb_value_to_i64(p, hv);
			}
			Type *rt = base_type(t);
			i64 rsz = gb_max(1, type_size_of(rt)), ral = gb_max(1, type_align_of(rt));
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)rsz, cb_align_shift(ral));
			ClValue res_ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
			for (isize k = 0; k < nf; k++) {
				Type *cft = base_type(bt->Struct.fields[k]->type);
				Type *ft = (cft->kind == Type_Array) ? cft->Array.elem : (cft->kind == Type_MultiPointer ? cft->MultiPointer.elem : cft);
				i64 soff = type_offset_of(bt, k);
				ClValue fbase = cb_soa_has_inline_columns(bt)
					? (soff == 0 ? soa_ptr : cl_iadd(p->b, soa_ptr, cl_iconst(p->b, CL_I64, soff)))
					: cl_load(p->b, CL_I64, soff == 0 ? soa_ptr : cl_iadd(p->b, soa_ptr, cl_iconst(p->b, CL_I64, soff)), 0, CL_MEM_NORMAL);
				ClValue new_fptr = cl_iadd(p->b, fbase, cl_imul(p->b, lo, cl_iconst(p->b, CL_I64, type_size_of(ft))));
				cl_store(p->b, new_fptr, res_ptr, cast(i32)type_offset_of(rt, k), CL_MEM_NORMAL);
			}
			cl_store(p->b, cl_isub(p->b, hi, lo), res_ptr, cast(i32)type_offset_of(rt, nf), CL_MEM_NORMAL);
			return cbValue{cbVal_Addr, t, {res_ptr}};
		}
		if (bt->kind == Type_Array) {
			data_ptr = slice_is_ptr ? slice_base_ptr : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			total_len = cl_iconst(p->b, CL_I64, bt->Array.count);
			elem_sz = type_size_of(bt->Array.elem);
		} else if (bt->kind == Type_EnumeratedArray) {
			data_ptr = slice_is_ptr ? slice_base_ptr : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			total_len = cl_iconst(p->b, CL_I64, bt->EnumeratedArray.count);
			elem_sz = type_size_of(bt->EnumeratedArray.elem);
		} else if (bt->kind == Type_Slice) {
			if (slice_is_ptr) {
				data_ptr = cl_load(p->b, CL_I64, slice_base_ptr, 0, CL_MEM_NORMAL);
				total_len = cl_load(p->b, CL_I64, slice_base_ptr, 8, CL_MEM_NORMAL);
			} else {
				cbValue sv = cb_emit_expr(p, base_expr);
				data_ptr = sv.scalars.vals[0];
				total_len = sv.scalars.vals[1];
			}
			elem_sz = type_size_of(bt->Slice.elem);
		} else if (bt->kind == Type_Basic && (bt->Basic.kind == Basic_string || bt->Basic.kind == Basic_string16)) {
			if (slice_is_ptr) {
				data_ptr = cl_load(p->b, CL_I64, slice_base_ptr, 0, CL_MEM_NORMAL);
				total_len = cl_load(p->b, CL_I64, slice_base_ptr, 8, CL_MEM_NORMAL);
			} else {
				cbValue sv = cb_emit_expr(p, base_expr);
				data_ptr = sv.scalars.vals[0];
				total_len = sv.scalars.vals[1];
			}
			elem_sz = (bt->Basic.kind == Basic_string16) ? 2 : 1;
		} else if (bt->kind == Type_DynamicArray) {
			ClValue ap = slice_is_ptr ? slice_base_ptr : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			data_ptr = cl_load(p->b, CL_I64, ap, 0, CL_MEM_NORMAL);
			total_len = cl_load(p->b, CL_I64, ap, 8, CL_MEM_NORMAL);
			elem_sz = type_size_of(bt->DynamicArray.elem);
		} else if (bt->kind == Type_FixedCapacityDynamicArray) {
			ClValue ap = slice_is_ptr ? slice_base_ptr : cb_addr_to_ptr(p, cb_emit_addr(p, base_expr));
			data_ptr = ap;
			total_len = cl_load(p->b, CL_I64, ap, cast(i32)type_offset_of(bt, 1), CL_MEM_NORMAL);
			elem_sz = type_size_of(bt->FixedCapacityDynamicArray.elem);
		} else if (bt->kind == Type_MultiPointer) {
			data_ptr = slice_is_ptr ? cl_load(p->b, CL_I64, slice_base_ptr, 0, CL_MEM_NORMAL) : cb_as_scalar(p, cb_emit_expr(p, base_expr));
			total_len = cl_iconst(p->b, CL_I64, 0x7fffffffffffffffLL);
			elem_sz = type_size_of(bt->MultiPointer.elem);
		}
		ClValue lo = cl_iconst(p->b, CL_I64, 0);
		if (expr->SliceExpr.low != nullptr) {
			cbValue lv = cb_emit_expr(p, expr->SliceExpr.low, t_int);
			if (bt->kind == Type_MultiPointer && expr->SliceExpr.high == nullptr) {
				// Match LLVM's `LLVMBuildGEP2` on `ptr[low:]` (no high), which sign-extends <64-bit indices.
				ClValue sv = cb_as_scalar(p, lv);
				u32 st = cl_value_type(p->b, sv);
				if (st == CL_I8 || st == CL_I16 || st == CL_I32) {
					lo = cl_sextend(p->b, CL_I64, sv);
				} else {
					lo = cb_value_to_i64(p, lv);
				}
			} else {
				lo = cb_value_to_i64(p, lv);
			}
		}
		ClValue hi = total_len;
		if (expr->SliceExpr.high != nullptr) {
			cbValue hv = cb_emit_expr(p, expr->SliceExpr.high, t_int);
			hi = cb_value_to_i64(p, hv);
		}
		if (!build_context.no_bounds_check && p->no_bounds_check_depth == 0 && !(expr->state_flags & StateFlag_no_bounds_check) &&
		    !(expr->state_flags & StateFlag_bounds_check_proven) && bt->kind != Type_MultiPointer) {
			ClValue lo_bad = cl_icmp(p->b, CL_ICC_SLT, lo, cl_iconst(p->b, CL_I64, 0));
			ClValue hi_bad = cl_icmp(p->b, CL_ICC_SLT, hi, lo);
			ClValue len_bad = cl_icmp(p->b, CL_ICC_SGT, hi, total_len);
			ClValue bad = cl_bor(p->b, lo_bad, cl_bor(p->b, hi_bad, len_bad));
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock err_blk = cl_block_new(p->b);
			cb_emit_brif(p, bad, err_blk, ok_blk);
			cb_start_block(p, err_blk);
			Entity *err_fn = cb_find_runtime_proc(p->gen, p->has_context ? "slice_expr_error_lo_hi_with_context" : "slice_expr_error_lo_hi_contextless");
			if (err_fn != nullptr) {
				TokenPos pos = ast_token(expr).pos;
				String fpath = get_file_path_string(pos.file_id);
				ClDataId fdid = cb_intern_string_literal(p->gen, fpath);
				ClGlobalValue fgv = cl_import_data(p->gen->mod, p->func, fdid);
				ClValue fptr = cl_symbol_value(p->b, CL_I64, fgv);
				ClValue flen = cl_iconst(p->b, CL_I64, fpath.len);
				ClFuncRef eref = cb_import_proc(p, err_fn);
				cbProcSig *esig = *map_get(&p->gen->proc_sigs, err_fn);
				Array<ClValue> eargs = {};
				array_init(&eargs, temporary_allocator());
				array_add(&eargs, fptr);
				array_add(&eargs, flen);
				array_add(&eargs, cl_iconst(p->b, CL_I32, pos.line));
				array_add(&eargs, cl_iconst(p->b, CL_I32, pos.column));
				array_add(&eargs, lo);
				array_add(&eargs, hi);
				array_add(&eargs, total_len);
				if (esig->has_context) array_add(&eargs, p->context_ptr);
				cl_call(p->b, eref, eargs.data, cast(size_t)eargs.count, nullptr, 0);
			}
			cl_trap(p->b, 2);
			p->block_terminated = true;
			cb_start_block(p, ok_blk);
		}
		ClValue res_ptr = cl_iadd(p->b, data_ptr, cl_imul(p->b, lo, cl_iconst(p->b, CL_I64, elem_sz)));
		if (base_type(t)->kind == Type_MultiPointer) {
			return cb_scalar_value(res_ptr, t);
		}
		cbValue out = {};
		out.kind = cbVal_Scalars;
		out.type = t;
		out.scalars.count = 2;
		out.scalars.vals[0] = res_ptr;
		out.scalars.vals[1] = cl_isub(p->b, hi, lo);
		return out;
	}

	case Ast_CompoundLit:
		return cb_emit_comp_lit(p, expr, type_hint);

	case Ast_CallExpr:
		return cb_emit_call(p, expr, type_hint);

	case Ast_OrElseExpr: {
		// Handle (val, ok_bool) and (val, err_enum/int/union) tuple or_else fallback.
		cbValue xv = cb_emit_expr(p, expr->OrElseExpr.x);
		if (xv.kind == cbVal_Scalars && xv.scalars.count >= 2) {
			isize last = xv.scalars.count - 1;
			ClValue flag = xv.scalars.vals[last];
			Type *xt = xv.type != nullptr ? base_type(xv.type) : nullptr;
			Type *last_t = (xt != nullptr && xt->kind == Type_Tuple && xt->Tuple.variables.count >= 2)
				? xt->Tuple.variables[xt->Tuple.variables.count - 1]->type
				: t_bool;
			bool is_bool_ok = cb_is_bool_type(last_t);
			ClValue is_ok = is_bool_ok
				? cb_ensure_i1_bool(p, flag, last_t)
				: cl_bxor(p->b, cb_ensure_i1_bool(p, flag, last_t), cl_iconst(p->b, CL_I8, 1));
			cbLocal *res_loc = cb_create_local(p, nullptr, t);
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock else_blk = cl_block_new(p->b);
			ClBlock end_blk = cl_block_new(p->b);
			cb_emit_brif(p, is_ok, ok_blk, else_blk);
			cb_start_block(p, ok_blk);
			cbValue ok_val = {};
			if (last == 1) {
				ok_val = cb_scalar_value(xv.scalars.vals[0], t);
			} else {
				ok_val.kind = cbVal_Scalars;
				ok_val.type = t;
				ok_val.scalars.count = last;
				for (isize i = 0; i < last; i++) ok_val.scalars.vals[i] = xv.scalars.vals[i];
			}
			cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, ok_val, t));
			cb_emit_jump(p, end_blk);
			cb_start_block(p, else_blk);
			cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, cb_emit_expr(p, expr->OrElseExpr.y, t), t));
			cb_emit_jump(p, end_blk);
			cb_start_block(p, end_blk);
			return cb_load_addr(p, cb_local_to_addr(p, res_loc));
		}
		if (xv.kind == cbVal_Addr) {
			Type *xt = xv.type != nullptr ? base_type(xv.type) : nullptr;
			if (xt != nullptr && xt->kind == Type_Tuple && xt->Tuple.variables.count >= 2) {
				isize n = xt->Tuple.variables.count;
				i64 last_off = 0;
				for (isize i = 0; i < n - 1; i++) {
					Type *ft = xt->Tuple.variables[i]->type;
					last_off = align_formula_isize(last_off, gb_max(1, type_align_of(ft)));
					last_off += type_size_of(ft);
				}
				Type *last_t = xt->Tuple.variables[n - 1]->type;
				last_off = align_formula_isize(last_off, gb_max(1, type_align_of(last_t)));
				cbValue last_val = cb_load_from_ptr(p, last_off == 0 ? xv.addr : cl_iadd(p->b, xv.addr, cl_iconst(p->b, CL_I64, last_off)), last_t);
				Type *lbt = last_t != nullptr ? base_type(last_t) : nullptr;
				ClValue is_ok = 0;
				if (cb_is_bool_type(last_t)) {
					is_ok = cb_ensure_i1_bool(p, cb_as_scalar(p, last_val), last_t);
				} else if (lbt != nullptr && lbt->kind == Type_Union) {
					is_ok = cl_icmp(p->b, CL_ICC_EQ, cb_emit_union_tag_load(p, last_val, last_t), cl_iconst(p->b, CL_I64, 0));
				} else {
					is_ok = cl_bxor(p->b, cb_ensure_i1_bool(p, cb_as_scalar(p, last_val), last_t), cl_iconst(p->b, CL_I8, 1));
				}
				cbLocal *res_loc = cb_create_local(p, nullptr, t);
				ClBlock ok_blk = cl_block_new(p->b);
				ClBlock else_blk = cl_block_new(p->b);
				ClBlock end_blk = cl_block_new(p->b);
				cb_emit_brif(p, is_ok, ok_blk, else_blk);
				cb_start_block(p, ok_blk);
				Type *ok_t = (n == 2) ? xt->Tuple.variables[0]->type : t;
				cbValue ok_val = cb_load_from_ptr(p, xv.addr, ok_t);
				cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, ok_val, t));
				cb_emit_jump(p, end_blk);
				cb_start_block(p, else_blk);
				cb_store_addr(p, cb_local_to_addr(p, res_loc), cb_emit_convert(p, cb_emit_expr(p, expr->OrElseExpr.y, t), t));
				cb_emit_jump(p, end_blk);
				cb_start_block(p, end_blk);
				return cb_load_addr(p, cb_local_to_addr(p, res_loc));
			}
		}
		return xv;
	}

	case Ast_OrReturnExpr: {
		// Evaluates expr returning (..., err_or_ok) or a single err_or_ok value (including union errors / cbVal_Addr).
		cbValue xv = cb_emit_expr(p, expr->OrReturnExpr.expr);
		Type *xt = xv.type != nullptr ? base_type(xv.type) : nullptr;
		Type *err_t = t_bool;
		cbValue err_val = {};
		cbValue ok_val = cb_empty_value(t);
		bool handled = false;
		if (xt != nullptr && xt->kind == Type_Tuple && xt->Tuple.variables.count >= 2) {
			isize n = xt->Tuple.variables.count;
			err_t = xt->Tuple.variables[n - 1]->type;
			if (xv.kind == cbVal_Scalars && xv.scalars.count >= 2) {
				cbFlatType eft = cb_flatten_type(err_t);
				isize ecount = (eft.ok && eft.count >= 1) ? eft.count : 1;
				isize prefix_leaves = xv.scalars.count - ecount;
				if (prefix_leaves >= 1) {
					if (ecount == 1) {
						err_val = cb_scalar_value(xv.scalars.vals[xv.scalars.count - 1], err_t);
					} else {
						err_val.kind = cbVal_Scalars;
						err_val.type = err_t;
						err_val.scalars.count = ecount;
						for (isize i = 0; i < ecount; i++) err_val.scalars.vals[i] = xv.scalars.vals[prefix_leaves + i];
					}
					if (cb_is_zero_sized(t)) {
						ok_val = cb_empty_value(t);
					} else if (prefix_leaves == 1) {
						ok_val = cb_scalar_value(xv.scalars.vals[0], t);
					} else {
						ok_val.kind = cbVal_Scalars;
						ok_val.type = t;
						ok_val.scalars.count = prefix_leaves;
						for (isize i = 0; i < prefix_leaves; i++) ok_val.scalars.vals[i] = xv.scalars.vals[i];
					}
					handled = true;
				}
			} else if (xv.kind == cbVal_Addr) {
				i64 off = 0;
				for (isize i = 0; i < n - 1; i++) {
					Type *ft = xt->Tuple.variables[i]->type;
					i64 al = gb_max(1, type_align_of(ft));
					off = align_formula_isize(off, al);
					off += type_size_of(ft);
				}
				off = align_formula_isize(off, gb_max(1, type_align_of(err_t)));
				ClValue err_ptr = (off == 0) ? xv.addr : cl_iadd(p->b, xv.addr, cl_iconst(p->b, CL_I64, off));
				err_val = cb_load_from_ptr(p, err_ptr, err_t);
				if (cb_is_zero_sized(t)) {
					ok_val = cb_empty_value(t);
				} else if (n == 2) {
					ok_val = cb_load_from_ptr(p, xv.addr, t);
				} else {
					ok_val = cbValue{cbVal_Addr, t, {xv.addr}};
				}
				handled = true;
			}
		} else if (xv.kind == cbVal_Scalar || (xv.kind == cbVal_Scalars && xv.scalars.count == 1) || xv.kind == cbVal_Addr) {
			err_t = xv.type != nullptr ? cb_unwrap_single_tuple(xv.type) : t_bool;
			err_val = xv;
			ok_val = cb_empty_value(t);
			handled = true;
		}
		if (!handled) return xv;

		Type *ebt = err_t != nullptr ? base_type(err_t) : nullptr;
		ClValue should_return = 0;
		if (cb_is_bool_type(err_t)) {
			should_return = cl_bxor(p->b, cb_ensure_i1_bool(p, cb_as_scalar(p, err_val), err_t), cl_iconst(p->b, CL_I8, 1));
		} else if (ebt != nullptr && ebt->kind == Type_Union) {
			ClValue tag = cb_emit_union_tag_load(p, err_val, err_t);
			should_return = cl_icmp(p->b, CL_ICC_NE, tag, cl_iconst(p->b, CL_I64, 0));
		} else {
			should_return = cb_ensure_i1_bool(p, cb_as_scalar(p, err_val), err_t);
		}
		ClBlock ret_blk = cl_block_new(p->b);
		ClBlock ok_blk = cl_block_new(p->b);
		cb_emit_brif(p, should_return, ret_blk, ok_blk);
		cb_start_block(p, ret_blk);
		bool in_inline = p->inline_frames.count > 0;
		Type *ret_t = in_inline ? p->inline_frames[p->inline_frames.count - 1].ret_type : base_type(p->type)->Proc.results;
		Array<cbLocal *> *nres = in_inline ? &p->inline_frames[p->inline_frames.count - 1].named_results : &p->named_results;
		cbValue rval = {};
		if (nres->count > 0) {
			cbLocal *last_named = (*nres)[nres->count - 1];
			cb_store_addr(p, cb_local_to_addr(p, last_named), cb_emit_convert(p, err_val, last_named->type));
			rval = cb_pack_named_results(p, ret_t, nres);
		} else {
			Type *ret_bt = ret_t != nullptr ? base_type(ret_t) : nullptr;
			if (ret_bt != nullptr && ret_bt->kind == Type_Tuple && ret_bt->Tuple.variables.count >= 2) {
				isize rn = ret_bt->Tuple.variables.count;
				Type *ret_last_t = ret_bt->Tuple.variables[rn - 1]->type;
				cbValue conv_err = cb_emit_convert(p, err_val, ret_last_t);
				rval = cb_zero_value(p, ret_t);
				if (rval.kind == cbVal_Scalars) {
					cbFlatType reft = cb_flatten_type(ret_last_t);
					isize recount = (reft.ok && reft.count >= 1) ? reft.count : 1;
					isize rbase = rval.scalars.count - recount;
					if (recount == 1) {
						rval.scalars.vals[rval.scalars.count - 1] = cb_as_scalar(p, conv_err);
					} else {
						if (conv_err.kind == cbVal_Addr) conv_err = cb_load_from_ptr(p, conv_err.addr, ret_last_t);
						for (isize i = 0; i < recount && rbase + i < rval.scalars.count; i++) {
							rval.scalars.vals[rbase + i] = conv_err.kind == cbVal_Scalars ? conv_err.scalars.vals[i] : cb_as_scalar(p, conv_err);
						}
					}
				} else {
					i64 rsz = gb_max(1, type_size_of(ret_t)), ral = gb_max(1, type_align_of(ret_t));
					ClValue rptr = cb_alloc_temp_ptr(p, rsz, ral);
					cb_emit_memset_zero(p, rptr, rsz, ral);
					i64 roff = 0;
					for (isize i = 0; i < rn - 1; i++) {
						Type *ft = ret_bt->Tuple.variables[i]->type;
						i64 al = gb_max(1, type_align_of(ft));
						roff = align_formula_isize(roff, al);
						roff += type_size_of(ft);
					}
					roff = align_formula_isize(roff, gb_max(1, type_align_of(ret_last_t)));
					cb_store_to_ptr(p, roff == 0 ? rptr : cl_iadd(p->b, rptr, cl_iconst(p->b, CL_I64, roff)), conv_err, ret_last_t);
					rval = cbValue{cbVal_Addr, ret_t, {rptr}};
				}
			} else {
				rval = cb_emit_convert(p, err_val, ret_t);
			}
		}
		if (in_inline) {
			cbInlineFrame &fr = p->inline_frames[p->inline_frames.count - 1];
			if (fr.ret_local != nullptr) cb_store_addr(p, cb_local_to_addr(p, fr.ret_local), rval);
			cb_emit_defers(p, fr.defer_depth, ast_token(expr).pos);
			cb_emit_jump(p, fr.return_block);
		} else {
			cb_emit_defers(p, 0, ast_token(expr).pos);
			cb_emit_return_values(p, rval);
		}
		cb_start_block(p, ok_blk);
		return ok_val;
	}

	case Ast_BasicDirective: {
		String dname = expr->BasicDirective.name.string;
		TokenPos pos = expr->BasicDirective.token.pos;
		if (dname == "caller_location" || dname == "location") {
			return cb_emit_source_code_location(p, p->name, pos);
		}
		if (dname == "branch_location") {
			return cb_emit_source_code_location(p, p->name, p->branch_location_pos);
		}
		if (dname == "file") {
			String fp = pos.file_id != 0 ? get_file_path_string(pos.file_id) : str_lit("");
			return cb_emit_const_value(p, exact_value_string(fp), t_string);
		}
		if (dname == "line") {
			return cb_scalar_value(cl_iconst(p->b, CL_I32, pos.line), t != nullptr ? t : t_i32);
		}
		if (dname == "procedure") {
			return cb_emit_const_value(p, exact_value_string(p->name), t_string);
		}
		if (dname == "load_directory") {
			return cb_emit_load_directory(p, expr, t);
		}
		return cb_zero_value(p, t);
	}

	case Ast_MatrixIndexExpr:
		return cb_load_addr(p, cb_emit_addr(p, expr));

	case Ast_TypeAssertion: {
		cbValue src = cb_emit_expr(p, expr->TypeAssertion.expr);
		Type *st = base_type(src.type);
		if (st != nullptr && st->kind == Type_Pointer) {
			Type *elem_t = st->Pointer.elem;
			src = cb_load_from_ptr(p, cb_as_scalar(p, src), elem_t);
			st = base_type(elem_t);
		}
		Type *target_t = expr->TypeAssertion.type != nullptr ? expr->TypeAssertion.type->tav.type : nullptr;
		if (target_t == nullptr && t != nullptr) {
			Type *tt = base_type(t);
			target_t = (tt->kind == Type_Tuple && tt->Tuple.variables.count >= 1) ? tt->Tuple.variables[0]->type : t;
		}
		bool want_ok = expr->TypeAssertion.optional_ok || (t != nullptr && base_type(t)->kind == Type_Tuple && base_type(t)->Tuple.variables.count == 2);

		ClValue ok = cl_iconst(p->b, CL_I8, 0);
		ClValue data_ptr = cl_iconst(p->b, CL_I64, 0);
		if (st != nullptr && st->kind == Type_Basic && st->Basic.kind == Basic_any) {
			data_ptr = src.scalars.vals[0];
			u64 want_id = type_hash_canonical_type(default_type(target_t));
			ok = cl_icmp(p->b, CL_ICC_EQ, src.scalars.vals[1], cl_iconst(p->b, CL_I64, cast(i64)want_id));
		} else if (st != nullptr && st->kind == Type_Union) {
			data_ptr = cb_value_to_ptr(p, src);
			if (is_type_union_maybe_pointer(st)) {
				ClValue pv = cb_as_scalar(p, src);
				u32 pcl = cl_value_type(p->b, pv);
				if (pcl == CL_VOID) pcl = CL_I64;
				ok = cl_icmp(p->b, CL_ICC_NE, pv, cl_iconst(p->b, pcl, 0));
			} else {
				i64 want_tag = cb_union_variant_index(st, target_t);
				ClValue got_tag = cb_emit_union_tag_load(p, src, st);
				ok = cl_icmp(p->b, CL_ICC_EQ, got_tag, cl_iconst(p->b, CL_I64, want_tag));
			}
		}

		if (want_ok) {
			cbLocal *val_loc = cb_create_local(p, nullptr, target_t);
			cb_store_addr(p, cb_local_to_addr(p, val_loc), cb_zero_value(p, target_t));
			ClBlock ok_blk = cl_block_new(p->b);
			ClBlock end_blk = cl_block_new(p->b);
			cb_emit_brif(p, ok, ok_blk, end_blk);
			cb_start_block(p, ok_blk);
			cb_store_addr(p, cb_local_to_addr(p, val_loc), cb_load_from_ptr(p, data_ptr, target_t));
			cb_emit_jump(p, end_blk);
			cb_start_block(p, end_blk);
			cbValue loaded = cb_load_addr(p, cb_local_to_addr(p, val_loc));
			cbFlatType vft = cb_flatten_type(target_t);
			cbValue out = {};
			if (vft.ok && vft.count + 1 <= CB_MAX_SROA_LEAVES) {
				out.kind = cbVal_Scalars;
				out.type = t;
				if (vft.count == 0) {
					out.kind = cbVal_Scalar;
					out.scalar = ok;
				} else if (vft.count == 1) {
					out.scalars.count = 2;
					out.scalars.vals[0] = cb_as_scalar(p, loaded);
					out.scalars.vals[1] = ok;
				} else {
					out.scalars.count = vft.count + 1;
					for (isize i = 0; i < vft.count; i++) out.scalars.vals[i] = loaded.scalars.vals[i];
					out.scalars.vals[vft.count] = ok;
				}
				return out;
			}
			// Stack-backed tuple fallback
			i64 sz = gb_max(1, type_size_of(t)), al = gb_max(1, type_align_of(t));
			ClStackSlot slot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
			ClValue ptr = cl_stack_addr(p->b, CL_I64, slot, 0);
			cb_store_to_ptr(p, ptr, loaded, target_t);
			i64 ok_off = align_formula_isize(type_size_of(target_t), 1);
			cl_store(p->b, ok, ptr, cast(i32)ok_off, CL_MEM_NORMAL);
			return cbValue{cbVal_Addr, t, {ptr}};
		}

		ClBlock ok_blk = cl_block_new(p->b);
		ClBlock trap_blk = cl_block_new(p->b);
		cb_emit_brif(p, ok, ok_blk, trap_blk);
		cb_start_block(p, trap_blk);
		cl_trap(p->b, 3); // failed type assertion
		p->block_terminated = true;
		cb_start_block(p, ok_blk);
		return cb_load_from_ptr(p, data_ptr, target_t);
	}

	case Ast_OrBranchExpr: {
		cbValue xv = cb_emit_expr(p, expr->OrBranchExpr.expr);
		cbLoopTarget *lt = cb_find_loop_target(p, expr->OrBranchExpr.label, expr->OrBranchExpr.token.kind == Token_or_continue);
		Type *xt = xv.type != nullptr ? base_type(xv.type) : nullptr;
		Type *err_t = t_bool;
		cbValue err_val = {};
		cbValue ok_val = cb_empty_value(t);
		bool handled = false;
		if (xt != nullptr && xt->kind == Type_Tuple && xt->Tuple.variables.count >= 2) {
			isize n = xt->Tuple.variables.count;
			err_t = xt->Tuple.variables[n - 1]->type;
			if (xv.kind == cbVal_Scalars && xv.scalars.count >= 2) {
				cbFlatType eft = cb_flatten_type(err_t);
				isize ecount = (eft.ok && eft.count >= 1) ? eft.count : 1;
				isize prefix_leaves = xv.scalars.count - ecount;
				if (prefix_leaves >= 1) {
					if (ecount == 1) {
						err_val = cb_scalar_value(xv.scalars.vals[xv.scalars.count - 1], err_t);
					} else {
						err_val.kind = cbVal_Scalars;
						err_val.type = err_t;
						err_val.scalars.count = ecount;
						for (isize i = 0; i < ecount; i++) err_val.scalars.vals[i] = xv.scalars.vals[prefix_leaves + i];
					}
					if (cb_is_zero_sized(t)) ok_val = cb_empty_value(t);
					else if (prefix_leaves == 1) ok_val = cb_scalar_value(xv.scalars.vals[0], t);
					else {
						ok_val.kind = cbVal_Scalars;
						ok_val.type = t;
						ok_val.scalars.count = prefix_leaves;
						for (isize i = 0; i < prefix_leaves; i++) ok_val.scalars.vals[i] = xv.scalars.vals[i];
					}
					handled = true;
				}
			} else if (xv.kind == cbVal_Addr) {
				i64 off = 0;
				for (isize i = 0; i < n - 1; i++) {
					Type *ft = xt->Tuple.variables[i]->type;
					i64 al = gb_max(1, type_align_of(ft));
					off = align_formula_isize(off, al);
					off += type_size_of(ft);
				}
				off = align_formula_isize(off, gb_max(1, type_align_of(err_t)));
				ClValue err_ptr = (off == 0) ? xv.addr : cl_iadd(p->b, xv.addr, cl_iconst(p->b, CL_I64, off));
				err_val = cb_load_from_ptr(p, err_ptr, err_t);
				if (cb_is_zero_sized(t)) ok_val = cb_empty_value(t);
				else if (n == 2) ok_val = cb_load_from_ptr(p, xv.addr, t);
				else ok_val = cbValue{cbVal_Addr, t, {xv.addr}};
				handled = true;
			}
		} else if (xv.kind == cbVal_Scalar || (xv.kind == cbVal_Scalars && xv.scalars.count == 1) || xv.kind == cbVal_Addr) {
			err_t = xv.type != nullptr ? cb_unwrap_single_tuple(xv.type) : t_bool;
			err_val = xv;
			ok_val = cb_empty_value(t);
			handled = true;
		}
		if (!handled) return xv;

		Type *ebt = err_t != nullptr ? base_type(err_t) : nullptr;
		ClValue should_branch = 0;
		if (cb_is_bool_type(err_t)) {
			should_branch = cl_bxor(p->b, cb_ensure_i1_bool(p, cb_as_scalar(p, err_val), err_t), cl_iconst(p->b, CL_I8, 1));
		} else if (ebt != nullptr && ebt->kind == Type_Union) {
			ClValue tag = cb_emit_union_tag_load(p, err_val, err_t);
			should_branch = cl_icmp(p->b, CL_ICC_NE, tag, cl_iconst(p->b, CL_I64, 0));
		} else {
			should_branch = cb_ensure_i1_bool(p, cb_as_scalar(p, err_val), err_t);
		}
		ClBlock br_blk = cl_block_new(p->b);
		ClBlock ok_blk = cl_block_new(p->b);
		cb_emit_brif(p, should_branch, br_blk, ok_blk);
		cb_start_block(p, br_blk);
		if (lt != nullptr) {
			cb_emit_defers(p, lt->defer_depth, ast_token(expr).pos);
			cb_emit_jump(p, expr->OrBranchExpr.token.kind == Token_or_continue ? lt->continue_block : lt->break_block);
		} else {
			cl_trap(p->b, 6);
			p->block_terminated = true;
		}
		cb_start_block(p, ok_blk);
		return ok_val;
	}

	case Ast_ProcLit: {
		Type *pt = (expr->tav.type != nullptr && base_type(expr->tav.type) != nullptr && base_type(expr->tav.type)->kind == Type_Proc && base_type(expr->tav.type)->Proc.is_closure)
			? expr->tav.type
			: (t != nullptr ? t : expr->tav.type);
		ClFuncId fid = cb_declare_anon_proc(p->gen, expr, pt);
		if (fid == CL_INVALID_ID) {
			return cb_zero_value(p, t != nullptr ? t : pt);
		}
		ClFuncRef fref = cl_import_func(p->gen->mod, p->func, fid);
		ClValue fn_ptr = cl_func_addr(p->b, CL_I64, fref);
		Type *bt = pt != nullptr ? base_type(pt) : nullptr;
		if (bt != nullptr && bt->kind == Type_Proc && bt->Proc.is_closure) {
			ClValue env_ptr = cl_iconst(p->b, CL_I64, 0);
			Type *env_type = bt->Proc.env_type;
			if (env_type != nullptr && bt->Proc.captures.count > 0) {
				i64 sz = gb_max(1, type_size_of(env_type));
				i64 al = gb_max(1, type_align_of(env_type));
				ClStackSlot eslot = cl_create_stack_slot(p->b, cast(u32)sz, cb_align_shift(al));
				env_ptr = cl_stack_addr(p->b, CL_I64, eslot, 0);
				cb_emit_memset_zero(p, env_ptr, sz, al);
				for (isize i = 0; i < bt->Proc.captures.count; i++) {
					Entity *shadow = bt->Proc.captures[i];
					Entity *outer = shadow->aliased_of;
					i64 foff = type_offset_of(env_type, i);
					ClValue dst = foff == 0 ? env_ptr : cl_iadd(p->b, env_ptr, cl_iconst(p->b, CL_I64, foff));
					cbAddr oa = {};
					if ((outer->flags & EntityFlag_Captured) != 0) {
						oa = cb_resolve_closure_capture_addr(p, outer);
					} else if (cbLocal *oloc = cb_lookup_local(p, outer)) {
						oa = cb_local_to_addr(p, oloc);
					} else if ((outer->flags & EntityFlag_Using) != 0 && outer->using_parent != nullptr) {
						oa = cb_resolve_using_addr(p, outer);
					} else {
						ClGlobalValue gv = cb_import_global(p, outer);
						oa.kind = cbAddr_Mem;
						oa.type = outer->type;
						oa.ptr = entity_variable_cold(outer)->thread_local_model.len != 0
							? cl_tls_value(p->b, CL_I64, gv)
							: cl_symbol_value(p->b, CL_I64, gv);
					}
					if ((shadow->flags & EntityFlag_CaptureByRef) != 0) {
						cl_store(p->b, cb_addr_to_ptr(p, oa), dst, 0, CL_MEM_NORMAL);
					} else {
						cb_store_to_ptr(p, dst, cb_load_addr(p, oa), outer->type);
					}
				}
			}
			cbValue out = {};
			out.kind = cbVal_Scalars;
			out.type = t != nullptr ? t : pt;
			out.scalars.count = 2;
			out.scalars.vals[0] = fn_ptr;
			out.scalars.vals[1] = env_ptr;
			return out;
		}
		return cb_scalar_value(fn_ptr, pt);
	}

	default: {
		String inl_name = p->inline_frames.count > 0 && p->inline_frames[p->inline_frames.count - 1].callee ? p->inline_frames[p->inline_frames.count - 1].callee->token.string : str_lit("");
		TokenPos pos = ast_token(expr).pos;
		cb_errorf(p->gen, "cranelift: unsupported expression kind %d (%.*s) in %.*s [inl=%.*s] line=%d", cast(int)expr->kind, LIT(ast_strings[expr->kind]), LIT(p->name), LIT(inl_name), cast(int)pos.line);
		return cb_zero_value(p, t);
	}
	}
	return cb_zero_value(p, t);
}
