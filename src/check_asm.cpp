#include "check_asm_cfg.cpp"

// Bit-width the operand's Odin type occupies in a register/immediate slot.
// Integers/floats/bools/pointers -> their size; #simd -> total vector width. 0 if unknown.
gb_internal i32 check_asm_operand_bit_width(Type *type) {
	if (type == nullptr || type == t_invalid) {
		return 0;
	}
	if (is_type_untyped(type)) {
		return -1;
	}
	i64 sz = type_size_of(base_type(type));
	if (sz <= 0) {
		return 0;
	}
	return cast(i32)(sz * 8);
}

gb_internal bool check_asm_target_supports_label_memory_operand(void) {
	switch (build_context.metrics.arch) {
	case TargetArch_amd64:
		return true;
	}
	return false;
}

template <typename AsmCtx>
gb_internal bool asm_form_exists_in_mode(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form) {
	return true;
}
gb_internal bool asm_form_exists_in_mode(Asm_amd64 *asm_ctx, Asm_amd64::Encoding const &form) {
	return asm_amd64_form_exists_in_mode(form);
}

template <typename AsmCtx>
gb_internal typename AsmCtx::OperandType asm_mode_slot(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form, typename AsmCtx::OperandType slot) {
	return slot;
}
gb_internal Asm_amd64::OperandType asm_mode_slot(Asm_amd64 *asm_ctx, Asm_amd64::Encoding const &form, Asm_amd64::OperandType slot) {
	return asm_amd64_mode_slot(form, slot);
}

template <typename AsmCtx>
gb_internal bool asm_register_exists_in_mode(AsmCtx *asm_ctx, u16 r) {
	return true;
}
gb_internal bool asm_register_exists_in_mode(Asm_amd64 *asm_ctx, u16 r) {
	return asm_amd64_register_exists_in_mode(cast(Asm_amd64::Register)r);
}

gb_internal AsmRegClass check_asm_reg_class_from_type(Type *type) {
	if (is_type_integer(type)) {
		return AsmRegClass_Integer;
	}
	if (is_type_float(type)) {
		return AsmRegClass_Float;
	}
	if (is_type_boolean(type)) {
		return AsmRegClass_Integer;
	}
	if (is_type_internally_pointer_like(type)) {
		return AsmRegClass_Integer;
	}
	if (is_type_simd_vector(type)) {
		return AsmRegClass_Vector;
	}
	return AsmRegClass_Unknown;
}

gb_internal bool is_valid_asm_parameter_type(Type *type) {
	if (is_type_integer(type) && type_size_of(type) > 8) {
		return false; // NOTE(bill): do not allow 128-bit integers
	}
	return check_asm_reg_class_from_type(type) != AsmRegClass_Unknown;
}

gb_internal bool check_asm_parameter_type(Ast *node, Type *type) {
	if (build_context.metrics.arch == TargetArch_i386 && check_asm_reg_class_from_type(type) == AsmRegClass_Integer && type_size_of(type) > 4) {
		gbString s = type_to_string(type);
		error(node, "Invalid type for an asm template on i386. Integer operands must be at most 32 bits, got '%s'", s);
		gb_string_free(s);
		return false;
	}
	if (is_valid_asm_parameter_type(type)) {
		return true;
	}
	gbString s = type_to_string(type);
	error(node, "Invalid type for an asm template. It must be an integer, float, boolean, pointer, multi-pointer, or #simd vector, got '%s'", s);
	gb_string_free(s);
	return false;
}

gb_internal void check_asm_redeclaration_error(Token name, Entity *found) {
	error(name,
	      "Redeclaration of '%.*s' in this scope\n"
	      "\tat %s",
	      LIT(name.string), token_pos_to_string(found->token.pos));
}

gb_internal bool asm_expr_is_poly_const(Ast *expr, bool *out_has_poly=nullptr) {
	if (expr == nullptr) {
		return false;
	}
	if (expr->tav.mode == Addressing_Constant) {
		return true;
	}
	switch (expr->kind) {
	case Ast_ParenExpr:
		return asm_expr_is_poly_const(expr->ParenExpr.expr, out_has_poly);
	case Ast_BasicLit:
		return true;
	case Ast_Ident: {
		Entity *e = entity_of_node(expr);
		if (e == nullptr) {
			return false;
		}
		if (e->kind == Entity_Constant) {
			return true;
		}
		if (e->kind == Entity_Variable && (e->flags & EntityFlag_PolyConst) != 0) {
			if (out_has_poly != nullptr) {
				*out_has_poly = true;
			}
			return true;
		}
		return false;
	}
	case Ast_UnaryExpr:
		return asm_expr_is_poly_const(expr->UnaryExpr.expr, out_has_poly);
	case Ast_BinaryExpr:
		return asm_expr_is_poly_const(expr->BinaryExpr.left, out_has_poly) &&
		       asm_expr_is_poly_const(expr->BinaryExpr.right, out_has_poly);
	case Ast_SelectorExpr:
		return expr->tav.mode == Addressing_Constant;
	}
	return false;
}

gb_internal AsmOperandKind determine_asm_operand_kind(Operand const *operand) {
	if (operand->mode == Addressing_Constant) {
		return AsmOperand_Immediate;
	}
	Ast *expr = operand->expr;
	switch (expr->kind) {
	case_ast_node(label, AsmLabelDecl, expr);
		return AsmOperand_Label;
	case_end;
	case_ast_node(reg, AsmRegister, expr);
		return AsmOperand_Register;
	case_end;
	case_ast_node(reg, AsmMemoryOperand, expr);
		return AsmOperand_Memory;
	case_end;
	case_ast_node(se, SelectorExpr, expr);
		// NOTE(bill): a procedure from another package, which is called directly like a label
		Entity *e = entity_of_node(expr);
		if (e != nullptr && (e->kind == Entity_Procedure || e->kind == Entity_ProcGroup)) {
			return AsmOperand_Label;
		}
		return AsmOperand_Invalid;
	case_end;
	case_ast_node(ident, Ident, expr);
		// TODO(bill): Is this correct?
		if (expr->tav.mode == Addressing_Constant) {
			return AsmOperand_Immediate;
		}
		Entity *e = entity_of_node(expr);
		if (e != nullptr && (e->kind == Entity_Procedure || e->kind == Entity_ProcGroup)) {
			return AsmOperand_Label; // NOTE(bill): a procedure named in the body is called directly like a label
		}
		if (e != nullptr && e->kind == Entity_Variable && (e->flags & EntityFlag_PolyConst) != 0) {
			return AsmOperand_Immediate;
		}
		return AsmOperand_Register;
	case_end;

	case_ast_node(ie, IndexExpr, expr);
		return AsmOperand_Lane;
	case_end;

	case_ast_node(ue, UnaryExpr, expr);
		if (asm_expr_is_poly_const(expr)) {
			return AsmOperand_Immediate;
		}
		return AsmOperand_Invalid;
	case_end;

	case_ast_node(pe, ParenExpr, expr);
		if (asm_expr_is_poly_const(expr)) {
			return AsmOperand_Immediate;
		}
		return AsmOperand_Invalid;
	case_end;

	case_ast_node(be, BinaryExpr, expr);
		if (asm_expr_is_poly_const(expr)) {
			return AsmOperand_Immediate;
		}
		return AsmOperand_RegisterShift;
	case_end;

	case_ast_node(rg, AsmRegisterGroup, expr);
		return AsmOperand_Register;
	case_end;

	}
	return AsmOperand_Invalid;
}

gb_internal bool asm_operand_kind_fits(AsmOperandKind dst, AsmOperandKind src) {
	if (dst == src) {
		return true;
	}
	switch (dst) {
	case AsmOperand_Register_Or_Memory:
		return src == AsmOperand_Register || src == AsmOperand_Memory;
	case AsmOperand_RegisterShift:
		return src == AsmOperand_Register;
	}
	return false;
}

gb_internal bool asm_reg_class_compatible(AsmRegClass want, AsmRegClass got) {
	switch (want) {
	case AsmRegClass_Integer:
		return got == AsmRegClass_Integer;
	case AsmRegClass_Float:
	case AsmRegClass_Vector:
		// A scalar float uses only the low lane, so it is valid in any vector
		// register slot; a #simd vector matches the vector class exactly.
		return got == AsmRegClass_Vector || got == AsmRegClass_Float;
	case AsmRegClass_Mask:
		return got == AsmRegClass_Mask;
	}
	return true;
}

gb_internal void check_asm_pin_type_compat(AsmRegClass reg_class, i32 reg_w, Type *decl_type,
                                           Ast *at, String pin_name, String param_name) {
	if (reg_class == AsmRegClass_Unknown ||
	    reg_w == 0 ||
	    decl_type == nullptr || decl_type == t_invalid) {
		return;
	}
	AsmRegClass got_class = check_asm_reg_class_from_type(decl_type);
	i32         got_w     = check_asm_operand_bit_width(decl_type);

	if (!asm_reg_class_compatible(reg_class, got_class)) {
		error(at, "Parameter '%.*s' is pinned to %%%.*s, but its type is in the wrong register class for that register",
		      LIT(param_name), LIT(pin_name));
		return;
	}
	// got_w < 0 == untyped constant: skip. Otherwise the value must fit the register.
	if (got_w > 0 && got_w > reg_w) {
		error(at, "Parameter '%.*s' (%d-bit) is wider than its pinned register %%%.*s (%d-bit)",
		      LIT(param_name), cast(int)got_w, LIT(pin_name), cast(int)reg_w);
	}
}


// NOTE(bill): what a template's body names: the parameters and immediates it refers to, and the registers it uses
// explicitly or implicitly, both as clobber bits and as register families. A pinned parameter is used through its register.
struct AsmBodyRefs {
	PtrSet<Entity *> entities;
	u16              bits;
	StringSet        families;
	bool             calls_out; // the callee or interrupt handler may take any register as an argument
};

// Reads Ident.entity, which check_asm_instruction_operand populates during operand checking.
template <typename AsmCtx>
gb_internal void check_asm_collect_refs(AsmCtx *asm_ctx, AsmBodyRefs *refs, Ast *expr) {
	if (expr == nullptr) {
		return;
	}
	switch (expr->kind) {
	case Ast_Ident:
		if (expr->Ident.entity != nullptr) {
			ptr_set_add(&refs->entities, cast(Entity *)expr->Ident.entity);
		}
		return;
	case Ast_AsmRegister: {
		String family = asm_register_family_name(asm_ctx, expr->AsmRegister.name.string);
		if (family.len != 0) {
			string_set_add(&refs->families, family);
		}
		refs->bits |= asm_ctx->clobber_bit_for_reg_name(expr->AsmRegister.name.string);
		return;
	}
	case Ast_AsmMemoryTerm:
		check_asm_collect_refs(asm_ctx, refs, expr->AsmMemoryTerm.operand);
		check_asm_collect_refs(asm_ctx, refs, expr->AsmMemoryTerm.scale);
		return;
	case Ast_AsmMemoryOperand:
		check_asm_collect_refs(asm_ctx, refs, expr->AsmMemoryOperand.segment_override);
		for (Ast *term : expr->AsmMemoryOperand.terms) {
			check_asm_collect_refs(asm_ctx, refs, term);
		}
		return;
	case Ast_IndexExpr:
		check_asm_collect_refs(asm_ctx, refs, expr->IndexExpr.expr);
		check_asm_collect_refs(asm_ctx, refs, expr->IndexExpr.index);
		return;
	case Ast_UnaryExpr:
		check_asm_collect_refs(asm_ctx, refs, expr->UnaryExpr.expr);
		return;
	case Ast_BinaryExpr:
		check_asm_collect_refs(asm_ctx, refs, expr->BinaryExpr.left);
		check_asm_collect_refs(asm_ctx, refs, expr->BinaryExpr.right);
		return;
	case Ast_AsmRegisterGroup:
		for (Ast *elem : expr->AsmRegisterGroup.registers) {
			check_asm_collect_refs(asm_ctx, refs, elem);
		}
		return;
	}
}

gb_internal Slice<Ast *> asm_slice_one(Ast **ptr) {
	Slice<Ast *> s = {};
	s.data = ptr;
	s.count = 1;
	return s;
}

gb_internal Entity *asm_scope_lookup(Scope *s, String name) {
	if (s == nullptr) {
		return nullptr;
	}
	u32 hash = 0;
	InternedString interned = string_interner_insert(name, 0, &hash);
	return scope_lookup(s, interned, hash);
}

gb_internal Entity *asm_scope_lookup_current(Scope *s, String name) {
	if (s == nullptr) {
		return nullptr;
	}
	u32 hash = 0;
	InternedString interned = string_interner_insert(name, 0, &hash);
	return scope_lookup_current(s, interned, hash);
}

template <typename AsmCtx>
gb_internal void asm_body_refs_walk(AsmCtx *asm_ctx, AsmBodyRefs *refs, Slice<Ast *> const &list) {
	for (Ast *node : list) {
		if (node == nullptr) {
			continue;
		}
		if (node->kind == Ast_WhenStmt) {
			AstWhenStmt *ws = &node->WhenStmt;
			check_asm_collect_refs(asm_ctx, refs, ws->cond);
			if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
				asm_body_refs_walk(asm_ctx, refs, ws->body->BlockStmt.stmts);
			}
			if (ws->else_stmt != nullptr) {
				if (ws->else_stmt->kind == Ast_BlockStmt) {
					asm_body_refs_walk(asm_ctx, refs, ws->else_stmt->BlockStmt.stmts);
				} else if (ws->else_stmt->kind == Ast_WhenStmt) {
					Ast *arr[1] = {ws->else_stmt};
					asm_body_refs_walk(asm_ctx, refs, asm_slice_one(arr));
				}
			}
			continue;
		}
		if (node->kind == Ast_AsmDirective) {
			for (Ast *op : node->AsmDirective.operands) {
				check_asm_collect_refs(asm_ctx, refs, op);
			}
		}
		if (node->kind != Ast_AsmInstruction) {
			continue;
		}
		for (Ast *op : node->AsmInstruction.operands) {
			check_asm_collect_refs(asm_ctx, refs, op);
		}
		// NOTE(bill): an implicit read (e.g. CQO reads RAX, CPUID reads EAX/ECX) uses the register too
		if (AsmInstructionFacts *facts = node->AsmInstruction.facts) {
			refs->bits      |= facts->read_regs;
			refs->calls_out |= facts->calls_out || facts->is_software_interrupt;
		}
	}
}

template <typename AsmCtx>
gb_internal void asm_body_refs_init(AsmCtx *asm_ctx, AsmBodyRefs *refs, AstAsmTemplate *at) {
	ptr_set_init(&refs->entities);
	string_set_init(&refs->families);
	Slice<Ast *> list = at->has_expanded ? at->expanded_instructions : at->instructions;
	asm_body_refs_walk(asm_ctx, refs, list);
}

gb_internal void asm_body_refs_destroy(AsmBodyRefs *refs) {
	ptr_set_destroy(&refs->entities);
	string_set_destroy(&refs->families);
}

template <typename AsmCtx>
gb_internal bool asm_body_refs_register(AsmCtx *asm_ctx, AsmBodyRefs *refs, String reg) {
	u16 bit = asm_ctx->clobber_bit_for_reg_name(reg);
	if ((refs->bits & bit) != 0) {
		return true;
	}
	String family = asm_register_family_name(asm_ctx, reg);
	return family.len != 0 && string_set_exists(&refs->families, family);
}
enum AsmMismatch : u8 {
	AsmMismatch_None,
	AsmMismatch_Size,        // register / vector width mismatch
	AsmMismatch_Class,       // register class mismatch
	AsmMismatch_ImmRange,    // constant immediate does not fit the slot width
	AsmMismatch_ImmType,     // non-integer constant where an integer immediate is required
	AsmMismatch_NamedReg,    // slot only a named hardware register can fill
	AsmMismatch_Writeback,   // memory operand whose #pre/#post writeback differs from the slot's
	AsmMismatch_ImplicitReg, // slot only its implicit register can fill (the count in `shr r, %cl`)
};

gb_global char const *asm_writeback_names[AsmMemoryOperand_COUNT] = {"", "pre", "post"};

// NOTE(bill): the writeback a memory slot takes. Only AArch64 has pre- and post-indexed addressing.
template <typename AsmCtx>
gb_internal AsmMemoryOperandKind asm_slot_writeback(AsmCtx *asm_ctx, typename AsmCtx::OperandType slot) {
	return AsmMemoryOperand_Default;
}
gb_internal AsmMemoryOperandKind asm_slot_writeback(Asm_arm64 *asm_ctx, Asm_arm64::OperandType slot) {
	switch (slot) {
	case Asm_arm64::OP_MEM_PRE:  return AsmMemoryOperand_Pre;
	case Asm_arm64::OP_MEM_POST: return AsmMemoryOperand_Post;
	}
	return AsmMemoryOperand_Default;
}

gb_internal AsmMemoryOperandKind asm_operand_writeback(Operand const *operand) {
	return operand->expr->kind == Ast_AsmMemoryOperand ? operand->expr->AsmMemoryOperand.kind : AsmMemoryOperand_Default;
}

// NOTE(bill): an implicit register the template must still name, e.g. the count in `shr r, %cl`.
// A bare `shr r` is the shift-by-one form.
template <typename AsmCtx>
gb_internal bool asm_slot_is_named_implicit(AsmCtx *asm_ctx, typename AsmCtx::OperandType slot) {
	return false;
}
gb_internal bool asm_slot_is_named_implicit(Asm_amd64 *asm_ctx, Asm_amd64::OperandType slot) {
	return slot == Asm_amd64::OP_CL_IMPL;
}

// NOTE(bill): A template writes an operand for each explicit slot, and for each implicit register it must still name.
template <typename AsmCtx>
gb_internal bool asm_slot_is_written(AsmCtx *asm_ctx, typename AsmCtx::OperandType slot) {
	return !asm_ctx->operand_type_is_implicit(slot) || asm_slot_is_named_implicit(asm_ctx, slot);
}

template <typename AsmCtx>
gb_internal int asm_form_operand_count(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form) {
	int count = cast(int)form.explicit_count();
	for (auto slot : form.ops) {
		if (asm_slot_is_named_implicit(asm_ctx, slot)) {
			count += 1;
		}
	}
	return count;
}

// The form's slot that a template's `index`-th operand fills, or -1
template <typename AsmCtx>
gb_internal int asm_form_operand_slot(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form, int index) {
	int seen = 0;
	for (int j = 0; j < gb_count_of(form.ops) && form.ops[j] != asm_ctx->OP_NONE; j++) {
		if (!asm_slot_is_written(asm_ctx, form.ops[j])) {
			continue;
		}
		if (seen == index) {
			return j;
		}
		seen += 1;
	}
	return -1;
}

// NOTE(bill): The accumulator short forms (e.g. `add eax, imm32`, `xchg eax, r32`, `mov al, moffs8`) are never matched.
// A template reaches the general form by naming the register, e.g. `add r, 5` with r pinned to %rax.
// Without the register (`add 5`), LLVM rejects them.
// IN and OUT keep theirs: an immediate port has no general form.
template <typename AsmCtx>
gb_internal bool asm_form_is_accumulator_short_form(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form) {
	return false;
}
gb_internal bool asm_form_is_accumulator_short_form(Asm_amd64 *asm_ctx, Asm_amd64::Encoding const &form) {
	switch (form.mnemonic) {
	case Asm_amd64::M_IN:
	case Asm_amd64::M_OUT:
		return false;
	}

	if (form.explicit_count() == 0) {
		return false; // e.g. `fstsw`, whose only operand is the accumulator
	}

	for (auto slot : form.ops) {
		switch (slot) {
		case Asm_amd64::OP_AL_IMPL:
		case Asm_amd64::OP_AX_IMPL:
		case Asm_amd64::OP_EAX_IMPL:
		case Asm_amd64::OP_RAX_IMPL:
			return true;
		}
	}
	return false;
}

// Does a constant immediate value fit a slot of `bits` width (0 == unconstrained)?
// Accepts either a signed or an unsigned interpretation of the bit pattern, which
// matches how the assembler treats imm fields (e.g. both 200 and -56 fit imm8).
gb_internal bool check_asm_immediate_value_fits(ExactValue ev, i32 bits, i32 *needed_, AsmMismatch *mismatch_) {
	if (ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational) {
		// Try to convert it if possible to an integer
		ev = exact_value_to_integer(ev);
	}

	switch (ev.kind) {
	case ExactValue_Bool:
		// Encodes as 0 or 1; fits any immediate slot with a non-zero width.
		if (needed_) *needed_ = 1;
		return true;

	case ExactValue_Integer: {
		mp_int const *v = &ev.value_integer;
		i32 mag_bits = cast(i32)mp_count_bits(v);
		if (needed_) *needed_ = mag_bits;

		if (bits == 0) {
			// TODO(bill): is this a decent width?!
			bits = 64; // slot does not pin a width, just set a decent default
		}
		if (mp_iszero(v)) {
			return true;
		}
		if (!mp_isneg(v)) {
			// Non-negative: fits if the unsigned bit pattern is <= `bits` wide.
			if (mag_bits <= bits) {
				return true;
			}
		} else {
			// Negative: fits signed in `bits` iff mp_count_bits(-v - 1) <= bits-1.
			// (-v-1 ranges 0 .. 2^(bits-1)-1 for the representable negatives.)
			mp_int tmp = {};
			mp_init(&tmp);
			defer (mp_clear(&tmp));
			mp_neg(v, &tmp);         // tmp = -v  (positive magnitude)
			mp_sub_d(&tmp, 1, &tmp); // tmp = -v - 1
			i32 nb = cast(i32)mp_count_bits(&tmp);
			if (needed_) *needed_ = nb + 1; // signed bit-width, for the diagnostic
			if (nb <= bits-1) {
				return true;
			}
		}
		if (mismatch_) *mismatch_ = AsmMismatch_ImmRange;
		return false;
	}

	case ExactValue_Float:
		// TODO(bill): does any architecture support floating-point immediates?
		// amd64 has no floating-point instruction immediates.
		if (needed_) *needed_ = 0;
		if (mismatch_) *mismatch_ = AsmMismatch_ImmType;
		return false;
	}
	if (mismatch_) *mismatch_ = AsmMismatch_ImmType;
	return false;
}

template <typename AsmCtx>
gb_internal bool asm_register_is_mask(AsmCtx *asm_ctx, String name) {
	return false;
}
gb_internal bool asm_register_is_mask(Asm_amd64 *asm_ctx, String name) {
	auto r = asm_ctx->register_lookup(name);
	return r != Asm_amd64::REG_INVALID && asm_ctx->reg_class(asm_ctx->register_codes[r]) == Asm_amd64::REG_CLASS_K;
}

template <typename AsmCtx>
gb_internal String asm_register_name_from_code(AsmCtx *asm_ctx, u32 code) {
	for (isize r = 1; r < AsmCtx::REG_COUNT; r++) {
		if (asm_ctx->register_codes[r] == code) {
			return asm_ctx->register_strings[r];
		}
	}
	return {};
}

// NOTE(bill): the whole register a named register is part of (e.g. %r8d -> r8, %ymm3 -> xmm3), spelt as LLVM clobbers it.
// Empty for the registers a clobber never names: the stack pointer, the zero registers, and system registers.
gb_internal String asm_register_family_name(Asm_amd64 *asm_ctx, String name) {
	auto r = asm_ctx->register_lookup(name);
	if (r == Asm_amd64::REG_INVALID) {
		return {};
	}
	u16 code = asm_ctx->register_codes[r];
	u16 num  = code & 0xFF;
	u16 full = 0;
	switch (asm_ctx->reg_class(code)) {
	case Asm_amd64::REG_CLASS_GPR64:
	case Asm_amd64::REG_CLASS_GPR32:
	case Asm_amd64::REG_CLASS_GPR16:
	case Asm_amd64::REG_CLASS_GPR8:
		full = Asm_amd64::REG_CLASS_GPR64 | num;
		break;
	case Asm_amd64::REG_CLASS_GPR8H: // %ah, %ch, %dh, and %bh are encoded as 4 to 7
		full = Asm_amd64::REG_CLASS_GPR64 | (num - 4);
		break;
	case Asm_amd64::REG_CLASS_XMM:
	case Asm_amd64::REG_CLASS_YMM:
	case Asm_amd64::REG_CLASS_ZMM:
		full = Asm_amd64::REG_CLASS_XMM | num;
		break;
	case Asm_amd64::REG_CLASS_K:
		full = code;
		break;
	default:
		return {};
	}
	if (full == (Asm_amd64::REG_CLASS_GPR64 | 4)) { // %rsp
		return {};
	}
	return asm_register_name_from_code(asm_ctx, full);
}

gb_internal String asm_register_family_name(Asm_arm64 *asm_ctx, String name) {
	auto r = asm_ctx->register_lookup(name);
	if (r == Asm_arm64::REG_INVALID) {
		return {};
	}
	u32 code = asm_ctx->register_codes[r];
	u32 num  = code & 0xFF;
	u32 full = 0;
	switch (asm_ctx->reg_class(code)) {
	case Asm_arm64::REG_CLASS_X:
	case Asm_arm64::REG_CLASS_W:
		if (num == 31) { // %xzr, %wzr
			return {};
		}
		full = Asm_arm64::REG_CLASS_X | num;
		break;
	case Asm_arm64::REG_CLASS_V:
	case Asm_arm64::REG_CLASS_B:
	case Asm_arm64::REG_CLASS_H:
	case Asm_arm64::REG_CLASS_S:
	case Asm_arm64::REG_CLASS_D:
	case Asm_arm64::REG_CLASS_Q:
		full = Asm_arm64::REG_CLASS_V | num;
		break;
	default:
		return {};
	}
	return asm_register_name_from_code(asm_ctx, full);
}

gb_internal String asm_register_family_name(Asm_riscv *asm_ctx, String name) {
	auto r = asm_ctx->register_lookup(name);
	if (r == Asm_riscv::REG_INVALID) {
		return {};
	}
	u16 code = asm_ctx->register_codes[r];
	u16 num  = code & 0xFF;
	switch (asm_ctx->reg_class(code)) {
	case Asm_riscv::REG_CLASS_GPR:
		switch (num) {
		case 0: // zero
		case 2: // sp
		case 3: // gp
		case 4: // tp
			return {};
		}
		return asm_ctx->register_strings[r];
	case Asm_riscv::REG_CLASS_FPR:
		return asm_ctx->register_strings[r];
	}
	return {};
}

// NOTE(bill): the registers a call out of a template may write, which is every register but the stack and frame pointers,
// as the callee's calling convention is not assumed. Below them are the registers an operand is pinned to when a template calls out,
// in order of preference.
gb_internal void asm_call_clobber_families(Asm_amd64 *asm_ctx, Array<String> *families) {
	for (u16 num = 0; num < 16; num++) {
		if (num == 4 || num == 5) { // %rsp, %rbp
			continue;
		}
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_GPR64 | num));
	}
	for (u16 num = 0; num < 32; num++) {
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_XMM | num));
	}
	for (u16 num = 0; num < 8; num++) {
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_K | num));
	}
}
gb_internal void asm_call_pin_candidates(Asm_amd64 *asm_ctx, AsmRegClass reg_class, Array<String> *candidates) {
	switch (reg_class) {
	case AsmRegClass_Integer: {
		static u16 const nums[] = {3, 12, 13, 14, 15, 6, 7, 8, 9, 10, 11, 1, 2, 0}; // %rbx, %r12 to %r15, then the rest
		for (u16 num : nums) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_GPR64 | num));
		}
		break;
	}
	case AsmRegClass_Float:
	case AsmRegClass_Vector:
		for (u16 i = 0; i < 16; i++) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_XMM | ((i + 8) % 16)));
		}
		break;
	case AsmRegClass_Mask:
		for (u16 num = 1; num < 8; num++) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_K | num));
		}
		break;
	}
}

gb_internal bool asm_arm64_x18_is_reserved(void) {
	// NOTE(bill): LLVM reserves x18 as the platform register on these by default
	return build_context.metrics.os == TargetOs_darwin || selected_subtarget == Subtarget_Android;
}
gb_internal void asm_call_clobber_families(Asm_arm64 *asm_ctx, Array<String> *families) {
	for (u32 num = 0; num < 31; num++) {
		if (num == 29 || (num == 18 && asm_arm64_x18_is_reserved())) { // the frame pointer, and the platform register
			continue;
		}
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_arm64::REG_CLASS_X | num));
	}
	for (u32 num = 0; num < 32; num++) {
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_arm64::REG_CLASS_V | num));
	}
}
gb_internal void asm_call_pin_candidates(Asm_arm64 *asm_ctx, AsmRegClass reg_class, Array<String> *candidates) {
	switch (reg_class) {
	case AsmRegClass_Integer: {
		static u32 const nums[] = {19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 16, 17};
		for (u32 num : nums) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_arm64::REG_CLASS_X | num));
		}
		break;
	}
	case AsmRegClass_Float:
	case AsmRegClass_Vector:
		for (u32 i = 0; i < 32; i++) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_arm64::REG_CLASS_V | ((i + 8) % 32)));
		}
		break;
	}
}

gb_internal void asm_call_clobber_families(Asm_riscv *asm_ctx, Array<String> *families) {
	for (u16 num = 1; num < 32; num++) {
		switch (num) {
		case 2: // sp
		case 3: // gp
		case 4: // tp
		case 8: // s0, the frame pointer
			continue;
		}
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_riscv::REG_CLASS_GPR | num));
	}
	for (u16 num = 0; num < 32; num++) {
		array_add(families, asm_register_name_from_code(asm_ctx, Asm_riscv::REG_CLASS_FPR | num));
	}
}
gb_internal void asm_call_pin_candidates(Asm_riscv *asm_ctx, AsmRegClass reg_class, Array<String> *candidates) {
	switch (reg_class) {
	case AsmRegClass_Integer: {
		// s1 to s11, then t0 to t6, then a0 to a7
		static u16 const nums[] = {9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 5, 6, 7, 28, 29, 30, 31, 10, 11, 12, 13, 14, 15, 16, 17};
		for (u16 num : nums) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_riscv::REG_CLASS_GPR | num));
		}
		break;
	}
	case AsmRegClass_Float:
	case AsmRegClass_Vector: {
		// fs0 to fs11, then ft0 to ft11, then fa0 to fa7
		static u16 const nums[] = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 0, 1, 2, 3, 4, 5, 6, 7, 28, 29, 30, 31, 10, 11, 12, 13, 14, 15, 16, 17};
		for (u16 num : nums) {
			array_add(candidates, asm_register_name_from_code(asm_ctx, Asm_riscv::REG_CLASS_FPR | num));
		}
		break;
	}
	}
}

// NOTE(bill): an output's register is already declared as written, and clobbering it as well
// lets LLVM drop the moves into it of an input tied to that output
template <typename AsmCtx>
gb_internal bool asm_register_family_is_pinned_output(AsmCtx *asm_ctx, Entity *tmpl_entity, String family) {
	for (auto const &ed : tmpl_entity->AsmTemplate->decls) {
		if (ed.param_group != AsmTemplateEntityDeclParamGroup_Output || ed.pin.len == 0) {
			continue;
		}
		if (asm_register_family_name(asm_ctx, ed.pin) == family) {
			return true;
		}
	}
	return false;
}

template <typename AsmCtx>
gb_internal void asm_clobber_written_register(AsmCtx *asm_ctx, Entity *tmpl_entity, String reg_name) {
	String family = asm_register_family_name(asm_ctx, reg_name);
	if (family.len == 0) {
		return;
	}
	if (asm_register_family_is_pinned_output(asm_ctx, tmpl_entity, family)) {
		return;
	}
	string_set_add(&tmpl_entity->AsmTemplate->clobber_registers_set, family);
}

// NOTE(bill): name each register by its family (%eax as rax) so the same register is never named twice;
// a register with no family, such as the stack pointer, keeps its name
template <typename AsmCtx>
gb_internal void asm_normalize_register_names(AsmCtx *asm_ctx, StringSet *set) {
	TEMPORARY_ALLOCATOR_GUARD();
	auto names = array_make<String>(temporary_allocator());
	for (String const &reg : *set) {
		String family = asm_register_family_name(asm_ctx, reg);
		if (family.len == 0) {
			family = reg;
		}
		array_add(&names, family);
	}
	string_set_clear(set);
	for (String const &name : names) {
		string_set_add(set, name);
	}
}

gb_internal bool asm_instruction_is_call(Asm_amd64 *asm_ctx, u16 mnemonic, Asm_amd64::Clobber const &clobber, u16 produced) {
	return mnemonic == Asm_amd64::M_CALL;
}
gb_internal bool asm_instruction_is_software_interrupt(Asm_amd64 *asm_ctx, u16 mnemonic) {
	return mnemonic == Asm_amd64::M_INT || mnemonic == Asm_amd64::M_INT3 || mnemonic == Asm_amd64::M_INTO;
}
gb_internal bool asm_instruction_is_software_interrupt(Asm_arm64 *asm_ctx, u16 mnemonic) {
	return false;
}
gb_internal bool asm_instruction_is_software_interrupt(Asm_riscv *asm_ctx, u16 mnemonic) {
	return false;
}
gb_internal bool asm_mnemonic_llvm_cannot_assemble(Asm_amd64 *asm_ctx, u16 mnemonic) {
	return mnemonic == Asm_amd64::M_UD0 || mnemonic == Asm_amd64::M_MCOMMIT;
}
gb_internal bool asm_mnemonic_llvm_cannot_assemble(Asm_arm64 *asm_ctx, u16 mnemonic) {
	return false;
}
gb_internal bool asm_mnemonic_llvm_cannot_assemble(Asm_riscv *asm_ctx, u16 mnemonic) {
	return false;
}
gb_internal bool asm_memory_size_needs_operand_type(Asm_amd64 *asm_ctx) {
	return true;
}
gb_internal bool asm_memory_size_needs_operand_type(Asm_arm64 *asm_ctx) {
	return false;
}
gb_internal bool asm_memory_size_needs_operand_type(Asm_riscv *asm_ctx) {
	return false;
}

template <typename AsmCtx>
gb_internal i32 asm_memory_slot_size_key(AsmCtx *asm_ctx, typename AsmCtx::OperandType slot) {
	i32 width = asm_ctx->operand_type_bit_width(slot);
	return width != 0 ? width : -1 - cast(i32)slot;
}
gb_internal bool asm_instruction_is_call(Asm_arm64 *asm_ctx, u16 mnemonic, Asm_arm64::Clobber const &clobber, u16 produced) {
	// bl, blr, and their authenticated forms write the link register
	return clobber.has_control() && (cast(u32)clobber.implicit_wr & Asm_arm64::ClobberReg_LR) != 0;
}
gb_internal bool asm_instruction_is_call(Asm_riscv *asm_ctx, u16 mnemonic, Asm_riscv::Clobber const &clobber, u16 produced) {
	// jal and jalr are calls when they link through ra, and jumps when they link through zero
	return clobber.has_control() && (produced & Asm_riscv::ClobberReg_RA) != 0;
}

// NOTE(bill): a call returns to the next instruction unless its callee is declared diverging (-> !).
// Nothing is assumed about the callee's calling convention: it may take any register as an argument,
// and every register and flag holds a value once it returns.
template <typename AsmCtx>
gb_internal void check_asm_call_facts(AsmCtx *asm_ctx, Entity *tmpl_entity, AsmInstructionFacts *facts, Slice<Operand> const &operands) {
	bool internal = false;
	bool diverges = false;
	for (auto const &op : operands) {
		if (op.expr->kind == Ast_AsmLabelDecl) {
			internal = true;
			continue;
		}
		Entity *e = entity_of_node(op.expr);
		if (e == nullptr || e->type == nullptr) {
			continue;
		}
		Type *t = base_type(e->type);
		if (t->kind != Type_Proc) {
			continue;
		}
		if (t->Proc.calling_convention == ProcCC_Odin) {
			error(op.expr,
			      "'%.*s' uses the Odin calling convention, whose hidden 'context' argument an 'asm' template cannot pass; "
			      "give it another calling convention, such as \"c\" or \"contextless\"",
			      LIT(e->token.string));
		}
		if (t->Proc.diverging) {
			diverges = true;
		}
	}

	facts->is_call     = true;
	facts->calls_out   = !internal;
	facts->is_terminal = diverges;

	facts->reads_every_register = true;

	facts->gen_regs  |= asm_ctx->CLOBBER_REGS_NAMED;
	facts->gen_flags  = cast(u16)~cast(u16)0;

	u8 full = cast(u8)(build_context.metrics.ptr_size*8);
	for (i32 idx = 0; idx < ASM_WIDTH_REG_COUNT; idx++) {
		if ((asm_ctx->CLOBBER_REGS_NAMED & (1u << idx)) != 0) {
			facts->gen_reg_w.e[idx] = full;
		}
	}

	for (auto const &ed : tmpl_entity->AsmTemplate->decls) {
		if (ed.param_group == AsmTemplateEntityDeclParamGroup_Output && ed.pin.len != 0) {
			asm_facts_add_gen_param(facts, ed.entity, asm_type_byte_mask(ed.entity->type), /*is_full*/true);
		}
	}
}

gb_internal bool asm_clobber_has_mem_barrier(Asm_amd64::Clobber const &c) {
	return (c.side_effects & (Asm_amd64::SideEffectFlag_FENCE |
	                          Asm_amd64::SideEffectFlag_CACHE |
	                          Asm_amd64::SideEffectFlag_SERIALIZING)) != 0;
}
gb_internal bool asm_clobber_has_mem_barrier(Asm_arm64::Clobber const &c) {
	return (cast(u16)c.side_effects & (Asm_arm64::SideEffectFlag_FENCE |
	                                   Asm_arm64::SideEffectFlag_ATOMIC |
	                                   Asm_arm64::SideEffectFlag_CACHE)) != 0;
}
gb_internal bool asm_clobber_has_mem_barrier(Asm_riscv::Clobber const &c) {
	return (c.side_effects & (Asm_riscv::SideEffectFlag_FENCE |
	                          Asm_riscv::SideEffectFlag_ATOMIC)) != 0;
}

template <typename AsmCtx>
gb_internal bool asm_form_is_vex_or_evex(AsmCtx const *asm_ctx, typename AsmCtx::Encoding const &form) {
	gb_unused(asm_ctx);
	gb_unused(form);
	return false;
}
gb_internal bool asm_form_is_vex_or_evex(Asm_amd64 const *asm_ctx, Asm_amd64::Encoding const &form) {
	gb_unused(asm_ctx);
	// Encoding_Flags bits 4..5 encode VEX_Type (0=NONE, 1=VEX, 2=EVEX, 3=XOP).
	return ((form.flags >> 4u) & 3u) != 0;
}

template <typename AsmCtx>
gb_internal void asm_clobber_implicit_vector_registers(AsmCtx *asm_ctx, Entity *tmpl_entity, u32 implicit_wr) {
	// only AMD64 has instructions which implicitly write every vector register
	gb_unused(asm_ctx);
	gb_unused(tmpl_entity);
	gb_unused(implicit_wr);
}
gb_internal void asm_clobber_implicit_vector_registers(Asm_amd64 *asm_ctx, Entity *tmpl_entity, u32 implicit_wr) {
	if ((implicit_wr & Asm_amd64::ClobberReg_VECTOR) == 0) {
		return;
	}
	// Clobber all xmm0..xmm15 for both vzeroall and vzeroupper: LLVM inline asm has
	// no upper-lane-only clobber, so omitting xmm6..xmm15 would let LLVM keep live
	// ymm6..ymm15/zmm6..zmm15 across vzeroupper and silently zero their upper lanes.
	for (u16 num = 0; num < 16; num++) {
		String name = asm_register_name_from_code(asm_ctx, Asm_amd64::REG_CLASS_XMM | num);
		asm_clobber_written_register(asm_ctx, tmpl_entity, name);
	}
}

gb_internal AsmTemplateEntityDecl *check_asm_find_decl(Entity *entity, Array<AsmTemplateEntityDecl> const &decls) {
	for_array(i, decls) {
		if (decls.data[i].entity == entity) {
			return &decls.data[i];
		}
	}
	return nullptr;
}

// NOTE(bill): the register an operand names: the register itself, or the one a parameter (or a view's source) is pinned to
gb_internal String check_asm_operand_register(Entity *tmpl_entity, Operand const *operand) {
	Ast *expr = operand->expr;
	if (expr->kind == Ast_AsmRegister) {
		return expr->AsmRegister.name.string;
	}
	Entity *e = entity_of_node(expr);
	if (e == nullptr) {
		return {};
	}
	auto const &decls = tmpl_entity->AsmTemplate->decls;
	AsmTemplateEntityDecl *ed = check_asm_find_decl(e, decls);
	return asm_decl_resolve_pin(decls, ed ? ed->total_index : -1);
}

// How an operand failed to fit a form's slot, and the widths involved, for a precise diagnostic
struct AsmSlotFit {
	AsmMismatch mismatch;
	i32         want_bits;
	i32         got_bits;
};

// Returns true if the operand's Odin type is size/class-compatible with the form's slot.
// `slot` here is the resolved OperandType at the correct (implicit-skipped) slot.
template <typename AsmCtx>
gb_internal bool check_asm_operand_size_class(AsmCtx *asm_ctx, Entity *tmpl_entity, typename AsmCtx::OperandType slot, Operand const *operand, AsmSlotFit *fit) {
	*fit = {};

	// e.g. `ldr r, #post [p + 8]` fills only a post-indexed slot, and `ldr r, [p + 8]` none.
	// Other targets have no writeback, and report #pre/#post on their own.
	if (build_context.metrics.arch == TargetArch_arm64 && asm_operand_writeback(operand) != asm_slot_writeback(asm_ctx, slot)) {
		fit->mismatch = AsmMismatch_Writeback;
		return false;
	}

	AsmOperandKind slot_kind = asm_ctx->kind_from_operand_type(slot);
	if (slot_kind == AsmOperand_Immediate) {
		fit->want_bits = asm_ctx->operand_type_bit_width(slot); // 32 for OP_IMM32
		if (operand->mode != Addressing_Constant) {
			return true; // $-immediate, bound per instantiation; defer
		}
		return check_asm_immediate_value_fits(operand->value, fit->want_bits, &fit->got_bits, &fit->mismatch);
	}
	Entity *e = entity_of_node(operand->expr);
	if (slot_kind == AsmOperand_Label && e != nullptr && (e->kind == Entity_Procedure || e->kind == Entity_ProcGroup)) {
		return true; // a procedure named in the body, which the assembler resolves like a label
	}

	// Register / memory-sized slots
	AsmRegClass want_class = asm_ctx->operand_type_reg_class(slot);
	i32         want_w     = asm_ctx->operand_type_bit_width(slot);
	Ast *       reg        = operand->expr->kind == Ast_AsmRegister ? operand->expr : nullptr;

	// e.g. the count in `shr r, %cl`: the register itself, or an operand of its width pinned to the same register
	if (asm_slot_is_named_implicit(asm_ctx, slot)) {
		String want = asm_ctx->implicit_reg_name(slot);
		String got  = check_asm_operand_register(tmpl_entity, operand);

		bool ok = false;
		if (reg != nullptr) {
			ok = got == want;
		} else {
			ok = asm_register_family_name(asm_ctx, got) == asm_register_family_name(asm_ctx, want) &&
			     check_asm_operand_bit_width(operand->type) == asm_ctx->operand_type_bit_width(slot);
		}
		if (!ok) {
			fit->mismatch = AsmMismatch_ImplicitReg;
		}
		return ok;
	}

	// A slot only a named hardware register can fill (segment/control/debug/x87/MMX)
	// carries no class and, apart from MMX, no width either. Nothing below would
	// reject a template parameter standing in for one.
	u16 want_named = asm_ctx->operand_type_named_reg_class(slot);
	if (want_named != 0) {
		bool ok = false;
		if (reg != nullptr) {
			auto r = asm_ctx->register_lookup(reg->AsmRegister.name.string);
			ok = r && asm_ctx->reg_class(asm_ctx->register_codes[r]) == want_named;
		}
		if (!ok) {
			fit->mismatch = AsmMismatch_NamedReg;
		}
		return ok;
	}

	// An opmask register has no Odin type of its own (it is typed as an integer), so it
	// fills an opmask slot whatever its width, and nothing else.
	if (reg != nullptr && asm_register_is_mask(asm_ctx, reg->AsmRegister.name.string)) {
		if (want_class != AsmRegClass_Mask) {
			fit->mismatch = AsmMismatch_Class;
		}
		return want_class == AsmRegClass_Mask;
	}

	// A pure-label / sizeless slot imposes no reg width/class.
	if (want_class == AsmRegClass_Unknown && want_w == 0) {
		return true;
	}
	fit->want_bits = want_w;

	// Determine the type whose width/class we actually measure.
	//
	// Memory operands encode their *access* type as a pointer: `[p]:u8` -> `^u8`,
	// with a bare `rawptr` meaning "unsized" (no explicit `:type` annotation). A
	// register/immediate/parameter operand measures its own type directly.
	Type *measured  = operand->type;
	bool  is_memory = determine_asm_operand_kind(operand) == AsmOperand_Memory;
	if (is_memory) {
		if (are_types_identical(measured, t_rawptr)) {
			// Unsized memory operand: the width is inferred elsewhere (from the
			// register operand or deferred), so nothing to check against here.
			return true;
		}
		measured = type_deref(measured); // ^u8 -> u8
	}

	AsmRegClass got_class = check_asm_reg_class_from_type(measured);
	i32         got_w     = check_asm_operand_bit_width(measured);
	if (got_w < 0) {
		// Untyped constant: width is a property of the value, not the type.
		if (operand->mode == Addressing_Constant && operand->value.kind == ExactValue_Integer) {
			got_w = gb_max(cast(i32)mp_count_bits(&operand->value.value_integer), 1); // zero still occupies a slot
		} else {
			got_w = 0; // unknown; skip the width comparison rather than fake a pass
		}
	}
	fit->got_bits = got_w;

	// Class check (only when the slot constrains a class).
	//
	// A *memory* operand against a register-or-memory slot (e.g. OP_XMM_M64) has no
	// lane semantics -- it is just N bytes of memory -- so its integer/vector class
	// must not be held against the slot's register class. Only width matters for the
	// memory interpretation. Register operands still get the full class check.
	bool is_lane = asm_ctx->operand_type_is_lane(slot);
	if (want_class != AsmRegClass_Unknown && !is_memory && !is_lane && !asm_reg_class_compatible(want_class, got_class)) {
		fit->mismatch = AsmMismatch_Class;
		return false;
	}

	// Width check.
	bool width_ok = true;
	if (want_w != 0 && got_w != 0) {
		if (want_class == AsmRegClass_Vector && !is_memory) {
			// A scalar float uses only the low lane, so it may be narrower than the
			// slot; a #simd vector or a lane element must match the width exactly.
			width_ok = (got_class == AsmRegClass_Float && !is_lane) ? got_w <= want_w : got_w == want_w;
		} else if (!is_memory &&
		           ((want_class == AsmRegClass_Float && got_class == AsmRegClass_Float && !asm_ctx->float_reg_width_is_exact()) ||
		            (want_class == AsmRegClass_Integer && !asm_ctx->integer_reg_width_is_exact()))) {
			// NOTE(bill): architectures such as RISC-V have registers which are
			// always the architecture width
			width_ok = got_w <= want_w;
		} else {
			// Integer/mask registers on exact-width targets, and all memory operands.
			width_ok = got_w == want_w;
		}
	}
	if (!width_ok) {
		fit->mismatch = AsmMismatch_Size;
	}
	return width_ok;
}


enum AsmAddrRole {
	AsmAddr_Base,
	AsmAddr_Index,
};

// Validate that a resolved base/index operand is a 32- or 64-bit integer register.
// `reg_name` is the literal register string when the operand was an AstAsmRegister
// (so rsp/esp-as-index can be caught), else the empty string.
gb_internal bool check_asm_addr_register(Operand const *operand, AsmAddrRole role, String reg_name, i32 *width_) {
	char const *role_name = (role == AsmAddr_Base) ? "base" : "index";

	AsmRegClass cls = check_asm_reg_class_from_type(operand->type);
	i32         w   = check_asm_operand_bit_width(operand->type);
	if (width_) *width_ = w;

	if (cls != AsmRegClass_Integer) {
		char const *got = "non-integer";
		if (cls == AsmRegClass_Vector) {
			got = "vector";
		} else if (cls == AsmRegClass_Mask) {
			got = "mask";
		}
		error(operand->expr, "A memory operand's %s must be an integer register, got a %s value", role_name, got);
		return false;
	}
	if (w != 32 && w != 64) {
		error(operand->expr, "A memory operand's %s must be a 32-bit or 64-bit register, got a %d-bit register", role_name, cast(int)w);
		return false;
	}
	if (role == AsmAddr_Index && reg_name.len != 0) {
		if (build_context.metrics.arch == TargetArch_amd64 || build_context.metrics.arch == TargetArch_i386) {
			// TODO(bill): This is a complete bodge for AMD64, and I need to see if regnalize this further
			// rsp/esp cannot be encoded as an index register.
			if (reg_name == "rsp" || reg_name == "esp") {
				error(operand->expr, "%%%.*s cannot be used as an index register", LIT(reg_name));
				return false;
			}
		}
	}
	return true;
}


gb_internal void asm_collect_poly_type_names(Type *t, Array<String> *names) {
	if (t == nullptr || names == nullptr) {
		return;
	}
	switch (t->kind) {
	case Type_Generic: {
		String nm = t->Generic.name;
		if (nm.len == 0 && t->Generic.entity != nullptr) {
			nm = t->Generic.entity->token.string;
		}
		if (nm.len != 0) {
			bool exists = false;
			for (String const &s : *names) {
				if (s == nm) {
					exists = true;
					break;
				}
			}
			if (!exists) {
				array_add(names, nm);
			}
		}
		if (t->Generic.specialized != nullptr) {
			asm_collect_poly_type_names(t->Generic.specialized, names);
		}
		return;
	}
	case Type_Pointer:
		asm_collect_poly_type_names(t->Pointer.elem, names);
		return;
	case Type_MultiPointer:
		asm_collect_poly_type_names(t->MultiPointer.elem, names);
		return;
	case Type_Array:
		asm_collect_poly_type_names(t->Array.elem, names);
		return;
	case Type_SimdVector:
		asm_collect_poly_type_names(t->SimdVector.elem, names);
		return;
	case Type_Slice:
		asm_collect_poly_type_names(t->Slice.elem, names);
		return;
	}
}

gb_internal Ast *asm_rewrite_poly_type_ast(Ast *node) {
	if (node == nullptr) {
		return nullptr;
	}
	switch (node->kind) {
	case Ast_PolyType:
		if (node->PolyType.type != nullptr && node->PolyType.type->kind == Ast_Ident) {
			Ast *id = clone_ast(node->PolyType.type, nullptr);
			id->tav = {};
			id->Ident.entity = nullptr;
			return id;
		}
		return node;
	case Ast_PointerType:
		node->tav = {};
		node->PointerType.type = asm_rewrite_poly_type_ast(node->PointerType.type);
		return node;
	case Ast_MultiPointerType:
		node->tav = {};
		node->MultiPointerType.type = asm_rewrite_poly_type_ast(node->MultiPointerType.type);
		return node;
	case Ast_ArrayType:
		node->tav = {};
		node->ArrayType.count = asm_rewrite_poly_type_ast(node->ArrayType.count);
		node->ArrayType.elem  = asm_rewrite_poly_type_ast(node->ArrayType.elem);
		return node;
	case Ast_ParenExpr:
		node->tav = {};
		node->ParenExpr.expr = asm_rewrite_poly_type_ast(node->ParenExpr.expr);
		return node;
	}
	return node;
}

gb_internal Type *check_asm_template_signature_params(
	CheckerContext *ctx,
	Scope *scope,
	Ast *_params,
	bool input_parameters,
	Array<AsmTemplateEntityDecl> *asm_template_entity_decls,
	bool allow_type_poly,
	bool is_specialization,
	bool *out_is_type_poly,
	Array<String> *out_poly_type_names
) {
	Type *tuple = alloc_type_tuple();
	if (_params == nullptr) {
		return tuple;
	}
	ast_node(field_list, FieldList, _params);
	Slice<Ast *> params = field_list->list;

	Array<Entity *> variables = {};
	variables.allocator = heap_allocator();

	i32 param_index = 0;
	for (Ast *param : params) {
		ast_node(field, Field, param);

		bool is_typeid_field = input_parameters && field->type != nullptr && field->type->kind == Ast_TypeidType;
		if (is_typeid_field) {
			if (!is_specialization && out_is_type_poly != nullptr) {
				*out_is_type_poly = true;
			}
			for_array(j, field->names) {
				Ast *name = field->names[j];
				if (name->kind != Ast_PolyType || name->PolyType.specialization != nullptr) {
					error(name, "Typeid parameters in an asm template must use '$Name: typeid'");
					continue;
				}
				name = name->PolyType.type;
				if (!ast_node_expect(name, Ast_Ident)) {
					continue;
				}
				if (is_blank_ident(name)) {
					error(name, "All parameters must have a name in an asm template");
					continue;
				}
				Token name_token = name->Ident.token;
				if (is_specialization) {
					Entity *bound = asm_scope_lookup_current(scope, name_token.string);
					Type *bt = (bound != nullptr && bound->kind == Entity_TypeName) ? bound->type : t_invalid;
					Entity *te = alloc_entity_type_name(scope, name_token, bt);
					te->TypeName.is_type_alias = true;
					te->state = EntityState_Resolved;
					array_add(&variables, te);
					param_index += 1;
				} else {
					Type *gt = alloc_type_generic(scope, 0, name->Ident.interned, nullptr);
					Entity *entity = alloc_entity_type_name(scope, name_token, gt);
					gt->Generic.entity = entity;
					entity->TypeName.is_type_alias = true;
					entity->state = EntityState_Resolved;
					Entity *found = scope_insert(scope, entity);
					if (found != nullptr) {
						check_asm_redeclaration_error(name_token, found);
						continue;
					}
					if (out_poly_type_names != nullptr) {
						asm_collect_poly_type_names(gt, out_poly_type_names);
					}
					array_add(&variables, entity);
					param_index += 1;
				}
			}
			continue;
		}

		Scope *prev_scope = ctx->scope;
		bool prev_allow = ctx->allow_polymorphic_types;
		Scope *prev_poly_scope = ctx->polymorphic_scope;
		bool prev_disallow_ret = ctx->disallow_polymorphic_return_types;
		ctx->scope = scope;
		ctx->allow_polymorphic_types = allow_type_poly && !is_specialization;
		ctx->polymorphic_scope = scope;
		ctx->disallow_polymorphic_return_types = !input_parameters;
		Type *type = check_type(ctx, field->type);
		ctx->scope = prev_scope;
		ctx->allow_polymorphic_types = prev_allow;
		ctx->polymorphic_scope = prev_poly_scope;
		ctx->disallow_polymorphic_return_types = prev_disallow_ret;

		if (is_type_polymorphic(type)) {
			if (!is_specialization && out_is_type_poly != nullptr) {
				*out_is_type_poly = true;
			}
			if (!is_specialization && out_poly_type_names != nullptr) {
				asm_collect_poly_type_names(type, out_poly_type_names);
			}
		} else if (!check_asm_parameter_type(field->type, type)) {
			continue;
		}

		for_array(j, field->names) {
			Ast *name = field->names[j];

			bool is_poly_name = false;

			switch (name->kind) {
			case Ast_Ident:
				break;
			case Ast_PolyType:
				GB_ASSERT(name->PolyType.specialization == nullptr);
				is_poly_name = true;
				name = name->PolyType.type;
				break;
			}

			if (!ast_node_expect(name, Ast_Ident)) {
				continue;
			}

			if (is_blank_ident(name)) {
				error(name, "All parameters must have a name in an asm template");
				continue;
			}
			Token name_token = name->Ident.token;

			Entity *entity = alloc_entity_param(scope, name_token, type, false, /*is_value*/true);
			if (is_poly_name) {
				entity->flags |= EntityFlag_PolyConst;
				if (!is_type_polymorphic(type) && is_type_internally_pointer_like(type)) {
					error(name, "Parameters with a pointer-like type cannot be used as $ immediates");
				}
			}

			Entity *found = scope_insert(scope, entity);
			if (found != nullptr) {
				check_asm_redeclaration_error(name_token, found);
				continue;
			}
			array_add(&variables, entity);

			AsmTemplateEntityDecl ed = asm_template_entity_decl_default(entity);
			if (is_poly_name) {
				ed.kind = AsmTemplateEntityDecl_Immediate;
			}
			if (input_parameters) {
				ed.param_group = AsmTemplateEntityDeclParamGroup_Input;
				ed.param_index = param_index++;
				ed.result_index = -1;
			} else {
				ed.param_group = AsmTemplateEntityDeclParamGroup_Output;
				ed.param_index  = -1;
				ed.result_index = param_index++;
			}

			ed.total_index = cast(i32)asm_template_entity_decls->count;
			array_add(asm_template_entity_decls, ed);
		}
	}

	tuple->Tuple.variables = slice_from_array(variables);

	return tuple;
}

gb_internal AsmTemplateEntityDeclKind check_asm_find_kind(Entity *entity, Array<AsmTemplateEntityDecl> const &decls) {
	AsmTemplateEntityDecl *ed = check_asm_find_decl(entity, decls);
	return ed ? ed->kind : AsmTemplateEntityDecl_Invalid;
}

// NOTE(bill): LLVM forbids writing an input-only operand.
// An input the template writes, itself or through a width-view, is tied to a discarded output.
gb_internal void check_asm_mark_input_written(Array<AsmTemplateEntityDecl> const &decls, AsmTemplateEntityDecl *ed) {
	if (ed != nullptr && ed->view_of >= 0) {
		ed = &decls.data[ed->view_of];
	}
	if (ed != nullptr && ed->param_group == AsmTemplateEntityDeclParamGroup_Input && ed->tie < 0) {
		ed->overwritten = true;
	}
}

gb_internal bool check_asm_is_immediate_param(Entity *tmpl_entity, Operand const *o) {
	Entity *pe = entity_of_node(o->expr);
	if (pe != nullptr && pe->kind == Entity_Variable) {
		return check_asm_find_kind(pe, tmpl_entity->AsmTemplate->decls) == AsmTemplateEntityDecl_Immediate;
	}
	return false;
}

// NOTE(bill): a template opting in to a feature with @(require_target_feature) or @(enable_target_feature)
// must not be rejected because the global build did not enable it
gb_internal bool check_asm_template_feature_is_enabled(Entity *tmpl_entity, String const &feature) {
	if (check_target_feature_is_enabled(feature, nullptr)) {
		return true;
	}
	Type *pt = tmpl_entity->AsmTemplate->proc_type;
	GB_ASSERT(pt->kind == Type_Proc);
	String req = pt->Proc.require_target_feature;
	String en  = pt->Proc.enable_target_feature;

	if (req.len != 0 && check_target_feature_is_superset_of(req, feature, nullptr)) {
		return true;
	}
	if (en.len != 0 && check_target_feature_is_superset_of(en, feature, nullptr)) {
		return true;
	}
	return false;
}


template <typename AsmCtx>
gb_internal void check_asm_specs(AsmCtx *asm_ctx, CheckerContext *ctx, Scope *scope, Slice<Ast *> const &specs, Array<AsmTemplateEntityDecl> *asm_template_entity_decls) {
	StringSet pin_set = {};
	string_set_init(&pin_set, specs.count);
	defer (string_set_destroy(&pin_set));

	StringSet pin_flag_set = {};
	string_set_init(&pin_flag_set, specs.count);
	defer (string_set_destroy(&pin_flag_set));

	for (Ast *spec_ : specs) {
		if (spec_->kind != Ast_AsmSpec) {
			continue;
		}
		ast_node(spec, AsmSpec, spec_);

		GB_ASSERT(spec->name->kind == Ast_Ident);

		Entity *input = scope_lookup_current(scope, spec->name->Ident.interned, spec->name->Ident.hash);
		add_entity_use(ctx, spec->name, input);

		Entity *other_scratch = nullptr;

		String pin = {};
		String pin_flag = {};
		AsmRegClass pin_reg_class = AsmRegClass_Unknown;
		i32         pin_reg_w     = 0;
		if (spec->value != nullptr) {
			if (spec->value->kind == Ast_Ident) {
				other_scratch = scope_lookup_current(scope, spec->value->Ident.interned, spec->value->Ident.hash);
				if (other_scratch) {
					add_entity_use(ctx, spec->value, other_scratch);
					if (check_asm_find_decl(other_scratch, *asm_template_entity_decls) == nullptr) {
						error(spec->value, "This must be another parameter, got %.*s", LIT(other_scratch->token.string));
					}
				} else {
					error(spec->value, "Undefined parameter declaration '%.*s'", LIT(spec->value->Ident.token.string));
				}
			} else {
				if (spec->value->kind != Ast_AsmRegister) {
					gbString s = expr_to_string(spec->value);
					error(spec->value, "Expected an asm register or scratch parameter, got %s", s);
					gb_string_free(s);
					continue;
				}

				ast_node(reg, AsmRegister, spec->value);
				pin = reg->name.string;
				if (pin.len != 0) {
					Operand op = {};
					if (check_register(asm_ctx, &op, reg)) {
						if (reg->flag.string.len != 0) {
							GB_ASSERT(pin == "flags");
							pin_flag = reg->flag.string;
							if (string_set_update(&pin_flag_set, pin_flag)) {
								error(spec->value, "Pinned register flag %%%.*s.%.*s has already been assigned", LIT(pin), LIT(pin_flag));
							}
						}
						if (string_set_update(&pin_set, pin) && pin != "flags") {
							error(spec->value, "Pinned register %%%.*s has already been assigned", LIT(pin));
						}
						if (reg->flag.string.len == 0) {
							pin_reg_class = check_asm_reg_class_from_type(op.type);
							pin_reg_w     = check_asm_operand_bit_width(op.type);
						}
					}
				}
			}
		}

		if (spec->tied_name == nullptr) {
			if (spec->type != nullptr) {
				Scope *prev_spec_scope = ctx->scope;
				ctx->scope = scope;
				Type *type = check_type(ctx, spec->type);
				ctx->scope = prev_spec_scope;
				if (!check_asm_parameter_type(spec->type, type)) {
					continue;
				}

				Token name_token = spec->name->Ident.token;

				Entity *entity = alloc_entity_param(scope, name_token, type, false, /*is_value*/true);
				entity->flags |= EntityFlag_Used;

				Entity *found = scope_insert(scope, entity);
				if (found == nullptr) {
					AsmTemplateEntityDecl ed = asm_template_entity_decl_default(entity);
					ed.param_group = AsmTemplateEntityDeclParamGroup_Scratch;
					ed.total_index = cast(i32)asm_template_entity_decls->count;
					ed.pin = pin;
					ed.pin_flag = pin_flag;
					if (pin.len != 0) {
						check_asm_pin_type_compat(pin_reg_class, pin_reg_w, type, spec->value, pin,
						                          spec->name->Ident.token.string);
					}

					if (other_scratch != nullptr) {
						// Width-view of another operand: `p0b: u8 = p0`.
						// p0b shares p0's register, viewed at p0b's declared width.
						AsmTemplateEntityDecl *src = check_asm_find_decl(other_scratch, *asm_template_entity_decls);

						// 1. The source must already exist and be a register-class operand
						//    (you cannot take a width-view of an immediate or memory operand).
						if (src == nullptr) {
							error(spec->value, "'%.*s' must refer to a previously declared parameter", LIT(other_scratch->token.string));
						} else {
							if (src->kind == AsmTemplateEntityDecl_Immediate || src->kind == AsmTemplateEntityDecl_Memory) {
								error(spec->value, "A width-view can only be taken of a register operand, not '%.*s'", LIT(other_scratch->token.string));
							}

							// 2. The view width must be a legal sub-register width and no wider
							//    than the source (only narrowing views exist).
							i32 view_w = check_asm_operand_bit_width(type);          // this decl's type (u8 -> 8)
							i32 src_w  = check_asm_operand_bit_width(src->entity->type);
							AsmRegClass view_class = check_asm_reg_class_from_type(type);
							AsmRegClass src_class  = check_asm_reg_class_from_type(src->entity->type);

							bool both_int = (view_class == AsmRegClass_Integer && src_class == AsmRegClass_Integer);
							bool both_vec_fp =
								(view_class == AsmRegClass_Vector || view_class == AsmRegClass_Float) &&
								(src_class  == AsmRegClass_Vector || src_class  == AsmRegClass_Float);

							if (!both_int && !both_vec_fp) {
								error(spec->type, "Width-views are only supported between integer registers or between SIMD/float registers");
							} else if (both_vec_fp) {
								if (build_context.metrics.arch == TargetArch_amd64) {
									switch (view_w) {
									case 32: case 64: case 128: case 256: case 512:
										if (view_w > src_w) {
											error(spec->type, "A SIMD/float width-view (%d-bit) cannot be wider than its source '%.*s' (%d-bit)",
											      cast(int)view_w, LIT(other_scratch->token.string), cast(int)src_w);
										}
										break;
									default:
										error(spec->type, "A SIMD/float width-view on x86-64 must be 32, 64, 128, 256, or 512 bits, got a %d-bit type",
										      cast(int)view_w);
										break;
									}
								} else if (view_w <= 0 || view_w > src_w || view_w > 128) {
									error(spec->type, "A SIMD/float width-view (%d-bit) cannot be wider than its source '%.*s' (%d-bit)",
									      cast(int)view_w, LIT(other_scratch->token.string), cast(int)src_w);
								}
							} else {
								switch (view_w) {
								case 8: case 16: case 32: case 64:
									if (view_w > src_w) {
										error(spec->type, "A width-view (%d-bit) cannot be wider than its source '%.*s' (%d-bit)",
										      cast(int)view_w, LIT(other_scratch->token.string), cast(int)src_w);
									}
									break;
								default:
									error(spec->type, "A width-view must be an 8, 16, 32, or 64-bit integer type, got a %d-bit type", cast(int)view_w);
									break;
								}
							}

							// 3. A view does not carry its own pin; it inherits the source's register.
							if (pin.len != 0) {
								error(spec->value, "A width-view cannot also be pinned to a register; it inherits the source operand's register");
							}

							ed.kind       = AsmTemplateEntityDecl_Register;
							ed.view_of    = src->total_index;
							ed.view_bits  = view_w;
							// A view is not itself an input/output/scratch slot for allocation:
							// mark it so the lowering passes skip it. Reuse the Scratch group but
							// with view_of >= 0 as the discriminator (see lowering note).
						}
					}

					if (other_scratch == nullptr && check_asm_reg_class_from_type(type) != AsmRegClass_Unknown) {
						ed.kind = AsmTemplateEntityDecl_Register;
					}

					array_add(asm_template_entity_decls, ed);
				} else {
					check_asm_redeclaration_error(name_token, found);
					continue;
				}
			} else if (input == nullptr) {
				error(spec->name, "Undefined parameter declaration '%.*s'", LIT(spec->name->Ident.token.string));
				continue;
			} else {
				AsmTemplateEntityDecl *i = check_asm_find_decl(input, *asm_template_entity_decls);
				GB_ASSERT(i != nullptr);
				if (i->pin.len == 0) {
					i->pin = pin;
					i->pin_flag = pin_flag;
					if (pin_flag.len != 0 && i->param_group != AsmTemplateEntityDeclParamGroup_Output) {
						error(spec->value, "Input parameters cannot be pinned to a flag style register");
					} else if (pin.len != 0 && pin_flag.len == 0) {
						check_asm_pin_type_compat(pin_reg_class, pin_reg_w, input->type, spec->value, pin,
						                          input->token.string);
					}
				} else {
					error(spec_, "Asm register has already been pinned");
				}

				if (other_scratch != nullptr) {
					error(spec->value, "Another parameter must be assigned/paired with a scratch parameter declaration");
				}
			}
		} else {
			GB_ASSERT(spec->tied_name->kind == Ast_Ident);

			if (spec->type != nullptr) {
				error(spec->type, "Tied register definitions cannot have a defined type since the values are already defined");
			}

			if (input == nullptr) {
				error(spec->name, "Undefined parameter declaration '%.*s'", LIT(spec->name->Ident.token.string));
				continue;
			}
			Entity *output = scope_lookup_current(scope, spec->tied_name->Ident.interned, spec->tied_name->Ident.hash);
			if (output == nullptr) {
				error(spec->name, "Undefined parameter declaration '%.*s'", LIT(spec->name->Ident.token.string));
				continue;
			}

			AsmTemplateEntityDecl *i = check_asm_find_decl(input,  *asm_template_entity_decls);
			AsmTemplateEntityDecl *o = check_asm_find_decl(output, *asm_template_entity_decls);
			if (i == nullptr || i->param_group != AsmTemplateEntityDeclParamGroup_Input) {
				error(input->token, "Parameter tied with '%.*s' must be an input parameter", LIT(output->token.string));
				continue;
			}
			if (o == nullptr || o->param_group != AsmTemplateEntityDeclParamGroup_Output) {
				error(output->token, "Parameter tied with '%.*s' must be an output parameter", LIT(input->token.string));
				continue;
			}

			i->tie = o->total_index;
			o->tie = i->total_index;

			i->pin = pin;
			o->pin = pin;
			if (pin.len != 0) {
				check_asm_pin_type_compat(pin_reg_class, pin_reg_w, input->type,  spec->value, pin, input->token.string);
				check_asm_pin_type_compat(pin_reg_class, pin_reg_w, output->type, spec->value, pin, output->token.string);
			}
			// Tied parameters share one physical register, so they must be the same register family (both integer, or both vector/float).
			// Width may legitimately differ (a narrow read feeding a wide write), so width is intentionally NOT checked.
			bool input_is_int  = check_asm_reg_class_from_type(input->type)  == AsmRegClass_Integer;
			bool output_is_int = check_asm_reg_class_from_type(output->type) == AsmRegClass_Integer;
			if (input_is_int != output_is_int) {
				error(spec->name, "Tied parameters '%.*s' and '%.*s' share a register but are in different register classes",
				      LIT(input->token.string), LIT(output->token.string));
			}

			if (other_scratch != nullptr) {
				error(spec->value, "Another parameter must be assigned/paired with a scratch parameter declaration, not a tie");
			}

			if (pin_flag.len != 0) {
				error(spec->value, "Input parameters, and thus tied parameters, cannot be pinned to a flag style register");
			}
		}


		for (Ast *dir_ : spec->directives) {
			ast_node(dir, BasicDirective, dir_);
			String name = dir->name.string;
			if (name == "no_init") {
				if (AsmTemplateEntityDecl *i = check_asm_find_decl(input, *asm_template_entity_decls)) {
					i->no_init = true;
					if (i->tie >= 0) {
						(*asm_template_entity_decls)[i->tie].no_init = true;
					}
				}
			} else {
				error(dir_, "Invalid directive for an asm specification, got '#%.*s'", LIT(name));
			}
		}
	}
}

template <typename AsmCtx>
gb_internal bool check_register(AsmCtx *asm_ctx, Operand *operand, AstAsmRegister *asm_reg) {
	String name = asm_reg->name.string;
	if (asm_reg->flag.kind == Token_Ident) {
		bool ok = true;
		i32 width = 0;

		String flag = asm_reg->flag.string;
		if (name != "flags") {
			error(asm_reg->name, "Register flags can only be called on %%flags");
			ok = false;
		} else {
			i32 bit = asm_ctx->flag_bit_from_name(flag, &width);
			if (bit < 0) {
				error(asm_reg->flag, "Unknown register %%flags name: %.*s", LIT(flag));
				ok = false;
			}
		}

		operand->type = t_bool;
		if (width > 1) {
			operand->type = t_u8;
		}
		return ok;
	}

	auto r = asm_ctx->register_lookup(name);
	if (r && !asm_register_exists_in_mode(asm_ctx, cast(u16)r)) {
		error(asm_reg->name, "Register %%%.*s does not exist on this target", LIT(name));
		return false;
	}
	if (r) {
		operand->mode = Addressing_Value;

		u16 width_in_bits = asm_ctx->reg_size(r);
		switch (width_in_bits) {
		case 0:
			// a register whose class the width table cannot describe, `%rip` being the only one.
			// anchored on the name rather than the operand, which clobbers and pins do not have
			error(asm_reg->name, "Asm registers with no operand width are not supported: %%%.*s", LIT(name));
			return false;
		case 8:
			operand->type = t_u8;
			break;
		case 16:
			operand->type = t_u16;
			break;
		case 32:
			operand->type = t_u32;
			break;
		case 64:
			operand->type = t_u64;
			break;
		case 80:
			error(asm_reg->name, "80-bit width asm registers are not supported");
			return false;
		case 128:
			operand->type = alloc_type_simd_vector(4, t_f32);
			break;
		case 256:
			operand->type = alloc_type_simd_vector(8, t_f32);
			break;
		case 512:
			operand->type = alloc_type_simd_vector(16, t_f32);
			break;
		default:
			error(asm_reg->name, "%d-bit width asm registers are not supported", width_in_bits);
			return false;
		}

		return true;
	}

	ERROR_BLOCK();
	error(asm_reg->name, "Unknown register for this target platform: %%%.*s", LIT(name));
	{
		auto dym = did_you_mean_make(heap_allocator(), asm_ctx->register_map.count, name);
		defer (did_you_mean_destroy(&dym));
		for (auto const &entry : asm_ctx->register_map) {
			did_you_mean_append(&dym, entry.key);
		}
		check_did_you_mean_print(&dym);
	}
	return false;
}

enum CheckMnemomicResult {
	CheckMnemomic_Invalid,
	CheckMnemomic_Mnemonic,
	CheckMnemomic_PseudoMnemonic,
	CheckMnemomic_PseudoMacroMnemonic,
	CheckMnemomic_Prefix,
};

template <typename AsmCtx>
gb_internal bool check_pseudo_macro_mnemonic(AsmCtx *asm_ctx, Entity *tmpl_entity,
                                             AstAsmInstruction *instr, Slice<Operand> const &operands) {
	if (build_context.metrics.arch != TargetArch_riscv64) {
		return false;
	}

	/*
		NOTE(bill): this is probably not even a complete list when it comes to
		of the pseudo macro mnemonics, but this currently covers most of them.
		It just handles those edge cases directly as the LLVM assembler will
		handle them directly any way.
	*/

	int const XLEN = cast(int)(build_context.metrics.ptr_size*8);

	String name = instr->name->Ident.token.string;

	auto want_int_reg = [&](Operand const *o, char const *role) {
		if (determine_asm_operand_kind(o) != AsmOperand_Register ||
		    check_asm_reg_class_from_type(o->type) != AsmRegClass_Integer) {
			error(o->expr, "'%.*s' %s must be an integer register", LIT(name), role);
			return false;
		}
		int width = check_asm_operand_bit_width(o->type);
		if (width > XLEN) {
			error(o->expr, "'%.*s' %s is wider than the %d-bit register width, got %d-bits", LIT(name), role, XLEN, width);
			return false;
		}
		return true;
	};

	if (name != "li" && name != "la" && name != "lla") {
		return false;
	}
	if (operands.count != 2) {
		error(instr->name, "'%.*s' expects 2 operands, got %td", LIT(name), operands.count);
		return true; // NOTE(bill): it exists but incorrectly handled
	}
	want_int_reg(&operands[0], "destination");

	if (name == "li") { // li rd, imm  — dest reg + assemble-time integer that fits XLEN (or a $-immediate)
		Operand const *imm = &operands[1];
		if (imm->mode == Addressing_Constant) {
			ExactValue ev = exact_value_to_integer(imm->value);
			if (ev.kind != ExactValue_Integer) {
				error(imm->expr, "'%.*s' immediate must be an integer constant", LIT(name));
				return true;
			}
			AsmMismatch m = AsmMismatch_None; i32 needed = 0;
			if (!check_asm_immediate_value_fits(ev, XLEN, &needed, &m)) {
				gbString vs = exact_value_to_string(ev);
				error(imm->expr, "'%.*s' immediate %s does not fit in a %d-bit register (needs %d bits)", LIT(name), vs, XLEN, needed);
				gb_string_free(vs);
			}
		} else if (!check_asm_is_immediate_param(tmpl_entity, imm)) {
			error(imm->expr, "'li' source must be a constant integer or a $ immediate parameter");
		}
	} else if (determine_asm_operand_kind(&operands[1]) != AsmOperand_Label) { // la / lla rd, symbol  — dest reg + a label
		error(operands[1].expr, "'%.*s' source must be a label", LIT(name));
	}
	return true;
}

template <typename AsmCtx>
gb_internal CheckMnemomicResult check_mnemonic_name(AsmCtx *asm_ctx, AstAsmInstruction *instr, u16 *mnemonic_, u8 *suffix_flags_) {
	Token token = instr->name->Ident.token;
	GB_ASSERT_MSG(token.kind == Token_Ident || token_is_keyword(token.kind), "got %.*s of kind %.*s", LIT(token.string), LIT(token_strings[token.kind]));
	String name = token.string;
	if (auto p = asm_ctx->prefix_lookup(name)) {
		*mnemonic_ = cast(u16)p;
		return CheckMnemomic_Prefix;
	}
	if (auto m = asm_ctx->mnemonic_lookup(name)) {
		*mnemonic_ = cast(u16)m;
		return CheckMnemomic_Mnemonic;
	}
	if (auto pm = asm_ctx->pseudo_mnemonic_lookup(name)) {
		*mnemonic_ = cast(u16)pm;
		return CheckMnemomic_PseudoMnemonic;
	}
	if (auto om = asm_ctx->mnemonic_lookup_ordered(name, suffix_flags_)) {
		*mnemonic_ = cast(u16)om;
		return CheckMnemomic_Mnemonic;
	}
	if (auto pmm = asm_ctx->pseudo_macro_mnemonic_lookup(name)) {
		*mnemonic_ = cast(u16)pmm;
		return CheckMnemomic_PseudoMacroMnemonic;
	}

	ERROR_BLOCK();
	if (instr->operands.count == 0) {
		error(instr->name, "Unknown mnemonic/prefix for this target platform: %.*s", LIT(name));
	} else {
		error(instr->name, "Unknown mnemonic for this target platform: %.*s", LIT(name));

	}
	auto dym = did_you_mean_make(heap_allocator(), asm_ctx->MNEMONIC_COUNT, name);
	defer (did_you_mean_destroy(&dym));
	for (u16 i = asm_ctx->M_INVALID+1; i < asm_ctx->MNEMONIC_COUNT; i++) {
		String str = asm_ctx->mnemonic_strings[i];
		did_you_mean_append(&dym, str);
	}
	if (instr->operands.count == 0) {
		for (u16 i = asm_ctx->PREFIX_INVALID+1; i < asm_ctx->PREFIX_COUNT; i++) {
			String str = asm_ctx->prefix_strings[i];
			did_you_mean_append(&dym, str);
		}
	}
	check_did_you_mean_print(&dym);
	return CheckMnemomic_Invalid;
}

gb_internal bool check_asm_instr_targets_internal_label(AstAsmInstruction *instr) {
	for (Ast *op : instr->operands) {
		if (op->kind == Ast_AsmLabelDecl) {
			return true; // resolved against label_scope during operand checking
		}
	}
	return false;
}


template <typename AsmCtx>
gb_internal i32 asm_slot_elem_bits(AsmCtx *asm_ctx, typename AsmCtx::OperandType slot) {
	gb_unused(asm_ctx); gb_unused(slot);
	return 0;
}
gb_internal i32 asm_slot_elem_bits(Asm_arm64 *asm_ctx, Asm_arm64::OperandType slot) {
	gb_unused(asm_ctx);
	switch (slot) {
	case Asm_arm64::OP_V_8B:  case Asm_arm64::OP_V_16B: case Asm_arm64::OP_B_REG: return 8;
	case Asm_arm64::OP_V_4H:  case Asm_arm64::OP_V_8H:
	case Asm_arm64::OP_V_4H_FP16: case Asm_arm64::OP_V_8H_FP16: case Asm_arm64::OP_H_REG: return 16;
	case Asm_arm64::OP_V_2S:  case Asm_arm64::OP_V_4S:  case Asm_arm64::OP_S_REG: return 32;
	case Asm_arm64::OP_V_1D:  case Asm_arm64::OP_V_2D:  case Asm_arm64::OP_D_REG: return 64;
	}
	return 0;
}

gb_internal i32 asm_operand_elem_bits(Operand const *operand) {
	if (operand->type == nullptr) {
		return 0;
	}
	Type *bt = base_type(operand->type);
	if (bt->kind == Type_SimdVector) {
		return cast(i32)(type_size_of(base_type(bt->SimdVector.elem)) * 8);
	}
	if (is_type_float(bt)) {
		return cast(i32)(type_size_of(bt) * 8);
	}
	return 0;
}

template <typename AsmCtx>
gb_internal bool asm_is_narrow_hi2(AsmCtx *asm_ctx, u16 mnemonic) {
	gb_unused(asm_ctx); gb_unused(mnemonic);
	return false;
}
gb_internal bool asm_is_narrow_hi2(Asm_arm64 *asm_ctx, u16 mnemonic) {
	gb_unused(asm_ctx);
	switch (mnemonic) {
	case Asm_arm64::M_XTN2:
	case Asm_arm64::M_SQXTN2:
	case Asm_arm64::M_UQXTN2:
	case Asm_arm64::M_SQXTUN2:
	case Asm_arm64::M_FCVTN2:
	case Asm_arm64::M_SHRN2:
	case Asm_arm64::M_RSHRN2:
	case Asm_arm64::M_SQSHRN2:
	case Asm_arm64::M_SQRSHRN2:
	case Asm_arm64::M_UQSHRN2:
	case Asm_arm64::M_UQRSHRN2:
	case Asm_arm64::M_SQSHRUN2:
	case Asm_arm64::M_SQRSHRUN2:
		return true;
	}
	return false;
}

template <typename AsmCtx>
gb_internal bool asm_slot_is_elem_agnostic(AsmCtx *asm_ctx, Slice<typename AsmCtx::Encoding> const &forms,
                                           int user_index, Slice<Operand> const &operands, typename AsmCtx::OperandType slot) {
	gb_unused(asm_ctx); gb_unused(forms); gb_unused(user_index); gb_unused(operands); gb_unused(slot);
	return true;
}
gb_internal bool asm_slot_is_elem_agnostic(Asm_arm64 *asm_ctx, Slice<Asm_arm64::Encoding> const &forms,
                                           int user_index, Slice<Operand> const &operands, Asm_arm64::OperandType slot) {
	i32 target_count = cast(i32)operands.count;
	i32 want_w = asm_ctx->operand_type_bit_width(slot);
	i32 first_eb = 0;
	for (auto const &f : forms) {
		if (asm_form_operand_count(asm_ctx, f) != target_count) {
			continue;
		}
		bool kinds_match = true;
		for (int k = 0; k < target_count; k++) {
			int ks = asm_form_operand_slot(asm_ctx, f, k);
			if (ks < 0 || ks >= gb_count_of(f.ops)) {
				kinds_match = false;
				break;
			}
			AsmOperandKind dst_k = asm_ctx->kind_from_operand_type(f.ops[ks]);
			AsmOperandKind src_k = determine_asm_operand_kind(&operands[k]);
			if (!asm_operand_kind_fits(dst_k, src_k)) {
				kinds_match = false;
				break;
			}
		}
		if (!kinds_match) {
			continue;
		}
		int raw_slot = asm_form_operand_slot(asm_ctx, f, user_index);
		if (raw_slot < 0 || raw_slot >= gb_count_of(f.ops)) {
			continue;
		}
		auto f_slot = f.ops[raw_slot];
		AsmRegClass cls = asm_ctx->operand_type_reg_class(f_slot);
		if (cls != AsmRegClass_Vector && cls != AsmRegClass_Float) {
			continue;
		}
		if (asm_ctx->operand_type_bit_width(f_slot) != want_w) {
			continue;
		}
		i32 eb = asm_slot_elem_bits(asm_ctx, f_slot);
		if (eb > 0) {
			if (first_eb == 0) {
				first_eb = eb;
			} else if (first_eb != eb) {
				return false;
			}
		}
	}
	switch (slot) {
	case Asm_arm64::OP_V_8B:
	case Asm_arm64::OP_V_16B:
	case Asm_arm64::OP_B_REG:
	case Asm_arm64::OP_H_REG:
	case Asm_arm64::OP_S_REG:
	case Asm_arm64::OP_D_REG:
	case Asm_arm64::OP_Q_REG:
		return true;
	}
	return false;
}

template <typename AsmCtx>
gb_internal i32 asm_slot_list_count(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form, int raw_slot) {
	gb_unused(asm_ctx); gb_unused(form); gb_unused(raw_slot);
	return 0;
}
gb_internal i32 asm_slot_list_count(Asm_arm64 *asm_ctx, Asm_arm64::Encoding const &form, int raw_slot) {
	gb_unused(asm_ctx);
	if (raw_slot < 0 || raw_slot >= gb_count_of(form.enc)) {
		return 0;
	}
	switch (form.enc[raw_slot]) {
	case Asm_arm64::ENC_VD_LIST1: case Asm_arm64::ENC_VN_LIST1: return 1;
	case Asm_arm64::ENC_VD_LIST2: case Asm_arm64::ENC_VN_LIST2: return 2;
	case Asm_arm64::ENC_VD_LIST3: case Asm_arm64::ENC_VN_LIST3: return 3;
	case Asm_arm64::ENC_VD_LIST4: case Asm_arm64::ENC_VN_LIST4: return 4;
	}
	return 0;
}

template <typename AsmCtx>
gb_internal bool asm_slot_is_base_only(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form, int raw_slot) {
	gb_unused(asm_ctx); gb_unused(form); gb_unused(raw_slot);
	return false;
}
gb_internal bool asm_slot_is_base_only(Asm_arm64 *asm_ctx, Asm_arm64::Encoding const &form, int raw_slot) {
	gb_unused(asm_ctx);
	if (raw_slot < 0 || raw_slot >= gb_count_of(form.enc)) {
		return false;
	}
	return form.enc[raw_slot] == Asm_arm64::ENC_OFFSET_BASE_A;
}

template <typename AsmCtx>
gb_internal i64 asm_simd_post_expected_bytes(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form) {
	gb_unused(asm_ctx); gb_unused(form);
	return 0;
}
gb_internal i64 asm_simd_post_expected_bytes(Asm_arm64 *asm_ctx, Asm_arm64::Encoding const &form) {
	i64 cnt = asm_slot_list_count(asm_ctx, form, 0);
	if (cnt == 0) {
		cnt = 1;
	}
	auto op0 = form.ops[0];
	i64 elem_bytes = 0;
	switch (op0) {
	case Asm_arm64::OP_V_ELEM_B: elem_bytes = 1; break;
	case Asm_arm64::OP_V_ELEM_H: elem_bytes = 2; break;
	case Asm_arm64::OP_V_ELEM_S: elem_bytes = 4; break;
	case Asm_arm64::OP_V_ELEM_D: elem_bytes = 8; break;
	}
	if (elem_bytes > 0) {
		return cnt * elem_bytes;
	}
	if (form.mnemonic == Asm_arm64::M_LD1R || form.mnemonic == Asm_arm64::M_LD2R ||
	    form.mnemonic == Asm_arm64::M_LD3R || form.mnemonic == Asm_arm64::M_LD4R) {
		i32 eb = asm_slot_elem_bits(asm_ctx, op0);
		return eb > 0 ? cnt * (eb / 8) : 0;
	}
	switch (op0) {
	case Asm_arm64::OP_V_8B:  case Asm_arm64::OP_V_4H:  case Asm_arm64::OP_V_2S:  case Asm_arm64::OP_V_1D:
		return cnt * 8;
	case Asm_arm64::OP_V_16B: case Asm_arm64::OP_V_8H:  case Asm_arm64::OP_V_4S:  case Asm_arm64::OP_V_2D:
		return cnt * 16;
	}
	return 0;
}

template <typename AsmCtx>
gb_internal bool asm_slot_is_simd_post(AsmCtx *asm_ctx, typename AsmCtx::Encoding const &form, int raw_slot) {
	gb_unused(asm_ctx); gb_unused(form); gb_unused(raw_slot);
	return false;
}
gb_internal bool asm_slot_is_simd_post(Asm_arm64 *asm_ctx, Asm_arm64::Encoding const &form, int raw_slot) {
	gb_unused(asm_ctx);
	if (raw_slot < 0 || raw_slot >= gb_count_of(form.enc)) {
		return false;
	}
	return form.enc[raw_slot] == Asm_arm64::ENC_OFFSET_SIMD_POST;
}

template <typename AsmCtx>
gb_internal i32 asm_vec_reg_num_from_name(AsmCtx *asm_ctx, String name) {
	gb_unused(asm_ctx); gb_unused(name);
	return -1;
}
gb_internal i32 asm_vec_reg_num_from_name(Asm_arm64 *asm_ctx, String name) {
	auto r = asm_ctx->register_lookup(name);
	if (r == Asm_arm64::REG_INVALID) {
		return -1;
	}
	u32 code = asm_ctx->register_codes[r];
	switch (asm_ctx->reg_class(code)) {
	case Asm_arm64::REG_CLASS_V:
	case Asm_arm64::REG_CLASS_B:
	case Asm_arm64::REG_CLASS_H:
	case Asm_arm64::REG_CLASS_S:
	case Asm_arm64::REG_CLASS_D:
	case Asm_arm64::REG_CLASS_Q:
		return cast(i32)(code & 0xFF);
	}
	return -1;
}

template <typename AsmCtx>
gb_internal i32 asm_reg_group_elem_vec_num(AsmCtx *asm_ctx, Ast *elem, Array<AsmTemplateEntityDecl> const &decls) {
	if (elem == nullptr) {
		return -1;
	}
	if (elem->kind == Ast_AsmRegister) {
		return asm_vec_reg_num_from_name(asm_ctx, elem->AsmRegister.name.string);
	}
	Entity *e = entity_of_node(elem);
	if (e != nullptr && e->kind == Entity_Variable) {
		AsmTemplateEntityDecl *d = check_asm_find_decl(e, decls);
		if (d != nullptr) {
			String pin = asm_decl_resolve_pin(decls, d->total_index);
			if (pin.len != 0) {
				return asm_vec_reg_num_from_name(asm_ctx, pin);
			}
		}
	}
	return -1;
}

template <typename AsmCtx>
gb_internal i32 asm_reg_group_count(AsmCtx *asm_ctx, Ast *expr, Array<AsmTemplateEntityDecl> const &decls) {
	if (expr == nullptr || expr->kind != Ast_AsmRegisterGroup) {
		return 1;
	}
	auto const &rg = expr->AsmRegisterGroup;
	if (rg.range_token.kind == Token_RangeFull || rg.range_token.kind == Token_RangeHalf) {
		if (rg.registers.count != 2) {
			return -1;
		}
		i32 n0 = asm_reg_group_elem_vec_num(asm_ctx, rg.registers[0], decls);
		i32 n1 = asm_reg_group_elem_vec_num(asm_ctx, rg.registers[1], decls);
		if (n0 < 0 || n1 < 0) {
			return -1;
		}
		i32 diff = (n1 - n0 + 32) % 32;
		return diff + (rg.range_token.kind == Token_RangeFull ? 1 : 0);
	}
	return cast(i32)rg.registers.count;
}

template <typename AsmCtx>
gb_internal void check_operand_constraints(AsmCtx *asm_ctx, Slice<Operand> const &operands, u16 mnemonic, String const &name) {
	i32 word_bits = cast(i32)(build_context.metrics.ptr_size * 8);

	// Value-range constraints (shift-count in range, non-zero divisor). Every mnemonic
	// decision lives in asm_ctx->operand_value_constraint; the logic below names none.
	for_array(i, operands) {
		Operand const *op = &operands[i];
		if (op->mode != Addressing_Constant) {
			continue; // register count (cl/rs2) or $-immediate: not knowable here
		}
		ExactValue ev = exact_value_to_integer(op->value);
		if (ev.kind != ExactValue_Integer) {
			continue;
		}

		AsmOperandConstraint c = asm_ctx->operand_value_constraint(mnemonic, cast(int)i);
		switch (c.kind) {
		case AsmOperandConstraint_ShiftCount: {
			i32 width = 0;
			if (c.width_operand < 0) {
				width = word_bits;
			} else if (c.width_operand < operands.count) {
				width = check_asm_operand_bit_width(operands[c.width_operand].type);
			}
			if (width <= 0) {
				break; // unknown target width; nothing to compare against
			}
			mp_int const *v = &ev.value_integer;
			bool too_big = mp_count_bits(v) > 63;
			i64  count   = too_big ? 0 : exact_value_to_i64(ev);
			if (mp_isneg(v) || too_big || count >= width) {
				gbString vs = exact_value_to_string(ev);
				error(op->expr, "'%.*s' shift count %s is out of range for the %d-bit operand (must be 0..<%d)",
				      LIT(name), vs, cast(int)width, cast(int)width);
				gb_string_free(vs);
			}
		} break;

		case AsmOperandConstraint_NonZeroDivisor:
			if (mp_iszero(&ev.value_integer)) {
				error(op->expr, "'%.*s' divides by a constant zero", LIT(name));
			}
			break;

		case AsmOperandConstraint_None:
			break;
		}
	}
}

template <typename AsmCtx>
gb_internal bool check_mnemonic(AsmCtx *asm_ctx, CheckerContext *ctx, Entity *tmpl_entity, AstAsmInstruction *instr,
                                u16 mnemonic, u16 pseudo_mnemonic, Slice<Operand> const &operands,
                                u8 previous_prefix, Ast *previous_prefix_instr,
                                AsmCfg *cfg) {
	GB_ASSERT(mnemonic > 0);
	auto   forms         = asm_ctx->encoding_forms(mnemonic);
	auto   clobber_forms = asm_ctx->clobber_forms(mnemonic);
	String name          = asm_ctx->mnemonic_strings[mnemonic];

	auto alias = asm_ctx->pseudo_alias(cast(u16)pseudo_mnemonic);
	if (pseudo_mnemonic) {
		name = asm_ctx->pseudo_mnemonic_strings[pseudo_mnemonic];
	}

	AsmInstructionFacts *facts = gb_alloc_item(permanent_allocator(), AsmInstructionFacts);
	facts->node = instr;
	facts->name = name;
	facts->gen_params.allocator       = heap_allocator();
	facts->gen_param_masks.allocator  = heap_allocator();
	facts->gen_param_full.allocator   = heap_allocator();
	facts->read_params.allocator      = heap_allocator();
	facts->read_param_masks.allocator = heap_allocator();

	defer ({
		for (auto const &op : operands) {
			if (op.expr->kind != Ast_AsmLabelDecl) {
				continue;
			}
			Entity *e = op.expr->AsmLabelDecl.name->Ident.entity;
			if (e == nullptr || e->kind != Entity_Label) {
				continue;
			}
			facts->branch_target = e;
			break;
		}

		instr->facts = facts;
	});


	bool is_pseudo             = pseudo_mnemonic != 0;
	int  target_explicit_count = is_pseudo ? alias.nargs : -1;

	auto form_user_operand_count = [&](typename AsmCtx::Encoding const &form) -> int {
		int count = is_pseudo ? target_explicit_count : asm_form_operand_count(asm_ctx, form);
		GB_ASSERT_MSG(count <= 4, "%d", count);
		return gb_max(count, 0);
	};

	auto pseudo_alias_arg_operand_index = [](AsmCtx *asm_ctx, auto a, int arg_index) -> int {
		if (arg_index < 0 || arg_index > 2) {
			return -1;
		}
		auto want = cast(typename AsmCtx::AliasSrc)(asm_ctx->AliasSrc_ARG0 + arg_index);
		for (int i = 0; i < gb_count_of(a.src); i++) {
			if (a.src[i] == want) {
				return i;
			}
		}
		return -1;
	};

	auto user_operand_target_index = [&](int user_i) -> int {
		if (!is_pseudo) {
			return user_i;
		}
		return pseudo_alias_arg_operand_index(asm_ctx, alias, user_i);
	};

	auto operand_slot_type = [&](typename AsmCtx::Encoding const &form, int user_index) -> typename AsmCtx::OperandType {
		int raw_slot = -1;
		if (is_pseudo) {
			raw_slot = user_operand_target_index(user_index);
		} else {
			raw_slot = asm_form_operand_slot(asm_ctx, form, user_index);
		}
		if (0 <= raw_slot && raw_slot < cast(int)gb_count_of(form.ops)) {
			return asm_mode_slot(asm_ctx, form, form.ops[raw_slot]);
		}
		return asm_ctx->OP_NONE;
	};

	auto describe_form = [&](typename AsmCtx::Encoding const &form, typename AsmCtx::Clobber const &clobber, isize max_count) -> gbString {
		gbString s = gb_string_make(heap_allocator(), "");
		int count = form_user_operand_count(form);
		for (int i = 0; i < count; i++) {
			auto slot = operand_slot_type(form, i);
			AsmOperandKind k = asm_ctx->kind_from_operand_type(slot);
			AsmRegClass    c = asm_ctx->operand_type_reg_class(slot);
			i32            w = asm_ctx->operand_type_bit_width(slot);

			if (asm_slot_is_named_implicit(asm_ctx, slot)) {
				String reg = asm_ctx->implicit_reg_name(slot);
				s = gb_string_append_fmt(s, "%%%.*s", LIT(reg));
			} else if (k == AsmOperand_Label) {
				s = gb_string_appendc(s, "label");
			} else if (k == AsmOperand_Immediate) {
				s = (w > 0) ? gb_string_append_fmt(s, "imm%d", cast(int)w)
				            : gb_string_appendc(s, "imm");
			} else {
				char const *reg = "reg";
				switch (c) {
				case AsmRegClass_Integer: reg = "r";   break;
				case AsmRegClass_Float:   reg = "f";   break;
				case AsmRegClass_Vector:  reg = "v";   break;
				case AsmRegClass_Mask:    reg = "k";   break;
				default:                  reg = "reg"; break;
				}
				switch (k) {
				case AsmOperand_Register:
					s = (w > 0) ? gb_string_append_fmt(s, "%s%d", reg, cast(int)w)
					            : gb_string_appendc(s, reg);
					break;
				case AsmOperand_Lane:
					s = (w > 0) ? gb_string_append_fmt(s, "v%d[i]", cast(int)w)
					            : gb_string_appendc(s, "v[i]");
					break;
				case AsmOperand_Memory:
					if (AsmMemoryOperandKind wb = asm_slot_writeback(asm_ctx, slot)) {
						s = gb_string_append_fmt(s, "#%s ", asm_writeback_names[wb]);
					}
					s = (w > 0) ? gb_string_append_fmt(s, "m%d", cast(int)w)
					            : gb_string_appendc(s, "m");
					break;
				case AsmOperand_Register_Or_Memory:
					s = (w > 0) ? gb_string_append_fmt(s, "%s/m%d", reg, cast(int)w)
					            : gb_string_append_fmt(s, "%s/m", reg);
					break;
				case AsmOperand_RegisterShift:
					s = (w > 0) ? gb_string_append_fmt(s, "%s%d{,sh}", reg, cast(int)w)
					            : gb_string_append_fmt(s, "%s{,sh}", reg);
					break;
				default:
					s = gb_string_appendc(s, "operand");
					break;
				}
			}

			if (i+1 < count) {
				s = gb_string_appendc(s, ", ");
			}

			if (max_count > 1) {
				switch (k) {
				case AsmOperand_Label: // 5 characters
					break;
				case AsmOperand_Immediate: // 3+ characters
				case AsmOperand_Register_Or_Memory:
					if (w == 0) {
						s = gb_string_appendc(s, "   ");
					} else if (w < 10) {
						s = gb_string_appendc(s, "  ");
					} else if (w < 100) {
						s = gb_string_appendc(s, " ");
					}
					break;
				case AsmOperand_Register: // 1+ characters
				case AsmOperand_Lane:
				case AsmOperand_Memory:
					if (w == 0) {
						s = gb_string_appendc(s, "    ");
					} else if (w < 10) {
						s = gb_string_appendc(s, "   ");
					} else if (w < 100) {
						s = gb_string_appendc(s, "  ");
					} else {
						s = gb_string_appendc(s, " ");
					}
					break;
				case AsmOperand_RegisterShift: // "<reg><w>{,sh}" — 5 trailing chars beyond the register arm
					if (w == 0) {
						s = gb_string_appendc(s, " ");
					}
					break;
				}
			}
		}
		bool all_implicit = true;
		for (int i = 0; i < count; i++) {
			auto slot = operand_slot_type(form, i);
			AsmOperandKind k = asm_ctx->kind_from_operand_type(slot);
			switch (k) {
			case AsmOperand_Label:
			case AsmOperand_Register:
			case AsmOperand_RegisterShift:
			case AsmOperand_Lane:
			case AsmOperand_Memory:
			case AsmOperand_Register_Or_Memory:
				all_implicit = false;
				break;
			case AsmOperand_Immediate:
				break;
			}

			if (!all_implicit) {
				break;
			}
		}
		if (all_implicit) {
			auto print_set = [&](char const *name, u16 bits) {
				if (bits == 0) {
					return;
				}
				int count = 0;
				s = gb_string_appendc(s, " ");
				s = gb_string_appendc(s, name);
				s = gb_string_appendc(s, "={");
				for (u16 bit = 1; bit != 0; bit <<= 1) {
					if ((bits & bit) == 0) {
						continue;
					}
					char const *rname = asm_reg_bit_spelling(asm_ctx, bit);
					if (count++ > 0) {
						s = gb_string_appendc(s, ", ");
					}
					s = gb_string_appendc(s, rname);
				}
				s = gb_string_appendc(s, "}");
			};

			u16 implicit_wr = clobber.implicit_wr & asm_ctx->CLOBBER_REGS_NAMED;
			u16 implicit_rd = clobber.implicit_rd & asm_ctx->CLOBBER_REGS_NAMED;

			u16 implicit_rw = implicit_wr | implicit_rd;

			if (implicit_rw != 0) {
				s = gb_string_appendc(s, "         //");
			}

			implicit_wr &= ~implicit_rw;
			implicit_rd &= ~implicit_rw;

			print_set("read/writes", implicit_rw);
			print_set("writes",      implicit_wr);
			print_set("reads",       implicit_rd);
		}


		return s;
	};

	auto print_closest_form = [&](isize form_index) {
		if (form_index < 0) {
			return;
		}

		gbString desc = describe_form(forms[form_index], clobber_forms[form_index], 1);
		defer (gb_string_free(desc));
		String line = make_string(cast(u8 const *)desc, gb_string_length(desc));
		line = string_trim_trailing_whitespace(line);
		if (line.len == 0) {
			error_line("\tClosest form: '%.*s'\n", LIT(name));
		} else {
			error_line("\tClosest form: '%.*s %.*s'\n", LIT(name), LIT(line));
		}
	};

	auto print_possible_forms = [&]() {
		Array<gbString> lines = {};
		lines.allocator = heap_allocator();
		defer (array_free(&lines));
		defer (
			for_array(i, lines) {
				gb_string_free(lines[i]);
			}
		);

		for_array(fi, forms) {
			if (asm_form_is_accumulator_short_form(asm_ctx, forms[fi])) {
				continue;
			}
			gbString desc = describe_form(forms[fi], clobber_forms[fi], forms.count);
			bool dup = false;
			for (auto const &l : lines) {
				if (gb_string_are_equal(l, desc)) {
					dup = true;
					break;
				}
			}
			if (dup) {
				gb_string_free(desc);
			} else {
				array_add(&lines, desc);
			}
		}
		if (lines.count == 0) {
			return;
		}

		error_line("\tPossible forms for '%.*s':\n", LIT(name));
		error_line("\t\t(r: int, v: vector, f: float, k: mask, m: memory,\n");
		error_line("\t\t r/m: reg-or-mem, imm: immediate; number: bit=width)\n");

		isize const MAX_SHOWN = 32;
		isize shown = gb_min(lines.count, MAX_SHOWN);
		for (isize i = 0; i < shown; i++) {
			String line = make_string(cast(u8 const *)lines[i], gb_string_length(lines[i]));
			if (line.len == 0) {
				error_line("\t\t%.*s\n", LIT(name)); // zero-operand form
			} else {
				error_line("\t\t%.*s %.*s\n", LIT(name), LIT(line));
			}
		}
		if (lines.count > shown) {
			isize rest = lines.count - shown;
			error_line("\t\t... and %td more form%s\n", rest, rest == 1 ? "" : "s");
		}
	};

	int  min_count         = I32_MAX;
	int  max_count         = -1;
	bool omits_accumulator = false; // e.g. `add 5`, written as if the accumulator were implicit

	for (auto form : forms) {
		int operand_count = asm_form_operand_count(asm_ctx, form);
		if (asm_form_is_accumulator_short_form(asm_ctx, form)) {
			if (operand_count == operands.count) {
				omits_accumulator = true;
			}
			continue;
		}
		min_count = gb_min(min_count, operand_count);
		max_count = gb_max(max_count, operand_count);
	}
	min_count = gb_max(min_count, 0);
	max_count = gb_max(max_count, 0);

	if (is_pseudo) {
		min_count = gb_min(min_count, target_explicit_count);
		max_count = gb_min(max_count, target_explicit_count);
	}

	// A prefix that none of this mnemonic's forms can take is unconditionally wrong,
	// independent of whether the operands match — catch it even on a match failure.
	if (previous_prefix > 0) {
		bool any_form_accepts = false;
		for (auto &form : forms) {
			bool req_mem = false;
			if (asm_ctx->prefix_kind_okay(previous_prefix, form, &req_mem)) {
				any_form_accepts = true;
				break;
			}
		}
		if (!any_form_accepts) {
			error(previous_prefix_instr ? previous_prefix_instr : instr->name,
			      "Asm prefix cannot be applied to '%.*s'", LIT(name));
		}
	}

	auto valid_spots = slice_make<bool>(heap_allocator(), max_count);
	defer (slice_free(&valid_spots, heap_allocator()));

	auto possible_kinds = slice_make<AsmOperandKind>(heap_allocator(), max_count);
	defer (slice_free(&possible_kinds, heap_allocator()));

	auto possible_class_kinds = slice_make<AsmRegClass>(heap_allocator(), max_count);
	defer (slice_free(&possible_class_kinds, heap_allocator()));

	bool  matched          = false;
	isize valid_form_index = -1;

	// Some instructions have no explicit operands but encode an implicit register
	// (exp. in/out use AL, AX, or EAX with DX). The template exposes this
	// register as a pinned parameter, whose width determines the encoding.
	//
	// Without this check, all zero-operand forms score equally, and the first
	// matching table entry wins.
	auto implicit_operands_match_pins = [&](typename AsmCtx::Encoding const &form) {
		GB_ASSERT(tmpl_entity->kind == Entity_AsmTemplate);
		auto const &decls = tmpl_entity->AsmTemplate->decls;

		for (auto slot : form.ops) {
			if (slot == asm_ctx->OP_NONE || asm_slot_is_written(asm_ctx, slot)) {
				continue;
			}

			u16 implicit_bit = asm_ctx->clobber_bit_for_reg_name(asm_ctx->implicit_reg_name(slot));
			i32 implicit_width = asm_ctx->operand_type_bit_width(slot);
			if (implicit_bit == 0 || implicit_width == 0) {
				continue;
			}

			for (auto const &decl : decls) {
				if (decl.pin.len == 0 || asm_ctx->clobber_bit_for_reg_name(decl.pin) != implicit_bit) {
					continue;
				}
				// A pin names a physical register family: %eax and %al share
				// RAX clobber bit -> its type supplies the sub-register width
				if (decl.entity != nullptr && check_asm_operand_bit_width(decl.entity->type) != implicit_width) {
					return false;
				}
			}
		}
		return true;
	};

	isize best_form  = -1;
	int   best_score = -1;
	int   best_dist  = I32_MAX; // secondary: prefer smaller width distance
	int   best_pref  = -1;      // tertiary: prefer wider slots (r64 over r32)

	auto score_form = [&](typename AsmCtx::Encoding const &form, int *score_, int *width_dist_, int *width_pref_) -> bool {
		if (!asm_form_exists_in_mode(asm_ctx, form)) {
			return false;
		}
		if (is_pseudo && cast(int)form.explicit_count() < target_explicit_count) {
			return false;
		} else if (operands.count != asm_form_operand_count(asm_ctx, form)) {
			return false;
		}
		if (asm_form_is_accumulator_short_form(asm_ctx, form)) {
			return false;
		}
		if (!implicit_operands_match_pins(form)) {
			return false;
		}

		int score      = 0;
		int width_dist = 0;
		int width_pref = 0;

		for_array(i, operands) {
			auto type = operand_slot_type(form, cast(int)i);
			Operand const *operand = &operands[i];
			AsmOperandKind dst = asm_ctx->kind_from_operand_type(type);
			AsmOperandKind src = determine_asm_operand_kind(operand);

			bool kind_ok = asm_operand_kind_fits(dst, src);

			// Bias toward wider register slots so an r64 form outranks an otherwise-equal r32 form.
			width_pref += cast(int)asm_ctx->operand_type_bit_width(type);

			bool       spot_ok = false;
			AsmSlotFit fit     = {};
			if (kind_ok) {
				bool mem_unsized = (src == AsmOperand_Memory) && are_types_identical(operand->type, t_rawptr);

				if (dst == AsmOperand_Register_Or_Memory && src == AsmOperand_Memory && mem_unsized) {
					spot_ok = true; // memory form accepts memory; no size check
				} else {
					spot_ok = check_asm_operand_size_class(asm_ctx, tmpl_entity, type, operand, &fit);
					bool width_mismatch = fit.mismatch == AsmMismatch_Size || fit.mismatch == AsmMismatch_ImmRange;
					if (!spot_ok && width_mismatch && fit.want_bits > 0 && fit.got_bits > 0) {
						width_dist += gb_abs(fit.want_bits - fit.got_bits);
					}
				}
			}

			if (spot_ok) {
				if (src == AsmOperand_Register) {
					i32 slot_eb = asm_slot_elem_bits(asm_ctx, type);
					i32 got_eb  = asm_operand_elem_bits(operand);
					if (slot_eb > 0 && got_eb > 0 && slot_eb != got_eb &&
					    !asm_slot_is_elem_agnostic(asm_ctx, forms, cast(int)i, operands, type)) {
						spot_ok = false;
						fit.mismatch = AsmMismatch_Size;
					}
				}
				if (spot_ok && build_context.metrics.arch == TargetArch_arm64) {
					int raw_slot = is_pseudo ? user_operand_target_index(cast(int)i) : asm_form_operand_slot(asm_ctx, form, cast(int)i);
					i32 slot_lc = asm_slot_list_count(asm_ctx, form, raw_slot);
					if (operand->expr->kind == Ast_AsmRegisterGroup) {
						i32 grp_lc = asm_reg_group_count(asm_ctx, operand->expr, tmpl_entity->AsmTemplate->decls);
						if (slot_lc != grp_lc) {
							spot_ok = false;
							fit.mismatch = AsmMismatch_Size;
						}
					} else if (slot_lc >= 2) {
						spot_ok = false;
						fit.mismatch = AsmMismatch_Size;
					}
				}
			}

			if (spot_ok) {
				if (src == AsmOperand_Register &&
				    fit.want_bits > 0 && fit.got_bits > 0 && fit.got_bits < fit.want_bits) {
					width_dist += gb_abs(fit.want_bits - fit.got_bits);
				}
				score += 2;
			} else if (kind_ok && fit.mismatch != AsmMismatch_NamedReg && fit.mismatch != AsmMismatch_Writeback) {
				// A slot wanting a named hardware register or another writeback is not a near miss.
				// It must not outrank a form that merely has the widths wrong.
				score += 1; // kind matched, only value/size/class failed
			}
		}

		*score_      = score;
		*width_dist_ = width_dist;
		*width_pref_ = width_pref;
		return true;
	};

	bool matched_feat = false;
	int  matched_dist = I32_MAX;
	for_array(form_index, forms) {
		int score      = 0;
		int width_dist = 0;
		int width_pref = 0;
		if (!score_form(forms[form_index], &score, &width_dist, &width_pref)) {
			continue;
		}

		if (score == operands.count * 2) {
			String feat = asm_ctx->feature_name_from_form(forms[form_index]);
			bool feat_ok = (feat.len == 0) || check_asm_template_feature_is_enabled(tmpl_entity, feat);
			if (feat_ok && width_dist == 0) {
				matched = true;
				valid_form_index = form_index;
				break;
			}
			bool better_match = !matched ||
			                    (feat_ok && !matched_feat) ||
			                    (feat_ok == matched_feat && width_dist < matched_dist);
			if (better_match) {
				matched = true;
				matched_feat = feat_ok;
				matched_dist = width_dist;
				valid_form_index = form_index;
			}
			continue;
		}

		// Lexicographic rank: score desc, then width_dist asc, then width_pref desc.
		bool better = false;
		if (score != best_score) {
			better = score > best_score;
		} else if (width_dist != best_dist) {
			better = width_dist < best_dist;
		} else {
			better = width_pref > best_pref;
		}
		if (better) {
			best_score = score;
			best_dist  = width_dist;
			best_pref  = width_pref;
			best_form  = form_index;
		}
	}

	if (operands.count < min_count || operands.count > max_count) {
		ERROR_BLOCK();
		if (omits_accumulator) {
			error(instr->name, "'%.*s' takes no implicit accumulator; write the register as an operand (e.g. %%rax, or a parameter pinned to it)", LIT(name));
		} else if (min_count == max_count) {
			error(instr->name, "The asm instruction '%.*s' expects %d operands, got %td", LIT(name), max_count, operands.count);
		} else {
			error(instr->name, "The asm instruction '%.*s' expects %d..=%d operands, got %td", LIT(name), min_count, max_count, operands.count);
		}
		print_possible_forms();
		return false;
	}

	if (matched) {
		if (asm_mnemonic_llvm_cannot_assemble(asm_ctx, cast(u16)mnemonic)) {
			error(instr->name, "'%.*s' is not supported in an 'asm' template, as LLVM's assembler does not accept it", LIT(name));
		}
		for (isize i = 0; asm_memory_size_needs_operand_type(asm_ctx) && i < operands.count; i++) {
			if (determine_asm_operand_kind(&operands[i]) != AsmOperand_Memory || !are_types_identical(operands[i].type, t_rawptr)) {
				continue;
			}
			Ast *mem = unparen_expr(operands[i].expr);
			if (mem != nullptr && mem->kind == Ast_AsmMemoryOperand && mem->AsmMemoryOperand.type != nullptr) {
				continue;
			}
			i32 chosen = asm_memory_slot_size_key(asm_ctx, operand_slot_type(forms[valid_form_index], cast(int)i));
			for (isize other = valid_form_index+1; other < forms.count; other++) {
				int score = 0, width_dist = 0, width_pref = 0;
				if (score_form(forms[other], &score, &width_dist, &width_pref) && score == operands.count * 2 &&
				    asm_memory_slot_size_key(asm_ctx, operand_slot_type(forms[other], cast(int)i)) != chosen) {
					error(operands[i].expr,
					      "The memory operand of '%.*s' has no size, and '%.*s' can access memory of more than one size here; "
					      "give it a type, e.g. '[p]:u32'", LIT(name), LIT(name));
					break;
				}
			}
		}

		if (previous_prefix > 0) {
			bool requires_memory_dest = false;
			if (asm_ctx->prefix_kind_okay(previous_prefix, forms[valid_form_index], &requires_memory_dest)) {
				if (operands.count != 0 && determine_asm_operand_kind(&operands[0]) != AsmOperand_Memory) {
					error(previous_prefix_instr ? previous_prefix_instr : instr->name,
					      "Asm prefix requires '%.*s' to have a memory destination operand", LIT(name));
				}
			}
		}

		auto *ate = tmpl_entity->AsmTemplate;

		instr->mnemonic = mnemonic;
		instr->valid_form_index = cast(i32)valid_form_index;

		check_operand_constraints(asm_ctx, operands, mnemonic, name);


		// NOTE(bill): The scaled-index shift must equal log2(transfer size) on targets that require it
		// e.g. on AArch64 register-offset loads/stores.
		// Generic: forms with form_transfer_bytes()==0, or operands with no constant scale, impose nothing.
		{
			u16 tb = asm_ctx->form_transfer_bytes(forms[valid_form_index]);
			if (build_context.metrics.arch == TargetArch_arm64 && tb != 0) {
				i64 want = cast(i64)floor_log2(cast(u32)tb);
				for_array(oi, operands) {
					Ast *e = operands[oi].expr;
					if (e->kind != Ast_AsmMemoryOperand) {
						continue;
					}
					auto *m = &e->AsmMemoryOperand;
					if (m->classify.scale == nullptr || m->classify.scale->tav.mode != Addressing_Constant) {
						continue;
					}
					i64 raw = exact_value_to_i64(exact_value_to_integer(m->classify.scale->tav.value()));
					// Normalise the '*' form to a shift amount; '<<'/'>>' are already shifts.
					i64 shift = raw;
					if (m->classify.scale_op.kind == Token_Mul) {
						shift = (is_power_of_two(raw) && raw <= 16) ? cast(i64)floor_log2(cast(u32)raw) : -1;
					}
					// shift 0 (unscaled) is always legal; otherwise it must match log2(size).
					if (shift != 0 && shift != want) {
						if (m->classify.scale_op.kind == Token_Mul) {
							error(m->classify.scale, "'%.*s' scaled-index multiplier must be %lld (the %u-byte transfer size), got %lld",
							      LIT(name), cast(long long)(cast(i64)1 << want), cast(unsigned)tb, cast(long long)raw);
						} else {
							error(m->classify.scale, "'%.*s' scaled-index shift must be %lld (log2 of the %u-byte transfer), got %lld",
							      LIT(name), cast(long long)want, cast(unsigned)tb, cast(long long)shift);
						}
					}
				}
			}
		}
		{
			// NOTE(bill): Feature Gating
			// The matched form may require a target feature (crc32b needs +crc, LSE atomics need +lse, ...).
			// The form carries its Feature. It is satisfied if the feature is globally enabled for the target,
			// OR if this template's own signature declares it via @(require_target_feature) / @(enable_target_feature)
			// see `check_asm_template_feature_is_enabled`
			String feat = asm_ctx->feature_name_from_form(forms[valid_form_index]);
			if (feat.len != 0) {
				bool ok = check_asm_template_feature_is_enabled(tmpl_entity, feat);

				if (!ok) {
					error(instr->name,
					      "'%.*s' requires the target feature '%.*s', which is not enabled; "
					      "enable it on this 'asm' template (e.g. @(enable_target_feature=\"%.*s\")), "
					      "or globally via '-target-features:\"%.*s\"' or a matching micro-architecture",
					      LIT(name), LIT(feat), LIT(feat), LIT(feat));
				}
			}
		}

		// Handle clobbering from mnemonic
		auto clobber = clobber_forms[valid_form_index];

		// Validate AArch64 base-only (`[base]`) and SIMD post-index (`#post [base + imm|reg]`) forms.
		if (build_context.metrics.arch == TargetArch_arm64) {
			auto const &vf = forms[valid_form_index];
			for_array(oi, operands) {
				Ast *oe = operands[oi].expr;
				if (oe->kind != Ast_AsmMemoryOperand) {
					continue;
				}
				int raw_slot = is_pseudo ? user_operand_target_index(cast(int)oi) : asm_form_operand_slot(asm_ctx, vf, cast(int)oi);
				if (oe->AsmMemoryOperand.kind == AsmMemoryOperand_Post &&
				    oe->AsmMemoryOperand.classify.index != nullptr) {
					if (!asm_slot_is_simd_post(asm_ctx, vf, raw_slot)) {
						error(oe, "'%.*s' does not support register post-increment; use a constant offset", LIT(name));
					}
				} else if (asm_slot_is_base_only(asm_ctx, vf, raw_slot)) {
					auto const &cls = oe->AsmMemoryOperand.classify;
					if (oe->AsmMemoryOperand.kind != AsmMemoryOperand_Default ||
					    cls.index != nullptr ||
					    (cls.has_disp_const && cls.disp_total != 0) ||
					    cls.label != nullptr) {
						error(oe, "'%.*s' only supports a bare '[base]' memory operand without an offset or index", LIT(name));
					}
				} else if (asm_slot_is_simd_post(asm_ctx, vf, raw_slot)) {
					auto const &cls = oe->AsmMemoryOperand.classify;
					if (oe->AsmMemoryOperand.kind == AsmMemoryOperand_Post && cls.index == nullptr) {
						i64 expected = asm_simd_post_expected_bytes(asm_ctx, vf);
						if (expected > 0 && (!cls.has_disp_const || cls.disp_total != expected)) {
							error(oe, "'%.*s' #post immediate offset must equal the transfer size (%lld bytes), got %lld",
							      LIT(name), cast(long long)expected, cast(long long)cls.disp_total);
						}
					}
				}
			}
		}

		facts->read_regs = cast(u16)clobber.implicit_rd & (asm_ctx->CLOBBER_REGS_NAMED | asm_stack_pointer_bit(asm_ctx));

		// NOTE(bill): reads_mem/writes_mem are per-FORM capability bits.
		// A form with an r/m slot (e.g. add r/m32, imm32) carries them even
		// when the operand resolved to a register, e.g. `add x, 123`.
		// Count a real access only when an operand actually resolved to memory,
		// or the access is implicit (no r/m slot exists to carry the bit: movs/stos/...).
		bool has_mem_operand = false;
		bool has_rm_slot     = false;
		auto const &valid_form = forms[valid_form_index];
		for_array(i, operands) {
			if (determine_asm_operand_kind(&operands[i]) == AsmOperand_Memory) {
				has_mem_operand = true;
			}
			AsmOperandKind op_kind = asm_ctx->kind_from_operand_type(operand_slot_type(valid_form, cast(int)i));
			if (op_kind == AsmOperand_Memory || op_kind == AsmOperand_Register_Or_Memory) {
				has_rm_slot = true;
			}
		}
		bool mem_is_real = has_mem_operand || (!has_rm_slot && operands.count > 0) || clobber.has_implicit_mem();

		// NOTE(bill): A named implicit register is read through its operand, e.g. %cl in `shr r, %cl`
		u16 read_ops = cast(u16)clobber.read;
		for (int s = 0; s < gb_count_of(valid_form.ops); s++) {
			if (asm_slot_is_named_implicit(asm_ctx, valid_form.ops[s])) {
				read_ops |= cast(u16)(1u << s);
			}
		}

		bool internal_branch = clobber.has_control() && check_asm_instr_targets_internal_label(instr);

		bool effective_side_effects = clobber.implies_side_effects() && !internal_branch;

		bool has_mem_barrier   = asm_clobber_has_mem_barrier(clobber);
		bool does_mem_read     = mem_is_real && clobber.reads_mem;
		bool does_mem_write    = mem_is_real && clobber.writes_mem;
		bool does_implicit_mem = mem_is_real && clobber.has_implicit_mem();

		ate->clobber_flags |= clobber.implies_clobber_flags();
		ate->has_mem_read  |= does_mem_read;
		ate->has_mem_write |= does_mem_write;
		if (has_mem_barrier || does_implicit_mem) {
			ate->mem_clobber_fallback = true;
		}
		if (!ate->reads_memory && !ate->scoped_memory) {
			ate->clobber_memory |= clobber.implies_clobber_memory() && mem_is_real;
		} else if (does_mem_read || does_mem_write) {
			if (!has_mem_operand) {
				ate->mem_clobber_fallback = true;
			} else {
				for_array(oi, operands) {
					if (determine_asm_operand_kind(&operands[oi]) != AsmOperand_Memory) {
						continue;
					}
					Ast *oe = operands[oi].expr;
					if (oe->kind != Ast_AsmMemoryOperand) {
						ate->mem_clobber_fallback = true;
						continue;
					}
					auto const &cls = oe->AsmMemoryOperand.classify;
					// Internal label-only memory (e.g. `[.tbl]`) is immutable rodata.
					if (cls.base == nullptr && cls.index == nullptr && cls.label != nullptr) {
						if (does_mem_write) {
							ate->mem_clobber_fallback = true;
						}
						continue;
					}
					Entity *base_e = (cls.base != nullptr) ? entity_of_node(cls.base) : nullptr;
					AsmTemplateEntityDecl *base_ed = (base_e != nullptr) ? check_asm_find_decl(base_e, ate->decls) : nullptr;
					bool ok = base_ed != nullptr &&
					          base_ed->param_group == AsmTemplateEntityDeclParamGroup_Input &&
					          base_ed->kind == AsmTemplateEntityDecl_Memory &&
					          !is_type_proc(base_ed->entity->type);
					if (ok && ate->scoped_memory) {
						if (does_mem_write && !base_ed->mem_write) {
							ok = false;
						}
						if (does_mem_read && !base_ed->mem_read) {
							ok = false;
						}
					} else if (ok && does_mem_write) {
						ok = false;
					}
					if (!ok) {
						ate->mem_clobber_fallback = true;
					}
				}
			}
		}
		ate->is_volatile |= effective_side_effects;

		ate->has_observable_side_effect |= effective_side_effects;
		ate->has_observable_side_effect |= clobber.writes_mem && mem_is_real;

		u16 output_pinned_mask = 0;
		for_array(i, ate->decls) {
			if (ate->decls[i].param_group == AsmTemplateEntityDeclParamGroup_Output) {
				output_pinned_mask |= asm_decl_resolve_pin_bit(asm_ctx, ate->decls, cast(i32)i);
			}
		}

		u16 produced = cast(u16)clobber.implicit_wr & asm_ctx->CLOBBER_REGS_NAMED;
		u16 explicit_writes = 0;

		u16 written_ops = cast(u16)clobber.written;
		u16 pinned_param_writes = 0;
		for_array(i, operands) {
			int tslot = user_operand_target_index(cast(int)i);
			if (tslot < 0 || tslot >= 4 || (written_ops & (1u << tslot)) == 0) {
				continue;
			}
			Ast *e = operands[i].expr;
			if (e->kind == Ast_AsmRegisterGroup) {
				auto const &rg = e->AsmRegisterGroup;
				if (rg.range_token.kind == Token_RangeFull || rg.range_token.kind == Token_RangeHalf) {
					i32 n0 = asm_reg_group_elem_vec_num(asm_ctx, rg.registers[0], ate->decls);
					i32 cnt = asm_reg_group_count(asm_ctx, e, ate->decls);
					if (n0 >= 0 && cnt > 0 && cnt <= 4) {
						for (i32 k = 0; k < cnt; k++) {
							i32 rnum = (n0 + k) % 32;
							char buf[8];
							gb_snprintf(buf, gb_size_of(buf), "v%d", rnum);
							String rname = copy_string(permanent_allocator(), make_string_c(buf));
							u16 b = asm_ctx->clobber_bit_for_reg_name(rname);
							produced |= b;
							explicit_writes |= b;
							asm_clobber_written_register(asm_ctx, tmpl_entity, rname);
						}
					}
				} else {
					for (Ast *elem : rg.registers) {
						if (elem->kind == Ast_AsmRegister) {
							u16 b = asm_ctx->clobber_bit_for_reg_name(elem->AsmRegister.name.string);
							produced |= b;
							explicit_writes |= b;
							asm_clobber_written_register(asm_ctx, tmpl_entity, elem->AsmRegister.name.string);
							continue;
						}
						Entity *pe = entity_of_node(elem);
						if (pe != nullptr && pe->kind == Entity_Variable) {
							AsmTemplateEntityDecl *d = check_asm_find_decl(pe, ate->decls);
							check_asm_mark_input_written(ate->decls, d);
							u16 pin_bit = asm_decl_resolve_pin_bit(asm_ctx, ate->decls, d ? d->total_index : -1);
							pinned_param_writes |= pin_bit;
						}
					}
				}
				continue;
			}
			if (e->kind == Ast_AsmRegister) {
				u16 b = asm_ctx->clobber_bit_for_reg_name(e->AsmRegister.name.string);
				produced |= b;
				explicit_writes |= b;
				asm_clobber_written_register(asm_ctx, tmpl_entity, e->AsmRegister.name.string);
				continue;
			}
			// NOTE(bill): A lane operand `v[idx]` is an IndexExpr with no entity of its own
			if (e->kind == Ast_IndexExpr) {
				e = e->IndexExpr.expr;
			}
			Entity *pe = entity_of_node(e);
			if (pe != nullptr && pe->kind == Entity_Variable) {
				AsmTemplateEntityDecl *d = check_asm_find_decl(pe, ate->decls);
				check_asm_mark_input_written(ate->decls, d);
				u16 pin_bit = asm_decl_resolve_pin_bit(asm_ctx, ate->decls, d ? d->total_index : -1);
				pinned_param_writes |= pin_bit;

				// NOTE(bill): A write through a pinned parameter defines its register at the operand's width
				i32 idx = asm_reg_index_from_bit(pin_bit);
				i32 w   = check_asm_operand_bit_width(operands[i].type);
				if (idx >= 0 && w > 0) {
					facts->gen_reg_w.e[idx] = cast(u8)gb_max(cast(i32)facts->gen_reg_w.e[idx], w);
				}
 			}
		}

		if (is_pseudo &&
		    build_context.metrics.arch == TargetArch_riscv64) {
			// Synthesized register sources (e.g. ra in `jal off` -> `jal ra, off`) also
			// write a physical register; record them so ra is treated as produced/clobbered.
			u16 synth = 0;
			for (int i = 0; i < gb_count_of(alias.src); i++) {
				if ((written_ops & (1u << i)) == 0) {
					continue;
				}
				if (alias.src[i] == asm_ctx->AliasSrc_LINK) {
					synth |= 1<<0; // ClobberReg_RA
				}
			}
			produced        |= synth;
			explicit_writes |= synth;
		}

		facts->gen_regs   = produced | pinned_param_writes;
		facts->gen_flags  = cast(u16)clobber.flags_wr_call();
		facts->read_flags = cast(u16)clobber.flags_rd_call();
		bool is_software_interrupt = asm_instruction_is_software_interrupt(asm_ctx, cast(u16)mnemonic);
		facts->is_software_interrupt = is_software_interrupt;
		if (is_software_interrupt) {
			facts->gen_flags = cast(u16)~cast(u16)0;
		}

		// NOTE(bill): mnemonics such as `xor r, r` / `sub r, r` act as zeroing the destination
		// independent of its prior value: the read is architecturally dead, so it must not count as a use.
		bool self_zeroing = false;
		if (asm_ctx->is_self_zeroing_idiom(cast(u16)mnemonic) && operands.count >= 2) {
			Entity *e0 = entity_of_node(operands[0].expr);
			bool all_same = (e0 != nullptr);
			for (isize k = 1; all_same && k < operands.count; k++) {
				all_same = entity_of_node(operands[k].expr) == e0;
			}
			// also treat literal %reg == %reg as self-zeroing (no entity, compare reg bits)
			if (!all_same && operands[0].expr->kind == Ast_AsmRegister) {
				u16 b0 = asm_ctx->clobber_bit_for_reg_name(operands[0].expr->AsmRegister.name.string);
				all_same = b0 != 0;
				for (isize k = 1; all_same && k < operands.count; k++) {
					all_same = operands[k].expr->kind == Ast_AsmRegister &&
					           asm_ctx->clobber_bit_for_reg_name(operands[k].expr->AsmRegister.name.string) == b0;
				}
			}
			self_zeroing = all_same;
		}


		for_array(i, operands) { // Sub-register widths for explicit named-register operands
			auto const &op = operands[i];
			Ast *e = op.expr;
			if (e->kind != Ast_AsmRegister) {
				continue;
			}
			u16 bit = asm_ctx->clobber_bit_for_reg_name(e->AsmRegister.name.string);
			i32 idx = asm_reg_index_from_bit(bit);
			if (idx < 0) {
				continue;
			}
			i32 w = check_asm_operand_bit_width(op.type);
			if (w <= 0) {
				w = 0;
				// Fallback to the register's intrinsic width for a bare %reg.
				auto r = asm_ctx->register_lookup(e->AsmRegister.name.string);
				if (r) {
					w = asm_ctx->reg_size(r);
				}
			}
			if (w == 0) {
				continue;
			}
			int tslot = user_operand_target_index(cast(int)i);
			if (0 <= tslot && tslot < 4) {
				if (!self_zeroing && read_ops & (1u << tslot)) {
					facts->read_reg_w.e[idx] = cast(u8)w;
					facts->read_regs |= bit; // NOTE(bill): let liveness + coarse rbw see the explicit read
				}
				if (cast(u16)clobber.written & (1u << tslot)) {
					facts->gen_reg_w.e [idx] = cast(u8)w;
				}
			}
		}

		{
			// NOTE(bill): A written register with no operand width, e.g. an implicit write such as RDTSC -> EDX:EAX,
			// is treated as a full-width definition, matching asm_full_kill_mask
			u8 full = cast(u8)(build_context.metrics.ptr_size*8);
			for (i32 idx = 0; idx < ASM_WIDTH_REG_COUNT; idx++) {
				if ((facts->gen_regs & (1u << idx)) != 0 && facts->gen_reg_w.e[idx] == 0) {
					facts->gen_reg_w.e[idx] = full;
				}
			}
		}


		bool writes_back_stack_pointer = false; // e.g. `stp %x29, %x30, #pre [%sp - 16]`
		for_array(i, operands) {
			int slot = user_operand_target_index(cast(int)i);
			if (slot < 0) {
				continue;
			}
			// A pre/post-index memory operand writes back (and reads) its base
			// register. The operand kind is Memory, so the register/lane path below
			// won't see it; record the base's def+use here so liveness sees the
			// cursor advance and a later read of it isn't flagged undefined.
			if (operands[i].expr->kind == Ast_AsmMemoryOperand) {
				auto *m     = &operands[i].expr->AsmMemoryOperand;
				Ast  *base  = m->classify.base; // NOTE(bill): a missing base was already reported
				Ast  *index = m->classify.index;
				if (base != nullptr) {
					Entity *be = entity_of_node(base);
					if (be != nullptr && be->kind == Entity_Variable) {
						u64 bmask = asm_type_byte_mask(be->type);
						asm_facts_add_read_param(facts, be, bmask);
						if (m->kind != AsmMemoryOperand_Default) {
							asm_facts_add_gen_param(facts, be, bmask, /*is_full*/true);
							check_asm_mark_input_written(ate->decls, check_asm_find_decl(be, ate->decls));
						}
					}
					if (m->kind != AsmMemoryOperand_Default && base->kind == Ast_AsmRegister) {
						asm_clobber_written_register(asm_ctx, tmpl_entity, base->AsmRegister.name.string);
						u16 base_bit = asm_ctx->clobber_bit_for_reg_name(base->AsmRegister.name.string);
						writes_back_stack_pointer |= (base_bit & asm_stack_pointer_bit(asm_ctx)) != 0;
					}
				}
				if (index != nullptr) {
					Entity *ie_ent = entity_of_node(index);
					if (ie_ent != nullptr && ie_ent->kind == Entity_Variable) {
						asm_facts_add_read_param(facts, ie_ent, asm_type_byte_mask(ie_ent->type));
					}
				}
				continue;
			}

			bool reads  = !self_zeroing && (read_ops & (1u << slot)) != 0;
			bool writes = (cast(u16)clobber.written & (1u << slot)) != 0;

			if (operands[i].expr->kind == Ast_AsmRegisterGroup) {
				auto const &rg = operands[i].expr->AsmRegisterGroup;
				if (rg.range_token.kind != Token_RangeFull && rg.range_token.kind != Token_RangeHalf) {
					for (Ast *elem : rg.registers) {
						Entity *ge = entity_of_node(elem);
						if (ge == nullptr || ge->kind != Entity_Variable) {
							continue;
						}
						u64 gmask = asm_type_byte_mask(ge->type);
						if (reads) {
							asm_facts_add_read_param(facts, ge, gmask);
						}
						if (writes) {
							asm_facts_add_gen_param(facts, ge, gmask, /*is_full*/true);
						}
					}
				}
				continue;
			}

			if (operands[i].expr->kind == Ast_IndexExpr) {
				Ast *base_expr = unparen_expr(operands[i].expr->IndexExpr.expr);
				Entity *pe = entity_of_node(base_expr);
				if (pe == nullptr || pe->kind != Entity_Variable) {
					continue;
				}
				i64 elem_bytes = type_size_of(base_array_type(pe->type));
				u64 lane_mask = 0;
				bool lane_known = false;
				Ast *idx_expr = operands[i].expr->IndexExpr.index;
				if (idx_expr->tav.mode == Addressing_Constant && idx_expr->tav.value().kind == ExactValue_Integer) {
					i64 lane = exact_value_to_i64(exact_value_to_integer(idx_expr->tav.value()));
					if (lane >= 0 && elem_bytes > 0 && elem_bytes < 64 && lane < 64 / elem_bytes) {
						lane_mask = ((1ull << cast(u64)elem_bytes) - 1ull) << cast(u64)(lane * elem_bytes);
						lane_known = true;
					}
				}
				if (writes) {
					// A lane write defines only that lane's bytes and does not read the lane itself.
					asm_facts_add_gen_param(facts, pe, lane_known ? lane_mask : 0, /*is_full*/false);
				} else if (reads) {
					asm_facts_add_read_param(facts, pe, lane_known ? lane_mask : asm_type_byte_mask(pe->type));
				}
				continue;
			}

			Ast *op_expr = operands[i].expr;
			if (op_expr->kind == Ast_BinaryExpr) {
				op_expr = op_expr->BinaryExpr.left;
			}
			Entity *pe = entity_of_node(op_expr);
			if (pe == nullptr || pe->kind != Entity_Variable) {
				continue;
			}

			bool narrow_hi2 = (slot == 0) && asm_is_narrow_hi2(asm_ctx, cast(u16)mnemonic);
			u64 mask = asm_type_byte_mask(pe->type);
			AsmTemplateEntityDecl *view = check_asm_find_decl(pe, ate->decls);
			if (view != nullptr && view->view_of >= 0) {
				i32 root_idx = asm_decl_resolve_root(ate->decls, view->total_index);
				Entity *src_e = ate->decls[root_idx].entity;
				i32 parent_w = check_asm_operand_bit_width(src_e->type);
				AsmRegClass src_rc = check_asm_reg_class_from_type(src_e->type);
				bool is_x86 = (build_context.metrics.arch == TargetArch_amd64 || build_context.metrics.arch == TargetArch_i386);
				bool is_vex_evex_vec = is_x86 &&
				                       (src_rc == AsmRegClass_Vector || src_rc == AsmRegClass_Float) &&
				                       asm_form_is_vex_or_evex(asm_ctx, valid_form) &&
				                       (view->view_bits == 128 || view->view_bits == 256);
				bool covers_parent = (view->view_bits == parent_w) ||
				                     (view->view_bits == 32 && src_rc == AsmRegClass_Integer) ||
				                     (build_context.metrics.arch == TargetArch_arm64 && (src_rc == AsmRegClass_Vector || src_rc == AsmRegClass_Float)) ||
				                     is_vex_evex_vec;
				if (reads) {
					asm_facts_add_read_param(facts, pe, narrow_hi2 ? 0x00FF : mask);
				}
				if (writes) {
					u64 wmask = narrow_hi2 ? 0xFF00 : (covers_parent ? asm_type_byte_mask(src_e->type) : mask);
					asm_facts_add_gen_param(facts, pe, wmask, !narrow_hi2 && covers_parent);
				}
			} else {
				if (reads) {
					asm_facts_add_read_param(facts, pe, narrow_hi2 ? 0x00FF : mask);
				}
				if (writes) {
					asm_facts_add_gen_param(facts, pe, narrow_hi2 ? 0xFF00 : mask, !narrow_hi2);
				}
			}
		}

		{
			// Terminality for a #diverging template: this instruction ends straight-line
			// flow off the end (jmp/ret/etc. -> CONTROL, hlt/ud2 -> HALT). A conditional
			// branch does NOT terminate (it can fall through), so require that the form
			// is not merely CONTROL-with-fallthrough. We approximate "unconditional" as
			// CONTROL|HALT with no explicit label/operand fallthrough below.

			bool control = clobber.has_control();
			bool halt    = clobber.has_halt();
			// A conditional branch reads a flag and can fall through -> not terminal.
			bool conditional = clobber.is_conditional(valid_form);

			facts->is_control  = control;
			facts->is_terminal = halt || (control && !conditional);

			// NOTE(Jeroen): e.g. ret, or a jump through a register or parameter, rather than to
			// one of the template's labels; a software interrupt hands its registers to the
			// handler as well
			bool to_label = check_asm_instr_targets_internal_label(instr);
			facts->reads_every_register = (control && !conditional && !halt && !to_label) || is_software_interrupt;
		}
		if (asm_instruction_is_call(asm_ctx, mnemonic, clobber, produced)) {
			check_asm_call_facts(asm_ctx, tmpl_entity, facts, operands);
			cfg->calls_out |= facts->calls_out;
		} else {
			for (auto const &op : operands) {
				Entity *e = entity_of_node(op.expr);
				if (e != nullptr && e->kind == Entity_Procedure) {
					error(op.expr, "A procedure can only be named in an 'asm' template as the target of a call");
				}
			}
		}

		if (cfg->stack_use == nullptr) {
			u16  stack_pointer_bit = asm_stack_pointer_bit(asm_ctx);
			bool pushes            = (cast(u32)clobber.implicit_wr & stack_pointer_bit) != 0 && clobber.writes_mem;
			bool writes_sp         = (explicit_writes & stack_pointer_bit) != 0 || writes_back_stack_pointer;

			char const *stack_use = nullptr;
			if (facts->is_call) {
				stack_use = "makes a call";
			} else if (pushes) {
				stack_use = "pushes onto the stack";
			} else if (writes_sp) {
				stack_use = "writes the stack pointer";
			}
			if (stack_use != nullptr) {
				cfg->stack_use      = stack_use;
				cfg->stack_use_node = instr->name;
			}
		}
		// NOTE(bill): an output's register is already declared as written.
		// Clobbering it as well lets LLVM drop the moves into it of an input tied to that output.
		// LLVM reserves the stack pointer, and a template must leave it as it found it.
		u16 implicit_clobbers = produced & ~output_pinned_mask & ~asm_stack_pointer_bit(asm_ctx);
		asm_ctx->clobber_implicit_regs(&ate->clobber_registers_set, implicit_clobbers);
		asm_clobber_implicit_vector_registers(asm_ctx, tmpl_entity, cast(u32)clobber.implicit_wr);

		// Purity inference
		if (cfg->can_be_pure) {
			// NOTE(bill): Only the first violating instruction is recorded
			// The later ones don't overwrite the reason.
			char const *why = nullptr;

			if (clobber.writes_mem && mem_is_real) {
				why = "it writes to memory";
			} else if (clobber.reads_mem && mem_is_real) {
				// A load's result depends on memory, which is not a value input.
				why = "it reads from memory";
			} else if (clobber.is_nondeterministic() ||
			           (is_pseudo && alias.is_nondeterministic())) {
				// rdtsc/rdrand/cpuid on x86
				// counter/entropy CSR reads on RISC-V.
				why = "it is nondeterministic";
			} else if (clobber.implies_clobber_memory() && mem_is_real) {
				why = "it accesses memory the compiler cannot see";
			} else if (effective_side_effects) {
				why = "it has an observable side effect";
			} else if (!internal_branch && clobber.has_control()) {
				// Internal jmp/jcc/ret over the template's own labels stays pure; a call
				// or an indirect/external transfer does not.
				why = "it possibly transfers control outside the inline 'asm' template";
			}

			if (why != nullptr) {
				cfg->can_be_pure        = false;
				cfg->impure_reason      = why;
				cfg->impure_reason_node = instr->name;
			}

			// NOTE(bill): return true even on a purity test because the instruction is still good
		}
		return true;
	}

	// NOTE(bill): Failure path
	auto fits = slice_make<AsmSlotFit>(heap_allocator(), max_count);
	defer (slice_free(&fits, heap_allocator()));
	if (best_form >= 0) {
		auto &form = forms[best_form];
		for_array(i, operands) {
			auto type = operand_slot_type(form, cast(int)i);
			AsmOperandKind dst = asm_ctx->kind_from_operand_type(type);
			AsmOperandKind src = determine_asm_operand_kind(&operands[i]);

			possible_kinds      [i] = dst;
			possible_class_kinds[i] = asm_ctx->reg_class_from_operand_type(type);

			valid_spots[i] = asm_operand_kind_fits(dst, src) &&
			                 check_asm_operand_size_class(asm_ctx, tmpl_entity, type, &operands[i], &fits[i]);
		}
	}

	begin_error_block();

	bool nearly = best_score >= gb_max(operands.count*2 - 2, 0);
	if (nearly) {
		error(instr->name, "'%.*s' operands nearly matched the expected encoding forms", LIT(name));
	} else {
		error(instr->name, "'%.*s' operands matched none of the expected encoding forms", LIT(name));
	}

	for_array(i, valid_spots) {
		if (valid_spots[i] || i >= operands.count) {
			continue;
		}
		auto dst = possible_kinds[i];
		AsmOperandKind src = determine_asm_operand_kind(&operands[i]);

		AsmRegClass dst_reg_class = possible_class_kinds[i];
		AsmRegClass src_reg_class = check_asm_reg_class_from_type(operands[i].type);

		AsmSlotFit const &fit = fits[i];
		AsmMismatch       m   = fit.mismatch;

		end_error_block();
		begin_error_block();

		if (m == AsmMismatch_ImmRange) {
			ExactValue ev = operands[i].value;
			gbString vs = exact_value_to_string(ev);
			i32 bits_required = 0;
			check_asm_immediate_value_fits(ev, fit.want_bits, &bits_required, nullptr);
			if (bits_required > 0) {
				error(operands[i].expr, "'%.*s' operand-%td is a %d-bit immediate value, but the value %s does not fit in the %d-bit immediate this form encodes",
				      LIT(name), i, bits_required, vs, cast(int)fit.want_bits);
			} else {
				error(operands[i].expr, "'%.*s' operand-%td is an immediate value, but the value %s does not fit in the %d-bit immediate this form encodes",
				      LIT(name), i, vs, cast(int)fit.want_bits);
			}
			gb_string_free(vs);
		} else if (m == AsmMismatch_ImmType) {
			error(operands[i].expr, "'%.*s' operand-%td: a floating-point constant cannot be used as an immediate",
			      LIT(name), i);
		} else if (m == AsmMismatch_Size && fit.want_bits && fit.got_bits) {
			error(operands[i].expr, "'%.*s' operand-%td has the wrong size: expected a %u-bit %.*s operand, got %u-bit",
			      LIT(name), i,
			      cast(unsigned)fit.want_bits, LIT(asm_reg_class_strings[dst_reg_class]),
			      cast(unsigned)fit.got_bits);
		} else if (m == AsmMismatch_Class) {
			error(operands[i].expr, "'%.*s' operand-%td is in the wrong register class, expected %d-bit %.*s %.*s, got %d-bit %.*s %.*s",
			      LIT(name), i,
			      fit.want_bits, LIT(asm_reg_class_strings[dst_reg_class]), LIT(asm_operand_kind_strings[dst]),
			      fit.got_bits,  LIT(asm_reg_class_strings[src_reg_class]), LIT(asm_operand_kind_strings[src]));
		} else if (m == AsmMismatch_Writeback) {
			auto slot = operand_slot_type(forms[best_form], cast(int)i);
			AsmMemoryOperandKind want = asm_slot_writeback(asm_ctx, slot);
			if (want == AsmMemoryOperand_Default) {
				error(operands[i].expr, "'%.*s' operand-%td is #%s, but no form of '%.*s' writes back its base register",
				      LIT(name), i, asm_writeback_names[asm_operand_writeback(&operands[i])], LIT(name));
			} else {
				error(operands[i].expr, "'%.*s' operand-%td must be a #%s memory operand",
				      LIT(name), i, asm_writeback_names[want]);
			}
		} else if (m == AsmMismatch_NamedReg) {
			auto slot = operand_slot_type(forms[best_form], cast(int)i);
			error(operands[i].expr, "'%.*s' operand-%td must be a named %.*s register, got a %.*s",
			      LIT(name), i,
			      LIT(asm_ctx->named_reg_class_string(asm_ctx->operand_type_named_reg_class(slot))),
			      LIT(asm_operand_kind_strings[src]));
		} else if (m == AsmMismatch_ImplicitReg) {
			auto   slot = operand_slot_type(forms[best_form], cast(int)i);
			String reg  = asm_ctx->implicit_reg_name(slot);
			error(operands[i].expr, "'%.*s' operand-%td must be %%%.*s or an %d-bit operand pinned to %%%.*s",
			      LIT(name), i, LIT(reg),
			      cast(int)asm_ctx->operand_type_bit_width(slot),
			      LIT(asm_register_family_name(asm_ctx, reg)));
		} else if (dst == AsmOperand_Immediate) {
			error(operands[i].expr, "'%.*s' operand-%td must be an assemble-time constant or a $ immediate parameter, got a %.*s",
			      LIT(name), i, LIT(asm_operand_kind_strings[src]));
		} else if (dst) {
			error(operands[i].expr, "'%.*s' operand-%td has an invalid kind, expected %.*s operand",
			      LIT(name), i, LIT(asm_operand_kind_expected_strings[dst]));
		} else {
			error(operands[i].expr, "'%.*s' operand-%td has an invalid kind", LIT(name), i);
		}
	}

	if (nearly && best_form >= 0) {
		print_closest_form(best_form);
	} else {
		print_possible_forms();
	}
	end_error_block();

	return false;
}


enum AsmTermCategory : u8 {
	AsmTermCategory_Other,
	AsmTermCategory_Register,
	AsmTermCategory_Const,
	AsmTermCategory_Immediate,
	AsmTermCategory_Label,
};

gb_internal AsmTermCategory check_asm_mem_term_category(Operand *o, Array<AsmTemplateEntityDecl> const &decls) {
	if (o == nullptr || o->expr == nullptr) {
		return AsmTermCategory_Other;
	}
	if (o->expr->kind == Ast_AsmLabelDecl) {
		return AsmTermCategory_Label;
	}
	if (o->expr->kind == Ast_AsmRegister) {
		return AsmTermCategory_Register;
	}
	if (o->mode == Addressing_Constant) {
		return AsmTermCategory_Const;
	}
	Entity *pe = entity_of_node(o->expr);
	if (pe != nullptr && pe->kind == Entity_Variable) {
		switch (check_asm_find_kind(pe, decls)) {
		case AsmTemplateEntityDecl_Immediate:
			return AsmTermCategory_Immediate;
		case AsmTemplateEntityDecl_Register:
		case AsmTemplateEntityDecl_Memory:
			return AsmTermCategory_Register;
		}
	}
	bool has_poly = false;
	if (asm_expr_is_poly_const(o->expr, &has_poly) && has_poly) {
		return AsmTermCategory_Immediate;
	}
	return AsmTermCategory_Other;
}

// NOTE(bill): a procedure named in the body, which may only be the target of a call
gb_internal void check_asm_procedure_operand(CheckerContext *ctx, Operand *operand, Ast *expr, bool allow_memory_operands) {
	if (operand->mode == Addressing_Invalid) {
		return;
	}
	defer (if (operand->mode == Addressing_Invalid) {
		operand->type = t_invalid;
	});

	Entity *e = entity_of_node(expr);
	if (operand->mode == Addressing_ProcGroup || (e != nullptr && e->kind == Entity_ProcGroup)) {
		error(expr, "A procedure group cannot be called from an 'asm' template; name one of its procedures instead");
		operand->mode = Addressing_Invalid;
		return;
	}
	if (e == nullptr || e->kind != Entity_Procedure) {
		error(expr, "Only asm parameters, constants, or procedures are allowed to be used within an 'asm' template");
		operand->mode = Addressing_Invalid;
		return;
	}
	if (!allow_memory_operands) {
		error(expr, "A procedure can only be named in an 'asm' template as the target of a call");
		operand->mode = Addressing_Invalid;
		return;
	}
	if (is_type_polymorphic(e->type)) {
		error(expr, "A polymorphic procedure cannot be called from an 'asm' template");
		operand->mode = Addressing_Invalid;
		return;
	}
	operand->mode = Addressing_Value;
	operand->type = e->type;
	add_type_and_value(ctx, expr, operand->mode, operand->type, {});
}

// NOTE(bill): a memory operand's base or index: a 32-bit or 64-bit integer register, or a register parameter.
// A pointer or integer parameter lowers to a register operand, so either kind of parameter is accepted.
template <typename AsmCtx>
gb_internal bool check_asm_mem_address_register(AsmCtx *asm_ctx, Operand *o, AsmAddrRole role, Array<AsmTemplateEntityDecl> const &decls, i32 *width_) {
	if (o->expr->kind == Ast_AsmRegister) {
		String reg_name = o->expr->AsmRegister.name.string;
		return check_register(asm_ctx, o, &o->expr->AsmRegister) &&
		       check_asm_addr_register(o, role, reg_name, width_);
	}

	Entity *pe = entity_of_node(o->expr);
	bool is_param = pe != nullptr && pe->kind == Entity_Variable;
	AsmTemplateEntityDeclKind kind = is_param ? check_asm_find_kind(pe, decls) : AsmTemplateEntityDecl_Invalid;
	if (kind == AsmTemplateEntityDecl_Register || kind == AsmTemplateEntityDecl_Memory) {
		return check_asm_addr_register(o, role, {}, width_);
	}

	gbString s = expr_to_string(o->expr);
	if (role == AsmAddr_Base) {
		error(o->expr, "A base value must be a register parameter, got %s", s);
	} else if (!is_param) {
		error(o->expr, "An index value must be an integer register, got %s", s);
	} else {
		gbString t = type_to_string(o->type);
		error(o->expr, "An index must be an integer register, got %s of type %s", s, t);
		gb_string_free(t);
	}
	gb_string_free(s);
	return false;
}

// NOTE(bill): a scale: a constant 1, 2, 4, or 8 (or a shift by 0 to 3), or a $ immediate parameter
gb_internal void check_asm_mem_scale(CheckerContext *ctx, Operand *scale, Token op, Array<AsmTemplateEntityDecl> const &decls) {
	bool    is_constant  = scale->mode == Addressing_Constant;
	Entity *pe           = entity_of_node(scale->expr);
	bool    is_immediate = pe != nullptr && pe->kind == Entity_Variable &&
	                       check_asm_find_kind(pe, decls) == AsmTemplateEntityDecl_Immediate;
	if (!is_type_integer(scale->type) || (!is_constant && !is_immediate)) {
		gbString s = expr_to_string(scale->expr);
		error(scale->expr, "A scale must be a constant integer or an immediate, got %s", s);
		gb_string_free(s);
		return;
	}
	if (!is_constant) {
		return;
	}

	gbString s = exact_value_to_string(scale->value);
	defer (gb_string_free(s));
	if (scale->value.kind != ExactValue_Integer) {
		error(scale->expr, "A scale must be a constant integer or an immediate, got %s", s);
		return;
	}

	i64 v = exact_value_to_i64(scale->value);
	switch (op.kind) {
	case Token_Mul:
		if (v != 1 && v != 2 && v != 4 && v != 8) {
			error(scale->expr, "A scale using '*' must be a constant integer or an immediate with the value 1, 2, 4, or 8, got %s", s);
		}
		break;
	case Token_Shl:
	case Token_Shr:
		if (v < 0 || v > 3) {
			error(scale->expr, "A shifting scale using '%.*s' must be a constant integer or an immediate with the value 0, 1, 2, or 3, got %s", LIT(op.string), s);
		}
		break;
	default:
		error(op, "Unknown/unhandled scaling operator '%.*s'", LIT(op.string));
		break;
	}
	if (op.kind == Token_Shr && build_context.metrics.arch != TargetArch_arm64) {
		error(op, "The target platform does not support '%.*s' for shifting scale parameters in memory operands", LIT(op.string));
	}
	add_type_and_value(ctx, scale->expr, scale->mode, scale->type, scale->value);
}

// NOTE(bill): a displacement: an integer constant which fits a signed 32-bit value (12-bit on RISC-V),
// a $ immediate parameter, or a label
gb_internal void check_asm_mem_displacement(Operand *disp, bool has_register, Array<AsmTemplateEntityDecl> const &decls) {
	Ast *expr = disp->expr;
	if (expr->kind == Ast_AsmRegister) {
		error(expr, "A displacement must be a constant integer value, got a register");
		return;
	}
	if (expr->kind == Ast_AsmLabelDecl) {
		// NOTE(bill): The label was resolved (and marked used) by the recursive operand check,
		// so all that is left is rejecting the encodings that cannot carry it.
		if (!check_asm_target_supports_label_memory_operand()) {
			error(expr, "The target platform does not support label references within memory operands");
		} else if (has_register) {
			error(expr, "A label reference within a memory operand cannot be combined with a base, index, or scale; it is always relative to the instruction pointer");
		}
		return;
	}

	// A displacement must be assemble-time constant. A register-valued
	// parameter belongs in the index slot, not the displacement.
	if (disp->mode == Addressing_Constant && disp->value.kind == ExactValue_Integer) {
		AsmMismatch m = AsmMismatch_None;
		i32 needed = 0;
		gbString vs = exact_value_to_string(disp->value);
		defer (gb_string_free(vs));
		if (!check_asm_immediate_value_fits(disp->value, 32, &needed, &m)) {
			error(expr, "A memory displacement must fit in a signed 32-bit value, got %s (needs %d bits)", vs, cast(int)needed);
		} else if (build_context.metrics.arch == TargetArch_riscv64) {
			i64 v = exact_value_to_i64(disp->value);
			if (v < -2048 || v > 2047) {
				error(expr, "A RISC-V memory displacement must be from -2048 to 2047, got %s", vs);
			}
		}
		return;
	}

	Entity *pe = entity_of_node(expr);
	if (pe != nullptr && pe->kind == Entity_Variable) {
		switch (check_asm_find_kind(pe, decls)) {
		case AsmTemplateEntityDecl_Immediate:
			return; // A $-immediate parameter is a legal (assemble-time) displacement.
		case AsmTemplateEntityDecl_Register:
			error(expr, "A register parameter cannot be a displacement; use it as an index, e.g. [base + %.*s]", LIT(expr->Ident.token.string));
			return;
		}
	}
	bool has_poly = false;
	if (asm_expr_is_poly_const(expr, &has_poly) && has_poly) {
		if (!is_type_integer(disp->type)) {
			gbString t = type_to_string(disp->type);
			error(expr, "A displacement immediate expression must be an integer, got %s", t);
			gb_string_free(t);
		}
		return;
	}

	gbString s = expr_to_string(expr);
	error(expr, "A displacement must be a constant integer or immediate, got %s", s);
	gb_string_free(s);
}

template <typename AsmCtx>
gb_internal void check_asm_instruction_operand(AsmCtx *asm_ctx, CheckerContext *ctx, Entity *entity, Operand *operand, Ast *expr, bool allow_memory_operands) {
	operand->expr = expr;
	operand->mode = Addressing_Invalid;
	operand->type = t_invalid;

	GB_ASSERT(entity->kind == Entity_AsmTemplate);
	auto *ate = entity->AsmTemplate;

	Scope *param_scope = ate->param_scope;
	Scope *label_scope = ate->label_scope;

	switch (expr->kind) {
	case_ast_node(ue, UnaryExpr, expr);
		Scope *prev_scope = ctx->scope;
		ctx->scope = param_scope;
		check_expr(ctx, operand, expr);
		ctx->scope = prev_scope;
		bool has_poly = false;
		if (operand->mode != Addressing_Constant &&
		    !(asm_expr_is_poly_const(expr, &has_poly) && has_poly)) {
			error(expr, "Asm operands within unary operands (+ - ~) can only compile time constants");
		}
		return;
	case_end;
	case_ast_node(pe, ParenExpr, expr);
		Scope *prev_scope = ctx->scope;
		ctx->scope = param_scope;
		check_expr(ctx, operand, expr);
		ctx->scope = prev_scope;
		bool has_poly = false;
		if (operand->mode != Addressing_Constant) {
			if (asm_expr_is_poly_const(expr, &has_poly) && has_poly) {
				return;
			}
			error(expr, "Asm operands within parentheses must be compile time constants");
			return;
		}

		Ast *inner = pe->expr;
		bool trivial = false;
		switch (inner->kind) {
		case Ast_BasicLit:
		case Ast_Ident:
			trivial = true;
			break;
		case Ast_UnaryExpr:
			// `(-3)` / `(~x)` — a unary on an atom parses fine unparenthesised.
			trivial = inner->UnaryExpr.expr->kind == Ast_BasicLit ||
			          inner->UnaryExpr.expr->kind == Ast_Ident;
			break;
		}
		if (trivial) {
			warning(expr, "Redundant parentheses around a single asm operand; the parentheses can be removed");
		}

		return;
	case_end;

	case_ast_node(i, Ident, expr);
		Entity *found = scope_lookup_current(param_scope, i->interned, i->hash);
		if (found != nullptr) {
			i->entity = found;
			operand->mode = Addressing_Value;
			operand->type = found->type;
			return;
		}
		found = scope_lookup(param_scope->parent, i->interned, i->hash);
		if (found == nullptr) {
			u32 cond_code = 0;
			if (asm_ctx->is_cond_code_name(i->token.string, &cond_code)) {
				// A condition code (e.g. `eq` in `csinc r, a, b, eq`) is not built-in:
				// condition codes are ordinary constants in Odin. Point the user at the
				// fix rather than the generic "undeclared" message.
				char bits[5] = {
					char('0' + ((cond_code >> 3) & 1)),
					char('0' + ((cond_code >> 2) & 1)),
					char('0' + ((cond_code >> 1) & 1)),
					char('0' + ( cond_code       & 1)),
					0,
				};
				error(expr, "Condition code '%.*s' is not defined in scope. Condition codes are ordinary constants in Odin, "
				            "define it e.g. `%.*s :: 0b%s` (%u)",
				            LIT(i->token.string), LIT(i->token.string), bits, cond_code);

				// NOTE(bill): Add this here to improve error propagation because this is the most likely result
				operand->mode  = Addressing_Constant;
				operand->value = exact_value_i64(cond_code);
				operand->type  = t_untyped_integer;

				add_type_and_value(ctx, expr, operand->mode, operand->type, operand->value);

				return;
			}
			error(expr, "Undeclared asm parameter or constant '%.*s'", LIT(i->token.string));
			return;
		}

		// NOTE(bill): resolved like any other identifier, as the constant may not have been checked yet,
		// e.g. one declared later in the same block, or one in a lazy file
		found = resolve_alias_entity(ctx, found, nullptr);
		if (found->kind == Entity_Procedure || found->kind == Entity_ProcGroup) {
			GB_ASSERT(ctx->scope == param_scope->parent);
			check_ident(ctx, operand, expr, nullptr, nullptr, false);
			i->entity = found; // NOTE(bill): check_ident leaves a procedure group's unset
			check_asm_procedure_operand(ctx, operand, expr, allow_memory_operands);
			return;
		}
		if (found->kind == Entity_Constant) {
			GB_ASSERT(ctx->scope == param_scope->parent);
			check_ident(ctx, operand, expr, nullptr, nullptr, false);
			if (operand->mode == Addressing_Invalid) {
				// NOTE(bill): already reported, e.g. an illegal declaration cycle
				return;
			}
		}
		if (operand->mode != Addressing_Constant) {
			error(expr, "Only asm parameters or constants are allowed to be used within an 'asm' template");
			operand->mode = Addressing_Invalid;
			operand->type = t_invalid;
			return;
		}

		add_type_and_value(ctx, expr, operand->mode, operand->type, operand->value);
		return;
	case_end;
	case_ast_node(bl, BasicLit, expr);
		check_expr(ctx, operand, expr);
		return;
	case_end;
	case_ast_node(asm_reg, AsmRegister, expr);
		check_register(asm_ctx, operand, asm_reg);
		return;
	case_end;
	case_ast_node(mem_op, AsmMemoryOperand, expr);
		operand->type = t_rawptr;
		operand->mode = Addressing_Value;

		if (!allow_memory_operands) {
			break;
		}

		if (Ast *seg = mem_op->segment_override) {
			Operand segment_override = {};
			check_asm_instruction_operand(asm_ctx, ctx, entity, &segment_override, seg, false);
			bool is_segment = seg->kind == Ast_AsmRegister &&
			                  asm_ctx->reg_is_segment(cast(u16)asm_ctx->register_lookup(seg->AsmRegister.name.string));
			if (!is_segment) {
				gbString s = expr_to_string(seg);
				error(seg, "A segment override must be a selector register parameter, got %s", s);
				gb_string_free(s);
			}
		}

		Operand base  = {};
		Operand index = {};
		Operand scale = {};
		Operand disp  = {};
		Token   scale_op = {};
		i64  disp_total     = 0;
		bool has_disp_const = false;
		Ast *disp_host      = nullptr; // node to host a folded constant displacement
		Ast *label_node     = nullptr;
		bool class_ok       = true;

		for (Ast *term_ast : mem_op->terms) {
			if (term_ast->kind != Ast_AsmMemoryTerm) {
				continue;
			}
			ast_node(term, AsmMemoryTerm, term_ast);
			bool neg = term->op.kind == Token_Sub;

			Operand o = {};
			check_asm_instruction_operand(asm_ctx, ctx, entity, &o, term->operand, false);
			AsmTermCategory operand_cat = check_asm_mem_term_category(&o, ate->decls);

			if (term->scale != nullptr) {
				Operand s = {};
				check_asm_instruction_operand(asm_ctx, ctx, entity, &s, term->scale, false);
				AsmTermCategory scale_cat = check_asm_mem_term_category(&s, ate->decls);

				bool scale_is_const = scale_cat == AsmTermCategory_Const || scale_cat == AsmTermCategory_Immediate;
				if (operand_cat == AsmTermCategory_Register && scale_is_const) {
					// reg*scale -> a genuine scaled index
					if (neg) {
						error(term->operand, "A memory index register cannot be negated");
						class_ok = false;
					} else if (index.expr != nullptr) {
						error(term->operand, "A memory operand may only have a single index register");
						class_ok = false;
					} else {
						index    = o;
						scale    = s;
						scale_op = term->scale_op;
					}
				} else if (operand_cat == AsmTermCategory_Const && scale_cat == AsmTermCategory_Const &&
				           o.value.kind == ExactValue_Integer && s.value.kind == ExactValue_Integer) {
					i64 iv = exact_value_to_i64(o.value);
					i64 sv = exact_value_to_i64(s.value);
					i64 v  = 0;
					// TODO(bill): should this be in big-int math or not?
					switch (term->scale_op.kind) {
					case Token_Shl:
					case Token_Shr:
						// A shift by a negative amount or by >= the width is undefined;
						// guard it rather than fold UB into the displacement.
						if (sv < 0 || sv >= 64) {
							error(term->scale_op, "A constant shift amount must be within 0 ..< 64, got %lld", cast(long long)sv);
							class_ok = false;
							sv = gb_clamp(sv, 0, 63);
							break;
						}
						v = (term->scale_op.kind == Token_Shl) ? (iv << sv) : (iv >> sv);
						break;
					case Token_Mul:
						v = iv * sv;
						break;
					default:
						error(term->scale_op, "Unknown/unhandled scaling operator '%.*s'", LIT(term->scale_op.string));
						class_ok = false;
						break;
					}
					disp_total += neg ? -v : v;
					has_disp_const = true;
					if (disp_host == nullptr) {
						disp_host = term->operand;
					}
				} else {
					error(term->operand, "A scaled term in a memory operand must be 'register*constant'");
					class_ok = false;
				}
				continue;
			}


			switch (operand_cat) {
			case AsmTermCategory_Register:
				if (neg) {
					error(term->operand, "A base or index register cannot be negated");
					class_ok = false;
				} else if (base.expr == nullptr) {
					base = o;
				} else if (index.expr == nullptr) {
					index = o;
				} else {
					error(term->operand, "A memory operand may have at most a base and an index register");
					class_ok = false;
				}
				break;
			case AsmTermCategory_Const:
				if (o.value.kind == ExactValue_Integer) {
					i64 v = exact_value_to_i64(o.value);
					disp_total += neg ? -v : v;
					has_disp_const = true;
					if (disp_host == nullptr) {
						disp_host = term->operand;
					}
				} else {
					// non-integer constant: let the displacement check below report it
					disp = o;
				}
				break;
			case AsmTermCategory_Immediate:
				// A $-immediate parameter is a legal assemble-time displacement.
				if (disp.expr != nullptr) {
					error(term->operand, "A memory operand may only have a single immediate displacement");
					class_ok = false;
				} else {
					disp = o;
				}
				break;
			case AsmTermCategory_Label:
				if (label_node != nullptr) {
					error(term->operand, "A memory operand may only reference a single label");
					class_ok = false;
				} else {
					label_node = term->operand;
					disp       = o;
				}
				break;
			default:
				{
					gbString s = expr_to_string(term->operand);
					error(term->operand, "Invalid term in a memory operand, got %s", s);
					gb_string_free(s);
					class_ok = false;
				}
				break;
			}
		}

		// Materialise a single displacement operand from the folded constant, unless a
		// label or immediate already occupies the displacement.
		if (disp.expr == nullptr && has_disp_const && disp_host != nullptr) {
			ExactValue folded = exact_value_i64(disp_total);
			add_type_and_value(ctx, disp_host, Addressing_Constant, t_untyped_integer, folded);
			disp.expr  = disp_host;
			disp.mode  = Addressing_Constant;
			disp.type  = t_untyped_integer;
			disp.value = folded;
		}

		mem_op->classify.base           = base.expr;
		mem_op->classify.index          = index.expr;
		mem_op->classify.scale          = scale.expr;
		mem_op->classify.scale_op       = scale_op;
		mem_op->classify.label          = label_node;
		mem_op->classify.disp_total     = disp_total;
		mem_op->classify.has_disp_const = has_disp_const;
		mem_op->classify.ok             = class_ok;

		// Defensive: a well-formed memory operand always classifies to at least one
		// of base / index / label / displacement. If none is set, the term list
		// reached the checker empty or malformed — e.g. a bare `[reg]` whose sole
		// term the parser dropped (it pushes terms only inside the +/- loop). Catch
		// that here rather than silently emitting a memory operand with no address.
		// A term which was already reported as invalid classifies to nothing.
		GB_ASSERT_MSG(!class_ok ||
		              !(base.expr == nullptr && index.expr == nullptr &&
		                label_node == nullptr && !has_disp_const && disp.expr == nullptr),
		              "asm: memory operand produced no base/index/displacement "
		              "(terms.count = %td); the parser likely dropped a single-term '[operand]'",
		              cast(isize)mem_op->terms.count);

		i32  base_w     = 0;
		i32  index_w    = 0;
		bool have_base  = base.expr  != nullptr && check_asm_mem_address_register(asm_ctx, &base,  AsmAddr_Base,  ate->decls, &base_w);
		bool have_index = index.expr != nullptr && check_asm_mem_address_register(asm_ctx, &index, AsmAddr_Index, ate->decls, &index_w);

		// base and index must be the same width
		// AArch64 register-offset addressing allows a 32-bit index with a 64-bit base
		// (extended-register form: uxtw/sxtw). Other targets require equal widths.
		bool ext_index_ok = build_context.metrics.arch == TargetArch_arm64 &&
		                    base_w == 64 && index_w == 32;
		if (have_base && have_index && base_w != index_w && !ext_index_ok) {
			error(base.expr,
			      "A memory operand's base and index registers must be the same width, got a %d-bit base and a %d-bit index",
			      cast(int)base_w, cast(int)index_w);
		}

		if (scale.expr != nullptr) {
			// a scale factor is meaningless without an index
			if (index.expr == nullptr) {
				error(scale.expr, "A scale factor requires an index register");
			}
			check_asm_mem_scale(ctx, &scale, scale_op, ate->decls);
		}
		if (disp.expr != nullptr) {
			bool has_register = base.expr != nullptr || index.expr != nullptr || scale.expr != nullptr;
			check_asm_mem_displacement(&disp, has_register, ate->decls);
		}

		if (!asm_ctx->supports_memory_index_not_just_disp()) {
			if (index.expr != nullptr) {
				error(index.expr, "The target platform does not support memory indexing within memory operands, only displacements");
			}
			if (scale.expr != nullptr) {
				error(scale.expr, "The target platform does not support memory index scaling within memory operands");
			}
		}

		if (build_context.metrics.arch == TargetArch_arm64 && class_ok && base.expr == nullptr && label_node == nullptr) {
			// NOTE(bill): AArch64 has no absolute addressing. Base register 31 is sp, not xzr.
			error(expr, "An AArch64 memory operand needs a base register");
		} else if (mem_op->kind != AsmMemoryOperand_Default) {
			// NOTE(bill): a writeback moves the base register by a constant offset (or on AArch64 #post, a 64-bit index register for LD1/ST1/LD1R)
			if (build_context.metrics.arch != TargetArch_arm64) {
				error(expr, "#pre/#post asm memory operands are not supported by the target platform");
			} else if (mem_op->kind == AsmMemoryOperand_Post && base.expr != nullptr && index.expr != nullptr &&
			           scale.expr == nullptr && disp.expr == nullptr && !has_disp_const && label_node == nullptr && index_w == 64) {
				// valid AArch64 register post-increment
			} else if (base.expr == nullptr || index.expr != nullptr || label_node != nullptr) {
				error(expr, "A #%s memory operand takes only a base register and a constant offset", asm_writeback_names[mem_op->kind]);
			}
		}

		if (mem_op->type) {
			Type *t = check_type(ctx, mem_op->type);
			if (t != nullptr && t != t_invalid) {
				if (is_valid_asm_parameter_type(t) && !is_type_internally_pointer_like(t)) {
					operand->type = alloc_type_pointer(t);
				} else {
					gbString s = type_to_string(t);
					error(mem_op->type, "Asm memory operands type interpretation must be either an integer, boolean, float, or #simd vector, got %s", s);
					gb_string_free(s);
					// leave operand->type == t_rawptr ("unsized")
				}
			}
		}

		return;
	case_end;
	case_ast_node(label, AsmLabelDecl, expr);
		ast_node(name, Ident, label->name);
		Entity *found = nullptr;
		for (Scope *ls = label_scope; ls != nullptr && ls != ctx->scope; ls = ls->parent) {
			Entity *cand = scope_lookup_current(ls, name->interned, name->hash);
			if (cand != nullptr && cand->kind == Entity_Label) {
				found = cand;
				break;
			}
		}
		if (found == nullptr) {
			error(expr, "Undeclared asm label '.%.*s'", LIT(name->token.string));
			return;
		}
		add_entity_use(ctx, label->name, found);
		add_type_and_value(ctx, expr, Addressing_Value, found->type, {});
		return;
	case_end;

	case_ast_node(ie, IndexExpr, expr);
		if (!allow_memory_operands) {
			error(expr, "Invalid use of an index expression in an asm operand");
			return;
		}

		Operand lhs = {};
		Operand rhs = {};
		check_asm_instruction_operand(asm_ctx, ctx, entity, &lhs, ie->expr,  false);
		check_asm_instruction_operand(asm_ctx, ctx, entity, &rhs, ie->index, false);

		auto lhs_kind = determine_asm_operand_kind(&lhs);
		if (lhs_kind != AsmOperand_Register) {
			gbString s = expr_to_string(lhs.expr);
			error(lhs.expr, "Expected a vector register, got '%s' which is %.*s",
			      s, LIT(asm_operand_kind_expected_strings[lhs_kind]));
			gb_string_free(s);
		} else if (!is_type_simd_vector(lhs.type)) {
			gbString s = type_to_string(lhs.type);
			error(lhs.expr, "Expected a vector register, got %s", s);
			gb_string_free(s);
		}

		auto rhs_kind = determine_asm_operand_kind(&rhs);
		if (rhs_kind != AsmOperand_Immediate) {
			gbString s = expr_to_string(rhs.expr);
			error(rhs.expr, "Expected an integer immediate as an index, got '%s' which is %.*s",
			      s, LIT(asm_operand_kind_expected_strings[rhs_kind]));
			gb_string_free(s);
		} else if (!is_type_integer(rhs.type)) {
			gbString s = type_to_string(rhs.type);
			error(rhs.expr, "Expected an integer immediate as an index, got %s", s);
			gb_string_free(s);
		} else if (rhs.mode != Addressing_Constant || rhs.value.kind != ExactValue_Integer) {
			Entity *pe = entity_of_node(rhs.expr);
			bool is_poly_const = pe != nullptr && pe->kind == Entity_Variable &&
			                     (pe->flags & EntityFlag_PolyConst) != 0;
			if (!is_poly_const) {
				error(rhs.expr, "A vector lane index must be an assemble-time integer constant");
			}
		}

		if (build_context.metrics.arch != TargetArch_arm64) {
			error(expr, "The target platform does not support vector element extraction syntax");
		}

		operand->expr = expr;
		operand->mode = Addressing_Value;
		operand->type = base_array_type(lhs.type);
		operand->value = {};

		add_type_and_value(ctx, operand->expr, operand->mode, operand->type, operand->value);

		if (rhs.mode == Addressing_Constant) {
			add_type_and_value(ctx, rhs.expr, rhs.mode, rhs.type, rhs.value);
		}
		return;
	case_end;

	case_ast_node(rg, AsmRegisterGroup, expr);
		if (build_context.metrics.arch != TargetArch_arm64) {
			error(expr, "Asm register lists are only supported on AArch64");
			return;
		}
		if (rg->registers.count == 0) {
			error(expr, "Asm register list cannot be empty");
			return;
		}
		bool is_range = rg->range_token.kind == Token_RangeFull || rg->range_token.kind == Token_RangeHalf;
		Operand first_op = {};
		bool ok = true;
		for_array(ri, rg->registers) {
			Operand elem_op = {};
			check_asm_instruction_operand(asm_ctx, ctx, entity, &elem_op, rg->registers[ri], false);
			if (elem_op.mode == Addressing_Invalid || elem_op.type == nullptr || elem_op.type == t_invalid) {
				ok = false;
				continue;
			}
			AsmOperandKind ek = determine_asm_operand_kind(&elem_op);
			AsmRegClass ec = check_asm_reg_class_from_type(elem_op.type);
			if (ek != AsmOperand_Register || (ec != AsmRegClass_Vector && ec != AsmRegClass_Float)) {
				error(rg->registers[ri], "AArch64 register list elements must be vector/FP registers");
				ok = false;
				continue;
			}
			if (ri == 0) {
				first_op = elem_op;
			} else if (!are_types_identical(elem_op.type, first_op.type) && !is_range) {
				error(rg->registers[ri], "All elements of an AArch64 register list must have the same type");
				ok = false;
			}
		}
		if (!ok) {
			return;
		}
		i32 count = cast(i32)rg->registers.count;
		if (is_range) {
			i32 n0 = asm_reg_group_elem_vec_num(asm_ctx, rg->registers[0], ate->decls);
			i32 n1 = asm_reg_group_elem_vec_num(asm_ctx, rg->registers[1], ate->decls);
			if (n0 < 0 || n1 < 0) {
				error(expr, "AArch64 register range requires explicit or pinned vector registers (e.g. {%%v0..=%%v3})");
				return;
			}
			count = ((n1 - n0 + 32) % 32) + (rg->range_token.kind == Token_RangeFull ? 1 : 0);
		}
		if (count < 1 || count > 4) {
			error(expr, "AArch64 register list must contain 1 to 4 registers, got %d", count);
			return;
		}
		if (count >= 2 && !is_range) {
			i32 prev = -1;
			for_array(ri, rg->registers) {
				i32 num = asm_reg_group_elem_vec_num(asm_ctx, rg->registers[ri], ate->decls);
				if (num < 0) {
					error(rg->registers[ri], "AArch64 multi-register list requires consecutively pinned vector registers (e.g. %%v0, %%v1, ...), because LLVM inline assembly cannot guarantee consecutive register allocation for unpinned operands");
					return;
				}
				if (prev >= 0 && num != ((prev + 1) % 32)) {
					error(rg->registers[ri], "AArch64 multi-register list requires consecutive vector registers (mod 32)");
					return;
				}
				prev = num;
			}
		}
		operand->expr = expr;
		operand->mode = Addressing_Value;
		operand->type = first_op.type;
		operand->value = {};
		add_type_and_value(ctx, operand->expr, operand->mode, operand->type, operand->value);
		return;
	case_end;

	case_ast_node(be, BinaryExpr, expr);
		{
			Scope *prev_scope = ctx->scope;
			ctx->scope = param_scope;
			Operand poly_op = {};
			check_expr(ctx, &poly_op, expr);
			ctx->scope = prev_scope;
			bool has_poly = false;
			if (poly_op.mode != Addressing_Invalid &&
			    (poly_op.mode == Addressing_Constant || (asm_expr_is_poly_const(expr, &has_poly) && has_poly))) {
				*operand = poly_op;
				return;
			}
		}
		switch (be->op.kind) {
		case Token_Shl:
		case Token_Shr:
		case Token_Mul:
			break;
		default:
			error(be->op, "Unsupported operator '%.*s' in an asm operand; only a register shift/scale ('<<', '>>', '*') is allowed here", LIT(be->op.string));
			return;
		}

		if (build_context.metrics.arch != TargetArch_arm64) {
			error(expr, "Asm shifted/scaled register operands are not supported by the target platform");
			return;
		}

		Operand reg    = {};
		Operand amount = {};
		check_asm_instruction_operand(asm_ctx, ctx, entity, &reg,    be->left,  false);
		check_asm_instruction_operand(asm_ctx, ctx, entity, &amount, be->right, false);
		if (reg.mode == Addressing_Invalid || amount.mode == Addressing_Invalid) {
			return;
		}
		if (determine_asm_operand_kind(&reg) != AsmOperand_Register) {
			gbString s = expr_to_string(reg.expr);
			error(reg.expr, "The left-hand side of a register shift/scale must be a register, got %s", s);
			gb_string_free(s);
			return;
		}

		if (determine_asm_operand_kind(&amount) != AsmOperand_Immediate) {
			error(amount.expr, "The right side of a register shift/scale must be an immediate");
			return;
		}

		if (amount.mode == Addressing_Constant && amount.value.kind == ExactValue_Integer) {
			i64 amt = exact_value_to_i64(amount.value);
			if (be->op.kind == Token_Mul) {
				if (amt <= 0 || (amt & (amt-1)) != 0) {
					error(be->right, "A register scale using '*' must be a positive power of two, got %lld", cast(long long)amt);
					return;
				}
			} else {
				i64 max_shift = 63;
				if (reg.type != nullptr && is_type_integer(reg.type)) {
					max_shift = 8*cast(i64)type_size_of(reg.type) - 1;
				}
				if (amt < 0 || amt > max_shift) {
					error(be->right, "A register shift amount must be within 0..=%lld, got %lld", cast(long long)max_shift, cast(long long)amt);
					return;
				}
			}
		}

		operand->mode = reg.mode;
		operand->type = reg.type;
		return;
	case_end;

	case_ast_node(se, SelectorExpr, expr);
		// NOTE(bill): a procedure or constant from another package, e.g. `call libc.strlen`
		check_expr(ctx, operand, expr);
		if (operand->mode == Addressing_Invalid || operand->mode == Addressing_Constant) {
			return;
		}
		check_asm_procedure_operand(ctx, operand, expr, allow_memory_operands);
		return;
	case_end;
	}

	{
		gbString s = expr_to_string(expr);
		error(expr, "Invalid asm operand, got %s", s);
		gb_string_free(s);
	}
	return;
}

// NOTE(bill): a call out of a template may write any register (see `asm_call_clobber_families`), so all of them are clobbered.
// That leaves LLVM nowhere to allocate a register operand, so each unpinned one is pinned to a register the template does not
// otherwise name: LLVM already knows the template writes an output or scratch, and an input there is tied to a discarded output.
template <typename AsmCtx>
gb_internal void check_asm_template_call_clobbers(AsmCtx *asm_ctx, Entity *entity, AstAsmTemplate *at) {
	auto *ate = entity->AsmTemplate;

	// NOTE(bill): the registers the template already uses: those it names or reads implicitly (e.g. %rdx for div),
	// those its parameters are pinned to, and those it clobbers (which includes every register it writes)
	AsmBodyRefs refs = {};
	asm_body_refs_init(asm_ctx, &refs, at);
	defer (asm_body_refs_destroy(&refs));

	StringSet *taken = &refs.families;
	for (u16 bit = 1; bit != 0; bit <<= 1) {
		if ((refs.bits & bit) != 0) {
			String name   = make_string_c(asm_ctx->clobber_reg_bit_name(bit));
			String family = asm_register_family_name(asm_ctx, name);
			string_set_add(taken, family.len != 0 ? family : name);
		}
	}
	for (auto const &ed : ate->decls) {
		String family = asm_register_family_name(asm_ctx, ed.pin);
		if (family.len != 0) {
			string_set_add(taken, family);
		}
	}
	for (String const &reg : ate->clobber_registers_set) {
		string_set_add(taken, reg);
	}

	StringSet written_operands = {}; // the registers of outputs and scratch
	string_set_init(&written_operands);
	defer (string_set_destroy(&written_operands));

	TEMPORARY_ALLOCATOR_GUARD();

	for (auto &ed : ate->decls) {
		if (ed.view_of >= 0) {
			continue;
		}
		bool in_register = false;
		switch (ed.param_group) {
		case AsmTemplateEntityDeclParamGroup_Input:
			in_register = ed.tie < 0 && (ed.kind == AsmTemplateEntityDecl_Register || ed.kind == AsmTemplateEntityDecl_Memory);
			break;
		case AsmTemplateEntityDeclParamGroup_Output:
			in_register = ed.kind == AsmTemplateEntityDecl_Register || ed.kind == AsmTemplateEntityDecl_Memory;
			break;
		case AsmTemplateEntityDeclParamGroup_Scratch:
			in_register = ed.kind == AsmTemplateEntityDecl_Register;
			break;
		}
		if (!in_register) {
			continue;
		}

		if (ed.pin.len == 0) {
			auto candidates = array_make<String>(temporary_allocator());
			asm_call_pin_candidates(asm_ctx, ed.reg_class, &candidates);
			for (String const &candidate : candidates) {
				if (!string_set_exists(taken, candidate)) {
					ed.pin = candidate;
					break;
				}
			}
			if (ed.pin.len == 0) {
				error(ed.entity->token,
				      "'asm' parameter '%.*s' needs a register, but this template calls out of itself, "
				      "which may write every register, and every register it could use is already named or pinned in the template",
				      LIT(ed.entity->token.string));
				continue;
			}
			string_set_add(taken, ed.pin);
		}

		if (ed.param_group != AsmTemplateEntityDeclParamGroup_Input) {
			String family = asm_register_family_name(asm_ctx, ed.pin);
			if (family.len != 0) {
				string_set_add(&written_operands, family);
			}
		}
	}

	auto families = array_make<String>(temporary_allocator());
	asm_call_clobber_families(asm_ctx, &families);
	for (String const &family : families) {
		if (string_set_exists(&written_operands, family)) {
			continue;
		}
		asm_clobber_written_register(asm_ctx, entity, family);
	}
	ate->clobber_flags        = true;
	ate->clobber_memory       = true;
	ate->mem_clobber_fallback = true;
}

// NOTE(bill): the signature is everything needed to call an asm template, the rest is checked by `check_asm_template_body`
gb_internal bool check_asm_template_signature(CheckerContext *ctx, Entity *entity, DeclInfo *d) {
	GB_ASSERT(entity->kind == Entity_AsmTemplate);
	auto *ate = entity->AsmTemplate;

	ast_node(at, AsmTemplate, d->init_expr);

	GB_ASSERT(at->signature != nullptr);
	if (at->signature->kind != Ast_ProcType) {
		error(at->signature, "Expected a valid signature, got %.*s", LIT(ast_strings[at->signature->kind]));
		entity->type = t_invalid;
		return false;
	}
	AstProcType *pt = &at->signature->ProcType;

	if (ate->param_scope == nullptr) {
		ate->param_scope = create_scope(ctx->info, ctx->scope);
	}
	if (ate->label_scope == nullptr) {
		ate->label_scope = create_scope(ctx->info, ctx->scope);
	}

	ate->decls.allocator = heap_allocator();
	if (!ate->is_specialization) {
		ate->poly_type_names.allocator = heap_allocator();
		ate->poly_specs.allocator = heap_allocator();
	}

	Type *params  = check_asm_template_signature_params(
		ctx, ate->param_scope, pt->params, true, &ate->decls,
		!ate->is_specialization, ate->is_specialization,
		&ate->is_type_poly, &ate->poly_type_names);
	Type *results = check_asm_template_signature_params(
		ctx, ate->param_scope, pt->results, false, &ate->decls,
		false, ate->is_specialization,
		&ate->is_type_poly, &ate->poly_type_names);

	Type *type = alloc_type_proc(ate->param_scope, params, params->Tuple.variables.count, results, results->Tuple.variables.count, false, pt->calling_convention);
	type->Proc.diverging = pt->diverging;
	if (!type->Proc.diverging && results->Tuple.variables.count != 0) {
		// always require the results of `asm` templates
		type->Proc.require_results = true;
	}
	if (ate->is_type_poly) {
		type->Proc.is_polymorphic = true;
	} else if (ate->is_specialization) {
		for (Entity *ve : params->Tuple.variables) {
			if (ve != nullptr && ve->kind == Entity_TypeName) {
				type->Proc.is_polymorphic = true;
				type->Proc.is_poly_specialized = true;
				break;
			}
		}
	}
	entity->type   = type;
	ate->proc_type = type;

	AttributeContext ac = make_attribute_context({}, {});
	check_decl_attributes(ctx, d->attributes, proc_decl_attribute, &ac);
	check_target_feature_attributes(ac, entity, type);
	return true;
}

// Helpers for `when` evaluation and composable asm macro expansion.
gb_internal bool asm_str_starts_with(String s, char const *prefix) {
	isize plen = gb_strlen(prefix);
	if (s.len < plen) {
		return false;
	}
	return gb_memcompare(s.text, prefix, plen) == 0;
}

gb_internal String asm_synth_name(char const *prefix, i32 id, String base) {
	gbString gs = gb_string_make_reserve(permanent_allocator(), base.len + 24);
	gs = gb_string_append_fmt(gs, "%s%d_%.*s", prefix, cast(int)id, LIT(base));
	return make_string(cast(u8 *)gs, gb_string_length(gs));
}

gb_internal bool asm_expr_only_uses_const_or_poly(Ast *expr, Array<AsmTemplateEntityDecl> const &decls) {
	if (expr == nullptr) {
		return false;
	}
	if (expr->tav.mode == Addressing_Constant) {
		return true;
	}
	switch (expr->kind) {
	case Ast_ParenExpr:
		return asm_expr_only_uses_const_or_poly(expr->ParenExpr.expr, decls);
	case Ast_BasicLit:
		return true;
	case Ast_Ident: {
		Entity *e = entity_of_node(expr);
		if (e == nullptr) {
			return false;
		}
		if (e->kind == Entity_Constant) {
			return true;
		}
		if (e->kind == Entity_Variable && (e->flags & EntityFlag_PolyConst) != 0) {
			return check_asm_find_decl(e, decls) != nullptr;
		}
		return false;
	}
	case Ast_UnaryExpr:
		return asm_expr_only_uses_const_or_poly(expr->UnaryExpr.expr, decls);
	case Ast_BinaryExpr:
		return asm_expr_only_uses_const_or_poly(expr->BinaryExpr.left, decls) &&
		       asm_expr_only_uses_const_or_poly(expr->BinaryExpr.right, decls);
	case Ast_SelectorExpr:
		return expr->tav.mode == Addressing_Constant;
	}
	return false;
}

struct AsmConstBinding {
	String     name;
	ExactValue value;
};

gb_internal bool asm_lookup_const_binding(Array<AsmConstBinding> const *bindings, String name, ExactValue *out) {
	if (bindings == nullptr) {
		return false;
	}
	for (AsmConstBinding const &b : *bindings) {
		if (b.name == name) {
			*out = b.value;
			return true;
		}
	}
	return false;
}

gb_internal bool asm_eval_const_expr(Ast *expr, Array<AsmConstBinding> const *const_bindings, Scope *fallback_scope, ExactValue *out) {
	if (expr == nullptr) {
		return false;
	}
	switch (expr->kind) {
	case Ast_ParenExpr:
		return asm_eval_const_expr(expr->ParenExpr.expr, const_bindings, fallback_scope, out);
	case Ast_BasicLit:
		if (expr->tav.mode == Addressing_Constant) {
			*out = expr->tav.value();
			return out->kind != ExactValue_Invalid;
		}
		*out = exact_value_from_basic_literal(expr->BasicLit.token.kind, expr->BasicLit.token.string);
		return out->kind != ExactValue_Invalid;
	case Ast_Ident: {
		String name = expr->Ident.token.string;
		if (asm_lookup_const_binding(const_bindings, name, out)) {
			return out->kind != ExactValue_Invalid;
		}
		if (expr->tav.mode == Addressing_Constant) {
			*out = expr->tav.value();
			return out->kind != ExactValue_Invalid;
		}
		Entity *e = entity_of_node(expr);
		if (e == nullptr && fallback_scope != nullptr) {
			e = asm_scope_lookup(fallback_scope, name);
		}
		if (e != nullptr && e->kind == Entity_Constant) {
			*out = e->Constant.value;
			return out->kind != ExactValue_Invalid;
		}
		return false;
	}
	case Ast_SelectorExpr:
		if (expr->tav.mode == Addressing_Constant) {
			*out = expr->tav.value();
			return out->kind != ExactValue_Invalid;
		}
		return false;
	case Ast_UnaryExpr: {
		ExactValue inner = {};
		if (!asm_eval_const_expr(expr->UnaryExpr.expr, const_bindings, fallback_scope, &inner)) {
			return false;
		}
		TokenKind opk = expr->UnaryExpr.op.kind;
		if (opk == Token_Not) {
			if (inner.kind != ExactValue_Bool) {
				return false;
			}
			*out = exact_value_bool(!inner.value_bool);
			return true;
		}
		if (opk == Token_Add || opk == Token_Sub || opk == Token_Xor) {
			if (inner.kind != ExactValue_Integer && inner.kind != ExactValue_Float) {
				return false;
			}
			*out = exact_unary_operator_value(opk, inner, 0, false);
			return out->kind != ExactValue_Invalid;
		}
		return false;
	}
	case Ast_BinaryExpr: {
		TokenKind opk = expr->BinaryExpr.op.kind;
		if (opk == Token_CmpAnd) {
			ExactValue lv = {};
			if (!asm_eval_const_expr(expr->BinaryExpr.left, const_bindings, fallback_scope, &lv) || lv.kind != ExactValue_Bool) {
				return false;
			}
			if (!lv.value_bool) {
				*out = exact_value_bool(false);
				return true;
			}
			ExactValue rv = {};
			if (!asm_eval_const_expr(expr->BinaryExpr.right, const_bindings, fallback_scope, &rv) || rv.kind != ExactValue_Bool) {
				return false;
			}
			*out = exact_value_bool(rv.value_bool);
			return true;
		}
		if (opk == Token_CmpOr) {
			ExactValue lv = {};
			if (!asm_eval_const_expr(expr->BinaryExpr.left, const_bindings, fallback_scope, &lv) || lv.kind != ExactValue_Bool) {
				return false;
			}
			if (lv.value_bool) {
				*out = exact_value_bool(true);
				return true;
			}
			ExactValue rv = {};
			if (!asm_eval_const_expr(expr->BinaryExpr.right, const_bindings, fallback_scope, &rv) || rv.kind != ExactValue_Bool) {
				return false;
			}
			*out = exact_value_bool(rv.value_bool);
			return true;
		}
		ExactValue lv = {};
		ExactValue rv = {};
		if (!asm_eval_const_expr(expr->BinaryExpr.left, const_bindings, fallback_scope, &lv) ||
		    !asm_eval_const_expr(expr->BinaryExpr.right, const_bindings, fallback_scope, &rv)) {
			return false;
		}
		switch (opk) {
		case Token_CmpEq:
		case Token_NotEq:
		case Token_Lt:
		case Token_LtEq:
		case Token_Gt:
		case Token_GtEq:
			*out = exact_value_bool(compare_exact_values(opk, lv, rv));
			return true;
		case Token_Shl:
		case Token_Shr:
			*out = exact_value_shift(opk, lv, rv);
			return out->kind != ExactValue_Invalid;
		case Token_Quo:
		case Token_Mod:
		case Token_ModMod:
			if (rv.kind == ExactValue_Integer && mp_iszero(&rv.value_integer)) {
				return false;
			}
			// fallthrough
		case Token_Add:
		case Token_Sub:
		case Token_Mul:
		case Token_And:
		case Token_Or:
		case Token_Xor:
		case Token_AndNot:
			*out = exact_binary_operator_value(opk, lv, rv);
			return out->kind != ExactValue_Invalid;
		}
		return false;
	}
	}
	return false;
}

struct AsmTypeBinding {
	String name;
	Type * type;
};

gb_internal Type *asm_lookup_type_binding(Array<AsmTypeBinding> const *bindings, String name) {
	if (bindings == nullptr) {
		return nullptr;
	}
	for (AsmTypeBinding const &b : *bindings) {
		if (b.name == name) {
			return b.type;
		}
	}
	return nullptr;
}

gb_internal bool asm_bind_type_param(
	Array<AsmTypeBinding> *bindings,
	String name,
	Type *concrete,
	Ast *err_node,
	Entity *tmpl,
	bool show_error
) {
	concrete = default_type(concrete);
	if (concrete == nullptr || concrete == t_invalid || is_type_untyped(concrete) || is_type_polymorphic(concrete)) {
		if (show_error && err_node != nullptr) {
			error(err_node, "Cannot infer concrete type for polymorphic asm parameter '$%.*s' in '%.*s'",
			      LIT(name), LIT(tmpl->token.string));
		}
		return false;
	}
	Type *prev = asm_lookup_type_binding(bindings, name);
	if (prev != nullptr) {
		if (!are_types_identical(prev, concrete)) {
			if (show_error && err_node != nullptr) {
				gbString sp = type_to_string(prev);
				gbString sg = type_to_string(concrete);
				error(err_node, "Conflicting type inference for polymorphic asm parameter '$%.*s' in '%.*s': got '%s' and '%s'",
				      LIT(name), LIT(tmpl->token.string), sp, sg);
				gb_string_free(sp);
				gb_string_free(sg);
			}
			return false;
		}
		return true;
	}
	AsmTypeBinding tb = {};
	tb.name = name;
	tb.type = concrete;
	array_add(bindings, tb);
	return true;
}

gb_internal bool asm_infer_type_bindings_from_pattern(
	Type *pattern,
	Type *got,
	Array<AsmTypeBinding> *bindings,
	Ast *err_node,
	Entity *tmpl,
	bool show_error
) {
	if (pattern == nullptr || got == nullptr || got == t_invalid) {
		return false;
	}
	if (!is_type_polymorphic(pattern)) {
		return true;
	}
	Type *pg = pattern;
	Type *gg = got;
	switch (pg->kind) {
	case Type_Generic: {
		String nm = pg->Generic.name;
		if (nm.len == 0 && pg->Generic.entity != nullptr) {
			nm = pg->Generic.entity->token.string;
		}
		if (pg->Generic.specialized != nullptr) {
			if (!asm_infer_type_bindings_from_pattern(pg->Generic.specialized, gg, bindings, err_node, tmpl, show_error)) {
				return false;
			}
		}
		return asm_bind_type_param(bindings, nm, gg, err_node, tmpl, show_error);
	}
	case Type_MultiPointer: {
		Type *cg = core_type(gg);
		if (cg->kind == Type_MultiPointer) {
			return asm_infer_type_bindings_from_pattern(pg->MultiPointer.elem, cg->MultiPointer.elem, bindings, err_node, tmpl, show_error);
		}
		if (cg->kind == Type_Pointer) {
			return asm_infer_type_bindings_from_pattern(pg->MultiPointer.elem, cg->Pointer.elem, bindings, err_node, tmpl, show_error);
		}
		if (show_error && err_node != nullptr) {
			gbString sp = type_to_string(pattern);
			gbString sg = type_to_string(got);
			error(err_node, "Cannot match operand of type '%s' against asm template parameter pattern '%s' in '%.*s'",
			      sg, sp, LIT(tmpl->token.string));
			gb_string_free(sp);
			gb_string_free(sg);
		}
		return false;
	}
	case Type_Pointer: {
		Type *cg = core_type(gg);
		if (cg->kind == Type_Pointer) {
			return asm_infer_type_bindings_from_pattern(pg->Pointer.elem, cg->Pointer.elem, bindings, err_node, tmpl, show_error);
		}
		if (cg->kind == Type_MultiPointer) {
			return asm_infer_type_bindings_from_pattern(pg->Pointer.elem, cg->MultiPointer.elem, bindings, err_node, tmpl, show_error);
		}
		if (show_error && err_node != nullptr) {
			gbString sp = type_to_string(pattern);
			gbString sg = type_to_string(got);
			error(err_node, "Cannot match operand of type '%s' against asm template parameter pattern '%s' in '%.*s'",
			      sg, sp, LIT(tmpl->token.string));
			gb_string_free(sp);
			gb_string_free(sg);
		}
		return false;
	}
	case Type_SimdVector: {
		Type *cg = core_type(gg);
		if (cg->kind != Type_SimdVector || (pg->SimdVector.generic_count == nullptr && pg->SimdVector.count != cg->SimdVector.count)) {
			if (show_error && err_node != nullptr) {
				gbString sp = type_to_string(pattern);
				gbString sg = type_to_string(got);
				error(err_node, "Cannot match operand of type '%s' against asm template parameter pattern '%s' in '%.*s'",
				      sg, sp, LIT(tmpl->token.string));
				gb_string_free(sp);
				gb_string_free(sg);
			}
			return false;
		}
		return asm_infer_type_bindings_from_pattern(pg->SimdVector.elem, cg->SimdVector.elem, bindings, err_node, tmpl, show_error);
	}
	case Type_Array: {
		Type *cg = core_type(gg);
		if (cg->kind != Type_Array || (pg->Array.generic_count == nullptr && pg->Array.count != cg->Array.count)) {
			if (show_error && err_node != nullptr) {
				gbString sp = type_to_string(pattern);
				gbString sg = type_to_string(got);
				error(err_node, "Cannot match operand of type '%s' against asm template parameter pattern '%s' in '%.*s'",
				      sg, sp, LIT(tmpl->token.string));
				gb_string_free(sp);
				gb_string_free(sg);
			}
			return false;
		}
		return asm_infer_type_bindings_from_pattern(pg->Array.elem, cg->Array.elem, bindings, err_node, tmpl, show_error);
	}
	}
	return true;
}

struct AsmMacroBinding {
	String     name;
	Ast *      ast;       // cloned template AST node to substitute (Ident, AsmRegister, BasicLit, etc.)
	Entity *   entity;    // resolved caller Entity* if register/param/scratch/view/polyconst/type
	i32        decl_idx;  // caller decl index if entity is in caller decls, else -1
	Type *     type;
	bool       is_imm;
	bool       is_type;
	bool       has_const;
	ExactValue const_val;
};

struct AsmMacroParamInfo {
	String name;
	Type * type;
	Ast *  type_ast;
	bool   is_imm;
	bool   is_type_param;
	String pin;
	String pin_flag;
};

struct AsmMacroScratchInfo {
	String name;
	Type * type;
	String pin;
	String pin_flag;
	String view_of;
};

struct AsmMacroTieInfo {
	String in_name;
	String out_name;
	String pin;
};

struct AsmMacroLabelMap {
	String orig_name;
	String fresh_name;
};

struct AsmExpandState {
	Entity *              caller_entity;
	EntityAsmTemplate *   caller_ate;
	AstAsmTemplate *      caller_at;
	Array<Entity *>       call_stack;
	i32                   next_macro_id;
	bool                  has_dynamic_when;
	bool                  ok;
};

gb_internal AsmMacroBinding const *asm_macro_find_binding(Array<AsmMacroBinding> const *bindings, String name) {
	if (bindings == nullptr) {
		return nullptr;
	}
	for (AsmMacroBinding const &b : *bindings) {
		if (b.name == name) {
			return &b;
		}
	}
	return nullptr;
}

gb_internal String asm_macro_lookup_label(Array<AsmMacroLabelMap> const *label_map, String name) {
	if (label_map == nullptr) {
		return {};
	}
	for (AsmMacroLabelMap const &lm : *label_map) {
		if (lm.orig_name == name) {
			return lm.fresh_name;
		}
	}
	return {};
}

gb_internal bool asm_macro_types_compatible(Type *want, Type *got) {
	if (want == nullptr || got == nullptr || want == t_invalid || got == t_invalid) {
		return false;
	}
	Type *cw = core_type(want);
	Type *cg = core_type(got);
	if (is_type_simd_vector(cw) || is_type_simd_vector(cg)) {
		return are_types_identical(cw, cg);
	}
	if (is_type_internally_pointer_like(cw) && is_type_internally_pointer_like(cg)) {
		return true;
	}
	AsmRegClass rcw = check_asm_reg_class_from_type(cw);
	AsmRegClass rcg = check_asm_reg_class_from_type(cg);
	if (rcw == AsmRegClass_Unknown || rcw != rcg) {
		return false;
	}
	i32 bw = check_asm_operand_bit_width(cw);
	i32 bg = check_asm_operand_bit_width(cg);
	return bw > 0 && bw == bg;
}

gb_internal Ast *asm_macro_synth_ident(Entity *e, TokenPos pos, String name) {
	Token tok = make_token_ident(name);
	tok.pos = pos;
	Ast *id = ast_ident(nullptr, tok);
	id->Ident.entity = e;
	return id;
}

gb_internal Ast *asm_macro_synth_const_ast(ExactValue ev, TokenPos pos, Ast *fallback_arg) {
	switch (ev.kind) {
	case ExactValue_Bool: {
		String bname = ev.value_bool ? str_lit("true") : str_lit("false");
		Entity *be = asm_scope_lookup(builtin_pkg->scope, bname);
		Ast *id = asm_macro_synth_ident(be, pos, bname);
		return id;
	}
	case ExactValue_Integer: {
		bool is_neg = mp_isneg(&ev.value_integer);
		ExactValue mag = ev;
		if (is_neg) {
			mag = exact_unary_operator_value(Token_Sub, ev, 0, false);
		}
		gbString gs = gb_string_make_reserve(permanent_allocator(), 32);
		u64 uv = exact_value_to_u64(mag);
		gs = gb_string_append_fmt(gs, "%llu", cast(unsigned long long)uv);
		Token lit_tok = {};
		lit_tok.kind = Token_Integer;
		lit_tok.string = make_string(cast(u8 *)gs, gb_string_length(gs));
		lit_tok.pos = pos;
		Ast *lit = ast_basic_lit(nullptr, lit_tok);
		lit->tav.mode = Addressing_Constant;
		lit->tav.type = t_untyped_integer;
		lit->tav.set_value(mag);
		if (is_neg) {
			Token sub_tok = {};
			sub_tok.kind = Token_Sub;
			sub_tok.string = str_lit("-");
			sub_tok.pos = pos;
			return ast_unary_expr(nullptr, sub_tok, lit);
		}
		return lit;
	}
	}
	return fallback_arg ? clone_ast(fallback_arg, nullptr) : nullptr;
}

gb_internal void asm_macro_collect_labels_walk(Slice<Ast *> const &list, Array<String> *out_names) {
	for (Ast *node : list) {
		if (node == nullptr) {
			continue;
		}
		if (node->kind == Ast_AsmLabelDecl) {
			String nm = node->AsmLabelDecl.name->Ident.token.string;
			bool exists = false;
			for (String const &s : *out_names) {
				if (s == nm) {
					exists = true;
					break;
				}
			}
			if (!exists) {
				array_add(out_names, nm);
			}
		} else if (node->kind == Ast_WhenStmt) {
			AstWhenStmt *ws = &node->WhenStmt;
			if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
				asm_macro_collect_labels_walk(ws->body->BlockStmt.stmts, out_names);
			}
			if (ws->else_stmt != nullptr) {
				if (ws->else_stmt->kind == Ast_BlockStmt) {
					asm_macro_collect_labels_walk(ws->else_stmt->BlockStmt.stmts, out_names);
				} else if (ws->else_stmt->kind == Ast_WhenStmt) {
					Ast *arr[1] = {ws->else_stmt};
					asm_macro_collect_labels_walk(asm_slice_one(arr), out_names);
				}
			}
		}
	}
}

gb_internal Ast *asm_macro_subst_expr(
	Ast *node,
	Array<AsmMacroBinding> const *bindings,
	Array<AsmMacroLabelMap> const *label_map,
	Scope *macro_outer_scope,
	TokenPos call_pos
) {
	if (node == nullptr) {
		return nullptr;
	}
	switch (node->kind) {
	case Ast_AsmLabelDecl: {
		Ast *cloned = clone_ast(node, nullptr);
		String orig = cloned->AsmLabelDecl.name->Ident.token.string;
		String fresh = asm_macro_lookup_label(label_map, orig);
		if (fresh.len != 0) {
			u32 fresh_hash = 0;
			cloned->AsmLabelDecl.name->Ident.token.string = fresh;
			cloned->AsmLabelDecl.name->Ident.interned = string_interner_insert(fresh, 0, &fresh_hash);
			cloned->AsmLabelDecl.name->Ident.hash = fresh_hash;
		}
		cloned->AsmLabelDecl.name->Ident.entity = nullptr;
		return cloned;
	}
	case Ast_Ident: {
		String name = node->Ident.token.string;
		if (AsmMacroBinding const *b = asm_macro_find_binding(bindings, name)) {
			Ast *rep = clone_ast(b->ast, nullptr);
			if (rep->kind == Ast_Ident && b->entity != nullptr) {
				rep->Ident.entity = b->entity;
			}
			if (b->is_type) {
				rep->tav = {};
			} else if (!b->has_const) {
				rep->tav = {};
			} else if (b->ast != nullptr && b->ast->tav.mode == Addressing_Constant) {
				rep->tav = b->ast->tav;
			} else {
				rep->tav = {};
			}
			return rep;
		}
		Ast *cloned = clone_ast(node, nullptr);
		// Resolve macro-package constants/procedures so cross-package macros keep working
		if (macro_outer_scope != nullptr && cloned->Ident.entity == nullptr) {
			Entity *e = asm_scope_lookup(macro_outer_scope, name);
			if (e != nullptr) {
				cloned->Ident.entity = e;
				if (e->kind == Entity_Constant && e->Constant.value.kind != ExactValue_Invalid) {
					cloned->tav = {};
					cloned->tav.mode = Addressing_Constant;
					cloned->tav.type = e->type;
					cloned->tav.set_value(e->Constant.value);
				}
			}
		} else {
			cloned->tav = {};
		}
		return cloned;
	}
	case Ast_SelectorExpr: {
		Ast *cloned = clone_ast(node, nullptr);
		if (cloned->tav.mode != Addressing_Constant && macro_outer_scope != nullptr &&
		    cloned->SelectorExpr.expr != nullptr && cloned->SelectorExpr.expr->kind == Ast_Ident &&
		    cloned->SelectorExpr.selector != nullptr && cloned->SelectorExpr.selector->kind == Ast_Ident) {
			Entity *pkg_e = asm_scope_lookup(macro_outer_scope, cloned->SelectorExpr.expr->Ident.token.string);
			if (pkg_e != nullptr && pkg_e->kind == Entity_ImportName && pkg_e->ImportName.scope != nullptr) {
				Entity *sel_e = asm_scope_lookup_current(pkg_e->ImportName.scope, cloned->SelectorExpr.selector->Ident.token.string);
				if (sel_e != nullptr) {
					cloned->SelectorExpr.expr->Ident.entity = pkg_e;
					cloned->SelectorExpr.selector->Ident.entity = sel_e;
					if (sel_e->kind == Entity_Constant && sel_e->Constant.value.kind != ExactValue_Invalid) {
						cloned->tav = {};
						cloned->tav.mode = Addressing_Constant;
						cloned->tav.type = sel_e->type;
						cloned->tav.set_value(sel_e->Constant.value);
					}
				}
			}
		}
		return cloned;
	}
	case Ast_BasicLit: {
		Ast *cloned = clone_ast(node, nullptr);
		if (cloned->tav.mode != Addressing_Constant) {
			ExactValue ev = exact_value_from_basic_literal(cloned->BasicLit.token.kind, cloned->BasicLit.token.string);
			cloned->tav = {};
			cloned->tav.mode = Addressing_Constant;
			cloned->tav.set_value(ev);
		}
		return cloned;
	}
	case Ast_AsmRegister: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->tav = {};
		return cloned;
	}
	case Ast_ParenExpr: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->ParenExpr.expr = asm_macro_subst_expr(node->ParenExpr.expr, bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	case Ast_UnaryExpr: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->UnaryExpr.expr = asm_macro_subst_expr(node->UnaryExpr.expr, bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	case Ast_BinaryExpr: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->BinaryExpr.left  = asm_macro_subst_expr(node->BinaryExpr.left,  bindings, label_map, macro_outer_scope, call_pos);
		cloned->BinaryExpr.right = asm_macro_subst_expr(node->BinaryExpr.right, bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	case Ast_IndexExpr: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->IndexExpr.expr  = asm_macro_subst_expr(node->IndexExpr.expr,  bindings, label_map, macro_outer_scope, call_pos);
		cloned->IndexExpr.index = asm_macro_subst_expr(node->IndexExpr.index, bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	case Ast_AsmMemoryOperand: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->AsmMemoryOperand.classify = {};
		cloned->AsmMemoryOperand.segment_override = asm_macro_subst_expr(node->AsmMemoryOperand.segment_override, bindings, label_map, macro_outer_scope, call_pos);
		for_array(ti, cloned->AsmMemoryOperand.terms) {
			Ast *term = cloned->AsmMemoryOperand.terms[ti];
			if (term != nullptr && term->kind == Ast_AsmMemoryTerm) {
				term->AsmMemoryTerm.operand = asm_macro_subst_expr(term->AsmMemoryTerm.operand, bindings, label_map, macro_outer_scope, call_pos);
				term->AsmMemoryTerm.scale   = asm_macro_subst_expr(term->AsmMemoryTerm.scale,   bindings, label_map, macro_outer_scope, call_pos);
			}
		}
		return cloned;
	}
	case Ast_AsmRegisterGroup: {
		Ast *cloned = clone_ast(node, nullptr);
		for_array(ri, cloned->AsmRegisterGroup.registers) {
			cloned->AsmRegisterGroup.registers[ri] = asm_macro_subst_expr(cloned->AsmRegisterGroup.registers[ri], bindings, label_map, macro_outer_scope, call_pos);
		}
		return cloned;
	}
	case Ast_CallExpr: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->CallExpr.proc = asm_macro_subst_expr(node->CallExpr.proc, bindings, label_map, macro_outer_scope, call_pos);
		for_array(ai, cloned->CallExpr.args) {
			cloned->CallExpr.args[ai] = asm_macro_subst_expr(node->CallExpr.args[ai], bindings, label_map, macro_outer_scope, call_pos);
		}
		cloned->tav = {};
		return cloned;
	}
	case Ast_ArrayType: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->ArrayType.count = asm_macro_subst_expr(node->ArrayType.count, bindings, label_map, macro_outer_scope, call_pos);
		cloned->ArrayType.elem  = asm_macro_subst_expr(node->ArrayType.elem,  bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	case Ast_PointerType: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->PointerType.type = asm_macro_subst_expr(node->PointerType.type, bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	case Ast_MultiPointerType: {
		Ast *cloned = clone_ast(node, nullptr);
		cloned->MultiPointerType.type = asm_macro_subst_expr(node->MultiPointerType.type, bindings, label_map, macro_outer_scope, call_pos);
		cloned->tav = {};
		return cloned;
	}
	}
	return clone_ast(node, nullptr);
}

gb_internal bool asm_cond_has_unbound_imm(Ast *expr, Array<AsmMacroBinding> const *bindings) {
	if (expr == nullptr) {
		return false;
	}
	switch (expr->kind) {
	case Ast_Ident:
		if (AsmMacroBinding const *b = asm_macro_find_binding(bindings, expr->Ident.token.string)) {
			return b->is_imm && !b->has_const;
		}
		return false;
	case Ast_ParenExpr:
		return asm_cond_has_unbound_imm(expr->ParenExpr.expr, bindings);
	case Ast_UnaryExpr:
		return asm_cond_has_unbound_imm(expr->UnaryExpr.expr, bindings);
	case Ast_BinaryExpr:
		return asm_cond_has_unbound_imm(expr->BinaryExpr.left, bindings) ||
		       asm_cond_has_unbound_imm(expr->BinaryExpr.right, bindings);
	case Ast_CallExpr:
		for (Ast *arg : expr->CallExpr.args) {
			if (asm_cond_has_unbound_imm(arg, bindings)) {
				return true;
			}
		}
		return false;
	}
	return false;
}

gb_internal void asm_macro_collect_used_idents(Ast *node, StringSet *used) {
	if (node == nullptr) {
		return;
	}
	switch (node->kind) {
	case Ast_Ident:
		string_set_update(used, node->Ident.token.string);
		break;
	case Ast_ParenExpr:
		asm_macro_collect_used_idents(node->ParenExpr.expr, used);
		break;
	case Ast_UnaryExpr:
		asm_macro_collect_used_idents(node->UnaryExpr.expr, used);
		break;
	case Ast_BinaryExpr:
		asm_macro_collect_used_idents(node->BinaryExpr.left, used);
		asm_macro_collect_used_idents(node->BinaryExpr.right, used);
		break;
	case Ast_IndexExpr:
		asm_macro_collect_used_idents(node->IndexExpr.expr, used);
		asm_macro_collect_used_idents(node->IndexExpr.index, used);
		break;
	case Ast_AsmMemoryOperand:
		asm_macro_collect_used_idents(node->AsmMemoryOperand.segment_override, used);
		for (Ast *t : node->AsmMemoryOperand.terms) {
			if (t != nullptr && t->kind == Ast_AsmMemoryTerm) {
				asm_macro_collect_used_idents(t->AsmMemoryTerm.operand, used);
				asm_macro_collect_used_idents(t->AsmMemoryTerm.scale, used);
			}
		}
		break;
	case Ast_AsmRegisterGroup:
		for (Ast *r : node->AsmRegisterGroup.registers) {
			asm_macro_collect_used_idents(r, used);
		}
		break;
	case Ast_AsmInstruction:
		for (Ast *op : node->AsmInstruction.operands) {
			asm_macro_collect_used_idents(op, used);
		}
		break;
	case Ast_AsmDirective:
		for (Ast *op : node->AsmDirective.operands) {
			asm_macro_collect_used_idents(op, used);
		}
		break;
	case Ast_AsmMacroCall:
		for (Ast *l : node->AsmMacroCall.lhs) {
			asm_macro_collect_used_idents(l, used);
		}
		for (Ast *a : node->AsmMacroCall.args) {
			asm_macro_collect_used_idents(a, used);
		}
		break;
	case Ast_WhenStmt:
		asm_macro_collect_used_idents(node->WhenStmt.cond, used);
		if (node->WhenStmt.body != nullptr && node->WhenStmt.body->kind == Ast_BlockStmt) {
			for (Ast *s : node->WhenStmt.body->BlockStmt.stmts) {
				asm_macro_collect_used_idents(s, used);
			}
		}
		if (node->WhenStmt.else_stmt != nullptr) {
			if (node->WhenStmt.else_stmt->kind == Ast_BlockStmt) {
				for (Ast *s : node->WhenStmt.else_stmt->BlockStmt.stmts) {
					asm_macro_collect_used_idents(s, used);
				}
			} else {
				asm_macro_collect_used_idents(node->WhenStmt.else_stmt, used);
			}
		}
		break;
	}
}

gb_internal void asm_macro_collect_params_from_field_list(
	Ast *field_list_node,
	Type *tuple_type,
	Array<AsmMacroParamInfo> *out_params
) {
	if (field_list_node == nullptr || tuple_type == nullptr || tuple_type->kind != Type_Tuple) {
		return;
	}
	ast_node(fl, FieldList, field_list_node);
	isize t_idx = 0;
	for (Ast *param : fl->list) {
		ast_node(field, Field, param);
		bool is_typeid = field->type != nullptr && field->type->kind == Ast_TypeidType;
		for (Ast *name_node : field->names) {
			bool is_imm = false;
			bool is_type_param = false;
			if (name_node->kind == Ast_PolyType) {
				if (is_typeid) {
					is_type_param = true;
				} else {
					is_imm = true;
				}
				name_node = name_node->PolyType.type;
			}
			if (name_node == nullptr || name_node->kind != Ast_Ident) {
				continue;
			}
			Type *pt = t_invalid;
			if (t_idx < tuple_type->Tuple.variables.count) {
				pt = tuple_type->Tuple.variables[t_idx]->type;
			}
			t_idx += 1;
			AsmMacroParamInfo info = {};
			info.name = name_node->Ident.token.string;
			info.type = pt;
			info.type_ast = field->type;
			info.is_imm = is_imm;
			info.is_type_param = is_type_param;
			array_add(out_params, info);
		}
	}
}

gb_internal Entity *asm_macro_lookup_callee(Scope *scope, Ast *callee) {
	if (callee == nullptr) {
		return nullptr;
	}
	Entity *e = nullptr;
	if (callee->kind == Ast_Ident) {
		e = asm_scope_lookup(scope, callee->Ident.token.string);
	} else if (callee->kind == Ast_SelectorExpr &&
	           callee->SelectorExpr.expr != nullptr && callee->SelectorExpr.expr->kind == Ast_Ident &&
	           callee->SelectorExpr.selector != nullptr && callee->SelectorExpr.selector->kind == Ast_Ident) {
		Entity *pkg_e = asm_scope_lookup(scope, callee->SelectorExpr.expr->Ident.token.string);
		if (pkg_e != nullptr && pkg_e->kind == Entity_ImportName && pkg_e->ImportName.scope != nullptr) {
			e = asm_scope_lookup_current(pkg_e->ImportName.scope, callee->SelectorExpr.selector->Ident.token.string);
		}
	}
	while (e != nullptr && (e->flags & EntityFlag_Overridden) && e->aliased_of != nullptr) {
		e = e->aliased_of;
	}
	return e;
}

template <typename AsmCtx>
gb_internal void asm_expand_instructions_list(
	AsmCtx *asm_ctx,
	CheckerContext *ctx,
	AsmExpandState *state,
	Slice<Ast *> const &src_list,
	Array<Ast *> *dst_list,
	Array<AsmMacroBinding> const *bindings,
	Array<AsmMacroLabelMap> const *label_map,
	Scope *macro_outer_scope,
	TokenPos call_pos
);

template <typename AsmCtx>
gb_internal void asm_expand_macro_call(
	AsmCtx *asm_ctx,
	CheckerContext *ctx,
	AsmExpandState *state,
	Ast *call_node,
	Array<Ast *> *dst_list,
	Array<AsmMacroBinding> const *outer_bindings,
	Array<AsmMacroLabelMap> const *outer_label_map,
	Scope *outer_macro_scope,
	TokenPos outer_call_pos
) {
	ast_node(mc, AsmMacroCall, call_node);

	Scope *lookup_scope = outer_macro_scope != nullptr ? outer_macro_scope : state->caller_ate->param_scope;
	Entity *macro = asm_macro_lookup_callee(lookup_scope, mc->callee);
	if (macro == nullptr) {
		gbString s = expr_to_string(mc->callee);
		error(mc->callee, "Undefined asm template '%s'", s);
		gb_string_free(s);
		state->ok = false;
		return;
	}
	if (macro->kind != Entity_AsmTemplate) {
		error(mc->callee, "Expected an asm template in asm macro call, got '%.*s'", LIT(macro->token.string));
		state->ok = false;
		return;
	}
	if (ctx != nullptr && ctx->decl != nullptr) {
		add_dependency(ctx->info, ctx->decl, macro);
	}

	// Recursion & depth checks
	for (Entity *active : state->call_stack) {
		if (active == macro) {
			error(call_node, "Recursive asm macro call to '%.*s' is not allowed", LIT(macro->token.string));
			state->ok = false;
			return;
		}
	}
	if (state->call_stack.count >= 32) {
		error(call_node, "Asm macro expansion depth exceeded (max 32) calling '%.*s'", LIT(macro->token.string));
		state->ok = false;
		return;
	}

	DeclInfo *md = decl_info_of_entity(macro);
	if (macro->state.load() != EntityState_Resolved && md != nullptr) {
		check_entity_decl(ctx, macro, md, nullptr);
	}
	EntityAsmTemplate *mate = macro->AsmTemplate;
	if (mate == nullptr || mate->node == nullptr || mate->proc_type == nullptr || mate->proc_type->kind != Type_Proc) {
		error(call_node, "Asm template '%.*s' has an invalid signature", LIT(macro->token.string));
		state->ok = false;
		return;
	}
	AstAsmTemplate *mat = &mate->node->AsmTemplate;
	AstProcType *mpt_ast = &mat->signature->ProcType;
	TypeProc *mpt = &mate->proc_type->Proc;

	// Build immutable parameter metadata from signature AST + resolved proc_type
	auto in_params = array_make<AsmMacroParamInfo>(heap_allocator());
	auto out_params = array_make<AsmMacroParamInfo>(heap_allocator());
	auto scratches = array_make<AsmMacroScratchInfo>(heap_allocator());
	auto ties = array_make<AsmMacroTieInfo>(heap_allocator());
	defer (array_free(&in_params));
	defer (array_free(&out_params));
	defer (array_free(&scratches));
	defer (array_free(&ties));

	asm_macro_collect_params_from_field_list(mpt_ast->params, mpt->params, &in_params);
	asm_macro_collect_params_from_field_list(mpt_ast->results, mpt->results, &out_params);

	// Check operand counts early
	if (mc->args.count != in_params.count) {
		error(call_node, "Asm macro '%.*s' expects %td input operand(s), got %td",
		      LIT(macro->token.string), in_params.count, mc->args.count);
		state->ok = false;
		return;
	}
	if (mc->lhs.count != out_params.count) {
		error(call_node, "Asm macro '%.*s' expects %td output operand(s), got %td",
		      LIT(macro->token.string), out_params.count, mc->lhs.count);
		state->ok = false;
		return;
	}

	// Build scratch/view/pin/tie metadata from immutable mat->specs
	Scope *macro_decl_scope = (md != nullptr && md->scope != nullptr) ? md->scope : macro->scope;
	CheckerContext macro_type_ctx = *ctx;
	macro_type_ctx.scope = macro_decl_scope;
	macro_type_ctx.decl = md;

	// Save raw spec ASTs for type-poly scratch resolution after $V inference
	auto scratch_type_asts = array_make<Ast *>(heap_allocator());
	defer (array_free(&scratch_type_asts));

	for (Ast *spec_ : mat->specs) {
		if (spec_ == nullptr || spec_->kind != Ast_AsmSpec) {
			continue;
		}
		AstAsmSpec *spec = &spec_->AsmSpec;
		String sname = spec->name->Ident.token.string;
		String pin = {};
		String pin_flag = {};
		String view_of = {};
		if (spec->value != nullptr) {
			if (spec->value->kind == Ast_AsmRegister) {
				pin = spec->value->AsmRegister.name.string;
				pin_flag = spec->value->AsmRegister.flag.string;
			} else if (spec->value->kind == Ast_Ident) {
				view_of = spec->value->Ident.token.string;
			}
		}
		if (spec->tied_name != nullptr) {
			AsmMacroTieInfo ti = {};
			ti.in_name = sname;
			ti.out_name = spec->tied_name->Ident.token.string;
			ti.pin = pin;
			array_add(&ties, ti);
		} else if (spec->type != nullptr) {
			Type *st = t_invalid;
			if (!mate->is_type_poly) {
				Ast *cloned_type = clone_ast(spec->type, nullptr);
				st = check_type(&macro_type_ctx, cloned_type);
			}
			AsmMacroScratchInfo si = {};
			si.name = sname;
			si.type = st;
			si.pin = pin;
			si.pin_flag = pin_flag;
			si.view_of = view_of;
			array_add(&scratches, si);
			array_add(&scratch_type_asts, spec->type);
		} else if (pin.len != 0) {
			if (pin_flag.len != 0) {
				error(call_node, "Asm macro '%.*s' parameter '%.*s' uses flag pin '%%%.*s.%.*s' which cannot be expanded inline",
				      LIT(macro->token.string), LIT(sname), LIT(pin), LIT(pin_flag));
				state->ok = false;
				return;
			}
			for (AsmMacroParamInfo &pi : in_params) {
				if (pi.name == sname) { pi.pin = pin; }
			}
			for (AsmMacroParamInfo &po : out_params) {
				if (po.name == sname) { po.pin = pin; }
			}
		}
	}

	auto bindings = array_make<AsmMacroBinding>(heap_allocator());
	defer (array_free(&bindings));

	auto type_bindings = array_make<AsmTypeBinding>(heap_allocator());
	defer (array_free(&type_bindings));

	auto sub_args = array_make<Ast *>(heap_allocator(), 0, in_params.count);
	auto arg_ops  = array_make<Operand>(heap_allocator(), 0, in_params.count);
	auto sub_lhs  = array_make<Ast *>(heap_allocator(), 0, out_params.count);
	auto lhs_ops  = array_make<Operand>(heap_allocator(), 0, out_params.count);
	defer (array_free(&sub_args));
	defer (array_free(&arg_ops));
	defer (array_free(&sub_lhs));
	defer (array_free(&lhs_ops));

	CheckerContext caller_param_ctx = *ctx;
	caller_param_ctx.scope = state->caller_ate->param_scope;
	TokenPos call_pos = (outer_call_pos.file_id != 0) ? outer_call_pos : ast_token(call_node).pos;

	Scope *macro_eval_scope = nullptr;

	// If the macro is type-polymorphic, evaluate caller operands first, infer $V across all args/outputs,
	// build macro_eval_scope with bound Entity_TypeName entries, and resolve param/output/scratch types.
	if (mate->is_type_poly) {
		bool infer_ok = true;
		for_array(i, in_params) {
			AsmMacroParamInfo const &pi = in_params[i];
			Ast *raw_arg = mc->args[i];
			Ast *s_arg = outer_bindings
				? asm_macro_subst_expr(raw_arg, outer_bindings, outer_label_map, outer_macro_scope, call_pos)
				: clone_ast(raw_arg, nullptr);
			if (s_arg != nullptr && s_arg->kind != Ast_AsmRegister) {
				s_arg->tav = {};
			}
			array_add(&sub_args, s_arg);

			Operand op = {};
			if (pi.is_type_param) {
				check_expr_or_type(&caller_param_ctx, &op, s_arg);
				if (op.mode != Addressing_Type) {
					error(raw_arg, "Asm macro '%.*s' type parameter '$%.*s' expects a type",
					      LIT(macro->token.string), LIT(pi.name));
					infer_ok = false;
				} else if (!asm_bind_type_param(&type_bindings, pi.name, op.type, raw_arg, macro, true)) {
					infer_ok = false;
				}
			} else if (pi.is_imm) {
				ExactValue ev = {};
				if (asm_eval_const_expr(s_arg, nullptr, state->caller_ate->param_scope, &ev)) {
					op.mode = Addressing_Constant;
					op.type = (ev.kind == ExactValue_Bool ? t_untyped_bool :
					          (ev.kind == ExactValue_Integer ? t_untyped_integer :
					          (ev.kind == ExactValue_Float ? t_untyped_float : t_invalid)));
					op.value = ev;
					op.expr = s_arg;
				} else {
					check_expr(&caller_param_ctx, &op, s_arg);
				}
				if (op.mode != Addressing_Invalid && is_type_polymorphic(pi.type)) {
					if (!asm_infer_type_bindings_from_pattern(pi.type, op.type, &type_bindings, raw_arg, macro, true)) {
						infer_ok = false;
					}
				}
			} else {
				check_asm_instruction_operand(asm_ctx, &caller_param_ctx, state->caller_entity, &op, s_arg, false);
				if (op.mode == Addressing_Invalid || op.type == nullptr || op.type == t_invalid) {
					infer_ok = false;
				} else if (op.mode != Addressing_Constant && is_type_polymorphic(pi.type)) {
					if (!asm_infer_type_bindings_from_pattern(pi.type, op.type, &type_bindings, raw_arg, macro, true)) {
						infer_ok = false;
					}
				}
			}
			array_add(&arg_ops, op);
		}
		for_array(i, out_params) {
			AsmMacroParamInfo const &po = out_params[i];
			Ast *raw_dst = mc->lhs[i];
			Ast *s_dst = outer_bindings
				? asm_macro_subst_expr(raw_dst, outer_bindings, outer_label_map, outer_macro_scope, call_pos)
				: clone_ast(raw_dst, nullptr);
			if (s_dst != nullptr && s_dst->kind != Ast_AsmRegister) {
				s_dst->tav = {};
			}
			array_add(&sub_lhs, s_dst);

			Operand op = {};
			check_asm_instruction_operand(asm_ctx, &caller_param_ctx, state->caller_entity, &op, s_dst, false);
			if (op.mode == Addressing_Invalid || op.type == nullptr || op.type == t_invalid) {
				infer_ok = false;
			} else if (op.mode != Addressing_Constant && is_type_polymorphic(po.type)) {
				if (!asm_infer_type_bindings_from_pattern(po.type, op.type, &type_bindings, raw_dst, macro, true)) {
					infer_ok = false;
				}
			}
			array_add(&lhs_ops, op);
		}

		for (String const &pname : mate->poly_type_names) {
			if (asm_lookup_type_binding(&type_bindings, pname) == nullptr) {
				error(call_node, "Could not infer polymorphic type parameter '$%.*s' for asm macro '%.*s'",
				      LIT(pname), LIT(macro->token.string));
				infer_ok = false;
			}
		}
		if (!infer_ok) {
			state->ok = false;
			return;
		}

		macro_eval_scope = create_scope(ctx->info, macro_decl_scope);
		for (AsmTypeBinding const &tb : type_bindings) {
			Token ttok = make_token_ident(tb.name);
			ttok.pos = call_pos;
			Entity *te = alloc_entity_type_name(macro_eval_scope, ttok, tb.type);
			te->TypeName.is_type_alias = true;
			te->state = EntityState_Resolved;
			scope_insert(macro_eval_scope, te);
		}
		macro_type_ctx.scope = macro_eval_scope;
		macro_type_ctx.allow_polymorphic_types = false;

		for (AsmMacroParamInfo &pi : in_params) {
			if (pi.is_type_param) {
				pi.type = asm_lookup_type_binding(&type_bindings, pi.name);
			} else if (pi.type_ast != nullptr && is_type_polymorphic(pi.type)) {
				Ast *rt = asm_rewrite_poly_type_ast(clone_ast(pi.type_ast, nullptr));
				pi.type = check_type(&macro_type_ctx, rt);
				if (!pi.is_imm && !check_asm_parameter_type(call_node, pi.type)) {
					state->ok = false;
					return;
				}
			}
		}
		for (AsmMacroParamInfo &po : out_params) {
			if (po.type_ast != nullptr && is_type_polymorphic(po.type)) {
				Ast *rt = asm_rewrite_poly_type_ast(clone_ast(po.type_ast, nullptr));
				po.type = check_type(&macro_type_ctx, rt);
				if (!check_asm_parameter_type(call_node, po.type)) {
					state->ok = false;
					return;
				}
			}
		}
		for_array(i, scratches) {
			Ast *rt = asm_rewrite_poly_type_ast(clone_ast(scratch_type_asts[i], nullptr));
			scratches[i].type = check_type(&macro_type_ctx, rt);
		}
	} else {
		for_array(i, scratches) {
			if (scratches[i].type == nullptr) {
				Ast *cloned_type = clone_ast(scratch_type_asts[i], nullptr);
				scratches[i].type = check_type(&macro_type_ctx, cloned_type);
			}
		}
	}

	auto check_pin_match = [&](String param_name, String want_pin, Ast *arg_ast, Entity *arg_entity, i32 arg_di) -> bool {
		if (want_pin.len == 0) {
			return true;
		}
		String want_fam = asm_register_family_name(asm_ctx, want_pin);
		if (arg_ast != nullptr && arg_ast->kind == Ast_AsmRegister) {
			String got_fam = asm_register_family_name(asm_ctx, arg_ast->AsmRegister.name.string);
			if (got_fam != want_fam) {
				error(arg_ast, "Asm macro '%.*s' parameter '%.*s' is pinned to %%%.*s, got %%%.*s",
				      LIT(macro->token.string), LIT(param_name), LIT(want_pin), LIT(arg_ast->AsmRegister.name.string));
				return false;
			}
			return true;
		}
		if (arg_entity != nullptr && arg_di >= 0) {
			String got_pin = asm_decl_resolve_pin(state->caller_ate->decls, arg_di);
			if (got_pin.len == 0 || asm_register_family_name(asm_ctx, got_pin) != want_fam) {
				error(arg_ast, "Asm macro '%.*s' parameter '%.*s' is pinned to %%%.*s; caller operand '%.*s' must be pinned to %%%.*s",
				      LIT(macro->token.string), LIT(param_name), LIT(want_pin), LIT(arg_entity->token.string), LIT(want_pin));
				return false;
			}
			return true;
		}
		error(arg_ast, "Asm macro '%.*s' parameter '%.*s' is pinned to %%%.*s; caller operand must be %%%.*s or a parameter pinned to %%%.*s",
		      LIT(macro->token.string), LIT(param_name), LIT(want_pin), LIT(want_pin), LIT(want_pin));
		return false;
	};

	// Bind input arguments (first substituting outer bindings if this is a nested macro call)
	for_array(i, in_params) {
		AsmMacroParamInfo const &pi = in_params[i];
		Ast *raw_arg = mc->args[i];
		Ast *sub_arg = mate->is_type_poly
			? sub_args[i]
			: (outer_bindings
				? asm_macro_subst_expr(raw_arg, outer_bindings, outer_label_map, outer_macro_scope, call_pos)
				: clone_ast(raw_arg, nullptr));
		if (!mate->is_type_poly && sub_arg != nullptr && sub_arg->kind != Ast_AsmRegister) {
			sub_arg->tav = {};
		}

		if (pi.is_type_param) {
			continue;
		}

		if (pi.is_imm) {
			ExactValue ev = {};
			if (mate->is_type_poly) {
				Operand op = arg_ops[i];
				if (op.mode == Addressing_Constant) {
					check_assignment(&caller_param_ctx, &op, pi.type, str_lit("asm macro immediate argument"));
					if (op.mode == Addressing_Invalid) {
						state->ok = false;
						continue;
					}
					Ast *const_ast = asm_macro_synth_const_ast(op.value, call_pos, sub_arg);
					AsmMacroBinding b = {};
					b.name = pi.name;
					b.ast = const_ast;
					b.type = pi.type;
					b.is_imm = true;
					b.has_const = true;
					b.const_val = op.value;
					array_add(&bindings, b);
					continue;
				}
			} else if (asm_eval_const_expr(sub_arg, nullptr, state->caller_ate->param_scope, &ev)) {
				Operand imm_op = {};
				imm_op.mode = Addressing_Constant;
				imm_op.type = is_type_boolean(pi.type) ? t_untyped_bool :
				              (ev.kind == ExactValue_Integer ? t_untyped_integer :
				              (ev.kind == ExactValue_Float ? t_untyped_float : t_invalid));
				imm_op.value = ev;
				imm_op.expr = sub_arg;
				check_assignment(&caller_param_ctx, &imm_op, pi.type, str_lit("asm macro immediate argument"));
				if (imm_op.mode == Addressing_Invalid) {
					state->ok = false;
					continue;
				}
				Ast *const_ast = asm_macro_synth_const_ast(ev, call_pos, sub_arg);
				AsmMacroBinding b = {};
				b.name = pi.name;
				b.ast = const_ast;
				b.type = pi.type;
				b.is_imm = true;
				b.has_const = true;
				b.const_val = ev;
				array_add(&bindings, b);
				continue;
			}
			Operand op = {};
			if (mate->is_type_poly) {
				op = arg_ops[i];
			} else {
				check_expr(&caller_param_ctx, &op, sub_arg);
			}
			if (op.mode == Addressing_Constant) {
				check_assignment(&caller_param_ctx, &op, pi.type, str_lit("asm macro immediate argument"));
				if (op.mode == Addressing_Invalid) {
					state->ok = false;
					continue;
				}
				Ast *const_ast = asm_macro_synth_const_ast(op.value, call_pos, sub_arg);
				AsmMacroBinding b = {};
				b.name = pi.name;
				b.ast = const_ast;
				b.type = pi.type;
				b.is_imm = true;
				b.has_const = true;
				b.const_val = op.value;
				array_add(&bindings, b);
			} else if (asm_expr_only_uses_const_or_poly(sub_arg, state->caller_ate->decls)) {
				if (!asm_macro_types_compatible(pi.type, op.type) &&
				    !(is_type_integer(pi.type) && is_type_integer(op.type) && core_type(pi.type) == core_type(op.type))) {
					gbString ws = type_to_string(pi.type);
					gbString gs = type_to_string(op.type);
					error(raw_arg, "Asm macro '%.*s' immediate parameter '%.*s' expects type '%s', got '%s'",
					      LIT(macro->token.string), LIT(pi.name), ws, gs);
					gb_string_free(ws);
					gb_string_free(gs);
					state->ok = false;
					continue;
				}
				Ast *bound_ast = sub_arg;
				if (bound_ast != nullptr && bound_ast->kind == Ast_ParenExpr) {
					Ast *inner = unparen_expr(bound_ast);
					if (inner != nullptr && inner->kind == Ast_Ident) {
						bound_ast = inner;
					}
				}
				AsmMacroBinding b = {};
				b.name = pi.name;
				b.ast = bound_ast;
				b.entity = (bound_ast != nullptr && bound_ast->kind == Ast_Ident) ? entity_of_node(bound_ast) : nullptr;
				b.type = pi.type;
				b.is_imm = true;
				array_add(&bindings, b);
			} else {
				error(raw_arg, "Asm macro '%.*s' immediate argument '%.*s' must be a constant or '$' immediate parameter",
				      LIT(macro->token.string), LIT(pi.name));
				state->ok = false;
			}
			continue;
		}

		// Register or pointer operand
		Operand op = {};
		if (mate->is_type_poly) {
			op = arg_ops[i];
		} else {
			check_asm_instruction_operand(asm_ctx, &caller_param_ctx, state->caller_entity, &op, sub_arg, false);
		}
		if (op.mode == Addressing_Invalid || op.type == nullptr || op.type == t_invalid) {
			state->ok = false;
			continue;
		}
		if (op.mode == Addressing_Constant) {
			error(raw_arg, "Asm macro '%.*s' parameter '%.*s' expects a register operand, got a constant",
			      LIT(macro->token.string), LIT(pi.name));
			state->ok = false;
			continue;
		}
		if (!asm_macro_types_compatible(pi.type, op.type)) {
			gbString ws = type_to_string(pi.type);
			gbString gs = type_to_string(op.type);
			error(raw_arg, "Asm macro '%.*s' parameter '%.*s' expects type '%s', got '%s'",
			      LIT(macro->token.string), LIT(pi.name), ws, gs);
			gb_string_free(ws);
			gb_string_free(gs);
			state->ok = false;
			continue;
		}
		Entity *arg_e = entity_of_node(sub_arg);
		i32 arg_di = -1;
		if (arg_e != nullptr) {
			if (AsmTemplateEntityDecl *ed = check_asm_find_decl(arg_e, state->caller_ate->decls)) {
				arg_di = ed->total_index;
			}
		}
		if (!check_pin_match(pi.name, pi.pin, sub_arg, arg_e, arg_di)) {
			state->ok = false;
			continue;
		}
		AsmMacroBinding b = {};
		b.name = pi.name;
		b.ast = sub_arg;
		b.entity = arg_e;
		b.decl_idx = arg_di;
		b.type = pi.type;
		array_add(&bindings, b);
	}

	// Bind output destinations
	for_array(i, out_params) {
		AsmMacroParamInfo const &po = out_params[i];
		Ast *raw_dst = mc->lhs[i];
		Ast *sub_dst = mate->is_type_poly
			? sub_lhs[i]
			: (outer_bindings
				? asm_macro_subst_expr(raw_dst, outer_bindings, outer_label_map, outer_macro_scope, call_pos)
				: clone_ast(raw_dst, nullptr));
		if (!mate->is_type_poly && sub_dst != nullptr && sub_dst->kind != Ast_AsmRegister) {
			sub_dst->tav = {};
		}
		Operand op = {};
		if (mate->is_type_poly) {
			op = lhs_ops[i];
		} else {
			check_asm_instruction_operand(asm_ctx, &caller_param_ctx, state->caller_entity, &op, sub_dst, false);
		}
		if (op.mode == Addressing_Invalid || op.type == nullptr || op.type == t_invalid) {
			state->ok = false;
			continue;
		}
		if (op.mode == Addressing_Constant) {
			error(raw_dst, "Asm macro '%.*s' output '%.*s' must be a writable register operand",
			      LIT(macro->token.string), LIT(po.name));
			state->ok = false;
			continue;
		}
		if (!asm_macro_types_compatible(po.type, op.type)) {
			gbString ws = type_to_string(po.type);
			gbString gs = type_to_string(op.type);
			error(raw_dst, "Asm macro '%.*s' output '%.*s' expects type '%s', got '%s'",
			      LIT(macro->token.string), LIT(po.name), ws, gs);
			gb_string_free(ws);
			gb_string_free(gs);
			state->ok = false;
			continue;
		}
		Entity *dst_e = entity_of_node(sub_dst);
		i32 dst_di = -1;
		if (dst_e != nullptr) {
			if (AsmTemplateEntityDecl *ed = check_asm_find_decl(dst_e, state->caller_ate->decls)) {
				dst_di = ed->total_index;
			}
		}
		if (!check_pin_match(po.name, po.pin, sub_dst, dst_e, dst_di)) {
			state->ok = false;
			continue;
		}
		AsmMacroBinding b = {};
		b.name = po.name;
		b.ast = sub_dst;
		b.entity = dst_e;
		b.decl_idx = dst_di;
		b.type = po.type;
		array_add(&bindings, b);
	}

	if (!state->ok) {
		return;
	}

	// Check tied parameter pairs (in -> out)
	for (AsmMacroTieInfo const &ti : ties) {
		AsmMacroBinding const *bi = asm_macro_find_binding(&bindings, ti.in_name);
		AsmMacroBinding const *bo = asm_macro_find_binding(&bindings, ti.out_name);
		if (bi == nullptr || bo == nullptr) {
			continue;
		}
		bool same = false;
		if (bi->entity != nullptr && bo->entity != nullptr) {
			if (bi->entity == bo->entity) {
				same = true;
			} else if (bi->decl_idx >= 0 && bo->decl_idx >= 0) {
				i32 ri = asm_decl_resolve_root(state->caller_ate->decls, bi->decl_idx);
				i32 ro = asm_decl_resolve_root(state->caller_ate->decls, bo->decl_idx);
				same = (ri == ro);
			}
		} else if (bi->ast != nullptr && bo->ast != nullptr &&
		           bi->ast->kind == Ast_AsmRegister && bo->ast->kind == Ast_AsmRegister) {
			same = asm_register_family_name(asm_ctx, bi->ast->AsmRegister.name.string) ==
			       asm_register_family_name(asm_ctx, bo->ast->AsmRegister.name.string);
		}
		if (!same) {
			error(call_node, "Tied asm macro parameters '%.*s' -> '%.*s' in '%.*s' require the same operand at the call site",
			      LIT(ti.in_name), LIT(ti.out_name), LIT(macro->token.string));
			state->ok = false;
			return;
		}
	}

	// Assign unique macro expansion id and freshen internal labels
	i32 macro_id = state->next_macro_id++;
	auto orig_labels = array_make<String>(heap_allocator());
	auto label_map = array_make<AsmMacroLabelMap>(heap_allocator());
	defer (array_free(&orig_labels));
	defer (array_free(&label_map));

	asm_macro_collect_labels_walk(mat->instructions, &orig_labels);
	for (String const &orig : orig_labels) {
		AsmMacroLabelMap lm = {};
		lm.orig_name = orig;
		lm.fresh_name = asm_synth_name("__asm_l", macro_id, orig);
		array_add(&label_map, lm);
	}

	// Pre-resolve macro-local `when`s into active instructions BEFORE allocating scratches,
	// so scratches used only inside dead `when` branches are never allocated!
	// First bind all scratches to placeholder identities while collecting used idents.
	auto active_raw = array_make<Ast *>(heap_allocator());
	defer (array_free(&active_raw));
	auto const_bindings = array_make<AsmConstBinding>(heap_allocator());
	defer (array_free(&const_bindings));
	for (AsmMacroBinding const &b : bindings) {
		if (b.is_imm && b.has_const) {
			AsmConstBinding cb = {};
			cb.name = b.name;
			cb.value = b.const_val;
			array_add(&const_bindings, cb);
		}
	}

	// Populate macro_eval_scope with bound type params, const immediates, and value params
	// so `when` conditions referencing V, size_of(V), type_of(a), etc. fold cleanly.
	if (macro_eval_scope != nullptr) {
		for (AsmMacroBinding const &b : bindings) {
			if (asm_scope_lookup_current(macro_eval_scope, b.name) != nullptr) {
				continue;
			}
			Token btok = make_token_ident(b.name);
			btok.pos = call_pos;
			if (b.is_imm && b.has_const && b.type != nullptr && b.type != t_invalid) {
				Entity *ce = alloc_entity_constant(macro_eval_scope, btok, b.type, b.const_val);
				ce->state = EntityState_Resolved;
				scope_insert(macro_eval_scope, ce);
			} else if (!b.is_imm && !b.is_type && b.type != nullptr && b.type != t_invalid) {
				Entity *ve = alloc_entity_param(macro_eval_scope, btok, b.type, false, true);
				ve->state = EntityState_Resolved;
				scope_insert(macro_eval_scope, ve);
			}
		}
	}

	// Helper lambda to filter dead `when` branches without expanding nested macros yet
	auto filter_when_lambda = [&](auto &&self, Slice<Ast *> const &list, Array<Ast *> *out) -> void {
		for (Ast *node : list) {
			if (node == nullptr) {
				continue;
			}
			if (node->kind == Ast_WhenStmt) {
				AstWhenStmt *ws = &node->WhenStmt;
				ExactValue cv = {};
				bool have_cv = asm_eval_const_expr(ws->cond, &const_bindings, macro_decl_scope, &cv) && cv.kind == ExactValue_Bool;
				if (!have_cv && macro_eval_scope != nullptr && !asm_cond_has_unbound_imm(ws->cond, &bindings)) {
					CheckerContext eval_ctx = *ctx;
					eval_ctx.scope = macro_eval_scope;
					eval_ctx.decl = md;
					eval_ctx.allow_polymorphic_types = false;
					Ast *cond_clone = clone_ast(ws->cond, nullptr);
					cond_clone->tav = {};
					Operand op = {};
					check_expr(&eval_ctx, &op, cond_clone);
					if (op.mode == Addressing_Constant && op.value.kind == ExactValue_Bool) {
						cv = op.value;
						have_cv = true;
					}
				}
				if (have_cv) {
					if (cv.value_bool) {
						if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
							self(self, ws->body->BlockStmt.stmts, out);
						}
					} else if (ws->else_stmt != nullptr) {
						if (ws->else_stmt->kind == Ast_BlockStmt) {
							self(self, ws->else_stmt->BlockStmt.stmts, out);
						} else if (ws->else_stmt->kind == Ast_WhenStmt) {
							Ast *arr[1] = {ws->else_stmt};
							self(self, asm_slice_one(arr), out);
						}
					}
					continue;
				}
			}
			array_add(out, node);
		}
	};
	filter_when_lambda(filter_when_lambda, mat->instructions, &active_raw);

	// Add bound type parameters as freshened `__asm_t<id>_<name>` aliases in caller's param_scope
	// so preserved dynamic `when` conditions referencing V (e.g. `size_of(V) == 8 && ROUND`) resolve
	// cleanly in the caller's scope without name collisions.
	if (macro_eval_scope != nullptr) {
		for (AsmTypeBinding const &tb : type_bindings) {
			String fresh_tname = asm_synth_name("__asm_t", macro_id, tb.name);
			Token ttok = make_token_ident(fresh_tname);
			ttok.pos = call_pos;
			Entity *te = alloc_entity_type_name(state->caller_ate->param_scope, ttok, tb.type);
			te->TypeName.is_type_alias = true;
			te->state = EntityState_Resolved;
			te->flags |= EntityFlag_Used;
			scope_insert(state->caller_ate->param_scope, te);

			AsmMacroBinding b = {};
			b.name = tb.name;
			b.ast = asm_macro_synth_ident(te, call_pos, fresh_tname);
			b.entity = te;
			b.decl_idx = -1;
			b.type = tb.type;
			b.is_type = true;
			array_add(&bindings, b);
		}
	}

	StringSet used_idents = {};
	string_set_init(&used_idents);
	defer (string_set_destroy(&used_idents));
	for (Ast *n : active_raw) {
		asm_macro_collect_used_idents(n, &used_idents);
	}
	// Keep source scratches referenced by any used width-view
	bool changed = true;
	while (changed) {
		changed = false;
		for (AsmMacroScratchInfo const &si : scratches) {
			if (si.view_of.len != 0 && string_set_exists(&used_idents, si.name)) {
				if (!string_set_exists(&used_idents, si.view_of)) {
					string_set_update(&used_idents, si.view_of);
					changed = true;
				}
			}
		}
	}

	// Allocate fresh caller scratch decls (non-views first, then views)
	for (AsmMacroScratchInfo const &si : scratches) {
		if (si.view_of.len != 0 || !string_set_exists(&used_idents, si.name)) {
			continue;
		}
		if (si.type == nullptr || si.type == t_invalid || !is_valid_asm_parameter_type(si.type)) {
			error(call_node, "Asm macro '%.*s' scratch '%.*s' has an invalid type",
			      LIT(macro->token.string), LIT(si.name));
			state->ok = false;
			return;
		}
		String fresh_name = asm_synth_name("__asm_m", macro_id, si.name);
		Token tok = make_token_ident(fresh_name);
		tok.pos = call_pos;
		Entity *se = alloc_entity_param(state->caller_ate->param_scope, tok, si.type, false, true);
		se->flags |= EntityFlag_Used;
		scope_insert(state->caller_ate->param_scope, se);

		AsmTemplateEntityDecl ed = asm_template_entity_decl_default(se);
		ed.param_group = AsmTemplateEntityDeclParamGroup_Scratch;
		ed.total_index = cast(i32)state->caller_ate->decls.count;
		ed.pin = si.pin;
		ed.pin_flag = si.pin_flag;
		if (check_asm_reg_class_from_type(si.type) != AsmRegClass_Unknown) {
			ed.kind = AsmTemplateEntityDecl_Register;
		}
		array_add(&state->caller_ate->decls, ed);

		AsmMacroBinding b = {};
		b.name = si.name;
		b.ast = asm_macro_synth_ident(se, call_pos, fresh_name);
		b.entity = se;
		b.decl_idx = ed.total_index;
		b.type = si.type;
		array_add(&bindings, b);
	}

	for (AsmMacroScratchInfo const &si : scratches) {
		if (si.view_of.len == 0 || !string_set_exists(&used_idents, si.name)) {
			continue;
		}
		AsmMacroBinding const *src_b = asm_macro_find_binding(&bindings, si.view_of);
		if (src_b == nullptr || src_b->decl_idx < 0) {
			error(call_node, "Width-view '%.*s' in asm macro '%.*s' requires a named register operand for '%.*s'",
			      LIT(si.name), LIT(macro->token.string), LIT(si.view_of));
			state->ok = false;
			return;
		}
		i32 root_idx = asm_decl_resolve_root(state->caller_ate->decls, src_b->decl_idx);
		AsmTemplateEntityDecl const &root_decl = state->caller_ate->decls[root_idx];
		i32 view_w = check_asm_operand_bit_width(si.type);
		i32 src_w  = check_asm_operand_bit_width(root_decl.entity->type);
		if (view_w <= 0 || view_w > src_w) {
			error(call_node, "Width-view '%.*s' (%d-bit) in asm macro '%.*s' cannot be wider than '%.*s' (%d-bit)",
			      LIT(si.name), cast(int)view_w, LIT(macro->token.string), LIT(si.view_of), cast(int)src_w);
			state->ok = false;
			return;
		}
		String fresh_name = asm_synth_name("__asm_m", macro_id, si.name);
		Token tok = make_token_ident(fresh_name);
		tok.pos = call_pos;
		Entity *ve = alloc_entity_param(state->caller_ate->param_scope, tok, si.type, false, true);
		ve->flags |= EntityFlag_Used;
		scope_insert(state->caller_ate->param_scope, ve);

		AsmTemplateEntityDecl ed = asm_template_entity_decl_default(ve);
		ed.param_group = AsmTemplateEntityDeclParamGroup_Scratch;
		ed.total_index = cast(i32)state->caller_ate->decls.count;
		ed.kind = AsmTemplateEntityDecl_Register;
		ed.view_of = root_idx;
		ed.view_bits = view_w;
		array_add(&state->caller_ate->decls, ed);

		AsmMacroBinding b = {};
		b.name = si.name;
		b.ast = asm_macro_synth_ident(ve, call_pos, fresh_name);
		b.entity = ve;
		b.decl_idx = ed.total_index;
		b.type = si.type;
		array_add(&bindings, b);
	}

	// Merge clobbers and flags from immutable mat->clobbers
	for (Ast *cl_node : mat->clobbers) {
		if (cl_node == nullptr || cl_node->kind != Ast_AsmClobber) {
			continue;
		}
		AstAsmClobber *cl = &cl_node->AsmClobber;
		if (cl->value == nullptr) {
			if (cl->name.string == "volatile") {
				state->caller_ate->is_volatile = true;
			} else if (cl->name.string == "align_stack") {
				state->caller_ate->is_align_stack = true;
			}
			continue;
		}
		if (cl->name.string == "clobber") {
			if (cl->value->kind == Ast_AsmRegister) {
				String reg = cl->value->AsmRegister.name.string;
				if (reg == "flags") {
					state->caller_ate->clobber_flags = true;
				} else {
					Operand tmp_op = {};
					if (check_register(asm_ctx, &tmp_op, &cl->value->AsmRegister)) {
						string_set_update(&state->caller_ate->clobber_registers_set, reg);
					}
				}
			} else if (cl->value->kind == Ast_Ident) {
				if (cl->value->Ident.token.string == "flags") {
					state->caller_ate->clobber_flags = true;
				} else if (cl->value->Ident.token.string == "memory") {
					state->caller_ate->explicit_clobber_memory = true;
					state->caller_ate->clobber_memory = true;
				}
			}
		} else if (cl->name.string == "reads" && cl->value->kind == Ast_Ident &&
		           cl->value->Ident.token.string == "memory") {
			if (state->caller_ate->pure_annotated) {
				error(cl->token, "'asm' template marked #pure cannot expand macro with '#reads memory'");
				state->caller_ate->clobber_memory = true;
			} else if (state->caller_ate->explicit_clobber_memory || state->caller_ate->scoped_memory) {
				state->caller_ate->mem_clobber_fallback = true;
			} else {
				state->caller_ate->reads_memory = true;
			}
		}
	}
	asm_normalize_register_names(asm_ctx, &state->caller_ate->clobber_registers_set);

	// Recursively expand the macro body inline into dst_list
	array_add(&state->call_stack, macro);
	asm_expand_instructions_list(
		asm_ctx, ctx, state,
		slice_from_array(active_raw), dst_list,
		&bindings, &label_map, macro_decl_scope, call_pos);
	array_pop(&state->call_stack);
}

template <typename AsmCtx>
gb_internal void asm_expand_instructions_list(
	AsmCtx *asm_ctx,
	CheckerContext *ctx,
	AsmExpandState *state,
	Slice<Ast *> const &src_list,
	Array<Ast *> *dst_list,
	Array<AsmMacroBinding> const *bindings,
	Array<AsmMacroLabelMap> const *label_map,
	Scope *macro_outer_scope,
	TokenPos call_pos
) {
	CheckerContext param_ctx = *ctx;
	param_ctx.scope = state->caller_ate->param_scope;

	for (Ast *node : src_list) {
		if (node == nullptr) {
			continue;
		}
		if (node->kind == Ast_WhenStmt) {
			AstWhenStmt *ws = &node->WhenStmt;
			Ast *cond = bindings
				? asm_macro_subst_expr(ws->cond, bindings, label_map, macro_outer_scope, call_pos)
				: clone_ast(ws->cond, nullptr);
			cond->tav = {};

			ExactValue cv = {};
			bool have_const = false;
			if (asm_eval_const_expr(cond, nullptr, state->caller_ate->param_scope, &cv) && cv.kind == ExactValue_Bool) {
				have_const = true;
			} else {
				Operand op = {};
				check_expr(&param_ctx, &op, cond);
				if (op.mode == Addressing_Constant && is_type_boolean(op.type)) {
					cv = op.value;
					have_const = true;
				} else if (op.mode != Addressing_Invalid && is_type_boolean(op.type) &&
				           asm_expr_only_uses_const_or_poly(cond, state->caller_ate->decls)) {
					// Depends on caller's `$` immediate parameter: preserve Ast_WhenStmt
					// and expand both branches recursively.
					state->has_dynamic_when = true;
					Array<Ast *> then_stmts = {};
					then_stmts.allocator = heap_allocator();
					if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
						asm_expand_instructions_list(asm_ctx, ctx, state, ws->body->BlockStmt.stmts, &then_stmts,
						                             bindings, label_map, macro_outer_scope, call_pos);
					}
					Token open_tok = ws->body ? ws->body->BlockStmt.open : ws->token;
					Token close_tok = ws->body ? ws->body->BlockStmt.close : ws->token;
					Ast *new_body = ast_block_stmt(nullptr, 0, then_stmts, open_tok, close_tok);

					Ast *new_else = nullptr;
					if (ws->else_stmt != nullptr) {
						Array<Ast *> else_stmts = {};
						else_stmts.allocator = heap_allocator();
						if (ws->else_stmt->kind == Ast_BlockStmt) {
							asm_expand_instructions_list(asm_ctx, ctx, state, ws->else_stmt->BlockStmt.stmts, &else_stmts,
							                             bindings, label_map, macro_outer_scope, call_pos);
							new_else = ast_block_stmt(nullptr, 0, else_stmts,
							                          ws->else_stmt->BlockStmt.open, ws->else_stmt->BlockStmt.close);
						} else if (ws->else_stmt->kind == Ast_WhenStmt) {
							Ast *arr[1] = {ws->else_stmt};
							asm_expand_instructions_list(asm_ctx, ctx, state, asm_slice_one(arr), &else_stmts,
							                             bindings, label_map, macro_outer_scope, call_pos);
							if (else_stmts.count == 1 && else_stmts[0]->kind == Ast_WhenStmt) {
								new_else = else_stmts[0];
							} else {
								new_else = ast_block_stmt(nullptr, 0, else_stmts, ws->token, ws->token);
							}
						}
					}
					array_add(dst_list, ast_when_stmt(nullptr, ws->token, cond, new_body, new_else));
					continue;
				} else {
					if (op.mode != Addressing_Invalid) {
						error(ws->cond, "Non-constant boolean 'when' condition in asm template");
					}
					state->ok = false;
					continue;
				}
			}

			if (have_const) {
				if (cv.value_bool) {
					if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
						asm_expand_instructions_list(asm_ctx, ctx, state, ws->body->BlockStmt.stmts, dst_list,
						                             bindings, label_map, macro_outer_scope, call_pos);
					}
				} else if (ws->else_stmt != nullptr) {
					if (ws->else_stmt->kind == Ast_BlockStmt) {
						asm_expand_instructions_list(asm_ctx, ctx, state, ws->else_stmt->BlockStmt.stmts, dst_list,
						                             bindings, label_map, macro_outer_scope, call_pos);
					} else if (ws->else_stmt->kind == Ast_WhenStmt) {
						Ast *arr[1] = {ws->else_stmt};
						asm_expand_instructions_list(asm_ctx, ctx, state, asm_slice_one(arr), dst_list,
						                             bindings, label_map, macro_outer_scope, call_pos);
					}
				}
			}
			continue;
		}

		if (node->kind == Ast_AsmMacroCall) {
			asm_expand_macro_call(asm_ctx, ctx, state, node, dst_list, bindings, label_map, macro_outer_scope, call_pos);
			continue;
		}

		if (bindings == nullptr && label_map == nullptr) {
			array_add(dst_list, node);
			continue;
		}

		switch (node->kind) {
		case Ast_AsmLabelDecl:
			array_add(dst_list, asm_macro_subst_expr(node, bindings, label_map, macro_outer_scope, call_pos));
			break;
		case Ast_AsmInstruction: {
			Ast *cloned = clone_ast(node, nullptr);
			cloned->AsmInstruction.facts = nullptr;
			cloned->AsmInstruction.valid_form_index = -1;
			for_array(oi, cloned->AsmInstruction.operands) {
				cloned->AsmInstruction.operands[oi] = asm_macro_subst_expr(
					cloned->AsmInstruction.operands[oi], bindings, label_map, macro_outer_scope, call_pos);
			}
			array_add(dst_list, cloned);
			break;
		}
		case Ast_AsmDirective: {
			Ast *cloned = clone_ast(node, nullptr);
			for_array(oi, cloned->AsmDirective.operands) {
				cloned->AsmDirective.operands[oi] = asm_macro_subst_expr(
					cloned->AsmDirective.operands[oi], bindings, label_map, macro_outer_scope, call_pos);
			}
			array_add(dst_list, cloned);
			break;
		}
		default:
			array_add(dst_list, clone_ast(node, nullptr));
			break;
		}
	}
}

gb_internal void asm_collect_labels_recursive(CheckerContext *ctx, Scope *scope, Slice<Ast *> const &list, bool allow_branch_scopes, PtrMap<Ast *, Scope *> *when_scopes) {
	for (Ast *instruction_ : list) {
		if (instruction_ == nullptr) {
			continue;
		}
		if (instruction_->kind == Ast_WhenStmt) {
			AstWhenStmt *ws = &instruction_->WhenStmt;
			if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
				Scope *then_scope = allow_branch_scopes ? create_scope(ctx->info, scope) : scope;
				if (allow_branch_scopes && when_scopes != nullptr) {
					map_set(when_scopes, ws->body, then_scope);
				}
				asm_collect_labels_recursive(ctx, then_scope, ws->body->BlockStmt.stmts, allow_branch_scopes, when_scopes);
			}
			if (ws->else_stmt != nullptr) {
				Scope *else_scope = allow_branch_scopes ? create_scope(ctx->info, scope) : scope;
				if (allow_branch_scopes && when_scopes != nullptr) {
					map_set(when_scopes, ws->else_stmt, else_scope);
				}
				if (ws->else_stmt->kind == Ast_BlockStmt) {
					asm_collect_labels_recursive(ctx, else_scope, ws->else_stmt->BlockStmt.stmts, allow_branch_scopes, when_scopes);
				} else if (ws->else_stmt->kind == Ast_WhenStmt) {
					Ast *arr[1] = {ws->else_stmt};
					asm_collect_labels_recursive(ctx, else_scope, asm_slice_one(arr), allow_branch_scopes, when_scopes);
				}
			}
			continue;
		}
		if (instruction_->kind == Ast_AsmLabelDecl) {
			ast_node(label, AsmLabelDecl, instruction_);
			GB_ASSERT(label->name->kind == Ast_Ident);
			Ast *name = label->name;
			if (is_blank_ident(name)) {
				error(name, "Asm label definition cannot be '_'");
				continue;
			}
			Entity *label_entity = alloc_entity_label(scope, name->Ident.token, nullptr, instruction_, nullptr);
			Entity *found = scope_insert(scope, label_entity);
			if (found != nullptr) {
				TokenPos pos = found->token.pos;
				error(name,
				      "Redeclaration of the label '%.*s' in this scope\n"
				      "\tat %s",
				      LIT(name->Ident.token.string), token_pos_to_string(pos));
				continue;
			}
			name->Ident.entity = label_entity;
		}
	}
}

template <typename AsmCtx>
gb_internal void asm_check_instructions_recursive(
	AsmCtx *asm_ctx,
	CheckerContext *ctx,
	Entity *entity,
	Slice<Ast *> const &list,
	AsmCfg *cfg,
	Array<Operand> *operands,
	bool *all_instructions_good,
	PtrMap<Ast *, Scope *> *when_scopes
) {
	u8 previous_prefix = 0;
	Ast *previous_prefix_instr = nullptr; // for a good error location

	for (Ast *instruction_ : list) {
		if (instruction_ == nullptr) {
			continue;
		}
		switch (instruction_->kind) {
		case_ast_node(ws, WhenStmt, instruction_);
			if (previous_prefix != 0) {
				error(previous_prefix_instr, "A prefix must be immediately followed by an instruction, but a 'when' block was found");
				previous_prefix = 0;
				previous_prefix_instr = nullptr;
			}
			if (ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
				Scope *saved_ls = entity->AsmTemplate->label_scope;
				if (when_scopes != nullptr) {
					if (Scope **bs = map_get(when_scopes, ws->body)) {
						entity->AsmTemplate->label_scope = *bs;
					}
				}
				asm_check_instructions_recursive(asm_ctx, ctx, entity, ws->body->BlockStmt.stmts, cfg, operands, all_instructions_good, when_scopes);
				entity->AsmTemplate->label_scope = saved_ls;
			}
			if (ws->else_stmt != nullptr) {
				Scope *saved_ls = entity->AsmTemplate->label_scope;
				if (when_scopes != nullptr) {
					if (Scope **bs = map_get(when_scopes, ws->else_stmt)) {
						entity->AsmTemplate->label_scope = *bs;
					}
				}
				if (ws->else_stmt->kind == Ast_BlockStmt) {
					asm_check_instructions_recursive(asm_ctx, ctx, entity, ws->else_stmt->BlockStmt.stmts, cfg, operands, all_instructions_good, when_scopes);
				} else if (ws->else_stmt->kind == Ast_WhenStmt) {
					Ast *arr[1] = {ws->else_stmt};
					asm_check_instructions_recursive(asm_ctx, ctx, entity, asm_slice_one(arr), cfg, operands, all_instructions_good, when_scopes);
				}
				entity->AsmTemplate->label_scope = saved_ls;
			}
		case_end;

		case_ast_node(instr, AsmInstruction, instruction_);
			GB_ASSERT(instr->name->kind == Ast_Ident);

			u16 mnemonic     = 0;
			u8  suffix_flags = 0;
			CheckMnemomicResult res = check_mnemonic_name(asm_ctx, instr, &mnemonic, &suffix_flags);

			array_clear(operands);
			for (Ast *expr : instr->operands) {
				Operand operand = {};
				check_asm_instruction_operand(asm_ctx, ctx, entity, &operand, expr, /*allow_memory_operands*/true);
				array_add(operands, operand);
			}

			if (res == CheckMnemomic_Prefix) {
				if (instr->operands.count != 0) {
					error(instr->name, "A prefix must not have any operands, and be separate from the instruction it is prefixing");
				}
				if (previous_prefix != 0) {
					error(instr->name, "A prefix cannot immediately follow another prefix");
				}
				previous_prefix = cast(u8)mnemonic;
				previous_prefix_instr = instruction_;
				break;
			}

			instr->suffix_flags = suffix_flags;
			switch (res) {
			case CheckMnemomic_Mnemonic:
				*all_instructions_good &= check_mnemonic(asm_ctx, ctx, entity, instr, mnemonic, 0, slice_from_array(*operands),
				                                         previous_prefix, previous_prefix_instr,
				                                         cfg);
				break;
			case CheckMnemomic_PseudoMnemonic: {
				u16 target_mnemonic = cast(u16)asm_ctx->pseudo_alias(mnemonic).target;
				*all_instructions_good &= check_mnemonic(asm_ctx, ctx, entity, instr, target_mnemonic, mnemonic, slice_from_array(*operands),
				                                         previous_prefix, previous_prefix_instr,
				                                         cfg);
				break;
			}
			case CheckMnemomic_PseudoMacroMnemonic:
				*all_instructions_good &= check_pseudo_macro_mnemonic(asm_ctx, entity, instr, slice_from_array(*operands));
				break;
			}
			cfg->saw_any_instructions |= res != CheckMnemomic_Invalid;

			// NOTE(bill): an invalid mnemonic was already reported, and a pending prefix now has no target
			previous_prefix = 0;
			previous_prefix_instr = nullptr;
		case_end;

		case_ast_node(label, AsmLabelDecl, instruction_);
			if (previous_prefix != 0) {
				error(previous_prefix_instr, "A prefix must be immediately followed by an instruction, but a label declaration was found");
				previous_prefix = 0;
				previous_prefix_instr = nullptr;
			}
		case_end;

		case_ast_node(dir, AsmDirective, instruction_);
			String name     = dir->name.string;
			bool   is_byte  = name == "byte";
			bool   is_align = name == "align";
			if (!is_byte && !is_align && name != "skip" && name != "nop") {
				error(dir->name, "Unknown asm directive: #%.*s", LIT(name));
				break;
			}
			if (is_byte && dir->operands.count == 0) {
				error(dir->name, "Expected 1 or more integers for the asm directive #%.*s", LIT(name));
				break;
			}
			if (!is_byte && dir->operands.count != 1) {
				error(dir->name, "Expected 1 integer for the asm directive #%.*s", LIT(name));
				break;
			}

			array_clear(operands);
			for (Ast *expr : dir->operands) {
				Operand operand = {};
				check_asm_instruction_operand(asm_ctx, ctx, entity, &operand, expr, /*allow_memory_operands*/true);
				array_add(operands, operand);
			}

			char const *expected = is_byte ? "an integer" : is_align ? "a power-of-two integer" : "an integer >0";
			for (auto &op : *operands) {
				ExactValue ev = exact_value_to_integer(op.value);
				if (op.mode != Addressing_Constant || (!is_byte && ev.kind != ExactValue_Integer)) {
					error(op.expr, "Expected %s for the asm directive #%.*s", expected, LIT(name));
					continue;
				}
				if (is_byte) {
					check_assignment(ctx, &op, t_u8, str_lit("asm '#byte' directive"));
					continue;
				}
				i64 iv = exact_value_to_i64(ev);
				if (iv < 0 || (is_align && !is_power_of_two(iv))) {
					error(op.expr, "Expected %s for the asm directive #%.*s, got %lld", expected, LIT(name), cast(long long)iv);
				}
			}
		case_end;

		default:
			error(instruction_, "Unexpected instruction in asm template");
			break;
		}
	}
	if (previous_prefix != 0) {
		error(previous_prefix_instr, "A prefix must be immediately followed by an instruction, but the template ended");
	}
}

struct AsmWhenCondFact {
	gbString key;
	bool     val;
};

struct AsmWhenVarBound {
	gbString var_key;
	bool     has_lo;
	bool     has_hi;
	i64      lo;
	i64      hi;
	Array<i64> neqs;
};

struct AsmWhenPathState {
	Array<AsmWhenCondFact> facts;
	Array<AsmWhenVarBound> bounds;
};

gb_internal void asm_when_append_key(gbString *out, Ast *expr) {
	expr = unparen_expr(expr);
	if (expr == nullptr) {
		*out = gb_string_appendc(*out, "N");
		return;
	}
	switch (expr->kind) {
	case Ast_Ident:
		*out = gb_string_append_fmt(*out, "I:%.*s", LIT(expr->Ident.token.string));
		return;
	case Ast_BasicLit:
		*out = gb_string_append_fmt(*out, "L:%.*s", LIT(expr->BasicLit.token.string));
		return;
	case Ast_UnaryExpr:
		*out = gb_string_append_fmt(*out, "U:%d(", cast(int)expr->UnaryExpr.op.kind);
		asm_when_append_key(out, expr->UnaryExpr.expr);
		*out = gb_string_appendc(*out, ")");
		return;
	case Ast_BinaryExpr:
		*out = gb_string_append_fmt(*out, "B:%d(", cast(int)expr->BinaryExpr.op.kind);
		asm_when_append_key(out, expr->BinaryExpr.left);
		*out = gb_string_appendc(*out, ",");
		asm_when_append_key(out, expr->BinaryExpr.right);
		*out = gb_string_appendc(*out, ")");
		return;
	default:
		*out = gb_string_append_fmt(*out, "P:%p", cast(void *)expr);
		return;
	}
}

gb_internal gbString asm_when_make_key(Ast *expr) {
	gbString s = gb_string_make_reserve(heap_allocator(), 32);
	asm_when_append_key(&s, expr);
	return s;
}

gb_internal bool asm_when_extract_i64(Ast *expr, i64 *out_val) {
	expr = unparen_expr(expr);
	if (expr == nullptr) {
		return false;
	}
	bool neg = false;
	if (expr->kind == Ast_UnaryExpr && expr->UnaryExpr.op.kind == Token_Sub) {
		neg = true;
		expr = unparen_expr(expr->UnaryExpr.expr);
	} else if (expr->kind == Ast_UnaryExpr && expr->UnaryExpr.op.kind == Token_Add) {
		expr = unparen_expr(expr->UnaryExpr.expr);
	}
	if (expr != nullptr && expr->tav.mode == Addressing_Constant && expr->tav.value().kind == ExactValue_Integer) {
		i64 v = exact_value_to_i64(exact_value_to_integer(expr->tav.value()));
		if (neg && v != INT64_MIN) {
			v = -v;
		} else if (neg) {
			return false;
		}
		*out_val = v;
		return true;
	}
	if (expr == nullptr || expr->kind != Ast_BasicLit || expr->BasicLit.token.kind != Token_Integer) {
		return false;
	}
	String s = expr->BasicLit.token.string;
	if (s.len == 0) {
		return false;
	}
	u64 mag = 0;
	u64 base = 10;
	isize start = 0;
	if (s.len >= 2 && s.text[0] == '0') {
		if (s.text[1] == 'x' || s.text[1] == 'X') { base = 16; start = 2; }
		else if (s.text[1] == 'b' || s.text[1] == 'B') { base = 2; start = 2; }
		else if (s.text[1] == 'o' || s.text[1] == 'O') { base = 8; start = 2; }
	}
	bool any = false;
	for (isize i = start; i < s.len; i++) {
		char c = cast(char)s.text[i];
		if (c == '_') { continue; }
		u64 digit = 0;
		if (c >= '0' && c <= '9') { digit = cast(u64)(c - '0'); }
		else if (c >= 'a' && c <= 'f') { digit = cast(u64)(c - 'a' + 10); }
		else if (c >= 'A' && c <= 'F') { digit = cast(u64)(c - 'A' + 10); }
		else { return false; }
		if (digit >= base) { return false; }
		if (mag > (UINT64_MAX - digit) / base) { return false; }
		mag = mag * base + digit;
		any = true;
	}
	if (!any) {
		return false;
	}
	if (neg) {
		if (mag > cast(u64)INT64_MAX + 1ull) { return false; }
		if (mag == cast(u64)INT64_MAX + 1ull) { *out_val = INT64_MIN; return true; }
		*out_val = -cast(i64)mag;
		return true;
	}
	if (mag > cast(u64)INT64_MAX) { return false; }
	*out_val = cast(i64)mag;
	return true;
}

gb_internal AsmWhenVarBound *asm_when_find_or_add_bound(AsmWhenPathState *state, gbString var_key) {
	for_array(i, state->bounds) {
		if (gb_strcmp(state->bounds[i].var_key, var_key) == 0) {
			return &state->bounds[i];
		}
	}
	AsmWhenVarBound b = {};
	b.var_key = gb_string_duplicate(heap_allocator(), var_key);
	b.neqs.allocator = heap_allocator();
	array_add(&state->bounds, b);
	return &state->bounds[state->bounds.count - 1];
}

gb_internal bool asm_when_bound_shrink_and_check(AsmWhenVarBound *b) {
	if (b->has_lo && b->has_hi) {
		if (b->lo > b->hi) {
			return false;
		}
		bool changed = true;
		while (changed) {
			changed = false;
			for_array(i, b->neqs) {
				i64 neq = b->neqs[i];
				if (b->lo == neq) {
					if (b->lo == INT64_MAX) { return false; }
					b->lo++;
					changed = true;
				}
				if (b->hi == neq) {
					if (b->hi == INT64_MIN) { return false; }
					b->hi--;
					changed = true;
				}
			}
			if (b->lo > b->hi) {
				return false;
			}
		}
	}
	return true;
}

gb_internal bool asm_when_assume_cmp(AsmWhenPathState *state, TokenKind op, Ast *lhs, Ast *rhs, bool want) {
	i64 rhs_val = 0;
	Ast *var_ast = nullptr;
	TokenKind cmp_op = op;
	if (asm_when_extract_i64(rhs, &rhs_val)) {
		var_ast = unparen_expr(lhs);
	} else if (asm_when_extract_i64(lhs, &rhs_val)) {
		var_ast = unparen_expr(rhs);
		switch (op) {
		case Token_Lt:   cmp_op = Token_Gt;   break;
		case Token_LtEq: cmp_op = Token_GtEq; break;
		case Token_Gt:   cmp_op = Token_Lt;   break;
		case Token_GtEq: cmp_op = Token_LtEq; break;
		default: break;
		}
	} else {
		return true;
	}
	if (!want) {
		switch (cmp_op) {
		case Token_CmpEq: cmp_op = Token_NotEq; break;
		case Token_NotEq: cmp_op = Token_CmpEq; break;
		case Token_Lt:    cmp_op = Token_GtEq;  break;
		case Token_LtEq:  cmp_op = Token_Gt;    break;
		case Token_Gt:    cmp_op = Token_LtEq;  break;
		case Token_GtEq:  cmp_op = Token_Lt;    break;
		default: return true;
		}
	}

	gbString var_key = asm_when_make_key(var_ast);
	defer (gb_string_free(var_key));
	AsmWhenVarBound *b = asm_when_find_or_add_bound(state, var_key);

	switch (cmp_op) {
	case Token_CmpEq:
		if (b->has_lo && rhs_val < b->lo) { return false; }
		if (b->has_hi && rhs_val > b->hi) { return false; }
		for_array(i, b->neqs) {
			if (b->neqs[i] == rhs_val) { return false; }
		}
		b->has_lo = true; b->lo = rhs_val;
		b->has_hi = true; b->hi = rhs_val;
		break;
	case Token_NotEq:
		for_array(i, b->neqs) {
			if (b->neqs[i] == rhs_val) { return true; }
		}
		array_add(&b->neqs, rhs_val);
		break;
	case Token_Lt:
		if (rhs_val == INT64_MIN) { return false; }
		rhs_val -= 1;
		if (!b->has_hi || rhs_val < b->hi) { b->has_hi = true; b->hi = rhs_val; }
		break;
	case Token_LtEq:
		if (!b->has_hi || rhs_val < b->hi) { b->has_hi = true; b->hi = rhs_val; }
		break;
	case Token_Gt:
		if (rhs_val == INT64_MAX) { return false; }
		rhs_val += 1;
		if (!b->has_lo || rhs_val > b->lo) { b->has_lo = true; b->lo = rhs_val; }
		break;
	case Token_GtEq:
		if (!b->has_lo || rhs_val > b->lo) { b->has_lo = true; b->lo = rhs_val; }
		break;
	default:
		return true;
	}
	return asm_when_bound_shrink_and_check(b);
}

gb_internal bool asm_when_assume(AsmWhenPathState *state, Ast *cond, bool want) {
	cond = unparen_expr(cond);
	if (cond == nullptr) {
		return true;
	}
	if (cond->kind == Ast_UnaryExpr && cond->UnaryExpr.op.kind == Token_Not) {
		return asm_when_assume(state, cond->UnaryExpr.expr, !want);
	}
	if (cond->kind == Ast_BinaryExpr) {
		TokenKind op = cond->BinaryExpr.op.kind;
		if (want && op == Token_CmpAnd) {
			return asm_when_assume(state, cond->BinaryExpr.left, true) &&
			       asm_when_assume(state, cond->BinaryExpr.right, true);
		}
		if (!want && op == Token_CmpOr) {
			return asm_when_assume(state, cond->BinaryExpr.left, false) &&
			       asm_when_assume(state, cond->BinaryExpr.right, false);
		}
		if (op == Token_CmpEq || op == Token_NotEq ||
		    op == Token_Lt || op == Token_LtEq ||
		    op == Token_Gt || op == Token_GtEq) {
			if (!asm_when_assume_cmp(state, op, cond->BinaryExpr.left, cond->BinaryExpr.right, want)) {
				return false;
			}
		}
	}
	gbString key = asm_when_make_key(cond);
	for_array(i, state->facts) {
		if (gb_strcmp(state->facts[i].key, key) == 0) {
			bool match = (state->facts[i].val == want);
			gb_string_free(key);
			return match;
		}
	}
	AsmWhenCondFact fact = {};
	fact.key = key;
	fact.val = want;
	array_add(&state->facts, fact);
	return true;
}

gb_internal AsmWhenPathState asm_when_state_clone(AsmWhenPathState const *src) {
	AsmWhenPathState dst = {};
	dst.facts.allocator = heap_allocator();
	dst.bounds.allocator = heap_allocator();
	for_array(i, src->facts) {
		AsmWhenCondFact f = {};
		f.key = gb_string_duplicate(heap_allocator(), src->facts[i].key);
		f.val = src->facts[i].val;
		array_add(&dst.facts, f);
	}
	for_array(i, src->bounds) {
		AsmWhenVarBound b = {};
		b.var_key = gb_string_duplicate(heap_allocator(), src->bounds[i].var_key);
		b.has_lo  = src->bounds[i].has_lo;
		b.has_hi  = src->bounds[i].has_hi;
		b.lo      = src->bounds[i].lo;
		b.hi      = src->bounds[i].hi;
		b.neqs.allocator = heap_allocator();
		for_array(j, src->bounds[i].neqs) {
			array_add(&b.neqs, src->bounds[i].neqs[j]);
		}
		array_add(&dst.bounds, b);
	}
	return dst;
}

gb_internal void asm_when_state_destroy(AsmWhenPathState *state) {
	for_array(i, state->facts) {
		gb_string_free(state->facts[i].key);
	}
	array_free(&state->facts);
	for_array(i, state->bounds) {
		gb_string_free(state->bounds[i].var_key);
		array_free(&state->bounds[i].neqs);
	}
	array_free(&state->bounds);
}

gb_internal void asm_enumerate_when_paths_impl(Slice<Ast *> const &list, isize idx, Array<Ast *> *cur_path, Array<Slice<Ast *>> *out_paths, isize max_paths, AsmWhenPathState const *state, bool *out_truncated) {
	if (out_paths->count >= max_paths) {
		if (out_truncated != nullptr) {
			*out_truncated = true;
		}
		return;
	}
	for (isize i = idx; i < list.count; i++) {
		Ast *node = list[i];
		if (node == nullptr) {
			continue;
		}
		if (node->kind == Ast_WhenStmt) {
			isize saved_len = cur_path->count;
			AstWhenStmt *ws = &node->WhenStmt;
			// True branch
			AsmWhenPathState true_state = asm_when_state_clone(state);
			bool true_ok = asm_when_assume(&true_state, ws->cond, true);
			if (true_ok && ws->body != nullptr && ws->body->kind == Ast_BlockStmt) {
				auto merged = array_make<Ast *>(heap_allocator());
				for (Ast *s : ws->body->BlockStmt.stmts) array_add(&merged, s);
				for (isize j = i + 1; j < list.count; j++) array_add(&merged, list[j]);
				asm_enumerate_when_paths_impl(slice_from_array(merged), 0, cur_path, out_paths, max_paths, &true_state, out_truncated);
				array_free(&merged);
			}
			asm_when_state_destroy(&true_state);
			cur_path->count = saved_len;
			// False branch
			AsmWhenPathState false_state = asm_when_state_clone(state);
			bool false_ok = asm_when_assume(&false_state, ws->cond, false);
			if (false_ok) {
				if (ws->else_stmt != nullptr) {
					auto merged = array_make<Ast *>(heap_allocator());
					if (ws->else_stmt->kind == Ast_BlockStmt) {
						for (Ast *s : ws->else_stmt->BlockStmt.stmts) array_add(&merged, s);
					} else if (ws->else_stmt->kind == Ast_WhenStmt) {
						array_add(&merged, ws->else_stmt);
					}
					for (isize j = i + 1; j < list.count; j++) array_add(&merged, list[j]);
					asm_enumerate_when_paths_impl(slice_from_array(merged), 0, cur_path, out_paths, max_paths, &false_state, out_truncated);
					array_free(&merged);
				} else {
					asm_enumerate_when_paths_impl(list, i + 1, cur_path, out_paths, max_paths, &false_state, out_truncated);
				}
			}
			asm_when_state_destroy(&false_state);
			cur_path->count = saved_len;
			return;
		}
		array_add(cur_path, node);
	}
	if (out_paths->count >= max_paths) {
		if (out_truncated != nullptr) {
			*out_truncated = true;
		}
		return;
	}
	Slice<Ast *> copy = slice_make<Ast *>(heap_allocator(), cur_path->count);
	for_array(k, *cur_path) {
		copy[k] = (*cur_path)[k];
	}
	array_add(out_paths, copy);
}

gb_internal void asm_enumerate_when_paths(Slice<Ast *> const &list, isize idx, Array<Ast *> *cur_path, Array<Slice<Ast *>> *out_paths, isize max_paths, bool *out_truncated=nullptr) {
	AsmWhenPathState state = {};
	state.facts.allocator = heap_allocator();
	state.bounds.allocator = heap_allocator();
	asm_enumerate_when_paths_impl(list, idx, cur_path, out_paths, max_paths, &state, out_truncated);
	asm_when_state_destroy(&state);
}

// NOTE(bill): the specification block, the clobbers, and the instructions
template <typename AsmCtx>
gb_internal void check_asm_template_body(AsmCtx *asm_ctx, CheckerContext *ctx, Entity *entity, DeclInfo *d) {
	GB_ASSERT(entity->kind == Entity_AsmTemplate);
	auto *ate = entity->AsmTemplate;

	ast_node(at, AsmTemplate, d->init_expr);

	Type *type = ate->proc_type;
	GB_ASSERT(type != nullptr && type->kind == Type_Proc);

	check_asm_specs(asm_ctx, ctx, ate->param_scope, at->specs, &ate->decls);

	auto set_once = [](bool *flag, Token name) {
		if (*flag) {
			error(name, "#%.*s has already been defined as an asm specification", LIT(name.string));
		}
		*flag = true;
	};

	bool is_pure_annotated = false;
	{ // check clobbers
		auto *clobber_registers_set  = &ate->clobber_registers_set;
		auto *preserve_registers_set = &ate->preserve_registers_set;

		for (Ast *clobber_ : at->clobbers) {
			ast_node(clobber, AsmClobber, clobber_);

			if (clobber->value == nullptr) {
				if (clobber->name.string == "volatile") {
					set_once(&ate->is_volatile, clobber->name);
				} else if (clobber->name.string == "align_stack") {
					set_once(&ate->is_align_stack, clobber->name);
				} else if (clobber->name.string == "pure") {
					set_once(&is_pure_annotated, clobber->name);
					ate->pure_annotated = true;
				} else {
					error(clobber->name, "Unknown clobber directive '#%.*s'", LIT(clobber->name.string));
				}
				continue;
			}

			if (clobber->name.string == "reads" || clobber->name.string == "writes") {
				bool is_reads = clobber->name.string == "reads";
				if (clobber->value->kind != Ast_Ident) {
					error(clobber->value, "Expected %s for a '#%.*s' specification",
					      is_reads ? "a pointer parameter or 'memory'" : "a pointer parameter",
					      LIT(clobber->name.string));
					continue;
				}
				String target_name = clobber->value->Ident.token.string;
				if (target_name == "memory") {
					if (!is_reads) {
						error(clobber->value, "'#writes memory' is not supported; use '#clobber memory' or '#writes <ptr>'");
					} else if (ate->reads_memory) {
						error(clobber->value, "#reads memory has already been defined");
					} else {
						ate->reads_memory = true;
					}
					continue;
				}
				AsmTemplateEntityDecl *ed = nullptr;
				for_array(di, ate->decls) {
					if (ate->decls[di].entity != nullptr && ate->decls[di].entity->token.string == target_name) {
						ed = &ate->decls[di];
						break;
					}
				}
				if (ed == nullptr) {
					error(clobber->value, "Undefined parameter '%.*s' for '#%.*s' specification",
					      LIT(target_name), LIT(clobber->name.string));
					continue;
				}
				Entity *param_entity = ed->entity;
				if (ed->param_group != AsmTemplateEntityDeclParamGroup_Input ||
				    ed->kind != AsmTemplateEntityDecl_Memory ||
				    is_type_proc(param_entity->type)) {
					error(clobber->value, "'#%.*s' requires a pointer input parameter, got '%.*s' of type %s",
					      LIT(clobber->name.string), LIT(target_name), type_to_string(param_entity->type));
					continue;
				}
				if (is_reads) {
					if (ed->mem_read) {
						error(clobber->value, "#reads %.*s has already been defined", LIT(target_name));
					}
					ed->mem_read = true;
				} else {
					if (ed->mem_write) {
						error(clobber->value, "#writes %.*s has already been defined", LIT(target_name));
					}
					ed->mem_write = true;
				}
				ate->scoped_memory = true;
				continue;
			}

			if (clobber->name.string != "preserve" && clobber->name.string != "clobber") {
				error(clobber->name, "Unknown clobber directive '#%.*s'", LIT(clobber->name.string));
				continue;
			}

			bool is_preserve = clobber->name.string == "preserve";
			auto *target_set = is_preserve ? preserve_registers_set : clobber_registers_set;

			switch (clobber->value->kind) {
			case_ast_node(asm_reg, AsmRegister, clobber->value)
				String reg = asm_reg->name.string;

				if (reg == "flags") {
					// `%flags` clobbers all condition flags — the preferred spelling.
					// A specific flag bit (`%flags.z`) can't be individually clobbered,
					// and flags are meaningless for `#preserve`.
					if (asm_reg->flag.string != "") {
						error(asm_reg->flag, "#%.*s on a specific flag ('%%flags.%.*s') is not allowed; use '%%flags' to clobber all condition flags",
						      LIT(clobber->name.string), LIT(asm_reg->flag.string));
					} else if (is_preserve) {
						error(clobber->value, "Expected a register for a '#preserve' specification, got '%%flags'");
					} else if (ate->clobber_flags) {
						error(clobber->value, "#clobber %%flags has already been defined");
					} else {
						ate->clobber_flags = true;
					}
				} else {
					if (asm_reg->flag.string != "") {
						error(asm_reg->flag, "#%.*s on specific flags is not allowed", LIT(clobber->name.string));
					}
					Operand operand = {};
					if (check_register(asm_ctx, &operand, asm_reg)) {
						if (string_set_update(target_set, reg)) {
							error(clobber->value, "#%.*s %%%.*s has already been defined", LIT(clobber->name.string), LIT(reg));
						}
					}
				}
			case_end;
			case_ast_node(ident, Ident, clobber->value);
				String str = ident->token.string;
				if (is_preserve) {
					// #preserve applies only to registers, not flags/memory.
					error(clobber->value, "Expected a register for a '#preserve' specification, got '%.*s'", LIT(str));
				} else if (str == "flags") {
					// Deprecated bare-identifier spelling; `%flags` is the register form.
					warning(clobber->value, "#clobber flags is deprecated; use '#clobber %%flags' instead");
					if (ate->clobber_flags) {
						error(clobber->value, "#clobber flags has already been defined");
					}
					ate->clobber_flags = true;
				} else if (str == "memory") {
					if (ate->explicit_clobber_memory) {
						error(clobber->value, "#clobber memory has already been defined");
					}
					ate->explicit_clobber_memory = true;
					ate->clobber_memory = true;
				} else {
					error(clobber->value, "Expected either a register, 'flags', or 'memory' for a '#%.*s' specification, got '%.*s'", LIT(clobber->name.string), LIT(str));
				}
			case_end;
			default:
				error(clobber->value, "Expected a register%s for a '#%.*s' specification",
				      is_preserve ? "" : ", 'flags', or 'memory'",
				      LIT(clobber->name.string));
				break;
			}
		}

		asm_normalize_register_names(asm_ctx, clobber_registers_set);
		asm_normalize_register_names(asm_ctx, preserve_registers_set);

		if (is_pure_annotated && ate->reads_memory) {
			error(entity->token, "'asm' template cannot be marked both #pure and '#reads memory'");
		} else if (is_pure_annotated && ate->scoped_memory) {
			error(entity->token, "'asm' template cannot be marked #pure with '#reads' or '#writes' memory effects");
		}
		if (ate->reads_memory && ate->scoped_memory) {
			error(entity->token, "'asm' template cannot combine '#reads memory' with '#reads' or '#writes' parameter effects");
		}
		if (ate->explicit_clobber_memory && (ate->reads_memory || ate->scoped_memory)) {
			error(entity->token, "'asm' template cannot combine '#clobber memory' with '#reads' or '#writes' memory effects");
		}
	}


	// Expand compile-time `when` blocks and inline asm macro calls into at->expanded_instructions
	// while keeping the raw parsed at->instructions immutable for concurrent readers.
	{
		AsmExpandState expand_state = {};
		expand_state.caller_entity = entity;
		expand_state.caller_ate    = ate;
		expand_state.caller_at     = at;
		expand_state.call_stack.allocator = heap_allocator();
		expand_state.ok = true;
		array_add(&expand_state.call_stack, entity);
		defer (array_free(&expand_state.call_stack));

		Array<Ast *> expanded = {};
		expanded.allocator = heap_allocator();
		asm_expand_instructions_list(
			asm_ctx, ctx, &expand_state,
			at->instructions, &expanded,
			nullptr, nullptr, nullptr, {});

		at->expanded_instructions = slice_from_array(expanded);
		at->has_expanded = true;
		at->has_dynamic_when = expand_state.has_dynamic_when;
		if (!expand_state.ok) {
			return;
		}
	}

	// Two distinct operands pinned to the same physical register only makes sense when
	// they are tied (they intentionally share one register). Compared by register family so
	// %eax and %rax collide. Flag pins ("flags") have no family and are skipped.
	for_array(i, ate->decls) {
		auto const &a = ate->decls[i];
		if (a.pin.len == 0) {
			continue;
		}
		String afamily = asm_register_family_name(asm_ctx, a.pin);
		if (afamily.len == 0) {
			continue;
		}
		for (isize j = i+1; j < ate->decls.count; j++) {
			auto const &b = ate->decls[j];
			if (b.pin.len == 0 || asm_register_family_name(asm_ctx, b.pin) != afamily) {
				continue;
			}
			bool tied = (a.tie == cast(i32)j) || (b.tie == cast(i32)i);
			if (tied) {
				continue;
			}
			error(b.entity ? b.entity->token : entity->token,
			      "Parameters '%.*s' and '%.*s' are both pinned to %%%.*s but are not tied",
			      LIT(a.entity->token.string), LIT(b.entity->token.string),
			      LIT(afamily));
		}
	}

	// NOTE(bill): LLVM does not allow a clobber of a register that is also an output
	for (auto const &ed : ate->decls) {
		if (ed.param_group != AsmTemplateEntityDeclParamGroup_Output || ed.pin.len == 0) {
			continue;
		}
		String family = asm_register_family_name(asm_ctx, ed.pin);
		if (family.len == 0) {
			continue;
		}
		if (string_set_exists(&ate->clobber_registers_set, family)) {
			error(ed.entity->token,
			      "'asm' output '%.*s' is pinned to %%%.*s, which '#clobber' also names; an output's register is already written, so remove the '#clobber'",
			      LIT(ed.entity->token.string), LIT(ed.pin));
		}
	}

	// collect label decls
	PtrMap<Ast *, Scope *> when_scopes = {};
	map_init(&when_scopes);
	defer (map_destroy(&when_scopes));
	asm_collect_labels_recursive(ctx, ate->label_scope, at->expanded_instructions, at->has_dynamic_when, &when_scopes);

	// NOTE(bill, 2026-08-24): Construct a control-flow graph (CFG) from the instructions
	// to do further analysis which is not possible with an conservative straight-line approximation
	// Using a CFG is a much sounder approach for calculating:
	// * read-before-writes
	//   * sub-register width checks
	//   * `%flags` checks
	// * divergence
	// * unreachable code
	// * liveness checks (forward and backwards)

	// NOTE(bill): the AsmCfg structure also hold information which is used to in the linear pass
	// mainly because it will be used later on by it, so it makes sense to keep them together as
	// one unit rather than two separate structures.

	AsmCfg cfg = {};
	asm_cfg_init(&cfg);
	defer (asm_cfg_destroy(&cfg));

	Array<Operand> operands = {};
	operands.allocator = heap_allocator();
	array_reserve(&operands, 16);
	defer (array_free(&operands));

	bool all_instructions_good = true;
	asm_check_instructions_recursive(asm_ctx, ctx, entity, at->expanded_instructions, &cfg, &operands, &all_instructions_good, &when_scopes);


	for (auto const &ed : ate->decls) {
		if (is_type_simd_vector(ed.entity->type)) {
			i32 vw = cast(i32)(type_size_of(ed.entity->type) * 8);
			String feat = asm_ctx->required_vector_feature(vw);
			if (feat.len != 0 && !check_asm_template_feature_is_enabled(entity, feat)) {
				error(ed.entity->token,
				      "'asm' vector operand '%.*s' is %d-bit, which requires the '%.*s' target feature",
				      LIT(ed.entity->token.string), vw, LIT(feat));
			}
		}

		if (ed.param_group == AsmTemplateEntityDeclParamGroup_Output) {
			if (ed.tie >= 0 || ed.no_init) {
				// ignore
			} else if (ed.pin.len != 0) {
				auto r = asm_ctx->register_lookup(ed.pin);
				if (asm_ctx->reg_is_non_allocateable(r)) {
					error(ed.entity->token,
					      "'asm' output '%.*s' is pinned to a register '%%%.*s' which cannot be an output; "
					      "read it into a general-purpose register in the body instead "
					      "(e.g. on AMD64, 'mov %%rax, %%%.*s' with the output pinned to %%rax)",
					      LIT(ed.entity->token.string), LIT(ed.pin), LIT(ed.pin));
				}
			}
		}
	}

	// NOTE(bill): After the linear collection pass of the mnemonics,
	// now do the CFG building, analysis, and liveness checks (only if everything was correct)
	if (!at->has_dynamic_when) {
		Ast dummy_at = {};
		dummy_at.kind = Ast_AsmTemplate;
		dummy_at.AsmTemplate = *at;
		dummy_at.AsmTemplate.instructions = at->expanded_instructions;
		check_asm_cfg_build(asm_ctx, &cfg, &dummy_at, entity);
		check_asm_cfg_analyse(asm_ctx, &cfg, entity);
		if (all_instructions_good) {
			check_asm_cfg_liveness(asm_ctx, &cfg, entity);
			check_asm_cfg_coalesce_scratch(asm_ctx, &cfg, entity);
		}
	} else {
		auto cur_path = array_make<Ast *>(heap_allocator());
		auto paths = array_make<Slice<Ast *>>(heap_allocator());
		defer (array_free(&cur_path));
		defer ({
			for (Slice<Ast *> p : paths) {
				slice_free(&p, heap_allocator());
			}
			array_free(&paths);
		});
		bool paths_truncated = false;
		asm_enumerate_when_paths(at->expanded_instructions, 0, &cur_path, &paths, 64, &paths_truncated);

		auto merged_interfere    = slice_make<AsmParamMask>(heap_allocator(), ASM_CFG_MAX_DECLS); defer (slice_free(&merged_interfere,    heap_allocator()));
		auto merged_needs_lo_vec = slice_make<bool>(heap_allocator(), ASM_CFG_MAX_DECLS);         defer (slice_free(&merged_needs_lo_vec, heap_allocator()));
		AsmParamMask merged_touched = asm_pm_zero();
		i32 merged_bit_to_decl[ASM_CFG_MAX_DECLS] = {};
		i32 merged_non_view_count = 0;

		bool merged_can_be_pure = true;
		bool merged_calls_out = false;
		char const *merged_stack_use = nullptr;
		Ast *merged_stack_use_node = nullptr;
		char const *merged_impure_reason = nullptr;
		Ast *merged_impure_reason_node = nullptr;
		for (Slice<Ast *> path : paths) {
			for (Ast *pn : path) {
				if (pn != nullptr && pn->kind == Ast_AsmLabelDecl &&
				    pn->AsmLabelDecl.name != nullptr) {
					Entity *le = pn->AsmLabelDecl.name->Ident.entity.load();
					if (le != nullptr && le->kind == Entity_Label) {
						le->Label.asm_block_index = -1;
					}
				}
			}
			AsmCfg path_cfg = {};
			asm_cfg_init(&path_cfg);
			path_cfg.saw_any_instructions = false;
			for (Ast *pn : path) {
				if (pn != nullptr && pn->kind == Ast_AsmInstruction && pn->AsmInstruction.facts != nullptr) {
					path_cfg.saw_any_instructions = true;
					break;
				}
			}
			Ast dummy_at = {};
			dummy_at.kind = Ast_AsmTemplate;
			dummy_at.AsmTemplate = *at;
			dummy_at.AsmTemplate.instructions = path;
			check_asm_cfg_build(asm_ctx, &path_cfg, &dummy_at, entity);
			check_asm_cfg_analyse(asm_ctx, &path_cfg, entity);
			if (path_cfg.blocks.count == 0 && !type->Proc.diverging) {
				for (auto const &ed : ate->decls) {
					if (ed.param_group == AsmTemplateEntityDeclParamGroup_Output && ed.tie < 0 && !ed.no_init) {
						error(ed.entity->token, "'asm' output parameter '%.*s' is not assigned on all paths through this template; its value is undefined",
						      LIT(ed.entity->token.string));
					}
				}
			}
			if (all_instructions_good) {
				check_asm_cfg_liveness(asm_ctx, &path_cfg, entity);
				if (!paths_truncated && path_cfg.blocks.count > 0 && path_cfg.non_view_count <= ASM_CFG_MAX_DECLS) {
					if (merged_non_view_count == 0) {
						merged_non_view_count = path_cfg.non_view_count;
						gb_memmove(merged_bit_to_decl, path_cfg.bit_to_decl.data, cast(isize)(path_cfg.non_view_count * gb_size_of(i32)));
					}
					check_asm_cfg_collect_interference(asm_ctx, &path_cfg, entity, merged_interfere.data, merged_needs_lo_vec.data, &merged_touched);
				}
			}
			merged_can_be_pure &= path_cfg.can_be_pure;
			merged_calls_out   |= path_cfg.calls_out;
			if (path_cfg.stack_use != nullptr && merged_stack_use == nullptr) {
				merged_stack_use = path_cfg.stack_use;
				merged_stack_use_node = path_cfg.stack_use_node;
			}
			if (path_cfg.impure_reason != nullptr && merged_impure_reason == nullptr) {
				merged_impure_reason = path_cfg.impure_reason;
				merged_impure_reason_node = path_cfg.impure_reason_node;
			}
			asm_cfg_destroy(&path_cfg);
		}
		if (all_instructions_good && !paths_truncated && merged_non_view_count > 1) {
			check_asm_cfg_apply_coalesce(entity, merged_bit_to_decl, merged_non_view_count, merged_interfere.data, merged_needs_lo_vec.data, merged_touched);
		}
		cfg.can_be_pure = merged_can_be_pure;
		cfg.calls_out = merged_calls_out;
		cfg.stack_use = merged_stack_use;
		cfg.stack_use_node = merged_stack_use_node;
		cfg.impure_reason = merged_impure_reason;
		cfg.impure_reason_node = merged_impure_reason_node;
	}


	AstFile *file = ctx->file ? ctx->file : entity->file;
	if (ast_file_vet_flags(file) & VetFlag_UnusedVariables) {
		for (auto const &entry : ate->label_scope->elements) {
			Entity *le = entry.value;
			if ((le->flags & EntityFlag_Used) == 0 && !asm_str_starts_with(le->token.string, "__asm_l")) {
				error(le->token, "'asm' label '.%.*s' is declared but never referenced by any instruction", LIT(le->token.string));
			}
		}

		AsmBodyRefs refs = {};
		asm_body_refs_init(asm_ctx, &refs, at);
		defer (asm_body_refs_destroy(&refs));

		// A reference to a width-view (or synthesized macro view) also uses its source root register.
		for (auto const &ed : ate->decls) {
			if (ed.view_of >= 0 && ptr_set_exists(&refs.entities, ed.entity)) {
				i32 root_idx = asm_decl_resolve_root(ate->decls, ed.view_of);
				if (root_idx >= 0 && root_idx < ate->decls.count) {
					ptr_set_update(&refs.entities, ate->decls[root_idx].entity);
				}
			}
		}

		for (auto const &ed : ate->decls) {
			if (asm_str_starts_with(ed.entity->token.string, "__asm_m")) {
				continue;
			}
			bool is_scratch   = ed.param_group == AsmTemplateEntityDeclParamGroup_Scratch && ed.view_of < 0;
			bool is_immediate = ed.kind        == AsmTemplateEntityDecl_Immediate;
			bool is_input     = ed.param_group == AsmTemplateEntityDeclParamGroup_Input;
			if (!is_scratch && !is_immediate && !is_input) {
				continue;
			}
			// Used if its identifier is referenced, or for a pinned one, if its register is
			// touched in the body, or the body calls out or raises a software interrupt
			// (the callee or handler may take it as an argument).
			if (ptr_set_exists(&refs.entities, ed.entity)) {
				continue;
			}
			if (ed.pin.len != 0 && (refs.calls_out || asm_body_refs_register(asm_ctx, &refs, ed.pin))) {
				continue;
			}
			if (ed.tie >= 0) {
				// TODO(bill): Handle this edge case?
				continue;
			}

			char const *what = is_immediate ? "immediate" :
			                   is_input     ? "input" :
			                                  "scratch";
			error(ed.entity->token, "'asm' %s parameter '%.*s' is declared but never used", what, LIT(ed.entity->token.string));
		}
	}

	bool has_scoped_read  = false;
	bool has_scoped_write = false;
	for (auto const &ed : ate->decls) {
		has_scoped_read  |= ed.mem_read;
		has_scoped_write |= ed.mem_write;
	}
	if (ate->explicit_clobber_memory || ate->mem_clobber_fallback || cfg.calls_out) {
		ate->clobber_memory = true;
	} else if (ate->reads_memory) {
		if (ate->has_mem_write) {
			ate->clobber_memory = true;
		}
	} else if (ate->scoped_memory) {
		if ((ate->has_mem_read && !has_scoped_read) ||
		    (ate->has_mem_write && !has_scoped_write)) {
			ate->clobber_memory = true;
		}
	}

	if (type->Proc.result_count == 0 && !ate->is_volatile && !ate->clobber_memory && !has_scoped_write && ate->has_observable_side_effect) {
		warning(entity->token,
		        "This asm template has an observable effect but declares no outputs "
		        "and does not #volatile in the specification block; it may be optimized away. "
		        "Please add #volatile if the effect is intended.");
	}

	// NOTE(bill): without #align_stack, the stack need not be aligned for a call, and LLVM may keep a procedure's values below
	// the stack pointer (the red zone on SysV), where a push or call in the template would overwrite them
	if (cfg.stack_use != nullptr && !ate->is_align_stack) {
		error(cfg.stack_use_node,
		      "This 'asm' template must declare #align_stack as it %s here; without it, the stack may not be aligned for a call, "
		      "and the procedure may keep values below the stack pointer, where the template would overwrite them",
		      cfg.stack_use);
	} else if (ate->is_align_stack && cfg.stack_use == nullptr) {
		warning(entity->token,
		        "#align_stack is redundant; this template neither pushes onto the stack, makes a call, nor writes the stack pointer");
	}

	bool declared_effects = ate->is_volatile || ate->clobber_memory || ate->reads_memory || ate->scoped_memory || ate->has_observable_side_effect;
	ate->is_pure = cfg.can_be_pure && !declared_effects && !type->Proc.diverging;
	if (is_pure_annotated && !ate->is_pure && !ate->reads_memory && !ate->scoped_memory) {
		char const *why = cfg.impure_reason;
		if (why == nullptr) {
			if (type->Proc.diverging) {
				why = "it is declared diverging (-> !) and computes no outputs";
			} else if (ate->clobber_memory) {
				why = "it declares '#clobber memory'";
			} else if (ate->is_volatile) {
				why = "it is declared '#volatile'";
			} else {
				why = "it declares an observable effect";
			}
		}
		Token tok = cfg.impure_reason_node ? ast_token(cfg.impure_reason_node) : entity->token;
		error(tok, "'asm' template is marked #pure but it is not pure: %s", why);
	}

	if (cfg.calls_out) {
		check_asm_template_call_clobbers(asm_ctx, entity, at);
	}

	// NOTE(bill): a pinned input whose register is written by name or implicitly is tied, not clobbered.
	// See `check_asm_mark_input_written` for writes through the parameter.
	for (auto &ed : ate->decls) {
		if (ed.param_group != AsmTemplateEntityDeclParamGroup_Input ||
		    ed.tie         >= 0                                     ||
		    ed.view_of     >= 0                                     ||
		    ed.pin.len     == 0) {
			continue;
		}
		// NOTE(bill): a pointer or procedure input is passed in a register too
		if (ed.kind != AsmTemplateEntityDecl_Register &&
		    ed.kind != AsmTemplateEntityDecl_Memory) {
			continue;
		}
		String family = asm_register_family_name(asm_ctx, ed.pin);
		u16    bit    = asm_ctx->clobber_bit_for_reg_name(ed.pin);
		if (family.len == 0 && bit == 0) {
			continue;
		}

		TEMPORARY_ALLOCATOR_GUARD();
		auto names = array_make<String>(temporary_allocator());
		for (String const &reg : ate->clobber_registers_set) {
			// NOTE(bill): an implicit clobber may be named by its bit (e.g. lr) rather than its family (x30)
			bool same_family = family.len != 0 && asm_register_family_name(asm_ctx, reg) == family;
			bool same_bit    = bit != 0 && asm_ctx->clobber_bit_for_reg_name(reg) == bit;
			if (same_family || same_bit) {
				array_add(&names, reg);
			}
		}
		for (String const &reg : names) {
			string_set_remove(&ate->clobber_registers_set, reg);
		}
		ed.overwritten |= names.count != 0;
	}
}

gb_internal void check_asm_template_from_entity(CheckerContext *c, Entity *e, DeclInfo *d) {
	GB_ASSERT(e->decl_info == d);
	if (!check_asm_template_signature(c, e, d)) {
		return;
	}
	if (e->AsmTemplate->is_type_poly) {
		// Body is checked per concrete specialization or inline macro expansion.
		return;
	}
	switch (build_context.metrics.arch) {
	case TargetArch_amd64:
	case TargetArch_i386:
	case TargetArch_riscv64:
	case TargetArch_arm64:
		check_asm_template_body_later(c, e);
		break;
	default:
		error(e->token, "asm templates are not currently supported for this target");
		break;
	}
}

gb_internal void check_asm_template_body_from_entity(CheckerContext *c, Entity *e) {
	GB_ASSERT(e->kind == Entity_AsmTemplate);
	DeclInfo *d = e->decl_info;
	GB_ASSERT(d != nullptr);

	Entity *anonymous_entity = e->AsmTemplate->node->AsmTemplate.anonymous_entity;
	if (anonymous_entity != nullptr && anonymous_entity != e) {
		// NOTE(bill): the call it is in was checked again and only the entity it made last is used
		return;
	}

	CheckerContext ctx = *c;
	ctx.scope = d->scope;
	ctx.decl  = d;

	if (build_context.metrics.arch == TargetArch_amd64 || build_context.metrics.arch == TargetArch_i386) {
		check_asm_template_body(&g_asm_amd64, &ctx, e, d);
	} else if (build_context.metrics.arch == TargetArch_riscv64) {
		check_asm_template_body(&g_asm_riscv, &ctx, e, d);
	} else if (build_context.metrics.arch == TargetArch_arm64) {
		check_asm_template_body(&g_asm_arm64, &ctx, e, d);
	} else {
		GB_PANIC("asm templates are not supported for this target");
	}

	add_deps_from_child_to_parent(d);
	e->flags |= EntityFlag_ProcBodyChecked;
}

gb_internal Entity *asm_specialize_type_poly_template(
	CheckerContext *c,
	Entity *base_entity,
	Array<Operand> *ordered_operands,
	Ast *call,
	bool show_error
) {
	GB_ASSERT(base_entity != nullptr && base_entity->kind == Entity_AsmTemplate);
	EntityAsmTemplate *base_ate = base_entity->AsmTemplate;
	GB_ASSERT(base_ate != nullptr && base_ate->is_type_poly);

	DeclInfo *base_decl = decl_info_of_entity(base_entity);
	if (base_ate->proc_type == nullptr || base_ate->proc_type->kind != Type_Proc) {
		return nullptr;
	}
	TypeProc *base_pt = &base_ate->proc_type->Proc;
	if (base_pt->params == nullptr || base_pt->params->kind != Type_Tuple) {
		return nullptr;
	}

	auto type_bindings = array_make<AsmTypeBinding>(heap_allocator());
	defer (array_free(&type_bindings));

	auto &vars = base_pt->params->Tuple.variables;
	for_array(i, vars) {
		if (i >= ordered_operands->count) {
			break;
		}
		Entity *param = vars[i];
		Operand *o = &(*ordered_operands)[i];
		if (param->kind == Entity_TypeName) {
			if (o->mode != Addressing_Type) {
				if (show_error) {
					error(o->expr ? o->expr : call, "Expected a type for asm type parameter '$%.*s' in '%.*s'",
					      LIT(param->token.string), LIT(base_entity->token.string));
				}
				return nullptr;
			}
			if (!asm_bind_type_param(&type_bindings, param->token.string, o->type, o->expr ? o->expr : call, base_entity, show_error)) {
				return nullptr;
			}
			continue;
		}
		if (!is_type_polymorphic(param->type)) {
			continue;
		}
		Type *infer_type = o->type;
		if (o->deferred_untyped_arg) {
			Operand tmp = {};
			check_expr_with_type_hint(c, &tmp, o->expr, nullptr);
			if (tmp.mode == Addressing_Invalid || tmp.type == nullptr || tmp.type == t_invalid) {
				return nullptr;
			}
			infer_type = tmp.type;
		} else if (o->mode == Addressing_Invalid || infer_type == nullptr || infer_type == t_invalid) {
			return nullptr;
		}
		if (!asm_infer_type_bindings_from_pattern(param->type, infer_type, &type_bindings, o->expr ? o->expr : call, base_entity, show_error)) {
			return nullptr;
		}
	}

	auto key_types = array_make<Type *>(heap_allocator(), 0, base_ate->poly_type_names.count);
	defer (array_free(&key_types));
	for (String const &pname : base_ate->poly_type_names) {
		Type *bt = asm_lookup_type_binding(&type_bindings, pname);
		if (bt == nullptr) {
			if (show_error) {
				error(call, "Could not infer polymorphic type parameter '$%.*s' for asm template '%.*s'",
				      LIT(pname), LIT(base_entity->token.string));
			}
			return nullptr;
		}
		array_add(&key_types, bt);
	}

	// Thread-safe lookup / reservation in base_ate->poly_specs
	AsmPolySpecEntry *entry = nullptr;
	bool need_build = false;
	mutex_lock(&base_ate->spec_mutex);
	for (AsmPolySpecEntry *existing : base_ate->poly_specs) {
		if (existing->types.count != key_types.count) {
			continue;
		}
		bool match = true;
		for_array(k, key_types) {
			if (!are_types_identical(existing->types[k], key_types[k])) {
				match = false;
				break;
			}
		}
		if (match) {
			entry = existing;
			break;
		}
	}
	if (entry == nullptr) {
		entry = permanent_alloc_item<AsmPolySpecEntry>();
		entry->types.allocator = heap_allocator();
		for (Type *kt : key_types) {
			array_add(&entry->types, kt);
		}
		array_add(&base_ate->poly_specs, entry);
		need_build = true;
	}
	mutex_unlock(&base_ate->spec_mutex);

	if (!need_build) {
		wait_signal_until_available(&entry->ready);
		return entry->entity;
	}

	Scope *base_decl_scope = (base_decl != nullptr && base_decl->scope != nullptr) ? base_decl->scope : base_entity->scope;
	Ast *cloned_node = clone_ast(base_ate->node, nullptr);
	AstAsmTemplate *cat = &cloned_node->AsmTemplate;
	if (cat->signature != nullptr && cat->signature->kind == Ast_ProcType) {
		AstProcType *cpt = &cat->signature->ProcType;
		if (cpt->params != nullptr && cpt->params->kind == Ast_FieldList) {
			for (Ast *fnode : cpt->params->FieldList.list) {
				if (fnode != nullptr && fnode->kind == Ast_Field && fnode->Field.type != nullptr &&
				    fnode->Field.type->kind != Ast_TypeidType) {
					fnode->Field.type = asm_rewrite_poly_type_ast(fnode->Field.type);
				}
			}
		}
		if (cpt->results != nullptr && cpt->results->kind == Ast_FieldList) {
			for (Ast *fnode : cpt->results->FieldList.list) {
				if (fnode != nullptr && fnode->kind == Ast_Field && fnode->Field.type != nullptr) {
					fnode->Field.type = asm_rewrite_poly_type_ast(fnode->Field.type);
				}
			}
		}
	}

	DeclInfo *sd = make_decl_info(base_decl_scope, nullptr);
	sd->init_expr = cloned_node;
	sd->scope = base_decl_scope;
	if (base_decl != nullptr) {
		sd->attributes = base_decl->attributes;
	}

	Entity *spec = alloc_entity_asm_template(base_decl_scope, base_entity->token, nullptr, cloned_node);
	spec->decl_info = sd;
	spec->file = base_entity->file;
	spec->pkg  = base_entity->pkg;
	spec->AsmTemplate->is_specialization = true;
	spec->AsmTemplate->param_scope = create_scope(c->info, base_decl_scope);
	spec->AsmTemplate->label_scope = create_scope(c->info, base_decl_scope);

	for (AsmTypeBinding const &tb : type_bindings) {
		Token ttok = make_token_ident(tb.name);
		ttok.pos = base_entity->token.pos;
		Entity *te = alloc_entity_type_name(spec->AsmTemplate->param_scope, ttok, tb.type);
		te->TypeName.is_type_alias = true;
		te->state = EntityState_Resolved;
		scope_insert(spec->AsmTemplate->param_scope, te);
	}

	CheckerContext sctx = *c;
	sctx.scope = base_decl_scope;
	sctx.decl  = sd;
	sctx.file  = base_entity->file ? base_entity->file : c->file;
	sctx.pkg   = sctx.file ? sctx.file->pkg : c->pkg;
	sctx.no_polymorphic_errors = !show_error;
	sctx.hide_polymorphic_errors = !show_error;
	sctx.asm_templates_to_check = nullptr;
	sctx.allow_polymorphic_types = false;

	if (check_asm_template_signature(&sctx, spec, sd)) {
		check_asm_template_body_from_entity(&sctx, spec);
		spec->state.store(EntityState_Resolved);
		entry->entity = spec;
	} else {
		spec->state.store(EntityState_Resolved);
		entry->entity = nullptr;
	}

	wait_signal_set(&entry->ready);
	return entry->entity;
}
