#define MULTITHREAD_OBJECT_GENERATION 1
#ifndef MULTITHREAD_OBJECT_GENERATION
#define MULTITHREAD_OBJECT_GENERATION 0
#endif

#ifndef USE_SEPARATE_MODULES
#define USE_SEPARATE_MODULES build_context.use_separate_modules
#endif

#ifndef LLVM_IGNORE_VERIFICATION
#define LLVM_IGNORE_VERIFICATION build_context.internal_ignore_llvm_verification
#endif

#ifndef LLVM_WEAK_MONOMORPHIZATION
#define LLVM_WEAK_MONOMORPHIZATION (USE_SEPARATE_MODULES && build_context.internal_weak_monomorphization)
#endif

#define LLVM_SET_INTERNAL_WEAK_LINKAGE(value) LLVMSetLinkage(value, USE_SEPARATE_MODULES ? LLVMWeakAnyLinkage : LLVMInternalLinkage);

#include "llvm_backend.hpp"
#include "llvm_error.hpp"
#include "llvm_visibility.hpp"

gb_internal bool lb_environment_flag_enabled(char const *name) {
		gbAllocator a = heap_allocator();
		char const *value = gb_get_env(name, a);
		defer (gb_free(a, cast(void *)value));
		return value != nullptr;
	}

gb_internal String lb_force_inline_filter(void) {
	static String filter = []() -> String {
		gbAllocator a = heap_allocator();
		char const *value = gb_get_env("ODIN_DISABLE_FORCE_INLINE_MATCH", a);
		defer (gb_free(a, cast(void *)value));
		if (value == nullptr) {
			return {};
		}
		return copy_string(permanent_allocator(), make_string_c(value));
	}();
	return filter;
}

gb_internal bool lb_force_inline_name_disabled(String name) {
	String filter = lb_force_inline_filter();
	return filter.len > 0 && string_contains_string(name, filter);
}

gb_internal bool lb_force_inline_function_disabled(void) {
	static bool disabled = lb_environment_flag_enabled("ODIN_DISABLE_FORCE_INLINE") ||
	                       lb_environment_flag_enabled("ODIN_DISABLE_FORCE_INLINE_FUNCTION");
	return disabled;
}

gb_internal bool lb_force_inline_callsite_disabled(void) {
	static bool disabled = lb_environment_flag_enabled("ODIN_DISABLE_FORCE_INLINE") ||
	                       lb_environment_flag_enabled("ODIN_DISABLE_FORCE_INLINE_CALLSITE");
	return disabled;
}

#ifndef CLANGD_TU_llvm_abi
#include "llvm_abi.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_opt
#include "llvm_backend_opt.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_general
#include "llvm_backend_general.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_debug
#include "llvm_backend_debug.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_const
#include "llvm_backend_const.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_type
#include "llvm_backend_type.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_utility
#include "llvm_backend_utility.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_expr
#include "llvm_backend_expr.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_stmt
#include "llvm_backend_stmt.cpp"
#endif
#ifndef CLANGD_TU_llvm_backend_proc
#include "llvm_backend_proc.cpp"
#endif
#include "llvm_backend_asm.cpp"

gb_internal String get_default_microarchitecture() {
	String default_march = str_lit("generic");
	if (build_context.metrics.arch == TargetArch_amd64) {
		// NOTE(bill): x86-64-v2 is more than enough for everyone
		//
		// x86-64: CMOV, CMPXCHG8B, FPU, FXSR, MMX, FXSR, SCE, SSE, SSE2
		// x86-64-v2: (close to Nehalem) CMPXCHG16B, LAHF-SAHF, POPCNT, SSE3, SSE4.1, SSE4.2, SSSE3
		// x86-64-v3: (close to Haswell) AVX, AVX2, BMI1, BMI2, F16C, FMA, LZCNT, MOVBE, XSAVE
		// x86-64-v4: AVX512F, AVX512BW, AVX512CD, AVX512DQ, AVX512VL
		if (build_context.metrics.os == TargetOs_freestanding || build_context.metrics.os == TargetOs_uefi) {
			default_march = str_lit("x86-64");
		} else {
			default_march = str_lit("x86-64-v2");
		}
	} else if (build_context.metrics.arch == TargetArch_i386) {
		default_march = str_lit("pentium4");
	} else if (build_context.metrics.arch == TargetArch_riscv64) {
		default_march = str_lit("generic-rv64");
	} else if (build_context.metrics.arch == TargetArch_arm32) {
		// The arm32 triple is `gnueabihf`, and the hard-float ABI passes floating point in the
		// VFP registers. `generic` has no FPU at all. LLVM cannot honor the ABI its own
		// triple asks for and quietly falls back to the soft-float convention.
		//
		// `arm1176jzf-s` is what clang picks by default for this same triple.
		default_march = str_lit("arm1176jzf-s");
	} else if (build_context.metrics.arch == TargetArch_arm64 && build_context.metrics.os == TargetOs_darwin &&
	           selected_subtarget == Subtarget_Default) {
		// Every arm64 Mac has an M1 or newer, and clang picks `apple-m1` for this triple. `generic` leaves out
		// LSE atomics and the Apple scheduling model. iOS devices can be older than M1, so they keep `generic`.
		default_march = str_lit("apple-m1");
	}

	return default_march;
}

gb_internal String get_final_microarchitecture() {
	BuildContext *bc = &build_context;

	String microarch = bc->microarch;
	if (microarch.len == 0) {
		microarch = get_default_microarchitecture();
	} else if (microarch == str_lit("native")) {
		microarch = make_string_c(LLVMGetHostCPUName());
	}
	return microarch;
}

// NOTE: LLVM tunes for the CPU it targets unless a procedure names another with "tune-cpu".
// The default `x86-64-v2` tunes for Sandy Bridge, where unaligned 256-bit loads and stores are slow:
// a procedure enabling AVX with `enable_target_feature` splits every one of them in two.
// Like clang, tune for `generic` when no -microarch is given.
gb_internal String get_tune_microarchitecture() {
	if (build_context.microarch.len == 0 && build_context.metrics.arch == TargetArch_amd64) {
		return str_lit("generic");
	}
	return {};
}

gb_internal String get_default_features() {
	BuildContext *bc = &build_context;

	bool is_native = bc->microarch == str_lit("native");
	if (is_native) {
		String features = make_string_c(LLVMGetHostCPUFeatures());

		if (features.len > 0) {
			// Update the features string so LLVM uses it later.
			if (bc->target_features_string.len > 0) {
				bc->target_features_string = concatenate3_strings(permanent_allocator(), features, str_lit(","), bc->target_features_string);
			} else {
				bc->target_features_string = features;
			}

			return features;
		}
	}

	int off = 0;
	for (int i = 0; i < bc->metrics.arch; i += 1) {
		off += target_microarch_counts[i];
	}

	String microarch = get_final_microarchitecture();

	// NOTE(laytan): for riscv64 to work properly with Odin, we need to enforce some features.
	// and we also overwrite the generic target to include more features so we don't default to
	// a potato feature set.
	if (bc->metrics.arch == TargetArch_riscv64) {
		if (microarch == str_lit("generic-rv64")) {
			// This is what clang does by default (on -march=rv64gc for General Computing), seems good to also default to.
			String features = str_lit("64bit,a,c,d,f,m,relax,zicsr,zifencei");

			// Update the features string so LLVM uses it later.
			if (bc->target_features_string.len > 0) {
				bc->target_features_string = concatenate3_strings(permanent_allocator(), features, str_lit(","), bc->target_features_string);
			} else {
				bc->target_features_string = features;
			}

			return features;
		}
	}

	for (int i = off; i < off+target_microarch_counts[bc->metrics.arch]; i += 1) {
		if (microarch_features_list[i].microarch == microarch) {
			return microarch_features_list[i].features;
		}
	}

	if (is_native) {
		return {};
	}

	GB_PANIC("unknown microarch: %.*s", LIT(microarch));
	return {};
}

gb_internal void lb_add_foreign_library_path(lbModule *m, Entity *e) {
	if (e == nullptr) {
		return;
	}
	GB_ASSERT(e->kind == Entity_LibraryName);
	GB_ASSERT(e->flags & EntityFlag_Used);

	mutex_lock(&m->gen->foreign_mutex);
	if (!ptr_set_update(&m->gen->foreign_libraries_set, e)) {
		array_add(&m->gen->foreign_libraries, e);
	}
	mutex_unlock(&m->gen->foreign_mutex);
}

gb_internal GB_COMPARE_PROC(foreign_library_cmp) {
	int cmp = 0;
	Entity *x = *(Entity **)a;
	Entity *y = *(Entity **)b;
	if (x == y) {
		return 0;
	}
	GB_ASSERT(x->kind == Entity_LibraryName);
	GB_ASSERT(y->kind == Entity_LibraryName);

	cmp = i64_cmp(x->LibraryName.priority_index, y->LibraryName.priority_index);
	if (cmp) {
		return cmp;
	}

	if (x->pkg != y->pkg) {
		isize order_x = x->pkg ? x->pkg->order : 0;
		isize order_y = y->pkg ? y->pkg->order : 0;
		cmp = isize_cmp(order_x, order_y);
		if (cmp) {
			return cmp;
		}
	}
	if (x->file != y->file) {
		String fullpath_x = x->file ? x->file->fullpath : (String{});
		String fullpath_y = y->file ? y->file->fullpath : (String{});
		String file_x = filename_from_path(fullpath_x);
		String file_y = filename_from_path(fullpath_y);

		cmp = string_compare(file_x, file_y);
		if (cmp) {
			return cmp;
		}
	}

	cmp = u64_cmp(x->order_in_src, y->order_in_src);
	if (cmp) {
		return cmp;
	}
	return i32_cmp(x->token.pos.offset, y->token.pos.offset);
}

gb_internal void lb_set_entity_from_other_modules_linkage_correctly(lbModule *other_module, Entity *e, String const &name) {
	if (other_module == nullptr) {
		return;
	}
	char const *cname = alloc_cstring(permanent_allocator(), name);
	mpsc_enqueue(&other_module->gen->entities_to_correct_linkage, lbEntityCorrection{other_module, e, cname});
}

gb_internal void lb_correct_entity_linkage(lbGenerator *gen) {
	for (lbEntityCorrection ec = {}; mpsc_dequeue(&gen->entities_to_correct_linkage, &ec); /**/) {
		if (ec.other_module == nullptr || ec.other_module->pre_ir_cache_hit || ec.other_module->mod == nullptr) {
			continue;
		}
		LLVMValueRef other_global = nullptr;
		if (ec.e->kind == Entity_Variable) {
			other_global = LLVMGetNamedGlobal(ec.other_module->mod, ec.cname);
			// Foreign globals belong to the linked library and must stay externally linked.
			if (other_global && !ec.e->Variable.is_foreign &&
			    (LLVMGetInitializer(other_global) != nullptr || LLVMIsExternallyInitialized(other_global))) {
				LLVM_SET_INTERNAL_WEAK_LINKAGE(other_global);
				if (!ec.e->Variable.is_export) {
					lb_llvm_set_hidden_visibility(other_global);
				}
			}
		} else if (ec.e->kind == Entity_Procedure) {
			other_global = LLVMGetNamedFunction(ec.other_module->mod, ec.cname);
			if (other_global && LLVMCountBasicBlocks(other_global) != 0) {
				LLVM_SET_INTERNAL_WEAK_LINKAGE(other_global);
				if (!ec.e->Procedure.is_export && !ec.e->Procedure.is_foreign) {
					lb_llvm_set_hidden_visibility(other_global);
				}
			}
		}
	}
}


gb_internal void lb_emit_init_context(lbProcedure *p, lbAddr addr) {
	TEMPORARY_ALLOCATOR_GUARD();

	GB_ASSERT(addr.kind == lbAddr_Context);
	GB_ASSERT(addr.ctx.sel.index.count == 0);

	auto args = array_make<lbValue>(temporary_allocator(), 1);
	args[0] = addr.addr;
	lb_emit_runtime_call(p, "__init_context", args);
}

gb_internal lbContextData *lb_push_context_onto_stack_from_implicit_parameter(lbProcedure *p) {
	Type *pt = base_type(p->type);
	GB_ASSERT(pt->kind == Type_Proc);
	GB_ASSERT(pt->Proc.calling_convention == ProcCC_Odin);

	String name = str_lit("__.context_ptr");

	Entity *e = alloc_entity_param(nullptr, make_token_ident(name), t_context_ptr, false, false);
	e->flags |= EntityFlag_NoAlias;

	LLVMValueRef context_ptr = LLVMGetParam(p->value, LLVMCountParams(p->value)-1);
	LLVMSetValueName2(context_ptr, cast(char const *)name.text, name.len);
	context_ptr = LLVMBuildPointerCast(p->builder, context_ptr, lb_type(p->module, e->type), "");

	lbValue param = {context_ptr, e->type};
	lb_add_entity(p->module, e, param);
	lbAddr ctx_addr = {};
	ctx_addr.kind = lbAddr_Context;
	ctx_addr.addr = param;

	lbContextData *cd = array_add_and_get(&p->context_stack);
	cd->ctx = ctx_addr;
	cd->scope_index = -1;
	cd->uses = +1; // make sure it has been used already
	return cd;
}

gb_internal lbContextData *lb_push_context_onto_stack(lbProcedure *p, lbAddr ctx) {
	ctx.kind = lbAddr_Context;
	lbContextData *cd = array_add_and_get(&p->context_stack);
	cd->ctx = ctx;
	cd->scope_index = p->scope_index;
	return cd;
}


gb_internal String lb_internal_gen_name_from_type(char const *prefix, Type *type) {
	gbString str = gb_string_make(permanent_allocator(), prefix);
	str = gb_string_appendc(str, "$$");
	gbString ct = temp_canonical_string(type);
	str = gb_string_append_length(str, ct, gb_string_length(ct));
	String proc_name = make_string(cast(u8 const *)str, gb_string_length(str));
	return proc_name;
}

gb_internal void lb_equal_proc_generate_body(lbModule *m, lbProcedure *p) {
	Type *type = p->internal_gen_type;

	Type *pt = alloc_type_pointer(type);
	LLVMTypeRef ptr_type = lb_type(m, pt);

	lb_begin_procedure_body(p);

	LLVMSetLinkage(p->value, LLVMInternalLinkage);
	// lb_add_attribute_to_proc(m, p->value, "readonly");
	lb_add_attribute_to_proc(m, p->value, "nounwind");

	LLVMValueRef x = LLVMGetParam(p->value, 0);
	LLVMValueRef y = LLVMGetParam(p->value, 1);
	x = LLVMBuildPointerCast(p->builder, x, ptr_type, "");
	y = LLVMBuildPointerCast(p->builder, y, ptr_type, "");
	lbValue lhs = {x, pt};
	lbValue rhs = {y, pt};

	lb_add_proc_attribute_at_index(p, 1+0, "nonnull");
	lb_add_proc_attribute_at_index(p, 1+1, "nonnull");

	lbBlock *block_same_ptr = lb_create_block(p, "same_ptr");
	lbBlock *block_diff_ptr = lb_create_block(p, "diff_ptr");

	lbValue same_ptr = lb_emit_comp(p, Token_CmpEq, lhs, rhs);
	lb_emit_if(p, same_ptr, block_same_ptr, block_diff_ptr);
	lb_start_block(p, block_same_ptr);
	LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_bool), 1, false));

	lb_start_block(p, block_diff_ptr);

	if (type->kind == Type_Struct) {
		type_set_offsets(type);

		lbBlock *block_false = lb_create_block(p, "bfalse");
		lbValue res = lb_const_bool(m, t_bool, true);

		for_array(i, type->Struct.fields) {
			lbBlock *next_block = lb_create_block(p, "btrue");

			lbValue pleft  = lb_emit_struct_ep(p, lhs, cast(i32)i);
			lbValue pright = lb_emit_struct_ep(p, rhs, cast(i32)i);
			lbValue left = lb_emit_load(p, pleft);
			lbValue right = lb_emit_load(p, pright);
			lbValue ok = lb_emit_comp(p, Token_CmpEq, left, right);

			lb_emit_if(p, ok, next_block, block_false);

			lb_emit_jump(p, next_block);
			lb_start_block(p, next_block);
		}

		LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_bool), 1, false));

		lb_start_block(p, block_false);

		LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_bool), 0, false));
	} else if (type->kind == Type_Union) {
		if (type_size_of(type) == 0) {
			LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_bool), 1, false));
		} else if (is_type_union_maybe_pointer(type)) {
			Type *v = type->Union.variants[0];
			Type *pv = alloc_type_pointer(v);

			lbValue left = lb_emit_load(p, lb_emit_conv(p, lhs, pv));
			lbValue right = lb_emit_load(p, lb_emit_conv(p, rhs, pv));

			lbValue ok = lb_emit_comp(p, Token_CmpEq, left, right);
			ok = lb_emit_conv(p, ok, t_bool);
			LLVMBuildRet(p->builder, ok.value);
		} else {
			lbBlock *block_false  = lb_create_block(p, "bfalse");
			lbBlock *block_switch = lb_create_block(p, "bswitch");

			lbValue left_tag  = lb_emit_load(p, lb_emit_union_tag_ptr(p, lhs));
			lbValue right_tag = lb_emit_load(p, lb_emit_union_tag_ptr(p, rhs));

			lbValue tag_eq = lb_emit_comp(p, Token_CmpEq, left_tag, right_tag);
			lb_emit_if(p, tag_eq, block_switch, block_false);

			lb_start_block(p, block_switch);

			unsigned variant_count = cast(unsigned)type->Union.variants.count;
			if (type->Union.kind != UnionType_no_nil) {
				variant_count += 1;
			}
			LLVMValueRef v_switch = LLVMBuildSwitch(p->builder, left_tag.value, block_false->block, variant_count);

			if (type->Union.kind != UnionType_no_nil) {
				lbBlock *case_block = lb_create_block(p, "bcase");
				lb_start_block(p, case_block);

				lbValue case_tag = lb_const_int(p->module, union_tag_type(type), 0);

				LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_bool), 1, false));

				LLVMAddCase(v_switch, case_tag.value, case_block->block);
			}

			for (Type *v : type->Union.variants) {
				lbBlock *case_block = lb_create_block(p, "bcase");
				lb_start_block(p, case_block);

				lbValue case_tag = lb_const_union_tag(p->module, type, v);

				Type *vp = alloc_type_pointer(v);

				lbValue left  = lb_emit_load(p, lb_emit_conv(p, lhs, vp));
				lbValue right = lb_emit_load(p, lb_emit_conv(p, rhs, vp));
				lbValue ok = lb_emit_comp(p, Token_CmpEq, left, right);
				ok = lb_emit_conv(p, ok, t_bool);

				LLVMBuildRet(p->builder, ok.value);


				LLVMAddCase(v_switch, case_tag.value, case_block->block);
			}

			lb_start_block(p, block_false);

			LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_bool), 0, false));
		}

	} else {
		lbValue left = lb_emit_load(p, lhs);
		lbValue right = lb_emit_load(p, rhs);
		lbValue ok = lb_emit_comp(p, Token_CmpEq, left, right);
		ok = lb_emit_conv(p, ok, t_bool);
		LLVMBuildRet(p->builder, ok.value);
	}

	lb_end_procedure_body(p);
}

gb_internal lbValue lb_equal_proc_for_type(lbModule *m, Type *type) {
	type = base_type(type);
	GB_ASSERT(is_type_comparable(type));

	String proc_name = lb_internal_gen_name_from_type("__$equal", type);
	lbProcedure **found = string_map_get(&m->gen_procs, proc_name);
	if (found) {
		lbProcedure *p = *found;
		GB_ASSERT(p != nullptr);
		return {p->value, p->type};
	}

	lbProcedure *p = lb_create_dummy_procedure(m, proc_name, t_equal_proc);
	string_map_set(&m->gen_procs, proc_name, p);
	p->internal_gen_type = type;
	p->generate_body = lb_equal_proc_generate_body;

	// p->generate_body(m, p);
	mpsc_enqueue(&m->procedures_to_generate, p);

	return {p->value, p->type};
}

gb_internal lbValue lb_simple_compare_hash(lbProcedure *p, Type *type, lbValue data, lbValue seed) {
	TEMPORARY_ALLOCATOR_GUARD();

	GB_ASSERT_MSG(is_type_simple_compare(type), "%s", type_to_string(type));

	auto args = array_make<lbValue>(temporary_allocator(), 3);
	args[0] = data;
	args[1] = seed;
	args[2] = lb_const_int(p->module, t_int, type_size_of(type));
	return lb_emit_runtime_call(p, runtime_default_hasher_fixed_name(p->module->info), args);
}

gb_internal void lb_add_callsite_force_inline(lbProcedure *p, lbValue ret_value) {
	if (!lb_force_inline_callsite_disabled() && !lb_force_inline_name_disabled(p->name)) {
		LLVMAddCallSiteAttribute(ret_value.value, LLVMAttributeIndex_FunctionIndex, lb_create_enum_attribute(p->module->ctx, "alwaysinline"));
	}
}

gb_internal lbValue lb_hasher_proc_for_type(lbModule *m, Type *type) {
	type = core_type(type);
	GB_ASSERT_MSG(is_type_comparable(type), "%s", type_to_string(type));

	Type *pt = alloc_type_pointer(type);

	String proc_name = lb_internal_gen_name_from_type("__$hasher", type);
	lbProcedure **found = string_map_get(&m->gen_procs, proc_name);
	if (found) {
		GB_ASSERT(*found != nullptr);
		return {(*found)->value, (*found)->type};
	}

	lbProcedure *p = lb_create_dummy_procedure(m, proc_name, t_hasher_proc);
	string_map_set(&m->gen_procs, proc_name, p);
	lb_begin_procedure_body(p);
	defer (lb_end_procedure_body(p));

	LLVMSetLinkage(p->value, LLVMInternalLinkage);
	// lb_add_attribute_to_proc(m, p->value, "readonly");
	lb_add_attribute_to_proc(m, p->value, "nounwind");

	LLVMValueRef x = LLVMGetParam(p->value, 0);
	LLVMValueRef y = LLVMGetParam(p->value, 1);
	lbValue data = {x, t_rawptr};
	lbValue seed = {y, t_uintptr};

	lb_add_proc_attribute_at_index(p, 1+0, "nonnull");
	// lb_add_proc_attribute_at_index(p, 1+0, "readonly");

	if (is_type_simple_compare(type)) {
		lbValue res = lb_simple_compare_hash(p, type, data, seed);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
		return {p->value, p->type};
	}

	TEMPORARY_ALLOCATOR_GUARD();

	if (type->kind == Type_Struct)  {
		type_set_offsets(type);
		data = lb_emit_conv(p, data, t_u8_ptr);

		auto args = array_make<lbValue>(temporary_allocator(), 2);
		for_array(i, type->Struct.fields) {
			GB_ASSERT(type->Struct.offsets != nullptr);
			i64 offset = type->Struct.offsets[i];
			Entity *field = type->Struct.fields[i];
			lbValue field_hasher = lb_hasher_proc_for_type(m, field->type);
			lbValue ptr = lb_emit_ptr_offset(p, data, lb_const_int(m, t_uintptr, offset));

			args[0] = ptr;
			args[1] = seed;
			seed = lb_emit_call(p, field_hasher, args);
		}
		LLVMBuildRet(p->builder, seed.value);
	} else if (type->kind == Type_Union)  {
		auto args = array_make<lbValue>(temporary_allocator(), 2);

		if (is_type_union_maybe_pointer(type)) {
			Type *v = type->Union.variants[0];
			lbValue variant_hasher = lb_hasher_proc_for_type(m, v);

			args[0] = data;
			args[1] = seed;
			lbValue res = lb_emit_call(p, variant_hasher, args);
			lb_add_callsite_force_inline(p, res);
			LLVMBuildRet(p->builder, res.value);
		}

		lbBlock *end_block = lb_create_block(p, "bend");
		data = lb_emit_conv(p, data, pt);

		lbValue tag_ptr = lb_emit_union_tag_ptr(p, data);
		lbValue tag = lb_emit_load(p, tag_ptr);

		LLVMValueRef v_switch = LLVMBuildSwitch(p->builder, tag.value, end_block->block, cast(unsigned)type->Union.variants.count);

		for (Type *v : type->Union.variants) {
			lbBlock *case_block = lb_create_block(p, "bcase");
			lb_start_block(p, case_block);

			lbValue case_tag = lb_const_union_tag(p->module, type, v);

			lbValue variant_hasher = lb_hasher_proc_for_type(m, v);

			args[0] = data;
			args[1] = seed;
			lbValue res = lb_emit_call(p, variant_hasher, args);
			LLVMBuildRet(p->builder, res.value);

			LLVMAddCase(v_switch, case_tag.value, case_block->block);
		}

		lb_start_block(p, end_block);
		LLVMBuildRet(p->builder, seed.value);

	} else if (type->kind == Type_Array) {
		lbAddr pres = lb_add_local_generated(p, t_uintptr, false);
		lb_addr_store(p, pres, seed);

		auto args = array_make<lbValue>(temporary_allocator(), 2);
		lbValue elem_hasher = lb_hasher_proc_for_type(m, type->Array.elem);

		auto loop_data = lb_loop_start(p, cast(isize)type->Array.count, t_i32);

		data = lb_emit_conv(p, data, pt);

		lbValue ptr = lb_emit_array_ep(p, data, loop_data.idx);
		args[0] = ptr;
		args[1] = lb_addr_load(p, pres);
		lbValue new_seed = lb_emit_call(p, elem_hasher, args);
		lb_addr_store(p, pres, new_seed);

		lb_loop_end(p, loop_data);

		lbValue res = lb_addr_load(p, pres);
		LLVMBuildRet(p->builder, res.value);
	} else if (type->kind == Type_EnumeratedArray) {
		lbAddr res = lb_add_local_generated(p, t_uintptr, false);
		lb_addr_store(p, res, seed);

		auto args = array_make<lbValue>(temporary_allocator(), 2);
		lbValue elem_hasher = lb_hasher_proc_for_type(m, type->EnumeratedArray.elem);

		auto loop_data = lb_loop_start(p, cast(isize)type->EnumeratedArray.count, t_i32);

		data = lb_emit_conv(p, data, pt);

		lbValue ptr = lb_emit_array_ep(p, data, loop_data.idx);
		args[0] = ptr;
		args[1] = lb_addr_load(p, res);
		lbValue new_seed = lb_emit_call(p, elem_hasher, args);
		lb_addr_store(p, res, new_seed);

		lb_loop_end(p, loop_data);

		lbValue vres = lb_addr_load(p, res);
		LLVMBuildRet(p->builder, vres.value);
	} else if (type->kind == Type_Matrix || type->kind == Type_SimdVector) {
		// NOTE: only reached when the element type is not simple compare (e.g. floats), so hash each
		// element with its own hasher, which keeps `+0` and `-0` hashing the same as they compare equal
		Type *elem = base_array_type(type);
		i64 count = 0;
		if (type->kind == Type_Matrix) {
			// matrices have no padding between columns (rows if #row_major)
			count = matrix_type_total_internal_elems(type);
		} else {
			count = type->SimdVector.count;
		}

		lbAddr res = lb_add_local_generated(p, t_uintptr, false);
		lb_addr_store(p, res, seed);

		auto args = array_make<lbValue>(temporary_allocator(), 2);
		lbValue elem_hasher = lb_hasher_proc_for_type(m, elem);

		auto loop_data = lb_loop_start(p, cast(isize)count, t_i32);

		lbValue elem_ptr = lb_emit_conv(p, data, alloc_type_pointer(elem));
		args[0] = lb_emit_ptr_offset(p, elem_ptr, loop_data.idx);
		args[1] = lb_addr_load(p, res);
		lbValue new_seed = lb_emit_call(p, elem_hasher, args);
		lb_addr_store(p, res, new_seed);

		lb_loop_end(p, loop_data);

		lbValue vres = lb_addr_load(p, res);
		LLVMBuildRet(p->builder, vres.value);
	} else if (is_type_cstring(type)) {
		auto args = array_make<lbValue>(temporary_allocator(), 2);
		args[0] = data;
		args[1] = seed;
		lbValue res = lb_emit_runtime_call(p, "default_hasher_cstring", args);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
	} else if (is_type_cstring16(type) || is_type_string16(type)) {
		// the length of these counts u16 units, not bytes
		auto args = array_make<lbValue>(temporary_allocator(), 2);
		args[0] = data;
		args[1] = seed;
		lbValue res = lb_emit_runtime_call(p, is_type_cstring16(type) ? "default_hasher_cstring16" : "default_hasher_string16", args);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
	} else if (is_type_string(type)) {
		auto args = array_make<lbValue>(temporary_allocator(), 2);
		args[0] = data;
		args[1] = seed;
		lbValue res = lb_emit_runtime_call(p, "default_hasher_string", args);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
	} else if (is_type_float(type)) {
		lbValue ptr = lb_emit_conv(p, data, pt);
		lbValue v = lb_emit_load(p, ptr);
		v = lb_emit_conv(p, v, t_f64);

		auto args = array_make<lbValue>(temporary_allocator(), 2);
		args[0] = v;
		args[1] = seed;
		lbValue res = lb_emit_runtime_call(p, "default_hasher_f64", args);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
	} else if (is_type_complex(type)) {
		lbValue ptr = lb_emit_conv(p, data, pt);
		lbValue xp = lb_emit_struct_ep(p, ptr, 0);
		lbValue yp = lb_emit_struct_ep(p, ptr, 1);

		lbValue x = lb_emit_conv(p, lb_emit_load(p, xp), t_f64);
		lbValue y = lb_emit_conv(p, lb_emit_load(p, yp), t_f64);

		auto args = array_make<lbValue>(temporary_allocator(), 3);
		args[0] = x;
		args[1] = y;
		args[2] = seed;
		lbValue res = lb_emit_runtime_call(p, "default_hasher_complex128", args);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
	} else if (is_type_quaternion(type)) {
		lbValue ptr = lb_emit_conv(p, data, pt);
		lbValue xp = lb_emit_struct_ep(p, ptr, 0);
		lbValue yp = lb_emit_struct_ep(p, ptr, 1);
		lbValue zp = lb_emit_struct_ep(p, ptr, 2);
		lbValue wp = lb_emit_struct_ep(p, ptr, 3);

		lbValue x = lb_emit_conv(p, lb_emit_load(p, xp), t_f64);
		lbValue y = lb_emit_conv(p, lb_emit_load(p, yp), t_f64);
		lbValue z = lb_emit_conv(p, lb_emit_load(p, zp), t_f64);
		lbValue w = lb_emit_conv(p, lb_emit_load(p, wp), t_f64);

		auto args = array_make<lbValue>(temporary_allocator(), 5);
		args[0] = x;
		args[1] = y;
		args[2] = z;
		args[3] = w;
		args[4] = seed;
		lbValue res = lb_emit_runtime_call(p, "default_hasher_quaternion256", args);
		lb_add_callsite_force_inline(p, res);
		LLVMBuildRet(p->builder, res.value);
	} else {
		GB_PANIC("Unhandled type for hasher: %s", type_to_string(type));
	}

	return {p->value, p->type};
}


#define LLVM_SET_VALUE_NAME(value, name) LLVMSetValueName2((value), (name), gb_count_of((name))-1);

struct lbMapKVH {
	lbValue mask; // capacity-1
	lbValue ks;   // ^Key
	lbValue vs;   // ^Value
	lbValue hs;   // ^uintptr
};

gb_internal lbMapKVH lb_map_kvh_data_static(lbProcedure *p, Type *type, lbValue map) {
	// NOTE(bill): This assumes that the map has been allocated already (i.e. `data != 0`)

	lbModule *m = p->module;
	lbValue one = lb_const_int(m, t_uintptr, 1);

	lbValue data     = lb_emit_struct_ev(p, map, 0);
	lbValue log2_cap = lb_emit_arith(p, Token_And, data, lb_const_int(m, t_uintptr, MAP_CACHE_LINE_SIZE-1), t_uintptr);
	lbValue capacity = lb_emit_arith(p, Token_Shl, one, log2_cap, t_uintptr);
	LLVM_SET_VALUE_NAME(capacity.value, "capacity");

	lbMapKVH res = {};
	res.mask = lb_emit_arith(p, Token_Sub, capacity, one, t_uintptr);
	LLVM_SET_VALUE_NAME(res.mask.value, "mask");

	lbValue ks = lb_map_data_uintptr(p, map);
	lbValue vs = lb_map_cell_index_static(p, type->Map.key, ks, capacity);
	lbValue hs = lb_map_cell_index_static(p, type->Map.value, vs, capacity);

	res.ks = lb_emit_conv(p, ks, alloc_type_pointer(type->Map.key));
	res.vs = lb_emit_conv(p, vs, alloc_type_pointer(type->Map.value));
	res.hs = lb_emit_conv(p, hs, alloc_type_pointer(t_uintptr));

	LLVM_SET_VALUE_NAME(res.ks.value, "ks");
	LLVM_SET_VALUE_NAME(res.vs.value, "vs");
	LLVM_SET_VALUE_NAME(res.hs.value, "hs");
	return res;
}


gb_internal lbValue lb_map_get_proc_for_type(lbModule *m, Type *type) {
	GB_ASSERT(!build_context.dynamic_map_calls);
	type = base_type(type);
	GB_ASSERT(type->kind == Type_Map);

	String proc_name = lb_internal_gen_name_from_type("__$map_get", type);
	lbProcedure **found = string_map_get(&m->gen_procs, proc_name);
	if (found) {
		GB_ASSERT(*found != nullptr);
		return {(*found)->value, (*found)->type};
	}

	lbProcedure *p = lb_create_dummy_procedure(m, proc_name, t_map_get_proc);
	string_map_set(&m->gen_procs, proc_name, p);

	p->internal_gen_type = type;

	lb_begin_procedure_body(p);
	defer (lb_end_procedure_body(p));

	LLVMSetLinkage(p->value, LLVMInternalLinkage);
	lb_add_attribute_to_proc(m, p->value, "nounwind");
	if (build_context.ODIN_DEBUG) {
		lb_add_attribute_to_proc(m, p->value, "noinline");
	}

	LLVMValueRef x = LLVMGetParam(p->value, 0);
	LLVMValueRef y = LLVMGetParam(p->value, 1);
	LLVMValueRef z = LLVMGetParam(p->value, 2);
	lbValue map_ptr = {x, t_rawptr};
	lbValue h       = {y, t_uintptr};
	lbValue key_ptr = {z, t_rawptr};

	LLVM_SET_VALUE_NAME(h.value, "hash");

	lb_add_proc_attribute_at_index(p, 1+0, "nonnull");
	lb_add_proc_attribute_at_index(p, 1+0, "readonly");

	lb_add_proc_attribute_at_index(p, 1+2, "nonnull");
	lb_add_proc_attribute_at_index(p, 1+2, "readonly");

	lbBlock *loop_block         = lb_create_block(p, "loop");
	lbBlock *hash_block         = lb_create_block(p, "hash");
	lbBlock *key_compare_block  = lb_create_block(p, "key_compare");
	lbBlock *empty_block        = lb_create_block(p, "empty");
	lbBlock *probe_block        = lb_create_block(p, "probe");
	lbBlock *increment_block    = lb_create_block(p, "increment");
	lbBlock *value_block        = lb_create_block(p, "value");
	lbBlock *nil_block          = lb_create_block(p, "nil");

	map_ptr = lb_emit_conv(p, map_ptr, t_raw_map_ptr);
	LLVM_SET_VALUE_NAME(map_ptr.value, "map_ptr");

	lbValue map = lb_emit_load(p, map_ptr);
	LLVM_SET_VALUE_NAME(map.value, "map");

	lbValue length = lb_map_len(p, map);
	LLVM_SET_VALUE_NAME(length.value, "length");

	lb_emit_if(p, lb_emit_comp(p, Token_CmpEq, length, lb_const_nil(m, t_int)), nil_block, hash_block);
	lb_start_block(p, hash_block);

	key_ptr = lb_emit_conv(p, key_ptr, alloc_type_pointer(type->Map.key));
	LLVM_SET_VALUE_NAME(key_ptr.value, "key_ptr");
	lbValue key = lb_emit_load(p, key_ptr);
	LLVM_SET_VALUE_NAME(key.value, "key");

	lbAddr pos = lb_add_local_generated(p, t_uintptr, false);
	lbAddr distance = lb_add_local_generated(p, t_uintptr, true);
	LLVM_SET_VALUE_NAME(pos.addr.value, "pos");
	LLVM_SET_VALUE_NAME(distance.addr.value, "distance");

	// NOTE(bill): length != 0, so the map has been allocated
	lbMapKVH kvh = lb_map_kvh_data_static(p, type, map);
	lbValue mask = kvh.mask;
	lbValue ks = kvh.ks;
	lbValue vs = kvh.vs;
	lbValue hs = kvh.hs;

	lb_addr_store(p, pos, lb_emit_arith(p, Token_And, h, mask, t_uintptr));

	lbValue zero_uintptr = lb_const_int(m, t_uintptr, 0);
	lbValue one_uintptr = lb_const_int(m, t_uintptr, 1);

	lb_emit_jump(p, loop_block);
	lb_start_block(p, loop_block);

	lbValue element_hash = lb_emit_load(p, lb_emit_ptr_offset(p, hs, lb_addr_load(p, pos)));
	LLVM_SET_VALUE_NAME(element_hash.value, "element_hash");

	// `h` is never empty nor a tombstone, so check for a match first
	lb_emit_if(p, lb_emit_comp(p, Token_CmpEq, element_hash, h), key_compare_block, empty_block);

	lb_start_block(p, empty_block);
	lb_emit_if(p, lb_emit_comp(p, Token_CmpEq, element_hash, zero_uintptr), nil_block, probe_block);

	lb_start_block(p, probe_block);
	{
		lbValue probe_distance = lb_emit_arith(p, Token_Sub, lb_addr_load(p, pos), element_hash, t_uintptr);
		probe_distance = lb_emit_arith(p, Token_And, probe_distance, mask, t_uintptr);
		LLVM_SET_VALUE_NAME(probe_distance.value, "probe_distance");

		lbValue cond = lb_emit_comp(p, Token_Gt, lb_addr_load(p, distance), probe_distance);
		lb_emit_if(p, cond, nil_block, increment_block);
	}

	lb_start_block(p, key_compare_block);
	{
		lbValue element_key = lb_map_cell_index_static(p, type->Map.key, ks, lb_addr_load(p, pos));
		element_key = lb_emit_conv(p, element_key, ks.type);

		LLVM_SET_VALUE_NAME(element_key.value, "element_key_ptr");
		lbValue cond = lb_emit_comp(p, Token_CmpEq, lb_emit_load(p, element_key), key);
		lb_emit_if(p, cond, value_block, increment_block);
	}

	lb_start_block(p, value_block);
	{
		lbValue element_value = lb_map_cell_index_static(p, type->Map.value, vs, lb_addr_load(p, pos));
		LLVM_SET_VALUE_NAME(element_value.value, "element_value_ptr");
		element_value = lb_emit_conv(p, element_value, t_rawptr);
		LLVMBuildRet(p->builder, element_value.value);
	}

	lb_start_block(p, increment_block);
	{
		lbValue pp = lb_addr_load(p, pos);
		pp = lb_emit_arith(p, Token_Add, pp, one_uintptr, t_uintptr);
		pp = lb_emit_arith(p, Token_And, pp, mask, t_uintptr);
		lb_addr_store(p, pos, pp);
		lb_emit_increment(p, distance.addr);
	}
	lb_emit_jump(p, loop_block);

	lb_start_block(p, nil_block);
	{
		lbValue res = lb_const_nil(m, t_rawptr);
		LLVMBuildRet(p->builder, res.value);
	}


	return {p->value, p->type};
}

// gb_internal void lb_debug_print(lbProcedure *p, String const &str) {
// 	auto args = array_make<lbValue>(heap_allocator(), 1);
// 	args[0] = lb_const_string(p->module, str);
// 	lb_emit_runtime_call(p, "print_string", args);
// }

gb_internal lbValue lb_map_set_proc_for_type(lbModule *m, Type *type) {
	TEMPORARY_ALLOCATOR_GUARD();

	GB_ASSERT(!build_context.dynamic_map_calls);
	type = base_type(type);
	GB_ASSERT(type->kind == Type_Map);

	String proc_name = lb_internal_gen_name_from_type("__$map_set", type);
	lbProcedure **found = string_map_get(&m->gen_procs, proc_name);
	if (found) {
		GB_ASSERT(*found != nullptr);
		return {(*found)->value, (*found)->type};
	}

	lbProcedure *p = lb_create_dummy_procedure(m, proc_name, t_map_set_proc);
	string_map_set(&m->gen_procs, proc_name, p);
	lb_begin_procedure_body(p);
	defer (lb_end_procedure_body(p));

	LLVMSetLinkage(p->value, LLVMInternalLinkage);
	lb_add_attribute_to_proc(m, p->value, "nounwind");
	if (build_context.ODIN_DEBUG) {
		lb_add_attribute_to_proc(m, p->value, "noinline");
	}

	lbValue map_ptr      = {LLVMGetParam(p->value, 0), t_rawptr};
	lbValue hash_param   = {LLVMGetParam(p->value, 1), t_uintptr};
	lbValue key_ptr      = {LLVMGetParam(p->value, 2), t_rawptr};
	lbValue value_ptr    = {LLVMGetParam(p->value, 3), t_rawptr};
	lbValue location_ptr = {LLVMGetParam(p->value, 4), t_source_code_location_ptr};

	map_ptr = lb_emit_conv(p, map_ptr, alloc_type_pointer(type));
	key_ptr = lb_emit_conv(p, key_ptr, alloc_type_pointer(type->Map.key));

	LLVM_SET_VALUE_NAME(map_ptr.value,      "map_ptr");
	LLVM_SET_VALUE_NAME(hash_param.value,   "hash_param");
	LLVM_SET_VALUE_NAME(key_ptr.value,      "key_ptr");
	LLVM_SET_VALUE_NAME(value_ptr.value,    "value_ptr");
	LLVM_SET_VALUE_NAME(location_ptr.value, "location");

	lb_add_proc_attribute_at_index(p, 1+0, "nonnull");
	lb_add_proc_attribute_at_index(p, 1+0, "noalias");

	lb_add_proc_attribute_at_index(p, 1+2, "nonnull");
	if (!are_types_identical(type->Map.key, type->Map.value)) {
		lb_add_proc_attribute_at_index(p, 1+2, "noalias");
	}
	lb_add_proc_attribute_at_index(p, 1+2, "readonly");

	lb_add_proc_attribute_at_index(p, 1+3, "nonnull");
	if (!are_types_identical(type->Map.key, type->Map.value)) {
		lb_add_proc_attribute_at_index(p, 1+3, "noalias");
	}
	lb_add_proc_attribute_at_index(p, 1+3, "readonly");

	lb_add_proc_attribute_at_index(p, 1+4, "nonnull");
	lb_add_proc_attribute_at_index(p, 1+4, "noalias");
	lb_add_proc_attribute_at_index(p, 1+4, "readonly");

	lbAddr hash_addr = lb_add_local_generated(p, t_uintptr, false);
	lb_addr_store(p, hash_addr, hash_param);
	LLVM_SET_VALUE_NAME(hash_addr.addr.value, "hash");

	////
	lbValue found_ptr = {};
	{
		lbValue map_get_proc = lb_map_get_proc_for_type(m, type);

		auto args = array_make<lbValue>(temporary_allocator(), 3);
		args[0] = lb_emit_conv(p, map_ptr, t_rawptr);
		args[1] = lb_addr_load(p, hash_addr);
		args[2] = key_ptr;

		found_ptr = lb_emit_call(p, map_get_proc, args);
	}
	LLVM_SET_VALUE_NAME(found_ptr.value, "found_ptr");


	lbBlock *found_block      = lb_create_block(p, "found");
	lbBlock *check_grow_block = lb_create_block(p, "check-grow");
	lbBlock *grow_fail_block  = lb_create_block(p, "grow-fail");
	lbBlock *insert_block     = lb_create_block(p, "insert");
	lbBlock *check_has_grown_block = lb_create_block(p, "check-has-grown");
	lbBlock *rehash_block     = lb_create_block(p, "rehash");

	// NOTE(bill): Unoptimized builds always insert through the runtime, keeping the code for each map type small
	lbBlock *slot_block = nullptr;
	if (build_context.optimization_level >= OptimizationLevel_Size) {
		slot_block = lb_create_block(p, "slot");
	}

	lb_emit_if(p, lb_emit_comp_against_nil(p, Token_NotEq, found_ptr), found_block, check_grow_block);
	lb_start_block(p, found_block);
	{
		lb_mem_copy_non_overlapping(p, found_ptr, value_ptr, lb_const_int(m, t_int, type_size_of(type->Map.value)));
		LLVMBuildRet(p->builder, lb_emit_conv(p, found_ptr, t_rawptr).value);
	}
	lb_start_block(p, check_grow_block);


	lbValue map_info = lb_gen_map_info_ptr(p->module, type);
	LLVM_SET_VALUE_NAME(map_info.value, "map_info");

	{
		auto args = array_make<lbValue>(temporary_allocator(), 3);
		args[0] = lb_emit_conv(p, map_ptr, t_rawptr);
		args[1] = map_info;
		args[2] = lb_emit_load(p, location_ptr);
		lbValue grow_err_and_has_grown = lb_emit_runtime_call(p, "__dynamic_map_check_grow", args);
		lbValue grow_err = lb_emit_struct_ev(p, grow_err_and_has_grown, 0);
		lbValue has_grown = lb_emit_struct_ev(p, grow_err_and_has_grown, 1);
		LLVM_SET_VALUE_NAME(grow_err.value,  "grow_err");
		LLVM_SET_VALUE_NAME(has_grown.value, "has_grown");

		lb_emit_if(p, lb_emit_comp_against_nil(p, Token_NotEq, grow_err), grow_fail_block, check_has_grown_block);

		lb_start_block(p, grow_fail_block);
		LLVMBuildRet(p->builder, LLVMConstNull(lb_type(m, t_rawptr)));

		lb_start_block(p, check_has_grown_block);

		lb_emit_if(p, has_grown, rehash_block, slot_block != nullptr ? slot_block : insert_block);
		lb_start_block(p, rehash_block);
		lbValue key = lb_emit_load(p, key_ptr);
		lbValue new_hash = lb_gen_map_key_hash(p, map_ptr, key, nullptr);
		LLVM_SET_VALUE_NAME(new_hash.value, "new_hash");
		lb_addr_store(p, hash_addr, new_hash);
		lb_emit_jump(p, insert_block);
	}

	if (slot_block != nullptr) {
		lbBlock *slot_loop_block  = lb_create_block(p, "slot-loop");
		lbBlock *slot_used_block  = lb_create_block(p, "slot-used");
		lbBlock *slot_probe_block = lb_create_block(p, "slot-probe");
		lbBlock *slot_next_block  = lb_create_block(p, "slot-next");
		lbBlock *place_block      = lb_create_block(p, "place");
		lbBlock *scan_block       = lb_create_block(p, "scan");
		lbBlock *displace_block   = lb_create_block(p, "displace");

		lb_start_block(p, slot_block);

		lbValue map = lb_emit_load(p, lb_emit_conv(p, map_ptr, t_raw_map_ptr));
		lbMapKVH kvh = lb_map_kvh_data_static(p, type, map);
		lbValue h = lb_addr_load(p, hash_addr);

		lbValue zero_uintptr   = lb_const_int(m, t_uintptr, 0);
		lbValue tombstone_mask = lb_const_int(m, t_uintptr, 1ull << (8*type_size_of(t_uintptr) - 1));
		lbValue key_size       = lb_const_int(m, t_int, type_size_of(type->Map.key));
		lbValue value_size     = lb_const_int(m, t_int, type_size_of(type->Map.value));

		auto hash_ptr_at = [&](lbValue slot) -> lbValue {
			return lb_emit_ptr_offset(p, kvh.hs, slot);
		};
		auto is_empty = [&](lbValue hash) -> lbValue {
			return lb_emit_comp(p, Token_CmpEq, hash, zero_uintptr);
		};
		auto is_tombstone = [&](lbValue hash) -> lbValue {
			return lb_emit_comp(p, Token_NotEq, lb_emit_arith(p, Token_And, hash, tombstone_mask, t_uintptr), zero_uintptr);
		};
		// map_probe_distance inlined
		auto probe_distance_of = [&](lbValue hash, lbValue slot) -> lbValue {
			return lb_emit_arith(p, Token_And, lb_emit_arith(p, Token_Sub, slot, hash, t_uintptr), kvh.mask, t_uintptr);
		};
		auto next_slot = [&](lbAddr slot) {
			lbValue next = lb_emit_arith(p, Token_Add, lb_addr_load(p, slot), lb_const_int(m, t_uintptr, 1), t_uintptr);
			lb_addr_store(p, slot, lb_emit_arith(p, Token_And, next, kvh.mask, t_uintptr));
		};

		lbAddr pos = lb_add_local_generated(p, t_uintptr, false);
		lbAddr distance = lb_add_local_generated(p, t_uintptr, true);
		LLVM_SET_VALUE_NAME(pos.addr.value,      "slot_pos");
		LLVM_SET_VALUE_NAME(distance.addr.value, "slot_distance");
		lb_addr_store(p, pos, lb_emit_arith(p, Token_And, h, kvh.mask, t_uintptr));

		lb_emit_jump(p,   slot_loop_block);
		lb_start_block(p, slot_loop_block);

		lbValue element_hash = lb_emit_load(p, hash_ptr_at(lb_addr_load(p, pos)));
		LLVM_SET_VALUE_NAME(element_hash.value, "slot_hash");

		lb_emit_if(p, is_empty(element_hash), place_block, slot_used_block);

		lb_start_block(p, slot_used_block);
		lb_emit_if(p, is_tombstone(element_hash), insert_block, slot_probe_block);

		lb_start_block(p, slot_probe_block);
		{
			lbValue probe_distance = probe_distance_of(element_hash, lb_addr_load(p, pos));
			lb_emit_if(p, lb_emit_comp(p, Token_Gt, lb_addr_load(p, distance), probe_distance), scan_block, slot_next_block);
		}

		lb_start_block(p, slot_next_block);
		{
			next_slot(pos);
			lb_emit_increment(p, distance.addr);
			lb_emit_jump(p, slot_loop_block);
		}

		lb_start_block(p, place_block);
		{
			lbValue slot = lb_addr_load(p, pos);
			lbValue key_dst   = lb_map_cell_index_static(p, type->Map.key,   kvh.ks, slot);
			lbValue value_dst = lb_map_cell_index_static(p, type->Map.value, kvh.vs, slot);
			lb_mem_copy_non_overlapping(p, key_dst,   key_ptr,   key_size);
			lb_mem_copy_non_overlapping(p, value_dst, value_ptr, value_size);
			lb_emit_store(p, hash_ptr_at(slot), h);

			lb_emit_increment(p, lb_map_len_ptr(p, map_ptr));

			LLVMBuildRet(p->builder, lb_emit_conv(p, value_dst, t_rawptr).value);
		}

		// NOTE(bill): The entry takes over this slot.
		// If no tombstone comes before the next empty slot, do what map_insert_hash_dynamic` does without them:
		// carry each displaced entry on to the next slot whose entry it is poorer than, until an empty slot
		lb_start_block(p, scan_block);
		{
			lbBlock *scan_loop_block = lb_create_block(p, "scan-loop");
			lbBlock *scan_used_block = lb_create_block(p, "scan-used");
			lbBlock *scan_next_block = lb_create_block(p, "scan-next");

			lbAddr scan = lb_add_local_generated(p, t_uintptr, false);
			lb_addr_store(p, scan, lb_addr_load(p, pos));

			lb_emit_jump(p,   scan_loop_block);
			lb_start_block(p, scan_loop_block);
			lbValue scan_hash = lb_emit_load(p, hash_ptr_at(lb_addr_load(p, scan)));
			lb_emit_if(p, is_empty(scan_hash), displace_block, scan_used_block);

			lb_start_block(p, scan_used_block);
			lb_emit_if(p, is_tombstone(scan_hash), insert_block, scan_next_block);

			lb_start_block(p, scan_next_block);
			next_slot(scan);
			lb_emit_jump(p, scan_loop_block);
		}

		lb_start_block(p, displace_block);
		{
			lbBlock *swap_loop_block  = lb_create_block(p, "swap-loop");
			lbBlock *swap_probe_block = lb_create_block(p, "swap-probe");
			lbBlock *swap_block       = lb_create_block(p, "swap");
			lbBlock *swap_next_block  = lb_create_block(p, "swap-next");
			lbBlock *swap_place_block = lb_create_block(p, "swap-place");

			lbValue value_dst = lb_map_cell_index_static(p, type->Map.value, kvh.vs, lb_addr_load(p, pos));

			lbAddr carried_key   = lb_add_local_generated(p, type->Map.key,   false);
			lbAddr carried_value = lb_add_local_generated(p, type->Map.value, false);
			lbAddr carried_hash  = lb_add_local_generated(p, t_uintptr,       false);
			lbAddr temp_key      = lb_add_local_generated(p, type->Map.key,   false);
			lbAddr temp_value    = lb_add_local_generated(p, type->Map.value, false);
			lb_mem_copy_non_overlapping(p, carried_key.addr,   key_ptr,   key_size);
			lb_mem_copy_non_overlapping(p, carried_value.addr, value_ptr, value_size);
			lb_addr_store(p, carried_hash, h);

			auto swap_memory = [&](lbValue a, lbValue b, lbValue temp, lbValue size) {
				lb_mem_copy_non_overlapping(p, temp, a,    size);
				lb_mem_copy_non_overlapping(p, a,    b,    size);
				lb_mem_copy_non_overlapping(p, b,    temp, size);
			};

			lb_emit_jump(p,   swap_loop_block);
			lb_start_block(p, swap_loop_block);
			lbValue slot       = lb_addr_load(p, pos);
			lbValue key_cell   = lb_map_cell_index_static(p, type->Map.key,   kvh.ks, slot);
			lbValue value_cell = lb_map_cell_index_static(p, type->Map.value, kvh.vs, slot);
			lbValue slot_hash  = lb_emit_load(p, hash_ptr_at(slot));
			lb_emit_if(p, is_empty(slot_hash), swap_place_block, swap_probe_block);

			lb_start_block(p, swap_probe_block);
			lbValue probe_distance = probe_distance_of(slot_hash, slot);
			lb_emit_if(p, lb_emit_comp(p, Token_Gt, lb_addr_load(p, distance), probe_distance), swap_block, swap_next_block);

			lb_start_block(p, swap_block);
			swap_memory(key_cell,   carried_key.addr,   temp_key.addr,   key_size);
			swap_memory(value_cell, carried_value.addr, temp_value.addr, value_size);
			lb_emit_store(p, hash_ptr_at(slot), lb_addr_load(p, carried_hash));
			lb_addr_store(p, carried_hash, slot_hash);
			lb_addr_store(p, distance, probe_distance);
			lb_emit_jump(p, swap_next_block);

			lb_start_block(p, swap_next_block);
			next_slot(pos);
			lb_emit_increment(p, distance.addr);
			lb_emit_jump(p, swap_loop_block);

			lb_start_block(p, swap_place_block);
			lb_mem_copy_non_overlapping(p, key_cell,   carried_key.addr,   key_size);
			lb_mem_copy_non_overlapping(p, value_cell, carried_value.addr, value_size);
			lb_emit_store(p, hash_ptr_at(slot), lb_addr_load(p, carried_hash));

			lb_emit_increment(p, lb_map_len_ptr(p, map_ptr));

			LLVMBuildRet(p->builder, lb_emit_conv(p, value_dst, t_rawptr).value);
		}
	}

	lb_start_block(p, insert_block);
	{
		auto args = array_make<lbValue>(temporary_allocator(), 5);
		args[0] = lb_emit_conv(p, map_ptr, t_rawptr);
		args[1] = map_info;
		args[2] = lb_addr_load(p, hash_addr);
		args[3] = lb_emit_conv(p, key_ptr,   t_uintptr);
		args[4] = lb_emit_conv(p, value_ptr, t_uintptr);

		lbValue result = lb_emit_runtime_call(p, "map_insert_hash_dynamic", args);

		lb_emit_increment(p, lb_map_len_ptr(p, map_ptr));

		LLVMBuildRet(p->builder, lb_emit_conv(p, result, t_rawptr).value);
	}

	return {p->value, p->type};
}

// A read-only table of the element size of each field of an #soa type, for intrinsics.type_soa_field_sizes
gb_internal lbValue lb_gen_soa_field_sizes_ptr(lbModule *m, Type *type) {
	lbAddr *found = map_get(&m->soa_field_sizes_map, type);
	if (found) {
		return found->addr;
	}

	Type *soa = base_type(type);
	isize count = soa_field_count(soa);
	Type *table_type = alloc_type_array(t_int, count);

	LLVMValueRef *sizes = gb_alloc_array(temporary_allocator(), LLVMValueRef, count);
	for (isize i = 0; i < count; i++) {
		Type *column = base_type(soa->Struct.fields[i]->type);
		Type *field_type = column->kind == Type_Array ? column->Array.elem : column->MultiPointer.elem;
		sizes[i] = lb_const_int(m, t_int, type_size_of(field_type)).value;
	}
	lbValue table = {llvm_const_array(m, lb_type(m, t_int), sizes, count), table_type};

	lbAddr addr = lb_add_global_generated_with_name(m, table_type, table, lb_internal_gen_name_from_type("ggv$soa_field_sizes", type));
	lb_make_global_private_const(addr);

	map_set(&m->soa_field_sizes_map, type, addr);
	return addr.addr;
}

gb_internal lbValue lb_gen_map_cell_info_ptr(lbModule *m, Type *type) {
	lbAddr *found = map_get(&m->map_cell_info_map, type);
	if (found) {
		return found->addr;
	}

	i64 size = 0, len = 0;
	map_cell_size_and_len(type, &size, &len);

	LLVMValueRef const_values[4] = {};
	const_values[0] = lb_const_int(m, t_uintptr, type_size_of(type)).value;
	const_values[1] = lb_const_int(m, t_uintptr, type_align_of(type)).value;
	const_values[2] = lb_const_int(m, t_uintptr, size).value;
	const_values[3] = lb_const_int(m, t_uintptr, len).value;
	LLVMValueRef llvm_res =  llvm_const_named_struct(m, t_map_cell_info, const_values, gb_count_of(const_values));
	lbValue res = {llvm_res, t_map_cell_info};

	lbAddr addr = lb_add_global_generated_with_name(m, t_map_cell_info, res, lb_internal_gen_name_from_type("ggv$map_cell_info", type));
	lb_make_global_private_const(addr);

	map_set(&m->map_cell_info_map, type, addr);

	return addr.addr;
}
gb_internal lbValue lb_gen_map_info_ptr(lbModule *m, Type *map_type) {
	map_type = base_type(map_type);
	GB_ASSERT(map_type->kind == Type_Map);

	lbAddr *found = map_get(&m->map_info_map, map_type);
	if (found) {
		return found->addr;
	}

	GB_ASSERT(t_map_info != nullptr);
	GB_ASSERT(t_map_cell_info != nullptr);

	LLVMValueRef key_cell_info   = lb_gen_map_cell_info_ptr(m, map_type->Map.key).value;
	LLVMValueRef value_cell_info = lb_gen_map_cell_info_ptr(m, map_type->Map.value).value;

	LLVMValueRef const_values[4] = {};
	const_values[0] = key_cell_info;
	const_values[1] = value_cell_info;
	const_values[2] = lb_hasher_proc_for_type(m, map_type->Map.key).value;
	const_values[3] = lb_equal_proc_for_type(m, map_type->Map.key).value;

	LLVMValueRef llvm_res = llvm_const_named_struct(m, t_map_info, const_values, gb_count_of(const_values));
	lbValue res = {llvm_res, t_map_info};

	lbAddr addr = lb_add_global_generated_with_name(m, t_map_info, res, lb_internal_gen_name_from_type("ggv$map_info", map_type));
	lb_make_global_private_const(addr);

	map_set(&m->map_info_map, map_type, addr);
	return addr.addr;
}

gb_internal lbValue lb_const_hash(lbModule *m, lbValue key, Type *key_type) {
	if (true) {
		return {};
	}

	lbValue hashed_key = {};

#if 0
	if (lb_is_const(key)) {
		u64 hash = 0xcbf29ce484222325;
		if (is_type_cstring(key_type)) {
			size_t length = 0;
			char const *text = LLVMGetAsString(key.value, &length);
			hash = fnv64a(text, cast(isize)length);
		} else if (is_type_string(key_type)) {
			unsigned data_indices[] = {0};
			unsigned len_indices[] = {1};
			LLVMValueRef data = LLVMConstExtractValue(key.value, data_indices, gb_count_of(data_indices));
			LLVMValueRef len  = LLVMConstExtractValue(key.value, len_indices,  gb_count_of(len_indices));
			i64 length = LLVMConstIntGetSExtValue(len);
			char const *text = nullptr;
			if (false && length != 0) {
			if (LLVMGetConstOpcode(data) != LLVMGetElementPtr) {
					return {};
				}
				// TODO(bill): THIS IS BROKEN! THIS NEEDS FIXING :P

				size_t ulength = 0;
				text = LLVMGetAsString(data, &ulength);
				gb_printf_err("%lld %llu %s\n", length, ulength, text);
				length = gb_min(length, cast(i64)ulength);
			}
			hash = fnv64a(text, cast(isize)length);
		} else {
			return {};
		}
		// TODO(bill): other const hash types

		if (build_context.word_size == 4) {
			hash &= 0xffffffffull;
		}
		hashed_key = lb_const_int(m, t_uintptr, hash);
	}
#endif
	return hashed_key;
}

gb_internal lbValue lb_gen_map_key_hash(lbProcedure *p, lbValue const &map_ptr, lbValue key, lbValue *key_ptr_) {
	TEMPORARY_ALLOCATOR_GUARD();

	Type* key_type = base_type(type_deref(map_ptr.type))->Map.key;

	lbValue real_key = lb_emit_conv(p, key, key_type);

	lbValue key_ptr = lb_address_from_load_or_generate_local(p, real_key);
	key_ptr = lb_emit_conv(p, key_ptr, t_rawptr);

	if (key_ptr_) *key_ptr_ = key_ptr;

	lbValue hashed_key = lb_const_hash(p->module, real_key, key_type);
	if (hashed_key.value == nullptr) {
		lbValue hasher = lb_hasher_proc_for_type(p->module, key_type);

		lbValue seed = {};
		{
			auto args = array_make<lbValue>(temporary_allocator(), 1);
			args[0] = lb_map_data_uintptr(p, lb_emit_load(p, map_ptr));
			seed = lb_emit_runtime_call(p, "map_seed_from_map_data", args);
		}

		auto args = array_make<lbValue>(temporary_allocator(), 2);
		args[0] = key_ptr;
		args[1] = seed;
		hashed_key = lb_emit_call(p, hasher, args);
	}

	return hashed_key;
}

gb_internal lbValue lb_internal_dynamic_map_get_ptr(lbProcedure *p, lbValue const &map_ptr, lbValue const &key) {
	TEMPORARY_ALLOCATOR_GUARD();

	Type *map_type = base_type(type_deref(map_ptr.type));
	GB_ASSERT(map_type->kind == Type_Map);

	lbValue ptr = {};
	lbValue key_ptr = {};
	lbValue hash = lb_gen_map_key_hash(p, map_ptr, key, &key_ptr);

	if (build_context.dynamic_map_calls) {
		auto args = array_make<lbValue>(temporary_allocator(), 4);
		args[0] = lb_emit_transmute(p, map_ptr, t_raw_map_ptr);
		args[1] = lb_gen_map_info_ptr(p->module, map_type);
		args[2] = hash;
		args[3] = key_ptr;

		ptr = lb_emit_runtime_call(p, "__dynamic_map_get", args);
	} else {
		lbValue map_get_proc = lb_map_get_proc_for_type(p->module, map_type);

		auto args = array_make<lbValue>(temporary_allocator(), 3);
		args[0] = lb_emit_conv(p, map_ptr, t_rawptr);
		args[1] = hash;
		args[2] = key_ptr;

		ptr = lb_emit_call(p, map_get_proc, args);
	}
	return lb_emit_conv(p, ptr, alloc_type_pointer(map_type->Map.value));
}

gb_internal void lb_internal_dynamic_map_set(lbProcedure *p, lbValue const &map_ptr, Type *map_type,
                                             lbValue const &map_key, lbValue const &map_value, Ast *node) {
	TEMPORARY_ALLOCATOR_GUARD();

	map_type = base_type(map_type);
	GB_ASSERT(map_type->kind == Type_Map);

	lbValue key_ptr = {};
	lbValue hash = lb_gen_map_key_hash(p, map_ptr, map_key, &key_ptr);

	lbValue v = lb_emit_conv(p, map_value, map_type->Map.value);
	lbValue value_ptr = lb_address_from_load_or_generate_local(p, v);

	if (build_context.dynamic_map_calls) {
		auto args = array_make<lbValue>(temporary_allocator(), 6);
		args[0] = lb_emit_conv(p, map_ptr, t_raw_map_ptr);
		args[1] = lb_gen_map_info_ptr(p->module, map_type);
		args[2] = hash;
		args[3] = lb_emit_conv(p, key_ptr, t_rawptr);
		args[4] = lb_emit_conv(p, value_ptr, t_rawptr);
		args[5] = lb_emit_source_code_location_as_global(p, node);
		lb_emit_runtime_call(p, "__dynamic_map_set", args);
	} else {
		lbValue map_set_proc = lb_map_set_proc_for_type(p->module, map_type);

		auto args = array_make<lbValue>(temporary_allocator(), 5);
		args[0] = lb_emit_conv(p, map_ptr, t_rawptr);
		args[1] = hash;
		args[2] = lb_emit_conv(p, key_ptr, t_rawptr);
		args[3] = lb_emit_conv(p, value_ptr, t_rawptr);
		args[4] = lb_emit_source_code_location_as_global(p, node);

		lb_emit_call(p, map_set_proc, args);
	}
}

gb_internal lbValue lb_dynamic_map_reserve(lbProcedure *p, lbValue const &map_ptr, isize const capacity, TokenPos const &pos) {
	TEMPORARY_ALLOCATOR_GUARD();

	String proc_name = {};
	if (p->entity) {
		proc_name = p->entity->token.string;
	}

	auto args = array_make<lbValue>(temporary_allocator(), 4);
	args[0] = lb_emit_conv(p, map_ptr, t_rawptr);
	args[1] = lb_gen_map_info_ptr(p->module, type_deref(map_ptr.type));
	args[2] = lb_const_int(p->module, t_uint, capacity);
	args[3] = lb_emit_source_code_location_as_global(p, proc_name, pos);
	return lb_emit_runtime_call(p, "__dynamic_map_reserve", args);
}

gb_internal lbProcedure *lb_create_objc_names(lbModule *main_module) {
	if (build_context.metrics.os != TargetOs_darwin) {
		return nullptr;
	}
	Type *proc_type = alloc_type_proc(nullptr, nullptr, 0, nullptr, 0, false, ProcCC_CDecl);
	lbProcedure *p = lb_create_dummy_procedure(main_module, str_lit("__$init_objc_names"), proc_type);
	lb_add_attribute_to_proc(p->module, p->value, "nounwind");
	p->is_startup = true;
	return p;
}

String lb_get_objc_type_encoding(Type *t, isize pointer_depth = 0) {
	// NOTE(harold): See https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/ObjCRuntimeGuide/Articles/ocrtTypeEncodings.html#//apple_ref/doc/uid/TP40008048-CH100

	// NOTE(harold): Darwin targets are always 64-bit. Should we drop this and assume "q" always?
	#define INT_SIZE_ENCODING (build_context.metrics.int_size == 4 ? "i" : "q")
	switch (t->kind) {
	case Type_Basic: {
		switch (t->Basic.kind) {
		case Basic_Invalid:
			return str_lit("?");

		case Basic_llvm_bool:
		case Basic_bool:
		case Basic_b8:
			return str_lit("B");

		case Basic_b16:
			return str_lit("C");
		case Basic_b32:
			return str_lit("I");
		case Basic_b64:
			return str_lit("q");
		case Basic_i8:
			return str_lit("c");
		case Basic_u8:
			return str_lit("C");
		case Basic_i16:
		case Basic_i16le:
		case Basic_i16be:
			return str_lit("s");
		case Basic_u16:
		case Basic_u16le:
		case Basic_u16be:
			return str_lit("S");
		case Basic_i32:
		case Basic_i32le:
		case Basic_i32be:
			return str_lit("i");
		case Basic_u32le:
		case Basic_u32:
		case Basic_u32be:
			return str_lit("I");
		case Basic_i64:
		case Basic_i64le:
		case Basic_i64be:
			return str_lit("q");
		case Basic_u64:
		case Basic_u64le:
		case Basic_u64be:
			return str_lit("Q");
		case Basic_i128:
		case Basic_i128le:
		case Basic_i128be:
			return str_lit("t");
		case Basic_u128:
		case Basic_u128le:
		case Basic_u128be:
			return str_lit("T");
		case Basic_rune:
			return str_lit("I");
		case Basic_f16:
		case Basic_f16le:
		case Basic_f16be:
			return str_lit("s");    // @harold: Closest we've got?
		case Basic_f32:
		case Basic_f32le:
		case Basic_f32be:
			return str_lit("f");
		case Basic_f64:
		case Basic_f64le:
		case Basic_f64be:
			return str_lit("d");

		case Basic_complex32:		return str_lit("{complex32=ss}");	// No f16 encoding, so fallback to i16, as above in Basic_f16*
		case Basic_complex64:		return str_lit("{complex64=ff}");
		case Basic_complex128:		return str_lit("{complex128=dd}");
		case Basic_quaternion64:    return str_lit("{quaternion64=ssss}");
		case Basic_quaternion128:   return str_lit("{quaternion128=ffff}");
		case Basic_quaternion256:   return str_lit("{quaternion256=dddd}");

		case Basic_int:
			return str_lit(INT_SIZE_ENCODING);
		case Basic_uint:
			return build_context.metrics.int_size == 4 ? str_lit("I") : str_lit("Q");
		case Basic_uintptr:
		case Basic_rawptr:
			return str_lit("^v");

		case Basic_string:
			return build_context.metrics.int_size == 4 ? str_lit("{string=*i}") : str_lit("{string=*q}");

		case Basic_string16:
			return build_context.metrics.int_size == 4 ? str_lit("{string16=*i}") : str_lit("{string16=*q}");

		case Basic_cstring: return str_lit("*");
		case Basic_cstring16: return str_lit("*");


		case Basic_any:     return str_lit("{any=^v^v}");  // rawptr + ^Type_Info

		case Basic_typeid:
			GB_ASSERT(t->Basic.size == 8);
			return str_lit("q");

		// Untyped types
		case Basic_UntypedBool:
		case Basic_UntypedInteger:
		case Basic_UntypedFloat:
		case Basic_UntypedComplex:
		case Basic_UntypedQuaternion:
		case Basic_UntypedString:
		case Basic_UntypedRune:
		case Basic_UntypedNil:
		case Basic_UntypedUninit:
			GB_PANIC("Untyped types cannot be @encoded()");
			return str_lit("?");
		}
		break;
	}

	case Type_Named:
	case Type_Struct:
	case Type_Union: {
		Type* base = t;
		if (base->kind == Type_Named) {
			base = base_type(base);
			if(base->kind != Type_Struct && base->kind != Type_Union) {
				return lb_get_objc_type_encoding(base, pointer_depth);
			}
		}

		const bool is_union = base->kind == Type_Union;
		if (!is_union) {
			// Treat struct as an Objective-C Class?
			if (has_type_got_objc_class_attribute(t) && pointer_depth == 0) {
				return str_lit("#");
			}
		}

		if (is_type_objc_object(base)) {
			return str_lit("@");
		}


		gbString s = gb_string_make_reserve(temporary_allocator(), 16);
		s = gb_string_append_length(s, is_union ? "(" :"{", 1);
		if (t->kind == Type_Named) {
			s = gb_string_append_length(s, t->Named.name.text, t->Named.name.len);
		}

		// Write fields
		if (pointer_depth < 2) {
			s = gb_string_append_length(s, "=", 1);

			if (!is_union) {
				for (auto &f : base->Struct.fields) {
					String field_type = lb_get_objc_type_encoding(f->type, pointer_depth);
					s = gb_string_append_length(s, field_type.text, field_type.len);
				}
			} else {
				for (auto &v : base->Union.variants) {
					String variant_type = lb_get_objc_type_encoding(v, pointer_depth);
					s = gb_string_append_length(s, variant_type.text, variant_type.len);
				}
			}
		}

		s = gb_string_append_length(s, is_union ? ")" :"}", 1);

		return make_string_c(s);
	}

	case Type_Generic:
		GB_PANIC("Generic types cannot be @encoded()");
		return str_lit("?");

	case Type_Pointer: {
		// NOTE: These types are pointers, so we must check here for special cases
		// Check for objc_SEL
		if (internal_check_is_assignable_to(t, t_objc_SEL)) {
			return str_lit(":");
		}

		// Check for objc_Class
		if (internal_check_is_assignable_to(t, t_objc_Class)) {
			return str_lit("#");
		}

		String pointee = lb_get_objc_type_encoding(t->Pointer.elem, pointer_depth +1);
		// Special case for Objective-C Objects
		if (pointer_depth == 0 && pointee == "@") {
			return pointee;
		}

		return concatenate_strings(temporary_allocator(), str_lit("^"), pointee);
	}

	case Type_MultiPointer:
		return concatenate_strings(temporary_allocator(), str_lit("^"), lb_get_objc_type_encoding(t->Pointer.elem, pointer_depth +1));

	case Type_Array: {
		String type_str = lb_get_objc_type_encoding(t->Array.elem, pointer_depth);

		gbString s = gb_string_make_reserve(temporary_allocator(), type_str.len + 8);
		s = gb_string_append_fmt(s, "[%lld%.*s]", t->Array.count, LIT(type_str));
		return make_string_c(s);
	}

	case Type_EnumeratedArray: {
		String type_str = lb_get_objc_type_encoding(t->EnumeratedArray.elem, pointer_depth);

		gbString s = gb_string_make_reserve(temporary_allocator(), type_str.len + 8);
		s = gb_string_append_fmt(s, "[%lld%.*s]", t->EnumeratedArray.count, LIT(type_str));
		return make_string_c(s);
	}

	case Type_Slice: {
		String type_str = lb_get_objc_type_encoding(t->Slice.elem, pointer_depth);
		gbString s = gb_string_make_reserve(temporary_allocator(), type_str.len + 8);
		s = gb_string_append_fmt(s, "{slice=^%.*s%s}", LIT(type_str), INT_SIZE_ENCODING);
		return make_string_c(s);
	}

	case Type_DynamicArray: {
		String type_str = lb_get_objc_type_encoding(t->DynamicArray.elem, pointer_depth);
		gbString s = gb_string_make_reserve(temporary_allocator(), type_str.len + 8);
		s = gb_string_append_fmt(s, "{dynamic=^%.*s%s%sAllocator={?^v}}", LIT(type_str), INT_SIZE_ENCODING, INT_SIZE_ENCODING);
		return make_string_c(s);
	}

	case Type_Map:
		return str_lit("{^v^v{Allocator=?^v}}");
	case Type_Enum:
		return lb_get_objc_type_encoding(t->Enum.base_type, pointer_depth);
	case Type_Tuple:
		// NOTE(harold): Is this type allowed here?
		return str_lit("?");
	case Type_Proc:
		return str_lit("?");
	case Type_BitSet: {
		Type *bitset_integer_type = t->BitSet.underlying;
		if (!bitset_integer_type) {
			switch (t->cached_size) {
				case 1:  bitset_integer_type = t_u8;   break;
				case 2:  bitset_integer_type = t_u16;  break;
				case 4:  bitset_integer_type = t_u32;  break;
				case 8:  bitset_integer_type = t_u64;  break;
				case 16: bitset_integer_type = t_u128; break;
			}
		}
		GB_ASSERT_MSG(bitset_integer_type, "Could not determine bit_set integer size for objc_type_encoding");

		return lb_get_objc_type_encoding(bitset_integer_type, pointer_depth);
	}

	case Type_SimdVector: {
		String type_str = lb_get_objc_type_encoding(t->SimdVector.elem, pointer_depth);
		gbString s = gb_string_make_reserve(temporary_allocator(), type_str.len + 5);
		gb_string_append_fmt(s, "[%lld%.*s]", t->SimdVector.count, LIT(type_str));
		return make_string_c(s);
	}

	case Type_Matrix: {
		String type_str = lb_get_objc_type_encoding(t->Matrix.elem, pointer_depth);
		gbString s = gb_string_make_reserve(temporary_allocator(), type_str.len + 5);
		i64 element_count = t->Matrix.column_count * t->Matrix.row_count;
		gb_string_append_fmt(s, "[%lld%.*s]", element_count, LIT(type_str));
		return make_string_c(s);
	}

	case Type_BitField:
		return lb_get_objc_type_encoding(t->BitField.backing_type, pointer_depth);
	case Type_SoaPointer: {
		gbString s = gb_string_make_reserve(temporary_allocator(), 8);
		s = gb_string_append_fmt(s, "{=^v%s}", INT_SIZE_ENCODING);
		return make_string_c(s);
	}

	} // End switch t->kind
	#undef INT_SIZE_ENCODING

	GB_PANIC("Unreachable");
	return str_lit("");
}

struct lbObjCGlobalClass {
	lbObjCGlobal g;
	union {
		lbValue      class_value;    // Local registered class value
		lbAddr       class_global;   // Global class pointer. Placeholder for class implementations which are registered in order of definition.
	};
};

gb_internal void lb_register_objc_thing(
	StringSet &handled,
	lbModule *m,
	Array<lbValue> &args,
	Array<lbObjCGlobalClass> &class_impls,
	StringMap<lbObjCGlobalClass> &class_map,
	lbProcedure *p,
	lbObjCGlobal const &g,
	char const *call
) {
	if (string_set_update(&handled, g.name)) {
		return;
	}

	lbAddr addr = {};
	lbValue *found = string_map_get(&m->members, g.global_name);
	if (found) {
		addr = lb_addr(*found);
	} else {
		lbValue v = {};
		LLVMTypeRef t = lb_type(m, g.type);
		v.value = LLVMAddGlobal(m->mod, t, g.global_name);
		v.type = alloc_type_pointer(g.type);
		addr = lb_addr(v);
		LLVMSetInitializer(v.value, LLVMConstNull(t));
	}

	// If this class requires an implementation, save it for registration below.
	if (g.class_impl_type != nullptr) {

		// Make sure the superclass has been initialized before us
		auto &tn = g.class_impl_type->Named.type_name->TypeName;
		Type *superclass = tn.objc_superclass;
		if (superclass != nullptr) {
			auto &superclass_global = string_map_must_get(&class_map, superclass->Named.type_name->TypeName.objc_class_name);
			lb_register_objc_thing(handled, m, args, class_impls, class_map, p, superclass_global.g, call);
			GB_ASSERT(superclass_global.class_global.addr.value);
		}

		lbObjCGlobalClass impl_global = {};
		impl_global.g            = g;
		impl_global.class_global = addr;

		array_add(&class_impls, impl_global);

		lbObjCGlobalClass* class_global = string_map_get(&class_map, g.name);
		if (class_global != nullptr) {
			class_global->class_global = addr;
		}
	}
	else {
		lbValue class_ptr  = {};
		lbValue class_name = lb_const_value(m, t_cstring, exact_value_string(g.name));

		args.count = 1;
		args[0] = class_name;
		class_ptr = lb_emit_runtime_call(p, call, args);

		lb_addr_store(p, addr, class_ptr);

		lbObjCGlobalClass* class_global = string_map_get(&class_map, g.name);
		if (class_global != nullptr) {
			class_global->class_value = class_ptr;
		}
	}
}

gb_internal GB_COMPARE_PROC(objc_global_cmp) {
	lbObjCGlobal const *x = cast(lbObjCGlobal const *)a;
	lbObjCGlobal const *y = cast(lbObjCGlobal const *)b;
	int cmp = string_compare(x->name, y->name);
	if (cmp == 0) {
		cmp = (x->class_impl_type != nullptr) - (y->class_impl_type != nullptr);
	}
	return cmp;
}

gb_internal GB_COMPARE_PROC(objc_class_type_cmp) {
	Type *x = *cast(Type **)a;
	Type *y = *cast(Type **)b;
	return entity_source_order_cmp(x->Named.type_name, y->Named.type_name);
}

gb_internal GB_COMPARE_PROC(objc_method_data_cmp) {
	ObjcMethodData const *x = cast(ObjcMethodData const *)a;
	ObjcMethodData const *y = cast(ObjcMethodData const *)b;
	return entity_source_order_cmp(x->proc_entity, y->proc_entity);
}

gb_internal void lb_finalize_objc_names(lbGenerator *gen, lbProcedure *p) {
	if (p == nullptr) {
		return;
	}
	lbModule *m = p->module;
	GB_ASSERT(m == &p->module->gen->default_module);

	TEMPORARY_ALLOCATOR_GUARD();

	StringSet handled = {};
	string_set_init(&handled);
	defer (string_set_destroy(&handled));

	auto args        = array_make<lbValue>(temporary_allocator(), 3, 8);
	auto class_impls = array_make<lbObjCGlobalClass>(temporary_allocator(), 0, 16);

	// Register all class implementations unconditionally, even if not statically referenced
	auto implementations = array_make<Entity *>(temporary_allocator(), 0, 16);
	for (Entity *e = {}; mpsc_dequeue(&gen->info->objc_class_implementations, &e); /**/) {
		array_add(&implementations, e);
	}
	array_sort(implementations, init_procedures_cmp);

	for (Entity *e : implementations) {
		GB_ASSERT(e->kind == Entity_TypeName && e->TypeName.objc_is_implementation);
		lb_handle_objc_find_or_register_class(p, e->TypeName.objc_class_name, e->type);

		if (build_context.bedrock) {
			error(e->token, "Objective-C related things are not allowed with '-bedrock'");
		}
	}

	// Ensure classes that have been implicitly referenced through
	// the objc_superclass attribute have a global variable available for them.
	TypeSet class_set{};
	type_set_init(&class_set, gen->objc_classes.count+16);
	defer (type_set_destroy(&class_set));

	auto referenced_classes = array_make<lbObjCGlobal>(temporary_allocator());
	for (lbObjCGlobal g = {}; mpsc_dequeue(&gen->objc_classes, &g); /**/) {
		array_add(&referenced_classes, g);

		Type *cls = g.class_impl_type;
		while (cls) {
			if (type_set_update(&class_set, cls)) {
				break;
			}
			GB_ASSERT(cls->kind == Type_Named);

			cls = cls->Named.type_name->TypeName.objc_superclass;
		}
	}

	// NOTE(bill): the queues are filled by the codegen threads and the set is in address order, so all are sorted
	auto class_types = array_make<Type *>(temporary_allocator(), 0, class_set.count);
	for (auto pair : class_set) {
		array_add(&class_types, pair.type);
	}
	array_sort(class_types, objc_class_type_cmp);

	for (Type *class_type : class_types) {
		Entity *e = class_type->Named.type_name;
		GB_ASSERT(e->kind == Entity_TypeName);
		auto &tn = e->TypeName;
		Type *class_impl = !tn.objc_is_implementation ? nullptr : class_type;
		lb_handle_objc_find_or_register_class(p, tn.objc_class_name, class_impl);

		if (build_context.bedrock) {
			error(e->token, "Objective-C related things are not allowed with '-bedrock'");
		}
	}
	for (lbObjCGlobal g = {}; mpsc_dequeue(&gen->objc_classes, &g); /**/) {
		array_add(&referenced_classes, g);
	}
	array_sort(referenced_classes, objc_global_cmp);

	for (auto &kv : m->info->objc_method_implementations) {
		array_sort(kv.value, objc_method_data_cmp);
	}

	// Add all class globals to a map so that we can look them up dynamically
	// in order to resolve out-of-order because classes that are being implemented
	// require their superclasses to be registered before them.
	StringMap<lbObjCGlobalClass> global_class_map{};
	string_map_init(&global_class_map, (usize)gen->objc_classes.count);
	defer (string_map_destroy(&global_class_map));

	for (lbObjCGlobal g : referenced_classes) {
		string_map_set(&global_class_map, g.name, lbObjCGlobalClass{g});
	}

	LLVMSetLinkage(p->value, LLVMInternalLinkage);
	lb_begin_procedure_body(p);

	// Register class globals, gathering classes that must be implemented
	for (auto &kv : global_class_map) {
		lb_register_objc_thing(handled, m, args, class_impls, global_class_map, p, kv.value.g, "objc_lookUpClass");
	}

	// Prefetch selectors for implemented methods so that they can also be registered.
	for (auto const &cd : class_impls) {
		auto &g = cd.g;
		Type *class_type = g.class_impl_type;

		Array<ObjcMethodData> *methods = map_get(&m->info->objc_method_implementations, class_type);
		if (!methods) {
			continue;
		}

		for (ObjcMethodData const &md : *methods) {
			lb_handle_objc_find_or_register_selector(p, md.ac.objc_selector);
		}
	}

	// Now we can register all referenced selectors
	auto selectors = array_make<lbObjCGlobal>(temporary_allocator());
	for (lbObjCGlobal g = {}; mpsc_dequeue(&gen->objc_selectors, &g); /**/) {
		array_add(&selectors, g);
	}
	array_sort(selectors, objc_global_cmp);
	for (lbObjCGlobal const &g : selectors) {
		lb_register_objc_thing(handled, m, args, class_impls, global_class_map, p, g, "sel_registerName");
	}


	// Emit method wrapper implementations and registration
	auto wrapper_args     = array_make<Type *>(temporary_allocator(), 2, 8);
	auto get_context_args = array_make<lbValue>(temporary_allocator(), 1);


	PtrMap<Type *, lbObjCGlobal> ivar_map{};
	map_init(&ivar_map, gen->objc_ivars.count);

	for (lbObjCGlobal g = {}; mpsc_dequeue(&gen->objc_ivars, &g); /**/) {
		map_set(&ivar_map, g.class_impl_type, g);
	}

	for (auto const &cd : class_impls) {
		auto &g = cd.g;

		Type *class_type     = g.class_impl_type;
		Type *class_ptr_type = alloc_type_pointer(class_type);
		Entity *e = class_type->Named.type_name;
		GB_ASSERT(e->kind == Entity_TypeName);

		if (build_context.bedrock) {
			error(e->token, "Objective-C related things are not allowed with '-bedrock'");
		}

		// Begin class registration: create class pair and update global reference
		lbValue class_value = {};

		{
			lbValue superclass_value = lb_const_nil(m, t_objc_Class);

			auto &tn = e->TypeName;
			Type *superclass = tn.objc_superclass;

			if (superclass != nullptr) {
				auto &superclass_global = string_map_must_get(&global_class_map, superclass->Named.type_name->TypeName.objc_class_name);
				superclass_value = superclass_global.class_value;
			}

			args.count = 3;
			args[0] = superclass_value;
			args[1] = lb_const_value(m, t_cstring, exact_value_string(g.name));
			args[2] = lb_const_int(m, t_uint, 0);
			class_value = lb_emit_runtime_call(p, "objc_allocateClassPair", args);

			lbObjCGlobalClass &mapped_global = string_map_must_get(&global_class_map, tn.objc_class_name);
			lb_addr_store(p, mapped_global.class_global, class_value);

			mapped_global.class_value = class_value;
		}


		Type *ivar_type = class_type->Named.type_name->TypeName.objc_ivar;

		Entity *context_provider = class_type->Named.type_name->TypeName.objc_context_provider;
		Type *contex_provider_self_ptr_type = nullptr;
		Type *contex_provider_self_named_type = nullptr;
		bool is_context_provider_ivar = false;
		lbValue context_provider_proc_value{};

		if (context_provider) {
			context_provider_proc_value = lb_find_procedure_value_from_entity(m, context_provider);

			contex_provider_self_ptr_type = base_type(context_provider->type->Proc.params->Tuple.variables[0]->type);
			GB_ASSERT(contex_provider_self_ptr_type->kind == Type_Pointer);
			contex_provider_self_named_type = base_named_type(type_deref(contex_provider_self_ptr_type));

			is_context_provider_ivar = ivar_type != nullptr && internal_check_is_assignable_to(contex_provider_self_named_type, ivar_type);
		}

		Array<ObjcMethodData> *methods = map_get(&m->info->objc_method_implementations, class_type);
		if (!methods) {
			continue;
		}

		// Check if it has any class methods ahead of time so that we know to grab the meta_class
		lbValue meta_class_value = {};
		for (const ObjcMethodData &md : *methods) {
			if (!md.ac.objc_is_class_method) {
				continue;
			}

			// Get the meta_class
			args.count       = 1;
			args[0]          = class_value;
			meta_class_value = lb_emit_runtime_call(p, "object_getClass", args);

			break;
		}

		for (const ObjcMethodData &md : *methods) {
			GB_ASSERT(md.proc_entity->kind == Entity_Procedure);
			Type *method_type = md.proc_entity->type;

			String proc_name = make_string_c("__$objc_method::");
			proc_name = concatenate_strings(temporary_allocator(), proc_name, g.name);
			proc_name = concatenate_strings(temporary_allocator(), proc_name, str_lit("::"));
			proc_name = concatenate_strings(permanent_allocator(), proc_name, md.ac.objc_name);

			wrapper_args.count = 2;
			wrapper_args[0] = md.ac.objc_is_class_method ? t_objc_Class : class_ptr_type;
			wrapper_args[1] = t_objc_SEL;

			isize method_param_count  = method_type->Proc.param_count;
			isize method_param_offset = 0;

			if (!md.ac.objc_is_class_method) {
				GB_ASSERT(method_param_count >= 1);
				method_param_count -= 1;
				method_param_offset = 1;
			}

			for (isize i = 0; i < method_param_count; i++) {
				array_add(&wrapper_args, method_type->Proc.params->Tuple.variables[method_param_offset+i]->type);
			}

			Type *wrapper_args_tuple = lb_alloc_forwarded_params(wrapper_args.data, wrapper_args.count);
			Type *wrapper_results_tuple = nullptr;

			if (method_type->Proc.result_count > 0) {
				GB_ASSERT(method_type->Proc.result_count == 1);
				wrapper_results_tuple = alloc_type_tuple_from_field_types(&method_type->Proc.results->Tuple.variables[0]->type, 1, false, true);
			}

			Type *wrapper_proc_type = alloc_type_proc(nullptr, wrapper_args_tuple, wrapper_args_tuple->Tuple.variables.count,
														wrapper_results_tuple, method_type->Proc.result_count, false, ProcCC_CDecl);

			lbProcedure *wrapper_proc = lb_create_dummy_procedure(m, proc_name, wrapper_proc_type);

			lb_add_function_type_attributes(wrapper_proc->value, lb_get_function_type(m, wrapper_proc_type), ProcCC_CDecl);

			// Emit the wrapper
			// LLVMSetLinkage(wrapper_proc->value, LLVMInternalLinkage);
			LLVMSetDLLStorageClass(wrapper_proc->value, LLVMDLLExportStorageClass);
			lb_add_attribute_to_proc(wrapper_proc->module, wrapper_proc->value, "nounwind");

			lb_begin_procedure_body(wrapper_proc);
			{
				lbValue self = lb_forwarded_param_value(wrapper_proc, 0);

				if (method_type->Proc.calling_convention == ProcCC_Odin) {
					GB_ASSERT(context_provider);

					// Emit the get odin context call
					get_context_args[0] = lbValue {
						self.value,
						contex_provider_self_ptr_type,
					};

					if (is_context_provider_ivar) {
						// The context provider takes the ivar's type.
						// Emit an objc_ivar_get call and use that pointer for 'self' instead.
						lbValue real_self {
							self.value,
							class_ptr_type
						};
						get_context_args[0] = lb_handle_objc_ivar_for_objc_object_pointer(wrapper_proc, real_self);
					}

					lbValue context = lb_emit_call(wrapper_proc, context_provider_proc_value, get_context_args);
					lb_push_context_onto_stack(wrapper_proc, lb_addr(lb_address_from_load_or_generate_local(wrapper_proc, context)));
				}

				auto method_args = array_make<lbValue>(temporary_allocator(), 0, method_param_count + method_param_offset);
				if (!md.ac.objc_is_class_method) {
					array_add(&method_args, self);
				}
				for (isize i = 0; i < method_param_count; i++) {
					array_add(&method_args, lb_forwarded_param_value(wrapper_proc, i+2));
				}

				// Call real procedure for method from here, passing the parameters expected, if any.
				lbValue method_proc_value = lb_find_procedure_value_from_entity(m, md.proc_entity);
				lb_emit_forwarding_call(wrapper_proc, method_proc_value, method_args);
			}
			lb_end_procedure_body(wrapper_proc);

			// Add the method to the class
			String method_encoding = str_lit("v");

			GB_ASSERT(method_type->Proc.result_count <= 1);
			if (method_type->Proc.result_count != 0) {
				method_encoding = lb_get_objc_type_encoding(method_type->Proc.results->Tuple.variables[0]->type);
			}

			if (!md.ac.objc_is_class_method) {
				method_encoding = concatenate_strings(temporary_allocator(), method_encoding, str_lit("@:"));
			} else {
				method_encoding = concatenate_strings(temporary_allocator(), method_encoding, str_lit("#:"));
			}

			for (isize i = 0; i < method_param_count; i++) {
				Type *param_type = method_type->Proc.params->Tuple.variables[i + method_param_offset]->type;
				String param_encoding = lb_get_objc_type_encoding(param_type);

				method_encoding = concatenate_strings(temporary_allocator(), method_encoding, param_encoding);
			}

			// Emit method registration
			lbAddr* sel_address = string_map_get(&m->objc_selectors, md.ac.objc_selector);
			GB_ASSERT(sel_address);
			lbValue selector_value = lb_addr_load(p, *sel_address);

			lbValue target_class = !md.ac.objc_is_class_method ? class_value : meta_class_value;

			args.count = 4;
			args[0] = target_class;   // Class
			args[1] = selector_value; // SEL
			args[2] = lbValue { wrapper_proc->value, wrapper_proc->type };
			args[3] = lb_const_value(m, t_cstring, exact_value_string(method_encoding));

			// TODO(harold): Emit check BOOL result and panic if false?
			lb_emit_runtime_call(p, "class_addMethod", args);

		} // End methods

		// Add ivar if we have one
		if (ivar_type != nullptr) {
			// Register a single ivar for this class
			Type *ivar_base = ivar_type->Named.base;

			// @note(harold): The alignment is supposed to be passed as log2(alignment): https://developer.apple.com/documentation/objectivec/class_addivar(_:_:_:_:_:)?language=objc
			const i64 size      = type_size_of(ivar_base);
			const i64 alignment = (i64)floor_log2((u64)type_align_of(ivar_base));

			// NOTE(harold): I've opted to not emit the type encoding for ivars in order to keep the data private.
			//               If there is desire in the future to emit the type encoding for introspection through the Obj-C runtime,
			//               then perhaps an option can be added for it then.
			// Should we pass the actual type encoding? Might not be ideal for obfuscation.
			String ivar_name  = str_lit("__$ivar");
			String ivar_types = str_lit("{= }");	//lb_get_objc_type_encoding(ivar_type);
			args.count = 5;
			args[0] = class_value;
			args[1] = lb_const_value(m, t_cstring, exact_value_string(ivar_name));
			args[2] = lb_const_value(m, t_uint, exact_value_u64((u64)size));
			args[3] = lb_const_value(m, t_u8, exact_value_u64((u64)alignment));
			args[4] = lb_const_value(m, t_cstring, exact_value_string(ivar_types));
			lb_emit_runtime_call(p, "class_addIvar", args);
		}

		// Complete the class registration
		args.count = 1;
		args[0] = class_value;
		lb_emit_runtime_call(p, "objc_registerClassPair", args);
	}

	// Register ivar offsets for any `objc_ivar_get` expressions emitted.
	auto ivars = array_make<lbObjCGlobal>(temporary_allocator(), 0, ivar_map.count);
	for (auto const& kv : ivar_map) {
		array_add(&ivars, kv.value);
	}
	array_sort(ivars, objc_global_cmp);
	for (lbObjCGlobal const& g : ivars) {
		lbAddr ivar_addr = {};
		lbValue *found = string_map_get(&m->members, g.global_name);

		if (found) {
			ivar_addr = lb_addr(*found);
			GB_ASSERT(ivar_addr.addr.type == t_int_ptr);
		} else {
			// Defined in an external package, define it now in the main package
			LLVMTypeRef t = lb_type(m, t_int);

			lbValue global = {};
			global.value = LLVMAddGlobal(m->mod, t, g.global_name);
			global.type  = t_int_ptr;

			LLVMSetInitializer(global.value, LLVMConstInt(t, 0, true));

			ivar_addr = lb_addr(global);
		}

		Entity *e = g.class_impl_type->Named.type_name;
		GB_ASSERT(e->kind == Entity_TypeName);

		String class_name = e->TypeName.objc_class_name;
		lbValue class_value = string_map_must_get(&global_class_map, class_name).class_value;

		args.count = 2;
		args[0] = class_value;
		args[1] = lb_const_value(m, t_cstring, exact_value_string(str_lit("__$ivar")));
		lbValue ivar = lb_emit_runtime_call(p, "class_getInstanceVariable", args);

		args.count = 1;
		args[0] = ivar;
		lbValue ivar_offset     = lb_emit_runtime_call(p, "ivar_getOffset", args);
		lbValue ivar_offset_int = lb_emit_conv(p, ivar_offset, t_int);

		lb_addr_store(p, ivar_addr, ivar_offset_int);

		if (build_context.bedrock) {
			error(e->token, "Objective-C related things are not allowed with '-bedrock'");
		}
	}

	lb_end_procedure_body(p);
}

gb_internal void lb_verify_function(lbModule *m, lbProcedure *p, bool dump_ll=false) {
	if (LLVM_IGNORE_VERIFICATION) {
		return;
	}

	if (!m->debug_builder && LLVMVerifyFunction(p->value, LLVMReturnStatusAction)) {
		char *llvm_error = nullptr;

		gb_printf_err("LLVM CODE GEN FAILED FOR PROCEDURE: %.*s\n", LIT(p->name));
		LLVMDumpValue(p->value);
		gb_printf_err("\n");
		if (dump_ll) {
			gb_printf_err("\n\n\n");
			String filepath_ll = lb_filepath_ll_for_module(m);
			if (LLVMPrintModuleToFile(m->mod, cast(char const *)filepath_ll.text, &llvm_error)) {
				gb_printf_err("LLVM Error: %s\n", llvm_error);
			}
		}
		LLVMVerifyFunction(p->value, LLVMPrintMessageAction);
		lb_record_worker_failure();
		return;
	}
}

gb_internal WORKER_TASK_PROC(lb_llvm_module_verification_worker_proc) {
	if (LLVM_IGNORE_VERIFICATION) {
		return 0;
	}

	char *llvm_error = nullptr;
	defer (LLVMDisposeMessage(llvm_error));
	lbModule *m = cast(lbModule *)data;

	if (LLVMVerifyModule(m->mod, LLVMReturnStatusAction, &llvm_error)) {
		gb_printf_err("LLVM Error in module %s:\n%s\n", m->module_name, llvm_error);
		if (build_context.keep_temp_files) {
			TIME_SECTION("LLVM Print Module to File");
			String filepath_ll = lb_filepath_ll_for_module(m);
			if (LLVMPrintModuleToFile(m->mod, cast(char const *)filepath_ll.text, &llvm_error)) {
				gb_printf_err("LLVM Error: %s\n", llvm_error);
				lb_record_worker_failure();
				return 1;
			}
		}
		lb_record_worker_failure();
		return 1;
	}
	return 0;
}

gb_internal bool lb_init_global_var(lbModule *m, lbProcedure *p, Entity *e, Ast *init_expr, lbGlobalVariable &var) {
	if (init_expr != nullptr)  {
		lbValue init = lb_build_expr(p, init_expr);
		if (init.value == nullptr) {
			LLVMTypeRef global_type = llvm_addr_type(p->module, var.var);
			if (is_type_untyped_nil(init.type)) {
				LLVMSetInitializer(var.var.value, LLVMConstNull(global_type));
				var.is_initialized = true;

				if (e->Variable.is_rodata) {
					LLVMSetGlobalConstant(var.var.value, true);
				}
				return true;
			}
			GB_PANIC("Invalid init value, got %s", expr_to_string(init_expr));
		}

		if (is_type_any(e->type)) {
			var.init = init;
		} else if (lb_is_const_or_global(init)) {
			if (!var.is_initialized) {
				// closures are non-constant 2-word aggregates and never reach this constant-global
				// initializer path; only bare proc pointers do.
				if (is_type_proc(init.type) && !is_type_closure(init.type)) {
					init.value = LLVMConstPointerCast(init.value, lb_type(p->module, init.type));
				}
				LLVMSetInitializer(var.var.value, init.value);
				var.is_initialized = true;

				if (e->Variable.is_rodata) {
					LLVMSetGlobalConstant(var.var.value, true);
				}
				return true;
			}
		} else {
			var.init = init;
		}
	}

	if (var.init.value != nullptr) {
		GB_ASSERT(!var.is_initialized);
		Type *t = type_deref(var.var.type);

		// NOTE: 'any' literals or 'any's that point to other variables can be handled by the generic path
		if (is_type_any(t) && !is_type_any(var.init.type) && init_expr->tav.mode != Addressing_Variable) {
			// NOTE(bill): Edge case for 'any' type
			Type *var_type = default_type(var.init.type);
			gbString var_name = gb_string_make(permanent_allocator(), "__$global_any::");
			gbString e_str = string_canonical_entity_name(temporary_allocator(), e);
			var_name = gb_string_append_length(var_name, e_str, gb_strlen(e_str));
			lbAddr g = lb_add_global_generated_with_name(m, var_type, {}, make_string_c(var_name));
			lb_addr_store(p, g, var.init);
			lbValue gp = lb_addr_get_ptr(p, g);

			lbValue data = lb_emit_struct_ep(p, var.var, 0);
			lbValue ti   = lb_emit_struct_ep(p, var.var, 1);
			lb_emit_store(p, data, lb_emit_conv(p, gp, t_rawptr));
			lb_emit_store(p, ti,   lb_typeid(p->module, var_type));
		} else {
			i64 sz = type_size_of(e->type);
			if (sz >= 4 * 1024) {
				warning(init_expr, "[Possible Code Generation Issue] Non-constant initialization is large (%lld bytes), and might cause problems with LLVM", cast(long long)sz);
			}

			LLVMTypeRef vt = llvm_addr_type(p->module, var.var);
			lbValue src0 = lb_emit_conv(p, var.init, t);
			LLVMValueRef dst = var.var.value;
			if (LLVMTypeOf(src0.value) != vt || !lb_try_copy_loaded_aggregate(p, dst, src0.value)) {
				LLVMValueRef src = OdinLLVMBuildTransmute(p, src0.value, vt);
				LLVMBuildStore(p->builder, src, dst);
			}
		}

		var.is_initialized = true;

		if (build_context.disable_non_constant_globals) {
			error(e->token, "Non-constant initialization of a global variable is disallowed with '-disable_non_constant_globals'");
		}
	}
	return false;
}


gb_internal bool lb_global_variable_has_constant_init(Entity *e, DeclInfo *decl) {
	TypeAndValue tav = type_and_value_of_expr(decl->init_expr);
	if (!is_type_any(e->type) && tav.mode != Addressing_Invalid && tav.value.kind != ExactValue_Invalid) {
		return true;
	}
	return is_type_untyped_nil(tav.type);
}

gb_internal void lb_create_global_variable(lbModule *m, lbGlobalVariable *var) {
	DeclInfo *decl = var->decl;
	Entity *e = decl->entity;

	bool is_foreign = e->Variable.is_foreign;
	bool is_export  = e->Variable.is_export;

	String name = lb_get_entity_name(m, e);

	lbValue g = {};
	g.type = alloc_type_pointer(e->type);

	if (is_foreign) {
		LLVMValueRef found = LLVMGetNamedGlobal(m->mod, alloc_cstring(permanent_allocator(), name));
		if (found != nullptr) {
			// NOTE: Another foreign block already imported this symbol; share its declaration.
			lb_add_foreign_library_path(m, entity_variable_cold(e)->foreign_library);
			g.value = found;
			var->var = g;
			lb_add_entity(m, e, g);
			lb_add_member(m, name, g);
			return;
		}
	}

	g.value = LLVMAddGlobal(m->mod, lb_type(m, e->type), alloc_cstring(permanent_allocator(), name));

	if (decl->init_expr != nullptr) {
		TypeAndValue tav = type_and_value_of_expr(decl->init_expr);
		if (!is_type_any(e->type)) {
			if (tav.mode != Addressing_Invalid) {
				if (tav.value.kind != ExactValue_Invalid) {
					auto cc = LB_CONST_CONTEXT_DEFAULT;
					cc.is_rodata = e->kind == Entity_Variable && e->Variable.is_rodata;
					cc.allow_local = false;
					cc.link_section = entity_variable_cold(e)->link_section;

					ExactValue v = tav.value;
					lbValue init = lb_const_value(m, e->type, v, tav.type, cc, decl->init_expr);

					LLVMDeleteGlobal(g.value);
					g.value = nullptr;
					g.value = LLVMAddGlobal(m->mod, LLVMTypeOf(init.value), alloc_cstring(permanent_allocator(), name));

					LLVMSetInitializer(g.value, init.value);
					var->is_initialized = true;
					if (cc.is_rodata) {
						LLVMSetGlobalConstant(g.value, true);
					}
				}
			}
		}
		if (!var->is_initialized && is_type_untyped_nil(tav.type)) {
			var->is_initialized = true;
			if (e->kind == Entity_Variable && e->Variable.is_rodata) {
				LLVMSetGlobalConstant(g.value, true);
			}
		}
	} else if (e->kind == Entity_Variable && e->Variable.is_rodata) {
		LLVMSetGlobalConstant(g.value, true);
	}

	lb_apply_thread_local_model(g.value, entity_variable_cold(e)->thread_local_model);

	u32 alignment = cast(u32)gb_max(type_align_of(e->type), entity_variable_cold(e)->custom_align);

	#ifdef __BIONIC__
	if (entity_variable_cold(e)->thread_local_model != "") {
		alignment = gb_max(alignment, 64);
	}
	#endif

	if (is_foreign) {
		LLVMSetLinkage(g.value, LLVMExternalLinkage);
		LLVMSetDLLStorageClass(g.value, LLVMDLLImportStorageClass);
		LLVMSetExternallyInitialized(g.value, true);
		lb_add_foreign_library_path(m, entity_variable_cold(e)->foreign_library);
	} else if (LLVMGetInitializer(g.value) == nullptr) {
		LLVMSetInitializer(g.value, LLVMConstNull(lb_type(m, e->type)));
	}
	if (is_export) {
		LLVMSetLinkage(g.value, LLVMDLLExportLinkage);
		LLVMSetDLLStorageClass(g.value, LLVMDLLExportStorageClass);
	} else if (!is_foreign) {
		LLVM_SET_INTERNAL_WEAK_LINKAGE(g.value);
		lb_set_separate_modules_visibility(g.value, e);
	}
	lb_set_linkage_from_entity_flags(m, g.value, e->flags, !is_foreign);
	LLVMSetAlignment(g.value, alignment);

	if (entity_variable_cold(e)->link_section.len > 0) {
		LLVMSetSection(g.value, alloc_cstring(permanent_allocator(), entity_variable_cold(e)->link_section));
	}
	if (e->flags & EntityFlag_Require) {
		lb_append_to_compiler_used(m, g.value);
	}

	if (m->debug_builder && !build_context.debug_line_tables_only) {
		String global_name = e->token.string;
		if (global_name.len != 0 && global_name != "_") {
			gbString name = gb_string_make(heap_allocator(), "");
			defer (gb_string_free(name));
			if (e->Variable.is_foreign || e->Variable.is_export || (e->flags & EntityFlag_CustomLinkName)) {
				size_t link_name_len = 0;
				char const *link_name = LLVMGetValueName2(g.value, &link_name_len);
				name = gb_string_append_length(name, link_name, link_name_len);
			} else {
				if (e->file != nullptr) {
					name = lb_debug_append_name_prefix(name, e->file, e);
				}
				name = gb_string_append_length(name, global_name.text, global_name.len);
			}
			global_name = make_string(cast(u8 *)name, gb_string_length(name));

			LLVMMetadataRef llvm_file = lb_get_file_metadata(m, e->file);
			LLVMMetadataRef llvm_scope = llvm_file;

			LLVMBool local_to_unit = LLVMGetLinkage(g.value) == LLVMInternalLinkage;

			LLVMMetadataRef llvm_expr = LLVMDIBuilderCreateExpression(m->debug_builder, nullptr, 0);
			LLVMMetadataRef llvm_decl = nullptr;

			u32 align_in_bits = cast(u32)(8*type_align_of(e->type));

			LLVMMetadataRef global_variable_metadata = LLVMDIBuilderCreateGlobalVariableExpression(
				m->debug_builder, llvm_scope,
				cast(char const *)global_name.text, global_name.len,
				"", 0, // linkage
				llvm_file, e->token.pos.line,
				lb_debug_type(m, e->type),
				local_to_unit,
				llvm_expr,
				llvm_decl,
				align_in_bits
			);
			lb_set_llvm_metadata(m, g.value, global_variable_metadata);
			LLVMGlobalSetMetadata(g.value, 0, global_variable_metadata);
		}
	}

	g.value = LLVMConstPointerCast(g.value, lb_type(m, alloc_type_pointer(e->type)));
	var->var = g;

	lb_add_entity(m, e, g);
	lb_add_member(m, name, g);

	GB_ASSERT(var->is_initialized == (decl->init_expr != nullptr && lb_global_variable_has_constant_init(e, decl)));
}

gb_internal lbProcedure *lb_create_startup_procedure(lbModule *m, String const &name) {
	Type *proc_type = alloc_type_proc(nullptr, nullptr, 0, nullptr, 0, false, ProcCC_Odin);

	lbProcedure *p = lb_create_dummy_procedure(m, name, proc_type);
	p->is_startup = true;
	if (build_context.no_plt) {
		lb_add_attribute_to_proc(p->module, p->value, "nonlazybind");
	}
	lb_add_attribute_to_proc(p->module, p->value, "optnone");
	lb_add_attribute_to_proc(p->module, p->value, "noinline");

	// Make sure shared libraries call their own runtime startup on Linux.
	LLVM_SET_INTERNAL_WEAK_LINKAGE(p->value);
	lb_llvm_set_hidden_visibility(p->value);
	return p;
}

gb_internal void lb_global_init_procedure_generate_body(lbModule *m, lbProcedure *p) {
	lb_begin_procedure_body(p);

	for (lbGlobalVariable *var : p->global_variables) {
		lb_init_global_var(m, p, var->decl->entity, var->decl->init_expr, *var);

		lbBlock *next = lb_create_block(p, "global.init", true);
		lb_emit_jump(p, next);
		lb_start_block(p, next);
	}

	lb_end_procedure_body(p);
}

// A global is initialized by the module it is defined in, so each run of the init order
// within one module gets its own procedure, and the startup calls them in that order.
gb_internal void lb_add_global_variable_to_initialize(lbModule *m, lbGlobalVariable *var) {
	lbGenerator *gen = m->gen;
	lbProcedure *p = nullptr;
	if (gen->global_init_procedures.count != 0) {
		p = gen->global_init_procedures[gen->global_init_procedures.count-1];
	}
	if (p == nullptr || p->module != m) {
		gbString name = gb_string_make(permanent_allocator(), LB_STARTUP_RUNTIME_PROC_NAME);
		name = gb_string_append_fmt(name, "$%td", gen->global_init_procedures.count);

		p = lb_create_startup_procedure(m, make_string_c(name));
		array_init(&p->global_variables, heap_allocator());
		p->generate_body = lb_global_init_procedure_generate_body;

		string_map_set(&m->gen_procs, p->name, p);
		mpsc_enqueue(&m->procedures_to_generate, p);
		array_add(&gen->global_init_procedures, p);
	}
	array_add(&p->global_variables, var);
}

gb_internal lbProcedure *lb_create_startup_runtime(lbModule *main_module, lbProcedure *objc_names) { // Startup Runtime
	lbProcedure *p = lb_create_startup_procedure(main_module, str_lit(LB_STARTUP_RUNTIME_PROC_NAME));
	p->objc_names = objc_names;

	lb_begin_procedure_body(p);
	// Startup may be reached from multiple exported entry points in no-entry builds.
	LLVMTypeRef startup_guard_type = LLVMInt1TypeInContext(main_module->ctx);
	LLVMValueRef startup_guard = LLVMGetNamedGlobal(main_module->mod, "__$startup_runtime_has_run");
	if (startup_guard == nullptr) {
		startup_guard = LLVMAddGlobal(main_module->mod, startup_guard_type, "__$startup_runtime_has_run");
		LLVMSetInitializer(startup_guard, LLVMConstInt(startup_guard_type, 0, false));
		LLVMSetAlignment(startup_guard, 1);
		LLVM_SET_INTERNAL_WEAK_LINKAGE(startup_guard);
		lb_llvm_set_hidden_visibility(startup_guard);
	}

	lbBlock *startup_run_block  = lb_create_block(p, "startup.run");
	lbBlock *startup_done_block = lb_create_block(p, "startup.done");
	LLVMValueRef startup_has_run = LLVMBuildLoad2(p->builder, startup_guard_type, startup_guard, "");
	LLVMBuildCondBr(p->builder, startup_has_run, startup_done_block->block, startup_run_block->block);
	lb_start_block(p, startup_run_block);
	LLVMBuildStore(p->builder, LLVMConstInt(startup_guard_type, 1, false), startup_guard);

	if (p->objc_names) {
		LLVMBuildCall2(p->builder, lb_type_internal_for_procedures_raw(main_module, p->objc_names->type), p->objc_names->value, nullptr, 0, "");
	}
	for (lbProcedure *init : main_module->gen->global_init_procedures) {
		lbValue value = {init->value, init->type};
		if (init->module != main_module) {
			lbProcedure *decl = lb_create_dummy_procedure(main_module, init->name, init->type);
			value = {decl->value, decl->type};
		}
		lb_emit_call(p, value, {}, ProcInlining_none, ProcTailing_none);
	}

	for (Entity *e : main_module->gen->info->init_procedures) {
		lbValue value = lb_find_procedure_value_from_entity(main_module, e);
		lb_emit_call(p, value, {}, ProcInlining_none, ProcTailing_none);
	}

	if (!lb_is_instr_terminating(LLVMGetLastInstruction(p->curr_block->block))) {
		LLVMBuildBr(p->builder, startup_done_block->block);
	}
	lb_start_block(p, startup_done_block);

	lb_end_procedure_body(p);

	return p;
}

gb_internal lbProcedure *lb_create_cleanup_runtime(lbModule *main_module) { // Cleanup Runtime
	Type *proc_type = alloc_type_proc(nullptr, nullptr, 0, nullptr, 0, false, ProcCC_Odin);

	lbProcedure *p = lb_create_dummy_procedure(main_module, str_lit(LB_CLEANUP_RUNTIME_PROC_NAME), proc_type);
	p->is_startup = true;
	if (build_context.no_plt) {
		lb_add_attribute_to_proc(p->module, p->value, "nonlazybind");
	}
	lb_add_attribute_to_proc(p->module, p->value, "optnone");
	lb_add_attribute_to_proc(p->module, p->value, "noinline");

	// Make sure shared libraries call their own runtime cleanup on Linux.
	LLVM_SET_INTERNAL_WEAK_LINKAGE(p->value);
	lb_llvm_set_hidden_visibility(p->value);

	lb_begin_procedure_body(p);

	CheckerInfo *info = main_module->gen->info;

	for (Entity *e : info->fini_procedures) {
		lbValue value = lb_find_procedure_value_from_entity(main_module, e);
		lb_emit_call(p, value, {}, ProcInlining_none, ProcTailing_none);
	}

	lb_end_procedure_body(p);

	lb_verify_function(main_module, p);
	return p;
}


gb_internal GB_COMPARE_PROC(llvm_global_entity_cmp) {
	Entity *x = *cast(Entity **)a;
	Entity *y = *cast(Entity **)b;
	if (x == y) {
		return 0;
	}
	if (x->kind != y->kind) {
		return cast(i32)(x->kind - y->kind);
	}

	i32 cmp = token_pos_cmp(x->token.pos, y->token.pos);
	if (cmp) {
		return cmp;
	}
	// NOTE(bill): polymorphic instances share their declaration's token,
	// so order them by their type, otherwise their order (and every name numbered after them)
	// follows the checking order
	return lb_entity_type_cmp(x, y);
}

gb_internal Array<lbModule *> lb_modules_by_cost(lbGenerator *gen);
gb_internal void lb_pre_ir_try_cache_modules(lbGenerator *gen);

gb_internal void lb_create_global_procedures_and_types(lbGenerator *gen, CodeGenGlobalPlan const &plan) {
	lb_procedure_import_preflight_finished.store(false, std::memory_order_relaxed);

	for (Entity *library : plan.foreign_libraries) {
		lb_add_foreign_library_path(&gen->default_module, library);
	}

	for (Entity *e : plan.global_entities) {

		lbModule *m = &gen->default_module;
		if (USE_SEPARATE_MODULES) {
			m = lb_module_of_entity(gen, e, m);
		}
		GB_ASSERT(m != nullptr);
		switch (e->kind) {
		case Entity_TypeName:
			array_add(&m->global_types_to_create, e);
			break;
		case Entity_Procedure:
			array_add(&m->global_procedures_to_create, e);
			break;
		default:
			GB_PANIC("unexpected global entity kind");
		}
	}

	{
		TEMPORARY_ALLOCATOR_GUARD();
		auto sorted_modules = array_make<lbModule *>(temporary_allocator(), 0, gen->modules.count);
		for (auto const &entry : gen->modules) {
			array_add(&sorted_modules, entry.value);
		}
		array_sort(sorted_modules, [](void const *a, void const *b) -> int {
			lbModule *x = *cast(lbModule *const *)a;
			lbModule *y = *cast(lbModule *const *)b;
			return gb_strcmp(x->module_name ? x->module_name : "", y->module_name ? y->module_name : "");
		});

		for (lbModule *m : sorted_modules) {
			array_sort(m->global_types_to_create, codegen_global_entity_cmp);
			array_sort(m->global_procedures_to_create, codegen_global_entity_cmp);
			m->estimated_cost = m->global_types_to_create.count + m->global_procedures_to_create.count;

			auto sorted_var_entities = array_make<Entity *>(temporary_allocator(), 0, m->global_variables.count);
			for (lbGlobalVariable *var : m->global_variables) {
				if (Entity *ve = var->decl->entity.load(std::memory_order_relaxed)) {
					array_add(&sorted_var_entities, ve);
				}
			}
			array_sort(sorted_var_entities, codegen_global_entity_cmp);
			for (Entity *e : sorted_var_entities) {
				(void)lb_get_entity_name(m, e);
			}
			for (Entity *e : m->global_types_to_create) {
				(void)lb_get_entity_name(m, e);
			}
			for (Entity *e : m->global_procedures_to_create) {
				(void)lb_get_entity_name(m, e);
			}
		}
	}

	lb_pre_ir_try_cache_modules(gen);

	if (build_context.ODIN_DEBUG && !build_context.debug_line_tables_only) {
		for (Entity *e : plan.constants) {
			lbModule *cm = USE_SEPARATE_MODULES ? lb_module_of_entity(gen, e, &gen->default_module) : &gen->default_module;
			if (cm != nullptr && cm->pre_ir_cache_hit) {
				continue;
			}
			lb_add_debug_info_for_global_constant_from_entity(gen, e);
		}
	}

	gen->modules_in_parallel = true;
	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		if (m->pre_ir_cache_hit) {
			continue;
		}
		for (Entity *e : m->global_types_to_create) {
			(void)lb_type(m, e->type);
		}

		for (Entity *e : m->global_procedures_to_create) {
			(void)lb_create_procedure(m, e);
		}
	}

	for (CodeGenProcedureImport const &import : plan.procedure_imports) {
		lbModule *requester_module = lb_module_of_entity(gen, import.requester, &gen->default_module);
		if (requester_module->pre_ir_cache_hit) {
			continue;
		}
		lbModule *procedure_module = lb_module_of_entity(gen, import.procedure, &gen->default_module);
		if (requester_module != procedure_module) {
			(void)lb_create_procedure(requester_module, import.procedure, true);
		}
	}

	for (Entity *e : plan.initial_procedure_bodies) {
		lbModule *m = &gen->default_module;
		if (USE_SEPARATE_MODULES) {
			m = lb_module_of_entity(gen, e, m);
		}
		if (m->pre_ir_cache_hit) {
			continue;
		}
		mpsc_enqueue(&m->procedures_to_generate, lb_create_procedure(m, e));
	}
	lb_procedure_import_preflight_finished.store(true, std::memory_order_relaxed);
	debugf("Procedure import preflight complete\n");
}

gb_internal void lb_generate_procedure(lbModule *m, lbProcedure *p);


gb_internal bool lb_is_module_empty(lbModule *m) {
	if (m->pre_ir_cache_hit) {
		return false;
	}
	if (m->mod == nullptr) {
		return true;
	}
	if (LLVMGetFirstFunction(m->mod) == nullptr &&
	    LLVMGetFirstGlobal(m->mod) == nullptr) {
		return true;
	}
	for (auto fn = LLVMGetFirstFunction(m->mod); fn != nullptr; fn = LLVMGetNextFunction(fn)) {
		if (LLVMGetFirstBasicBlock(fn) != nullptr) {
			return false;
		}
	}

	for (auto g = LLVMGetFirstGlobal(m->mod); g != nullptr; g = LLVMGetNextGlobal(g)) {
		if (!LLVMIsDeclaration(g) && !LLVMIsExternallyInitialized(g)) {
			return false;
		}
	}
	return true;
}

// NOTE(bill): The C API writes bitcode without a module summary and a linker treats a module without one as regular LTO.
//
// The `embed-bitcode` pass writes the module with a ThinLTO summary into `@llvm.embedded.object`; its bytes are the file.
// 
// LLVM takes the pass for ELF from LLVM 17 and for COFF from LLVM 22, and stops with a fatal error for anything else.
//
// Mach-O and wasm keep plain bitcode and link as regular LTO.
gb_internal bool lb_lto_bitcode_has_summary(void) {
	if (is_arch_wasm() || build_context.metrics.os == TargetOs_darwin) {
		return false;
	}
	if (string_contains_string(build_context.metrics.target_triplet, str_lit("-windows"))) {
		return LLVM_VERSION_MAJOR >= 22;
	}
	return true;
}

// NOTE(bill): A linker compiles LTO bitcode for its own default CPU, plain `x86-64` on amd64 unless a procedure names one.
//
// Without these, `-lto` would ignore `-microarch` and `-target-features`, 
// and LLVM cannot select code built for them, such as an SSSE3 shuffle inlined into a procedure that relies on the default `x86-64-v2`.
gb_internal void lb_add_lto_target_attributes(lbModule *m) {
	String cpu      = m->gen->target_cpu;
	String features = m->gen->target_features;
	for (LLVMValueRef fn = LLVMGetFirstFunction(m->mod); fn != nullptr; fn = LLVMGetNextFunction(fn)) {
		if (LLVMIsDeclaration(fn)) {
			continue;
		}
		if (cpu.len != 0 && LLVMGetStringAttributeAtIndex(fn, LLVMAttributeIndex_FunctionIndex, "target-cpu", 10) == nullptr) {
			lb_add_attribute_to_proc_with_string(m, fn, str_lit("target-cpu"), cpu);
		}
		// A procedure with `enable_target_feature` already has these, merged into its own.
		if (features.len != 0 && LLVMGetStringAttributeAtIndex(fn, LLVMAttributeIndex_FunctionIndex, "target-features", 15) == nullptr) {
			lb_add_attribute_to_proc_with_string(m, fn, str_lit("target-features"), features);
		}
	}
}

gb_internal bool lb_write_lto_bitcode(lbModule *m, LLVMTargetMachineRef target_machine, String filepath) {
	char const *path = cast(char const *)filepath.text;
	lb_add_lto_target_attributes(m);
	if (!lb_lto_bitcode_has_summary()) {
		return LLVMWriteBitcodeToFile(m->mod, path) == 0;
	}

	LLVMPassBuilderOptionsRef pb_options = LLVMCreatePassBuilderOptions();
	defer (LLVMDisposePassBuilderOptions(pb_options));
	LLVMErrorRef llvm_err = LLVMRunPasses(m->mod, "embed-bitcode<thinlto;emit-summary>", target_machine, pb_options);
	if (llvm_err != nullptr) {
		char *llvm_error = LLVMGetErrorMessage(llvm_err);
		gb_printf_err("LLVM Error: %s\n", llvm_error);
		LLVMDisposeErrorMessage(llvm_error);
		return false;
	}

	LLVMValueRef embedded = LLVMGetNamedGlobal(m->mod, "llvm.embedded.object");
	GB_ASSERT(embedded != nullptr);
	size_t size = 0;
	char const *data = LLVMGetAsString(LLVMGetInitializer(embedded), &size);

	gbFile f = {};
	if (gb_file_create(&f, path) != gbFileError_None) {
		return false;
	}
	defer (gb_file_close(&f));
	return gb_file_write(&f, data, cast(isize)size);
}

// Object files kept across builds. A module whose IR matches the IR of a module in the previous build of the same
// output reuses that build's object file instead of generating machine code again. The key is a hash of the
// module's bitcode and of everything else that shapes the machine code (target, CPU, features, code generation
// level, relocation and code model, LLVM and compiler build), so any change to the module, the compiler or the
// target misses. Objects live in <output folder>/.odin-objects/<output name>/; after each build the folder keeps
// only the objects that build used. Enabled with ODIN_OBJECT_CACHE=1 for builds with separate modules.
#if !defined(GB_SYSTEM_WINDOWS)
#include <fcntl.h>
#include <sys/file.h>
#endif

struct lbObjectCache {
	bool               enabled;
	String             dir; // ends with a separator
	u64                config_hash;
	u64                pre_ir_config_hash;
	BlockingMutex      mutex;
	StringSet          used; // file names in dir that this build used
	std::atomic<isize> hits;
	std::atomic<isize> pre_ir_hits;
	std::atomic<isize> misses;
};
gb_global lbObjectCache lb_object_cache;

gb_internal void lb_object_cache_init(char const *target_triple, String llvm_cpu, char const *llvm_features,
                                      LLVMCodeGenOptLevel code_gen_level, LLVMCodeModel code_mode) {
	if (!lb_environment_flag_enabled("ODIN_OBJECT_CACHE")) {
		return;
	}
	if (!USE_SEPARATE_MODULES || build_context.lto_kind != LTO_None || build_context.keep_object_files ||
	    build_context.keep_temp_files || build_context.build_diagnostics || build_context.warn_excessive_inlining) {
		return;
	}
	switch (build_context.build_mode) {
	case BuildMode_Executable:
	case BuildMode_StaticLibrary:
	case BuildMode_DynamicLibrary:
		break;
	default:
		return;
	}
	String basename = build_context.build_paths[BuildPath_Output].basename;
	String name = build_context.build_paths[BuildPath_Output].name;
	String root = concatenate_strings(permanent_allocator(), basename, str_lit("/.odin-objects"));
	(void)check_if_exists_directory_otherwise_create(root);
	String dir = concatenate3_strings(permanent_allocator(), root, str_lit("/"), name);
	(void)check_if_exists_directory_otherwise_create(dir);
	if (!path_is_directory(dir)) {
		return;
	}
	// Two builds of the same output may run at once; one could remove objects the other is about to link. The
	// build that holds the lock uses the cache, and the lock ends with the process; any other builds the usual way.
	TEMPORARY_ALLOCATOR_GUARD();
#if defined(GB_SYSTEM_WINDOWS)
	String lock_path = concatenate_strings(temporary_allocator(), dir, str_lit("/.lock"));
	String16 wlock = string_to_string16(temporary_allocator(), lock_path);
	HANDLE lock = CreateFileW(cast(wchar_t const *)wlock.text, GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (lock == INVALID_HANDLE_VALUE) {
		return;
	}
	OVERLAPPED ov = {};
	if (!LockFileEx(lock, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
		CloseHandle(lock);
		return;
	}
#else
	char const *lock_path = alloc_cstring(temporary_allocator(), concatenate_strings(temporary_allocator(), dir, str_lit("/.lock")));
	int lock = open(lock_path, O_CREAT | O_RDWR, 0644);
	if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
		if (lock >= 0) {
			close(lock);
		}
		return;
	}
#endif

	gbString config = gb_string_make(temporary_allocator(), "");
	config = gb_string_append_fmt(config, "v3|%s|%.*s|%s|%d|%d|%d|%d|%d|%d|%d|%u|%s|%s %s",
		target_triple, LIT(llvm_cpu), llvm_features,
		cast(int)code_gen_level, cast(int)get_reloc_mode(), cast(int)code_mode, cast(int)build_context.fast_isel,
		cast(int)build_context.optimization_level, cast(int)build_context.ODIN_DEBUG, cast(int)build_context.debug_line_tables_only,
		cast(unsigned)build_context.sanitizer_flags,
		LLVM_VERSION_STRING, __DATE__, __TIME__);

	lb_object_cache.dir = concatenate_strings(permanent_allocator(), dir, str_lit("/"));
	lb_object_cache.config_hash = gb_murmur64(config, gb_string_length(config));
	string_set_init(&lb_object_cache.used, 1024);
	lb_object_cache.enabled = true;
}

gb_internal bool lb_object_cache_move_file(char const *src, char const *dst) {
#if defined(GB_SYSTEM_WINDOWS)
	TEMPORARY_ALLOCATOR_GUARD();
	String16 wsrc = string_to_string16(temporary_allocator(), make_string_c(src));
	String16 wdst = string_to_string16(temporary_allocator(), make_string_c(dst));
	return !!MoveFileExW(cast(wchar_t const *)wsrc.text, cast(wchar_t const *)wdst.text, MOVEFILE_REPLACE_EXISTING);
#else
	return !!gb_file_move(src, dst);
#endif
}

// The cache path of module m's object file, keyed by its bitcode; records the name as used by this build.
gb_internal String lb_object_cache_path(lbModule *m) {
	LLVMMemoryBufferRef bitcode = LLVMWriteBitcodeToMemoryBuffer(m->mod);
	void const *data = LLVMGetBufferStart(bitcode);
	isize size = cast(isize)LLVMGetBufferSize(bitcode);
	u64 seed = lb_object_cache.config_hash;
	u64 h0 = gb_murmur64_seed(data, size, seed);
	u64 h1 = gb_murmur64_seed(data, size, ~seed ^ 0x9e3779b97f4a7c15ull);
	LLVMDisposeMemoryBuffer(bitcode);

	String ext = infer_object_extension_from_build_context();
	char name[48] = {};
	gb_snprintf(name, gb_size_of(name), "%016llx%016llx.%.*s", cast(unsigned long long)h0, cast(unsigned long long)h1, LIT(ext));
	String file_name = copy_string(permanent_allocator(), make_string_c(name));
	{
		MUTEX_GUARD(&lb_object_cache.mutex);
		string_set_add(&lb_object_cache.used, file_name);
	}
	return concatenate_strings(permanent_allocator(), lb_object_cache.dir, file_name);
}

// Leaves the cache with only the objects this build used, and reports what the cache saved.
gb_internal void lb_object_cache_finish(void) {
	if (!lb_object_cache.enabled) {
		return;
	}
	Array<FileInfo> files = {};
	array_init(&files, heap_allocator());
	defer (array_free(&files));
	if (read_directory(substring(lb_object_cache.dir, 0, lb_object_cache.dir.len-1), &files) == ReadDirectory_None) {
		for (FileInfo const &file : files) {
			if (!file.is_dir && file.name != ".lock" && !string_set_exists(&lb_object_cache.used, file.name)) {
				gb_file_remove(alloc_cstring(temporary_allocator(), file.fullpath));
			}
		}
	}
	isize total_hits = lb_object_cache.hits.load();
	isize pre_ir_hits = lb_object_cache.pre_ir_hits.load();
	if (pre_ir_hits > 0) {
		gb_printf_err("object cache: %td reused (%td pre-IR), %td generated\n", total_hits, pre_ir_hits, lb_object_cache.misses.load());
	} else {
		gb_printf_err("object cache: %td reused, %td generated\n", total_hits, lb_object_cache.misses.load());
	}
}

// Writes a pre-IR reference file pointing at the cached bitcode-keyed object basename.
gb_internal void lb_object_cache_write_pre_ir_ref(lbModule *m, String const &object_path) {
	if (!lb_object_cache.enabled || m == nullptr || m->pre_ir_ref_path.len == 0 || object_path.len == 0) {
		return;
	}
	if (!string_starts_with(object_path, lb_object_cache.dir) || object_path.len <= lb_object_cache.dir.len) {
		return;
	}
	String target_name = substring(object_path, lb_object_cache.dir.len, object_path.len);

	char const *ref_c = alloc_cstring(heap_allocator(), m->pre_ir_ref_path);
	defer (gb_free(heap_allocator(), cast(void *)ref_c));
	String temporary = concatenate_strings(heap_allocator(), m->pre_ir_ref_path, str_lit(".tmp"));
	defer (gb_free(heap_allocator(), cast(void *)temporary.text));
	char const *temporary_c = alloc_cstring(heap_allocator(), temporary);
	defer (gb_free(heap_allocator(), cast(void *)temporary_c));
	defer (gb_file_remove(temporary_c));

	gbFile f = {};
	if (gb_file_create(&f, temporary_c) != gbFileError_None) {
		return;
	}
	b32 wrote = gb_file_write(&f, target_name.text, target_name.len);
	gb_file_close(&f);
	if (!wrote) {
		return;
	}
	(void)lb_object_cache_move_file(temporary_c, ref_c);
}

struct lbLLVMEmitWorker {
	LLVMTargetMachineRef target_machine;
	LLVMCodeGenFileType code_gen_file_type;
	String filepath_obj;
	lbModule *m;
	bool profile_enabled;
	u64 profile_ticks;
};

gb_internal bool lb_llvm_profile_enabled(void) {
	gbAllocator a = heap_allocator();
	char const *profile = gb_get_env("ODIN_LLVM_PROFILE", a);
	defer (gb_free(a, cast(void *)profile));
	return profile != nullptr;
}

gb_internal GB_COMPARE_PROC(lb_llvm_emit_worker_profile_cmp) {
	auto const *x = *cast(lbLLVMEmitWorker *const *)a;
	auto const *y = *cast(lbLLVMEmitWorker *const *)b;
	if (x->profile_ticks != y->profile_ticks) {
		return x->profile_ticks > y->profile_ticks ? -1 : 1;
	}
	return string_compare(x->filepath_obj, y->filepath_obj);
}

gb_internal bool lb_try_emit_cached_object(lbLLVMEmitWorker *wd) {
	if (!lb_object_cache.enabled || wd->code_gen_file_type != LLVMObjectFile) {
		return false;
	}
	String cached = wd->m->cache_path;
	if (cached.len == 0) {
		cached = lb_object_cache_path(wd->m);
		char const *cached_c = alloc_cstring(permanent_allocator(), cached);
		if (gb_file_exists(cached_c)) {
			lb_object_cache.hits.fetch_add(1);
			wd->m->object_path = cached;
			lb_object_cache_write_pre_ir_ref(wd->m, cached);
			return true;
		}
		lb_object_cache.misses.fetch_add(1);
	}

	char const *cached_c = alloc_cstring(heap_allocator(), cached);
	defer (gb_free(heap_allocator(), cast(void *)cached_c));
	// Publish only complete objects. Use the ordinary output path if cache I/O fails.
	String temporary = concatenate_strings(heap_allocator(), cached, str_lit(".tmp"));
	defer (gb_free(heap_allocator(), cast(void *)temporary.text));
	char const *temporary_c = alloc_cstring(heap_allocator(), temporary);
	defer (gb_free(heap_allocator(), cast(void *)temporary_c));
	defer (gb_file_remove(temporary_c));
	char *llvm_error = nullptr;
	if (LLVMTargetMachineEmitToFile(wd->target_machine, wd->m->mod, cast(char *)temporary_c, wd->code_gen_file_type, &llvm_error)) {
		LLVMDisposeMessage(llvm_error);
		return false;
	}
	if (!lb_object_cache_move_file(temporary_c, cached_c)) {
		return false;
	}
	wd->m->object_path = cached;
	lb_object_cache_write_pre_ir_ref(wd->m, cached);
	return true;
}

gb_internal LLVMTargetMachineRef lb_ensure_target_machine(lbModule *m) {
	if (m->target_machine == nullptr) {
		lbGenerator *gen = m->gen;
		LLVMTargetMachineRef tm = LLVMCreateTargetMachine(
			gen->target,
			gen->target_triple,
			gen->target_cpu_cstr,
			gen->target_features_cstr,
			gen->code_gen_level,
			gen->reloc_mode,
			gen->code_mode);
	#if LLVM_VERSION_MAJOR >= 18
		if (build_context.fast_isel) {
			LLVMSetTargetMachineFastISel(tm, true);
		}
	#endif
		m->target_machine = tm;
	}
	return m->target_machine;
}

gb_internal void lb_dispose_module_llvm_resources(lbModule *m) {
	if (m == nullptr) {
		return;
	}
	if (m->mod != nullptr) {
		LLVMDisposeModule(m->mod);
		m->mod = nullptr;
	}
	if (m->ctx != nullptr) {
		LLVMContextDispose(m->ctx);
		m->ctx = nullptr;
	}
	if (m->target_machine != nullptr) {
		LLVMDisposeTargetMachine(m->target_machine);
		m->target_machine = nullptr;
	}
}

// Pre-IR module caching: hashes each eligible module's frontend inputs (config, defines, #load
// files, owned source files, owned entities, structural types + RTTI indices, and cross-module
// dependencies) before LLVM IR emission. On a hit, the module reuses its cached bitcode-keyed
// object file via a `pre_<hash>.ref` indirection and disposes its empty LLVMContext immediately.
struct lbPreIRHasher {
	u64 h0;
	u64 h1;
};

gb_internal lbPreIRHasher lb_pre_ir_hash_init(u64 seed) {
	lbPreIRHasher h = {};
	h.h0 = seed;
	h.h1 = ~seed ^ 0x9e3779b97f4a7c15ull;
	return h;
}

gb_internal void lb_pre_ir_hash_bytes(lbPreIRHasher *h, void const *data, isize len) {
	u64 ulen = cast(u64)len;
	h->h0 = gb_murmur64_seed(&ulen, gb_size_of(ulen), h->h0);
	h->h1 = gb_murmur64_seed(&ulen, gb_size_of(ulen), h->h1);
	if (len > 0 && data != nullptr) {
		h->h0 = gb_murmur64_seed(data, len, h->h0);
		h->h1 = gb_murmur64_seed(data, len, h->h1);
	}
}

gb_internal void lb_pre_ir_hash_u64(lbPreIRHasher *h, u64 v) {
	h->h0 = gb_murmur64_seed(&v, gb_size_of(v), h->h0);
	h->h1 = gb_murmur64_seed(&v, gb_size_of(v), h->h1);
}

gb_internal void lb_pre_ir_hash_i64(lbPreIRHasher *h, i64 v) {
	lb_pre_ir_hash_u64(h, cast(u64)v);
}

gb_internal void lb_pre_ir_hash_bool(lbPreIRHasher *h, bool v) {
	lb_pre_ir_hash_u64(h, v ? 1ull : 0ull);
}

gb_internal void lb_pre_ir_hash_string(lbPreIRHasher *h, String const &s) {
	lb_pre_ir_hash_bytes(h, s.text, s.len);
}

gb_internal void lb_pre_ir_hash_cstr(lbPreIRHasher *h, char const *s) {
	if (s == nullptr) {
		lb_pre_ir_hash_u64(h, 0);
		return;
	}
	lb_pre_ir_hash_bytes(h, s, gb_strlen(s));
}

gb_internal u64 lb_pre_ir_stable_entity_flags(Entity *e) {
	u64 const transient_mask = EntityFlag_Visited | EntityFlag_Used | EntityFlag_ProcBodyChecked;
	return e->flags.load(std::memory_order_relaxed) & ~transient_mask;
}

gb_internal u64 lb_pre_ir_compute_global_seed(lbGenerator *gen) {
	TEMPORARY_ALLOCATOR_GUARD();
	lbPreIRHasher h = lb_pre_ir_hash_init(lb_object_cache.config_hash ^ 0x5052454952563100ull);
	lb_pre_ir_hash_cstr(&h, "pre-ir-v2");

	BuildContext *bc = &build_context;
	lb_pre_ir_hash_i64(&h, cast(i64)bc->metrics.os);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->metrics.arch);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->metrics.abi);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->endian_kind);
	lb_pre_ir_hash_i64(&h, bc->ptr_size);
	lb_pre_ir_hash_i64(&h, bc->int_size);
	lb_pre_ir_hash_i64(&h, bc->max_align);
	lb_pre_ir_hash_i64(&h, bc->max_simd_align);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->build_mode);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->command_kind);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->ODIN_WINDOWS_SUBSYSTEM);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->ODIN_ERROR_POS_STYLE);
	lb_pre_ir_hash_bool(&h, bc->ODIN_DEBUG);
	lb_pre_ir_hash_bool(&h, bc->debug_line_tables_only);
	lb_pre_ir_hash_bool(&h, bc->ODIN_DISABLE_ASSERT);
	lb_pre_ir_hash_bool(&h, bc->ODIN_DEFAULT_TO_NIL_ALLOCATOR);
	lb_pre_ir_hash_bool(&h, bc->ODIN_DEFAULT_TO_PANIC_ALLOCATOR);
	lb_pre_ir_hash_bool(&h, bc->ODIN_FOREIGN_ERROR_PROCEDURES);
	lb_pre_ir_hash_bool(&h, bc->ODIN_VALGRIND_SUPPORT);
	lb_pre_ir_hash_bool(&h, bc->no_bounds_check);
	lb_pre_ir_hash_bool(&h, bc->no_type_assert);
	lb_pre_ir_hash_bool(&h, bc->no_rtti);
	lb_pre_ir_hash_bool(&h, bc->no_crt);
	lb_pre_ir_hash_bool(&h, bc->no_thread_local);
	lb_pre_ir_hash_bool(&h, bc->no_entry_point);
	lb_pre_ir_hash_bool(&h, bc->dynamic_map_calls);
	lb_pre_ir_hash_bool(&h, bc->disable_red_zone);
	lb_pre_ir_hash_bool(&h, bc->disable_unwind);
	lb_pre_ir_hash_bool(&h, bc->no_plt);
	lb_pre_ir_hash_bool(&h, bc->emit_downcast_assert);
	lb_pre_ir_hash_bool(&h, bc->no_instrumentation_force_inline);
	lb_pre_ir_hash_bool(&h, bc->lifetime_markers);
	lb_pre_ir_hash_bool(&h, bc->dynamic_literals);
	lb_pre_ir_hash_bool(&h, bc->strict_style);
	lb_pre_ir_hash_bool(&h, bc->use_separate_modules);
	lb_pre_ir_hash_bool(&h, bc->module_per_file);
	lb_pre_ir_hash_bool(&h, bc->internal_no_inline);
	lb_pre_ir_hash_bool(&h, bc->internal_by_reference);
	lb_pre_ir_hash_bool(&h, bc->internal_weak_monomorphization);
	lb_pre_ir_hash_bool(&h, bc->enable_rvo);
	lb_pre_ir_hash_bool(&h, bc->webkit_switch_workaround);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->integer_division_by_zero_behaviour);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->stack_protector);
	lb_pre_ir_hash_i64(&h, cast(i64)bc->source_code_location_info);
	lb_pre_ir_hash_bool(&h, bc->disable_non_constant_globals);
	lb_pre_ir_hash_bool(&h, bc->disable_init_fini);
	lb_pre_ir_hash_bool(&h, bc->bedrock);
	lb_pre_ir_hash_string(&h, bc->minimum_os_version_string);
	lb_pre_ir_hash_string(&h, bc->ODIN_BUILD_PROJECT_NAME);
	lb_pre_ir_hash_string(&h, bc->ODIN_VERSION);
	lb_pre_ir_hash_i64(&h, bc->path_prefix_maps.count);
	for (PathPrefixMap const &ppm : bc->path_prefix_maps) {
		lb_pre_ir_hash_string(&h, ppm.from);
		lb_pre_ir_hash_string(&h, ppm.to);
	}

	// Sorted -define:KEY=VALUE pairs.
	struct DefinePair {
		char const *key;
		String      value;
	};
	auto defines = array_make<DefinePair>(temporary_allocator(), 0, bc->defined_values.count);
	for (auto const &entry : bc->defined_values) {
		array_add(&defines, DefinePair{entry.key, entry.value});
	}
	array_sort(defines, [](void const *a, void const *b) -> int {
		auto const *x = cast(DefinePair const *)a;
		auto const *y = cast(DefinePair const *)b;
		return gb_strcmp(x->key, y->key);
	});
	lb_pre_ir_hash_i64(&h, defines.count);
	for (DefinePair const &dp : defines) {
		lb_pre_ir_hash_cstr(&h, dp.key);
		lb_pre_ir_hash_string(&h, dp.value);
	}

	// Sorted #load(...) / #load_directory(...) files.
	if (gen->info != nullptr) {
		auto loads = array_make<LoadFileCache *>(temporary_allocator(), 0, gen->info->load_file_cache.count);
		for (auto const &entry : gen->info->load_file_cache) {
			if (entry.value != nullptr) {
				array_add(&loads, entry.value);
			}
		}
		array_sort(loads, [](void const *a, void const *b) -> int {
			LoadFileCache *x = *cast(LoadFileCache *const *)a;
			LoadFileCache *y = *cast(LoadFileCache *const *)b;
			return string_compare(x->path, y->path);
		});
		lb_pre_ir_hash_i64(&h, loads.count);
		for (LoadFileCache *lfc : loads) {
			lb_pre_ir_hash_string(&h, lfc->path);
			lb_pre_ir_hash_bool(&h, lfc->exists);
			lb_pre_ir_hash_bool(&h, lfc->is_dir);
			lb_pre_ir_hash_i64(&h, lfc->data.len);
			if (lfc->data.len > 0 && lfc->data.text != nullptr) {
				lb_pre_ir_hash_u64(&h, gb_murmur64(lfc->data.text, lfc->data.len));
			}
		}
	}

	return h.h0 ^ (h.h1 * 0x9e3779b97f4a7c15ull);
}

gb_internal bool lb_module_eligible_for_pre_ir_cache(lbGenerator *gen, lbModule *m) {
	if (m == nullptr || m->mod == nullptr) {
		return false;
	}
	if (m == &gen->default_module || m == gen->equal_module) {
		return false;
	}
	if (m->is_debug_types_module || m->type_info_members != nullptr) {
		return false;
	}
	for (lbModule *tm : gen->type_info_modules) {
		if (m == tm) {
			return false;
		}
	}
	if (m->pkg == nullptr || m->pkg->kind == Package_Runtime || m->pkg->kind == Package_Builtin) {
		return false;
	}
	if (m->split_part > 0) {
		return false;
	}
	if (m->procedures_to_generate.count.load(std::memory_order_relaxed) > 0 ||
	    m->values.count > 0 || m->procedure_values.count > 0) {
		return false;
	}
	if (m->global_variables.count == 0 &&
	    m->global_types_to_create.count == 0 &&
	    m->global_procedures_to_create.count == 0) {
		return false;
	}
	if (build_context.metrics.os == TargetOs_darwin) {
		for (AstFile *f : m->pkg->files) {
			for (Ast *imp : f->imports) {
				if (imp != nullptr && imp->kind == Ast_ImportDecl) {
					if (string_contains_string(imp->ImportDecl.fullpath, str_lit("darwin/Foundation")) ||
					    string_contains_string(imp->ImportDecl.fullpath, str_lit("vendor/darwin")) ||
					    string_contains_string(imp->ImportDecl.spelled_path, str_lit("darwin/Foundation")) ||
					    string_contains_string(imp->ImportDecl.spelled_path, str_lit("vendor/darwin"))) {
						return false;
					}
				}
			}
		}
		for (Entity *e : m->global_types_to_create) {
			if (e->TypeName.objc_class_name.len > 0 || e->TypeName.objc_is_implementation) {
				return false;
			}
		}
		for (Entity *e : m->global_procedures_to_create) {
			EntityProcedureCold const *cold = entity_procedure_cold(e);
			if (e->Procedure.is_objc_impl_or_import || e->Procedure.is_objc_class_method ||
			    cold->objc_selector_name.len > 0 || cold->objc_class != nullptr) {
				return false;
			}
		}
	}
	return true;
}

struct lbPreIRModuleHashState {
	lbPreIRHasher          h;
	lbGenerator *          gen;
	lbModule *             m;
	PtrMap<Type *, bool>   visited_types;
	PtrMap<Entity *, bool> visited_deps;
	PtrMap<AstFile *, u64> *file_hashes;
};

gb_internal u64 lb_pre_ir_file_content_hash(lbPreIRModuleHashState *s, AstFile *f) {
	if (f == nullptr) {
		return 0;
	}
	if (u64 *cached = map_get(s->file_hashes, f)) {
		return *cached;
	}
	u64 hash = 0;
	if (f->tokenizer.start != nullptr && f->tokenizer.end >= f->tokenizer.start) {
		isize len = cast(isize)(f->tokenizer.end - f->tokenizer.start);
		hash = gb_murmur64_seed(f->tokenizer.start, len, cast(u64)len ^ 0x46494c4548415348ull);
	}
	map_set(s->file_hashes, f, hash);
	return hash;
}

gb_internal void lb_pre_ir_hash_file_ref(lbPreIRModuleHashState *s, AstFile *f) {
	if (f == nullptr) {
		lb_pre_ir_hash_u64(&s->h, 0);
		return;
	}
	lb_pre_ir_hash_u64(&s->h, 1);
	lb_pre_ir_hash_string(&s->h, f->fullpath);
	lb_pre_ir_hash_u64(&s->h, f->flags);
	lb_pre_ir_hash_u64(&s->h, f->fast_math_flags);
	lb_pre_ir_hash_u64(&s->h, lb_pre_ir_file_content_hash(s, f));
}

gb_internal void lb_pre_ir_hash_type(lbPreIRModuleHashState *s, Type *t);

gb_internal void lb_pre_ir_hash_bigint(lbPreIRHasher *h, BigInt const &bi) {
	lb_pre_ir_hash_i64(h, cast(i64)bi.sign);
	lb_pre_ir_hash_i64(h, cast(i64)bi.used);
	if (bi.used > 0 && bi.dp != nullptr) {
		lb_pre_ir_hash_bytes(h, bi.dp, cast(isize)(gb_size_of(*bi.dp) * bi.used));
	}
}

gb_internal void lb_pre_ir_hash_exact_value(lbPreIRModuleHashState *s, ExactValue const &v) {
	lb_pre_ir_hash_i64(&s->h, cast(i64)v.kind);
	switch (v.kind) {
	case ExactValue_Invalid:
		break;
	case ExactValue_Bool:
		lb_pre_ir_hash_bool(&s->h, v.value_bool);
		break;
	case ExactValue_String:
		lb_pre_ir_hash_string(&s->h, v.value_string);
		break;
	case ExactValue_String16:
		lb_pre_ir_hash_bytes(&s->h, v.value_string16.text, v.value_string16.len * cast(isize)gb_size_of(u16));
		break;
	case ExactValue_Integer:
		lb_pre_ir_hash_bigint(&s->h, v.value_integer);
		break;
	case ExactValue_Float:
		lb_pre_ir_hash_bytes(&s->h, &v.value_float, gb_size_of(v.value_float));
		break;
	case ExactValue_Rational:
		if (v.value_rational != nullptr) {
			lb_pre_ir_hash_bigint(&s->h, v.value_rational->num);
			lb_pre_ir_hash_bigint(&s->h, v.value_rational->den);
		}
		break;
	case ExactValue_Pointer:
		lb_pre_ir_hash_i64(&s->h, v.value_pointer);
		break;
	case ExactValue_Complex:
		if (v.value_complex != nullptr) {
			lb_pre_ir_hash_exact_value(s, v.value_complex->real);
			lb_pre_ir_hash_exact_value(s, v.value_complex->imag);
		}
		break;
	case ExactValue_Quaternion:
		if (v.value_quaternion != nullptr) {
			lb_pre_ir_hash_exact_value(s, v.value_quaternion->real);
			lb_pre_ir_hash_exact_value(s, v.value_quaternion->imag);
			lb_pre_ir_hash_exact_value(s, v.value_quaternion->jmag);
			lb_pre_ir_hash_exact_value(s, v.value_quaternion->kmag);
		}
		break;
	case ExactValue_Typeid:
		lb_pre_ir_hash_type(s, v.value_typeid);
		break;
	case ExactValue_Variant:
		lb_pre_ir_hash_type(s, v.variant_type);
		break;
	case ExactValue_Compound:
	case ExactValue_Procedure:
	case ExactValue_AsmTemplate:
		break;
	default:
		break;
	}
}

gb_internal void lb_pre_ir_hash_type(lbPreIRModuleHashState *s, Type *t) {
	if (t == nullptr) {
		lb_pre_ir_hash_u64(&s->h, 0);
		return;
	}
	lb_pre_ir_hash_u64(&s->h, 1);
	lb_pre_ir_hash_i64(&s->h, cast(i64)t->kind);
	bool concrete = is_type_typed(t) && !is_type_polymorphic(t);
	lb_pre_ir_hash_bool(&s->h, concrete);
	if (concrete) {
		lb_pre_ir_hash_u64(&s->h, type_hash_canonical_type(t));
		lb_pre_ir_hash_i64(&s->h, type_size_of(t));
		lb_pre_ir_hash_i64(&s->h, type_align_of(t));
		if (!build_context.no_rtti) {
			lb_pre_ir_hash_i64(&s->h, cast(i64)lb_type_info_index(s->m->info, t, false));
		}
	}

	if (map_get(&s->visited_types, t) != nullptr) {
		return;
	}
	map_set(&s->visited_types, t, true);

	if (!concrete) {
		if (t->kind == Type_Basic) {
			lb_pre_ir_hash_i64(&s->h, cast(i64)t->Basic.kind);
			lb_pre_ir_hash_u64(&s->h, t->Basic.flags);
		}
		return;
	}

	switch (t->kind) {
	case Type_Basic:
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Basic.kind);
		lb_pre_ir_hash_u64(&s->h, t->Basic.flags);
		lb_pre_ir_hash_i64(&s->h, t->Basic.size);
		break;
	case Type_Named:
		lb_pre_ir_hash_string(&s->h, t->Named.name);
		if (t->Named.type_name != nullptr) {
			lb_pre_ir_hash_u64(&s->h, lb_pre_ir_stable_entity_flags(t->Named.type_name));
			lb_pre_ir_hash_bool(&s->h, t->Named.type_name->TypeName.is_type_alias);
		}
		lb_pre_ir_hash_type(s, t->Named.base);
		break;
	case Type_Pointer:
		lb_pre_ir_hash_type(s, t->Pointer.elem);
		break;
	case Type_MultiPointer:
		lb_pre_ir_hash_type(s, t->MultiPointer.elem);
		break;
	case Type_Slice:
		lb_pre_ir_hash_type(s, t->Slice.elem);
		break;
	case Type_DynamicArray:
		lb_pre_ir_hash_type(s, t->DynamicArray.elem);
		break;
	case Type_SoaPointer:
		lb_pre_ir_hash_type(s, t->SoaPointer.elem);
		break;
	case Type_Array:
		lb_pre_ir_hash_i64(&s->h, t->Array.count);
		lb_pre_ir_hash_type(s, t->Array.elem);
		break;
	case Type_EnumeratedArray:
		lb_pre_ir_hash_i64(&s->h, t->EnumeratedArray.count);
		lb_pre_ir_hash_bool(&s->h, t->EnumeratedArray.is_sparse);
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->EnumeratedArray.op);
		lb_pre_ir_hash_type(s, t->EnumeratedArray.elem);
		lb_pre_ir_hash_type(s, t->EnumeratedArray.index);
		if (t->EnumeratedArray.min_value != nullptr) {
			lb_pre_ir_hash_exact_value(s, *t->EnumeratedArray.min_value);
		}
		if (t->EnumeratedArray.max_value != nullptr) {
			lb_pre_ir_hash_exact_value(s, *t->EnumeratedArray.max_value);
		}
		break;
	case Type_FixedCapacityDynamicArray:
		lb_pre_ir_hash_i64(&s->h, t->FixedCapacityDynamicArray.capacity);
		lb_pre_ir_hash_i64(&s->h, t->FixedCapacityDynamicArray.padding_needed);
		lb_pre_ir_hash_type(s, t->FixedCapacityDynamicArray.elem);
		break;
	case Type_Map:
		lb_pre_ir_hash_type(s, t->Map.key);
		lb_pre_ir_hash_type(s, t->Map.value);
		break;
	case Type_SimdVector:
		lb_pre_ir_hash_i64(&s->h, t->SimdVector.count);
		lb_pre_ir_hash_type(s, t->SimdVector.elem);
		break;
	case Type_Matrix:
		lb_pre_ir_hash_i64(&s->h, t->Matrix.row_count);
		lb_pre_ir_hash_i64(&s->h, t->Matrix.column_count);
		lb_pre_ir_hash_i64(&s->h, t->Matrix.stride_in_bytes);
		lb_pre_ir_hash_bool(&s->h, t->Matrix.is_row_major);
		lb_pre_ir_hash_type(s, t->Matrix.elem);
		break;
	case Type_BitSet:
		lb_pre_ir_hash_i64(&s->h, t->BitSet.lower);
		lb_pre_ir_hash_i64(&s->h, t->BitSet.upper);
		lb_pre_ir_hash_type(s, t->BitSet.elem);
		lb_pre_ir_hash_type(s, t->BitSet.underlying);
		break;
	case Type_Tuple:
		lb_pre_ir_hash_bool(&s->h, t->Tuple.is_packed);
		lb_pre_ir_hash_i64(&s->h, t->Tuple.variables.count);
		for (Entity *v : t->Tuple.variables) {
			lb_pre_ir_hash_string(&s->h, v->token.string);
			lb_pre_ir_hash_u64(&s->h, lb_pre_ir_stable_entity_flags(v));
			lb_pre_ir_hash_type(s, v->type);
		}
		break;
	case Type_Struct:
		type_set_offsets(t);
		lb_pre_ir_hash_i64(&s->h, t->Struct.custom_align);
		lb_pre_ir_hash_i64(&s->h, t->Struct.custom_min_field_align);
		lb_pre_ir_hash_i64(&s->h, t->Struct.custom_max_field_align);
		lb_pre_ir_hash_bool(&s->h, t->Struct.is_packed);
		lb_pre_ir_hash_bool(&s->h, t->Struct.is_raw_union);
		lb_pre_ir_hash_bool(&s->h, t->Struct.is_no_copy);
		lb_pre_ir_hash_bool(&s->h, t->Struct.is_all_or_none);
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Struct.soa_kind);
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Struct.soa_count);
		lb_pre_ir_hash_i64(&s->h, t->Struct.fields.count);
		for_array(i, t->Struct.fields) {
			Entity *f = t->Struct.fields[i];
			lb_pre_ir_hash_string(&s->h, f->token.string);
			lb_pre_ir_hash_u64(&s->h, lb_pre_ir_stable_entity_flags(f));
			lb_pre_ir_hash_i64(&s->h, t->Struct.offsets ? t->Struct.offsets[i] : 0);
			if (t->Struct.tags != nullptr) {
				lb_pre_ir_hash_string(&s->h, t->Struct.tags[i]);
			}
			lb_pre_ir_hash_type(s, f->type);
		}
		break;
	case Type_Union:
		lb_pre_ir_hash_i64(&s->h, t->Union.custom_align);
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Union.kind);
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Union.tag_size.load(std::memory_order_relaxed));
		lb_pre_ir_hash_i64(&s->h, t->Union.variants.count);
		for (Type *v : t->Union.variants) {
			lb_pre_ir_hash_type(s, v);
		}
		break;
	case Type_BitField:
		lb_pre_ir_hash_type(s, t->BitField.backing_type);
		lb_pre_ir_hash_i64(&s->h, t->BitField.fields.count);
		for_array(i, t->BitField.fields) {
			Entity *f = t->BitField.fields[i];
			lb_pre_ir_hash_string(&s->h, f->token.string);
			lb_pre_ir_hash_u64(&s->h, t->BitField.bit_sizes[i]);
			lb_pre_ir_hash_i64(&s->h, t->BitField.bit_offsets[i]);
			if (t->BitField.tags != nullptr) {
				lb_pre_ir_hash_string(&s->h, t->BitField.tags[i]);
			}
			lb_pre_ir_hash_type(s, f->type);
		}
		break;
	case Type_Enum:
		lb_pre_ir_hash_type(s, t->Enum.base_type);
		lb_pre_ir_hash_i64(&s->h, t->Enum.fields.count);
		for (Entity *f : t->Enum.fields) {
			lb_pre_ir_hash_string(&s->h, f->token.string);
			lb_pre_ir_hash_exact_value(s, f->Constant.value);
		}
		break;
	case Type_Proc:
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Proc.calling_convention);
		lb_pre_ir_hash_bool(&s->h, t->Proc.variadic);
		lb_pre_ir_hash_i64(&s->h, cast(i64)t->Proc.variadic_index);
		lb_pre_ir_hash_bool(&s->h, t->Proc.c_vararg);
		lb_pre_ir_hash_bool(&s->h, t->Proc.diverging);
		lb_pre_ir_hash_bool(&s->h, t->Proc.return_by_pointer);
		lb_pre_ir_hash_bool(&s->h, t->Proc.optional_ok);
		lb_pre_ir_hash_bool(&s->h, t->Proc.is_closure);
		lb_pre_ir_hash_string(&s->h, t->Proc.require_target_feature);
		lb_pre_ir_hash_string(&s->h, t->Proc.enable_target_feature);
		lb_pre_ir_hash_type(s, t->Proc.params);
		lb_pre_ir_hash_type(s, t->Proc.results);
		lb_pre_ir_hash_type(s, t->Proc.env_type);
		break;
	default:
		break;
	}
}

gb_internal GB_COMPARE_PROC(lb_pre_ir_entity_dep_cmp) {
	Entity *x = *cast(Entity *const *)a;
	Entity *y = *cast(Entity *const *)b;
	if (x == y) {
		return 0;
	}
	if (x->kind != y->kind) {
		return cast(int)x->kind - cast(int)y->kind;
	}
	String px = x->pkg ? x->pkg->fullpath : String{};
	String py = y->pkg ? y->pkg->fullpath : String{};
	int cmp = string_compare(px, py);
	if (cmp != 0) {
		return cmp;
	}
	String fx = x->file ? x->file->fullpath : String{};
	String fy = y->file ? y->file->fullpath : String{};
	cmp = string_compare(fx, fy);
	if (cmp != 0) {
		return cmp;
	}
	cmp = i32_cmp(x->token.pos.offset, y->token.pos.offset);
	if (cmp != 0) {
		return cmp;
	}
	cmp = i32_cmp(x->token.pos.line, y->token.pos.line);
	if (cmp != 0) {
		return cmp;
	}
	cmp = i32_cmp(x->token.pos.column, y->token.pos.column);
	if (cmp != 0) {
		return cmp;
	}
	cmp = string_compare(x->token.string, y->token.string);
	if (cmp != 0) {
		return cmp;
	}
	u64 hx = (x->type != nullptr && is_type_typed(x->type) && !is_type_polymorphic(x->type)) ? type_hash_canonical_type(x->type) : cast(u64)(x->type ? x->type->kind : 0);
	u64 hy = (y->type != nullptr && is_type_typed(y->type) && !is_type_polymorphic(y->type)) ? type_hash_canonical_type(y->type) : cast(u64)(y->type ? y->type->kind : 0);
	cmp = u64_cmp(hx, hy);
	if (cmp != 0) {
		return cmp;
	}
	String *mx = x->ir_mangled_name.load(std::memory_order_relaxed);
	String *my = y->ir_mangled_name.load(std::memory_order_relaxed);
	return string_compare(mx ? *mx : String{}, my ? *my : String{});
}

gb_internal void lb_pre_ir_hash_decl_deps(lbPreIRModuleHashState *s, DeclInfo *decl);

gb_internal void lb_pre_ir_hash_dep_entity(lbPreIRModuleHashState *s, Entity *dep) {
	if (dep == nullptr) {
		return;
	}
	if (map_get(&s->visited_deps, dep) != nullptr) {
		return;
	}
	map_set(&s->visited_deps, dep, true);

	lb_pre_ir_hash_i64(&s->h, cast(i64)dep->kind);
	lb_pre_ir_hash_u64(&s->h, lb_pre_ir_stable_entity_flags(dep));
	lb_pre_ir_hash_string(&s->h, dep->token.string);

	switch (dep->kind) {
	case Entity_Constant:
		lb_pre_ir_hash_type(s, dep->type);
		lb_pre_ir_hash_exact_value(s, dep->Constant.value);
		switch (dep->Constant.value.kind) {
		case ExactValue_Compound:
		case ExactValue_Procedure:
		case ExactValue_AsmTemplate:
		case ExactValue_Variant:
			lb_pre_ir_hash_file_ref(s, dep->file);
			lb_pre_ir_hash_i64(&s->h, cast(i64)dep->token.pos.offset);
			break;
		default:
			break;
		}
		lb_pre_ir_hash_decl_deps(s, dep->decl_info);
		break;
	case Entity_TypeName:
		lb_pre_ir_hash_type(s, dep->type);
		lb_pre_ir_hash_decl_deps(s, dep->decl_info);
		break;
	case Entity_Variable: {
		lbModule *owner = lb_module_of_entity(s->gen, dep, &s->gen->default_module);
		if (owner != nullptr) {
			lb_pre_ir_hash_string(&s->h, lb_get_entity_name(owner, dep));
		}
		lb_pre_ir_hash_type(s, dep->type);
		lb_pre_ir_hash_bool(&s->h, dep->Variable.is_foreign);
		lb_pre_ir_hash_bool(&s->h, dep->Variable.is_export);
		lb_pre_ir_hash_bool(&s->h, dep->Variable.is_rodata);
		EntityVariableCold const *cold = entity_variable_cold(dep);
		lb_pre_ir_hash_string(&s->h, cold->thread_local_model);
		lb_pre_ir_hash_string(&s->h, cold->link_name);
		lb_pre_ir_hash_string(&s->h, cold->link_prefix);
		lb_pre_ir_hash_string(&s->h, cold->link_suffix);
		lb_pre_ir_hash_string(&s->h, cold->link_section);
		lb_pre_ir_hash_i64(&s->h, cold->custom_align);
	} break;
	case Entity_Procedure: {
		lbModule *owner = lb_module_of_entity(s->gen, dep, &s->gen->default_module);
		if (owner != nullptr) {
			lb_pre_ir_hash_string(&s->h, lb_get_entity_name(owner, dep));
		}
		lb_pre_ir_hash_type(s, dep->type);
		lb_pre_ir_hash_u64(&s->h, dep->Procedure.tags);
		lb_pre_ir_hash_i64(&s->h, cast(i64)dep->Procedure.optimization_mode);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.is_foreign);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.is_export);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.is_memcpy_like);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.uses_branch_location);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.no_sanitize_address);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.no_sanitize_memory);
		lb_pre_ir_hash_bool(&s->h, dep->Procedure.no_sanitize_thread);
		EntityProcedureCold const *cold = entity_procedure_cold(dep);
		lb_pre_ir_hash_string(&s->h, cold->link_name);
		lb_pre_ir_hash_string(&s->h, cold->link_prefix);
		lb_pre_ir_hash_string(&s->h, cold->link_suffix);
		lb_pre_ir_hash_string(&s->h, cold->link_section);
		lb_pre_ir_hash_u64(&s->h, cold->fast_math_flags);
		lb_pre_ir_hash_i64(&s->h, cast(i64)cold->deferred_procedure.kind);
		DeclInfo *d = dep->decl_info;
		bool is_force_inline = d != nullptr && d->proc_lit != nullptr &&
		                       d->proc_lit->kind == Ast_ProcLit &&
		                       d->proc_lit->ProcLit.inlining == ProcInlining_inline;
		lb_pre_ir_hash_bool(&s->h, is_force_inline);
		if (is_force_inline) {
			lb_pre_ir_hash_file_ref(s, dep->file);
			lb_pre_ir_hash_i64(&s->h, cast(i64)dep->token.pos.offset);
			lb_pre_ir_hash_decl_deps(s, d);
		}
	} break;
	case Entity_LibraryName:
		lb_pre_ir_hash_string(&s->h, dep->LibraryName.name);
		lb_pre_ir_hash_i64(&s->h, dep->LibraryName.priority_index);
		lb_pre_ir_hash_string(&s->h, dep->LibraryName.extra_linker_flags);
		lb_pre_ir_hash_i64(&s->h, dep->LibraryName.paths.count);
		for (String const &p : dep->LibraryName.paths) {
			lb_pre_ir_hash_string(&s->h, p);
		}
		break;
	case Entity_ProcGroup: {
		TEMPORARY_ALLOCATOR_GUARD();
		auto group_entities = array_make<Entity *>(temporary_allocator(), 0, dep->ProcGroup.entities.count);
		for (Entity *pe : dep->ProcGroup.entities) {
			if (pe != nullptr) {
				array_add(&group_entities, pe);
			}
		}
		array_sort(group_entities, lb_pre_ir_entity_dep_cmp);
		lb_pre_ir_hash_i64(&s->h, group_entities.count);
		for (Entity *pe : group_entities) {
			lb_pre_ir_hash_dep_entity(s, pe);
		}
	} break;
	default:
		lb_pre_ir_hash_type(s, dep->type);
		break;
	}
}

gb_internal void lb_pre_ir_hash_decl_deps(lbPreIRModuleHashState *s, DeclInfo *decl) {
	if (decl == nullptr || decl->deps.count == 0) {
		return;
	}
	TEMPORARY_ALLOCATOR_GUARD();
	auto deps = array_make<Entity *>(temporary_allocator(), 0, decl->deps.count);
	FOR_PTR_SET(dep, decl->deps) {
		if (dep != nullptr) {
			array_add(&deps, dep);
		}
	}
	array_sort(deps, lb_pre_ir_entity_dep_cmp);
	lb_pre_ir_hash_i64(&s->h, deps.count);
	for (Entity *dep : deps) {
		lb_pre_ir_hash_dep_entity(s, dep);
	}
}

gb_internal void lb_pre_ir_enqueue_debug_homed_types(lbGenerator *gen, PtrMap<Type *, bool> &visited_types) {
	if (!build_context.ODIN_DEBUG || build_context.debug_line_tables_only || gen->debug_types_modules.count == 0) {
		return;
	}
	TEMPORARY_ALLOCATOR_GUARD();
	Array<lbModule *> const &types_modules = gen->debug_types_modules;
	for (auto const &entry : visited_types) {
		Type *type = entry.key;
		if (type == nullptr || !is_type_typed(type) || is_type_polymorphic(type)) {
			continue;
		}
		type = lb_debug_codeview_enum_type(type);
		Type *record_bt = base_type(type);
		bool is_record = false;
		switch (record_bt->kind) {
		case Type_Struct:
		case Type_Union:
		case Type_Enum:
		case Type_BitSet:
			is_record = true;
			break;
		case Type_Basic:
			if (type->kind == Type_Basic) {
				switch (type->Basic.kind) {
				case Basic_typeid: is_record = !build_context.no_rtti; break;
				case Basic_any:    is_record = true;                   break;
				}
			}
			break;
		}
		if (is_record && record_bt->kind != Type_Tuple && !lb_debug_type_is_defined_everywhere(record_bt)) {
			String record_name = type_to_canonical_string(temporary_allocator(), type);
			lbModule *owner = types_modules[string_hash(record_name) % types_modules.count];
			mpsc_enqueue(&owner->debug_homed_types, type);
		}
	}
}

gb_internal void lb_pre_ir_try_cache_modules(lbGenerator *gen) {
	if (!lb_object_cache.enabled) {
		return;
	}
	if (lb_object_cache.pre_ir_config_hash == 0) {
		lb_object_cache.pre_ir_config_hash = lb_pre_ir_compute_global_seed(gen);
	}

	// Keep __$type_info_data linkage identical across cold (0 pre-IR hits) and warm builds.
	if (!build_context.no_rtti && lb_global_type_info_data_entity != nullptr) {
		lb_set_entity_from_other_modules_linkage_correctly(&gen->default_module, lb_global_type_info_data_entity, str_lit(LB_TYPE_INFO_DATA_NAME));
	}

	PtrMap<AstFile *, u64> file_hashes = {};
	map_init(&file_hashes, 512);
	defer (map_destroy(&file_hashes));

	auto sorted_modules = array_make<lbModule *>(heap_allocator(), 0, gen->modules.count);
	defer (array_free(&sorted_modules));
	for (auto const &entry : gen->modules) {
		array_add(&sorted_modules, entry.value);
	}
	array_sort(sorted_modules, [](void const *a, void const *b) -> int {
		lbModule *x = *cast(lbModule *const *)a;
		lbModule *y = *cast(lbModule *const *)b;
		return gb_strcmp(x->module_name ? x->module_name : "", y->module_name ? y->module_name : "");
	});

	for (lbModule *m : sorted_modules) {
		if (!lb_module_eligible_for_pre_ir_cache(gen, m)) {
			continue;
		}

		TEMPORARY_ALLOCATOR_GUARD();
		lbPreIRModuleHashState s = {};
		s.h = lb_pre_ir_hash_init(lb_object_cache.pre_ir_config_hash);
		s.gen = gen;
		s.m = m;
		map_init(&s.visited_types, 64);
		defer (map_destroy(&s.visited_types));
		map_init(&s.visited_deps, 64);
		defer (map_destroy(&s.visited_deps));
		s.file_hashes = &file_hashes;

		lb_pre_ir_hash_cstr(&s.h, m->module_name);
		lb_pre_ir_hash_string(&s.h, m->pkg->fullpath);
		lb_pre_ir_hash_i64(&s.h, cast(i64)m->split_part);

		// Sort owned global variables deterministically (m->global_variables follows variable_init_order).
		auto sorted_vars = array_make<lbGlobalVariable *>(temporary_allocator(), 0, m->global_variables.count);
		for (lbGlobalVariable *var : m->global_variables) {
			if (var->decl->entity.load(std::memory_order_relaxed) != nullptr) {
				array_add(&sorted_vars, var);
			}
		}
		array_sort(sorted_vars, [](void const *a, void const *b) -> int {
			lbGlobalVariable *vx = *cast(lbGlobalVariable *const *)a;
			lbGlobalVariable *vy = *cast(lbGlobalVariable *const *)b;
			Entity *ex = vx->decl->entity.load(std::memory_order_relaxed);
			Entity *ey = vy->decl->entity.load(std::memory_order_relaxed);
			return codegen_global_entity_cmp(&ex, &ey);
		});

		// Hash sorted owned package source files (and any external source files for poly instantiations).
		PtrMap<AstFile *, bool> seen_files = {};
		map_init(&seen_files, m->pkg->files.count + 16);
		defer (map_destroy(&seen_files));
		auto files = array_make<AstFile *>(temporary_allocator(), 0, m->pkg->files.count + 16);
		auto add_file = [&](AstFile *f) {
			if (f != nullptr && map_get(&seen_files, f) == nullptr) {
				map_set(&seen_files, f, true);
				array_add(&files, f);
			}
		};
		for (AstFile *f : m->pkg->files) {
			add_file(f);
		}
		for (lbGlobalVariable *var : sorted_vars) {
			Entity *ve = var->decl->entity.load(std::memory_order_relaxed);
			if (ve != nullptr) {
				add_file(ve->file);
			}
		}
		for (Entity *e : m->global_types_to_create) {
			add_file(e->file);
		}
		for (Entity *e : m->global_procedures_to_create) {
			add_file(e->file);
		}
		array_sort(files, [](void const *a, void const *b) -> int {
			AstFile *x = *cast(AstFile *const *)a;
			AstFile *y = *cast(AstFile *const *)b;
			return string_compare(x->fullpath, y->fullpath);
		});
		lb_pre_ir_hash_i64(&s.h, files.count);
		for (AstFile *f : files) {
			lb_pre_ir_hash_file_ref(&s, f);
		}

		// Hash owned globals, types, and procedures + their dependencies.
		lb_pre_ir_hash_i64(&s.h, sorted_vars.count);
		for (lbGlobalVariable *var : sorted_vars) {
			Entity *e = var->decl->entity.load(std::memory_order_relaxed);
			lb_pre_ir_hash_string(&s.h, lb_get_entity_name(m, e));
			lb_pre_ir_hash_u64(&s.h, lb_pre_ir_stable_entity_flags(e));
			lb_pre_ir_hash_i64(&s.h, cast(i64)e->token.pos.offset);
			lb_pre_ir_hash_type(&s, e->type);
			lb_pre_ir_hash_decl_deps(&s, var->decl);
		}

		lb_pre_ir_hash_i64(&s.h, m->global_types_to_create.count);
		for (Entity *e : m->global_types_to_create) {
			lb_pre_ir_hash_string(&s.h, lb_get_entity_name(m, e));
			lb_pre_ir_hash_u64(&s.h, lb_pre_ir_stable_entity_flags(e));
			lb_pre_ir_hash_i64(&s.h, cast(i64)e->token.pos.offset);
			lb_pre_ir_hash_type(&s, e->type);
			lb_pre_ir_hash_decl_deps(&s, e->decl_info);
		}

		lb_pre_ir_hash_i64(&s.h, m->global_procedures_to_create.count);
		for (Entity *e : m->global_procedures_to_create) {
			lb_pre_ir_hash_string(&s.h, lb_get_entity_name(m, e));
			lb_pre_ir_hash_u64(&s.h, lb_pre_ir_stable_entity_flags(e));
			lb_pre_ir_hash_i64(&s.h, cast(i64)e->token.pos.offset);
			lb_pre_ir_hash_type(&s, e->type);
			lb_pre_ir_hash_decl_deps(&s, e->decl_info);
		}

		// Run cross-module linkage promotion and debug-type homing identically on BOTH
		// pre-IR hits and pre-IR misses so cold (Run 1) and warm (Run 2+) produce
		// identical IR for all non-pre-IR modules.
		lb_pre_ir_enqueue_debug_homed_types(gen, s.visited_types);
		auto sorted_visited_deps = array_make<Entity *>(temporary_allocator(), 0, s.visited_deps.count);
		for (auto const &dep_entry : s.visited_deps) {
			if (dep_entry.key != nullptr) {
				array_add(&sorted_visited_deps, dep_entry.key);
			}
		}
		array_sort(sorted_visited_deps, lb_pre_ir_entity_dep_cmp);
		for (Entity *dep : sorted_visited_deps) {
			if (dep->kind != Entity_Variable && dep->kind != Entity_Procedure) {
				continue;
			}
			lbModule *owner = lb_module_of_entity(gen, dep, &gen->default_module);
			if (owner != nullptr && owner != m && !owner->pre_ir_cache_hit) {
				lb_set_entity_from_other_modules_linkage_correctly(owner, dep, lb_get_entity_name(owner, dep));
			}
		}

		char ref_name_buf[64] = {};
		gb_snprintf(ref_name_buf, gb_size_of(ref_name_buf), "pre_%016llx%016llx.ref",
			cast(unsigned long long)s.h.h0, cast(unsigned long long)s.h.h1);
		String ref_file_name = copy_string(permanent_allocator(), make_string_c(ref_name_buf));
		String ref_full_path = concatenate_strings(permanent_allocator(), lb_object_cache.dir, ref_file_name);
		m->pre_ir_ref_path = ref_full_path;
		{
			MUTEX_GUARD(&lb_object_cache.mutex);
			string_set_add(&lb_object_cache.used, ref_file_name);
		}

		char const *ref_c = alloc_cstring(temporary_allocator(), ref_full_path);
		gbFileContents fc = gb_file_read_contents(heap_allocator(), false, ref_c);
		if (fc.data != nullptr && fc.size > 0 && fc.size < 128) {
			String target_name = make_string(cast(u8 const *)fc.data, fc.size);
			String target_full = concatenate_strings(temporary_allocator(), lb_object_cache.dir, target_name);
			char const *target_c = alloc_cstring(temporary_allocator(), target_full);
			if (gb_file_exists(target_c)) {
				String perm_target_name = copy_string(permanent_allocator(), target_name);
				String perm_target_full = concatenate_strings(permanent_allocator(), lb_object_cache.dir, perm_target_name);
				{
					MUTEX_GUARD(&lb_object_cache.mutex);
					string_set_add(&lb_object_cache.used, perm_target_name);
				}
				gb_file_free_contents(&fc);

				lb_object_cache.hits.fetch_add(1);
				lb_object_cache.pre_ir_hits.fetch_add(1);
				m->pre_ir_cache_hit = true;
				m->cache_hit = true;
				m->is_non_empty = true;
				m->object_path = perm_target_full;

				// Preserve foreign library registration that this module's IR gen would have performed.
				auto register_foreign_lib = [&](Entity *e) {
					if (e == nullptr) {
						return;
					}
					Entity *fl = nullptr;
					if (e->kind == Entity_LibraryName) {
						fl = e;
					} else if (e->kind == Entity_Procedure && e->Procedure.is_foreign) {
						fl = entity_procedure_cold(e)->foreign_library;
					} else if (e->kind == Entity_Variable && e->Variable.is_foreign) {
						fl = entity_variable_cold(e)->foreign_library;
					}
					if (fl != nullptr && (fl->flags.load(std::memory_order_relaxed) & EntityFlag_Used)) {
						lb_add_foreign_library_path(m, fl);
					}
				};
				for (lbGlobalVariable *var : sorted_vars) {
					register_foreign_lib(var->decl->entity.load(std::memory_order_relaxed));
				}
				for (Entity *e : m->global_procedures_to_create) {
					register_foreign_lib(e);
				}
				for (Entity *dep : sorted_visited_deps) {
					register_foreign_lib(dep);
				}

				if (m->debug_builder != nullptr) {
					LLVMDisposeDIBuilder(m->debug_builder);
					m->debug_builder = nullptr;
				}
				if (m->const_dummy_builder != nullptr) {
					LLVMDisposeBuilder(m->const_dummy_builder);
					m->const_dummy_builder = nullptr;
				}
				lb_dispose_module_llvm_resources(m);
				continue;
			}
		}
		if (fc.data != nullptr) {
			gb_file_free_contents(&fc);
		}
	}
}

gb_internal WORKER_TASK_PROC(lb_llvm_emit_worker_proc) {
	GB_ASSERT(MULTITHREAD_OBJECT_GENERATION);

	char *llvm_error = nullptr;

	auto wd = cast(lbLLVMEmitWorker *)data;
	u64 start = wd->profile_enabled ? time_stamp_time_now() : 0;

	wd->target_machine = lb_ensure_target_machine(wd->m);
	if (build_context.lto_kind != LTO_None) {
		if (!lb_write_lto_bitcode(wd->m, wd->target_machine, wd->filepath_obj)) {
			gb_printf_err("Failed to write bitcode file: %.*s\n", LIT(wd->filepath_obj));
			lb_record_worker_failure();
			return 1;
		}
	} else if (!lb_try_emit_cached_object(wd) &&
	           LLVMTargetMachineEmitToFile(wd->target_machine, wd->m->mod, cast(char *)wd->filepath_obj.text, wd->code_gen_file_type, &llvm_error)) {
		gb_printf_err("LLVM Error: %s\n", llvm_error);
		LLVMDisposeMessage(llvm_error);
		lb_record_worker_failure();
		return 1;
	}
	lb_dispose_module_llvm_resources(wd->m);
	if (wd->profile_enabled) {
		wd->profile_ticks = time_stamp_time_now()-start;
	}
	debugf("Generated File: %.*s\n", LIT(wd->filepath_obj));
	return 0;
}


gb_internal void lb_llvm_function_pass_per_function_internal(lbModule *module, lbProcedure *p, lbFunctionPassManagerKind pass_manager_kind = lbFunctionPassManager_default) {
	LLVMPassManagerRef pass_manager = module->function_pass_managers[pass_manager_kind];
	lb_run_function_pass_manager(pass_manager, p, pass_manager_kind);
}

gb_internal i64 lb_module_cost(lbModule *m);

gb_internal WORKER_TASK_PROC(lb_llvm_function_pass_per_module) {
	lbModule *m = cast(lbModule *)data;
	if (m->pre_ir_cache_hit || m->mod == nullptr) {
		return 0;
	}
	{
		GB_ASSERT(m->function_pass_managers[lbFunctionPassManager_default] == nullptr);

		for (i32 i = 0; i < lbFunctionPassManager_COUNT; i++) {
			m->function_pass_managers[i] = LLVMCreateFunctionPassManagerForModule(m->mod);
		}

		for (i32 i = 0; i < lbFunctionPassManager_COUNT; i++) {
			LLVMInitializeFunctionPassManager(m->function_pass_managers[i]);
		}

		for (i32 i = 0; i < lbFunctionPassManager_COUNT; i++) {
			LLVMFinalizeFunctionPassManager(m->function_pass_managers[i]);
		}
	}

	if (m == &m->gen->default_module) {
		lb_llvm_function_pass_per_function_internal(m, m->gen->startup_runtime);
		lb_llvm_function_pass_per_function_internal(m, m->gen->cleanup_runtime);
		lb_llvm_function_pass_per_function_internal(m, m->gen->objc_names);
	}

	MUTEX_GUARD_BLOCK(&m->generated_procedures_mutex) for (lbProcedure *p : m->generated_procedures) {
		if (p->body != nullptr) { // Build Procedure
			lbFunctionPassManagerKind pass_manager_kind = lbFunctionPassManager_default;
			if (p->flags & lbProcedureFlag_WithoutMemcpyPass) {
				pass_manager_kind = lbFunctionPassManager_default_without_memcpy;
				lb_remove_attribute_from_proc(p->module, p->value, "optsize"); // incompatible with optnone
				lb_add_attribute_to_proc(p->module, p->value, "optnone");
				lb_add_attribute_to_proc(p->module, p->value, "noinline");
			} else {
				if (p->entity && p->entity->kind == Entity_Procedure) {
					switch (p->entity->Procedure.optimization_mode) {
					case ProcedureOptimizationMode_None:
						pass_manager_kind = lbFunctionPassManager_none;
						GB_ASSERT(lb_proc_has_attribute(p->module, p->value, "optnone"));
						GB_ASSERT(lb_proc_has_attribute(p->module, p->value, "noinline"));
						break;
					case ProcedureOptimizationMode_FavorSize:
						GB_ASSERT(lb_proc_has_attribute(p->module, p->value, "optsize"));
						break;
					}
				}
			}

			lb_llvm_function_pass_per_function_internal(m, p, pass_manager_kind);
		}
	}

	for (auto const &entry : m->gen_procs) {
		lbProcedure *p = entry.value;
		if (string_starts_with(p->name, str_lit("__$map"))) {
			lb_llvm_function_pass_per_function_internal(m, p, lbFunctionPassManager_none);
		} else {
			lb_llvm_function_pass_per_function_internal(m, p);
		}
	}

	m->estimated_cost = lb_module_cost(m);
	return 0;
}


void lb_remove_unused_functions_and_globals(lbGenerator *gen) {
	for (auto &entry : gen->modules) {
		lbModule *m = entry.value;
		if (m->pre_ir_cache_hit || m->mod == nullptr) {
			continue;
		}
		lb_run_remove_unused_function_pass(m);
		lb_run_remove_unused_globals_pass(m);
	}
}

gb_internal String lb_filepath_obj_for_module(lbModule *m);

struct lbLLVMModulePassWorkerData {
	lbModule *m;
	LLVMTargetMachineRef target_machine;
	bool do_threading;
	bool profile_enabled;
	u64 profile_ticks;
	String filepath_obj;
	isize function_count;
	isize global_count;
	isize basic_block_count;
	isize instruction_count;
};

gb_internal void lb_llvm_profile_module_stats(LLVMModuleRef mod, isize *function_count, isize *global_count, isize *basic_block_count, isize *instruction_count) {
	isize functions = 0;
	isize globals = 0;
	isize basic_blocks = 0;
	isize instructions = 0;

	for (auto fn = LLVMGetFirstFunction(mod); fn != nullptr; fn = LLVMGetNextFunction(fn)) {
		functions += 1;
		for (auto block = LLVMGetFirstBasicBlock(fn); block != nullptr; block = LLVMGetNextBasicBlock(block)) {
			basic_blocks += 1;
			for (auto inst = LLVMGetFirstInstruction(block); inst != nullptr; inst = LLVMGetNextInstruction(inst)) {
				instructions += 1;
			}
		}
	}
	for (auto global = LLVMGetFirstGlobal(mod); global != nullptr; global = LLVMGetNextGlobal(global)) {
		globals += 1;
	}

	*function_count = functions;
	*global_count = globals;
	*basic_block_count = basic_blocks;
	*instruction_count = instructions;
}

gb_internal void lb_remove_lifetime_markers(lbModule *m) {
	for (LLVMValueRef function = LLVMGetFirstFunction(m->mod);
	     function != nullptr;
	     function = LLVMGetNextFunction(function)) {
		for (LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(function);
		     block != nullptr;
		     block = LLVMGetNextBasicBlock(block)) {
			for (LLVMValueRef instruction = LLVMGetFirstInstruction(block);
			     instruction != nullptr;
			     /**/) {
				LLVMValueRef current_instruction = instruction;
				instruction = LLVMGetNextInstruction(instruction);
				if (LLVMGetInstructionOpcode(current_instruction) != LLVMCall) {
					continue;
				}

				LLVMValueRef called_value = LLVMGetCalledValue(current_instruction);
				size_t name_len = 0;
				char const *name = called_value == nullptr ? nullptr : LLVMGetValueName2(called_value, &name_len);
				if (name == nullptr) {
					continue;
				}
				String call_name = make_string(cast(u8 const *)name, cast(isize)name_len);
				if (!string_starts_with(call_name, str_lit("llvm.lifetime."))) {
					continue;
				}

				LLVMInstructionEraseFromParent(current_instruction);
			}
		}
	}
}

gb_internal GB_COMPARE_PROC(lb_llvm_module_pass_worker_profile_cmp) {
	auto const *x = *cast(lbLLVMModulePassWorkerData *const *)a;
	auto const *y = *cast(lbLLVMModulePassWorkerData *const *)b;
	if (x->profile_ticks != y->profile_ticks) {
		return x->profile_ticks > y->profile_ticks ? -1 : 1;
	}
	return string_compare(x->filepath_obj, y->filepath_obj);
}

// NOTE(bill): With LTO, the linker optimizes each module again once it has imported from the others.
// Like LLVM's `thinlto-pre-link`, the compile step keeps only the simplification half of its pipeline:
// it stops before `elim-avail-extern`, rotates loops for LTO, and leaves function specialization to the linker.
gb_internal char const *lb_lto_pre_link_passes(char const *passes) {
	struct Edit { String from, to; };
	Edit const edits[] = {
		{str_lit("loop-rotate<header-duplication;no-prepare-for-lto>"), str_lit("loop-rotate<header-duplication;prepare-for-lto>")},
		{str_lit("\nipsccp,"),                                          str_lit("\nipsccp<no-func-spec>,")},
	};

	String s = make_string_c(passes);
	isize seam = string_index(s, str_lit("\nelim-avail-extern,"));
	GB_ASSERT_MSG(seam >= 0, "The optimization half of the pipeline must start with `elim-avail-extern`");
	s.len = seam+1;

	gbString out = gb_string_make_reserve(temporary_allocator(), s.len + 128);
	for (;;) {
		isize at = s.len;
		Edit const *edit = nullptr;
		for (Edit const &e : edits) {
			isize i = string_index(s, e.from);
			if (0 <= i && i < at) {
				at = i;
				edit = &e;
			}
		}
		out = gb_string_append_length(out, s.text, at);
		if (edit == nullptr) {
			break;
		}
		out = gb_string_append_length(out, edit->to.text, edit->to.len);
		s = substring(s, at + edit->from.len, s.len);
	}
	return gb_string_appendc(out, "function(annotation-remarks),\ncanonicalize-aliases,\nname-anon-globals,\nverify\n");
}

gb_internal bool lb_run_module_passes(lbLLVMModulePassWorkerData *wd, Array<char const *> const &passes) {
	LLVMPassBuilderOptionsRef pb_options = LLVMCreatePassBuilderOptions();
	defer (LLVMDisposePassBuilderOptions(pb_options));
	if (is_arch_wasm() && build_context.optimization_level >= 1) {
		// AlwaysInliner creates lifetime markers for escaping trace frames. Remove
		// those hints before later optimization passes can elide the frame fields.
		LLVMErrorRef always_inline_err = LLVMRunPasses(wd->m->mod, "always-inline", wd->target_machine, pb_options);
		if (always_inline_err != nullptr) {
			lb_llvm_print_pass_error(always_inline_err);
			lb_record_worker_failure();
			return 1;
		}
		lb_remove_lifetime_markers(wd->m);
	}

	gbString passes_str = gb_string_make_reserve(heap_allocator(), 1024);
	defer (gb_string_free(passes_str));
	for_array(i, passes) {
		if (i != 0) {
			passes_str = gb_string_appendc(passes_str, ",");
		}
		passes_str = gb_string_appendc(passes_str, passes[i]);
	}
	for (isize i = 0; i < gb_string_length(passes_str); /**/) {
		switch (passes_str[i]) {
		case ' ':
		case '\n':
		case '\t':
			gb_memmove(&passes_str[i], &passes_str[i+1], gb_string_length(passes_str)-i);
			GB_STRING_HEADER(passes_str)->length -= 1;
			continue;
		default:
			i += 1;
			break;
		}
	}

	LLVMErrorRef llvm_err = LLVMRunPasses(wd->m->mod, passes_str, wd->target_machine, pb_options);

	if (llvm_err == nullptr) {
		return true;
	}

	lb_llvm_print_pass_error(llvm_err);

	if (build_context.keep_temp_files) {
		char *llvm_error = nullptr;
		TIME_SECTION("LLVM Print Module to File");
		String filepath_ll = lb_filepath_ll_for_module(wd->m);
		if (LLVMPrintModuleToFile(wd->m->mod, cast(char const *)filepath_ll.text, &llvm_error)) {
			gb_printf_err("LLVM Error: %s\n", llvm_error);
		}
	}
	lb_record_worker_failure();
	return false;
}

gb_internal WORKER_TASK_PROC(lb_llvm_module_pass_worker_proc) {
	auto wd = cast(lbLLVMModulePassWorkerData *)data;
	if (wd->m->pre_ir_cache_hit || wd->m->cache_hit || wd->m->mod == nullptr) {
		return 0;
	}
	u64 start = wd->profile_enabled ? time_stamp_time_now() : 0;

	// Pre-pass object cache lookup: hash the finalized pre-pass IR so unchanged
	// modules skip both LLVM module optimization passes and object emission.
	if (lb_object_cache.enabled && !lb_is_module_empty(wd->m)) {
		String cached = lb_object_cache_path(wd->m);
		wd->m->cache_path = cached;
		char const *cached_c = alloc_cstring(heap_allocator(), cached);
		defer (gb_free(heap_allocator(), cast(void *)cached_c));
		if (gb_file_exists(cached_c)) {
			lb_object_cache.hits.fetch_add(1);
			wd->m->cache_hit = true;
			wd->m->is_non_empty = true;
			wd->m->object_path = cached;
			lb_object_cache_write_pre_ir_ref(wd->m, cached);
			lb_dispose_module_llvm_resources(wd->m);
			if (wd->profile_enabled) {
				wd->profile_ticks = time_stamp_time_now()-start;
			}
			return 0;
		}
		lb_object_cache.misses.fetch_add(1);
	}

	LLVMTargetMachineRef target_machine = lb_ensure_target_machine(wd->m);
	wd->target_machine = target_machine;

	LLVMPassManagerRef module_pass_manager = LLVMCreatePassManager();
	defer (LLVMDisposePassManager(module_pass_manager));
	LLVMRunPassManager(module_pass_manager, wd->m->mod);

	auto passes = array_make<char const *>(heap_allocator(), 0, 64);
	defer (array_free(&passes));

	auto sanitizers = array_make<char const *>(heap_allocator(), 0, 4);
	defer (array_free(&sanitizers));

	if (build_context.ODIN_DEBUG && build_context.optimization_level >= OptimizationLevel_Minimal) {
		// NOTE(bill): assignment tracking follows each variable's stores through the optimizations, so more of them keep
		// a location; it must run first, and it sets the `debug-info-assignment-tracking` module flag itself.
		// It is a function pass, wrapped so the pipeline is still parsed as one of module passes.
		array_add(&passes, "function(declare-to-assign)");
	}

	#ifndef CLANGD_TU_llvm_backend_passes

	#include "llvm_backend_passes.cpp"

	#endif

	if (build_context.lto_kind != LTO_None && build_context.optimization_level >= OptimizationLevel_Size) {
		passes[passes.count-1] = lb_lto_pre_link_passes(passes[passes.count-1]);
	}

	// asan - Linux, Darwin, Windows
	// msan - linux
	// tsan - Linux, Darwin
	// ubsan - Linux, Darwin, Windows (NOT SUPPORTED WITH LLVM C-API)

	// With LTO, sanitizer passes run at link time (via -fsanitize= linker flags)
	// where the linker has whole-program visibility. Running them here too would
	// double-instrument every module, producing "Redundant instrumentation" warnings.
	// Per-function sanitize attributes in the bitcode are preserved and respected
	// by the linker's sanitizer pass.
	if (build_context.lto_kind == LTO_None) {
		if (build_context.sanitizer_flags & SanitizerFlag_Address) {
			array_add(&sanitizers, "asan");
		}
		if (build_context.sanitizer_flags & SanitizerFlag_Memory) {
			array_add(&sanitizers, "msan");
		}
		if (build_context.sanitizer_flags & SanitizerFlag_Thread) {
			array_add(&sanitizers, "tsan");
		}
	}

	if (passes.count == 0) {
		array_add(&passes, "verify");
	}
	if (!lb_run_module_passes(wd, passes)) {
		return 1;
	}

	// NOTE(bill): Large call temporaries are placed after the optimizations and before a sanitizer instruments the frame.
	lb_place_large_call_temps(wd->m);
	if (sanitizers.count != 0 && !lb_run_module_passes(wd, sanitizers)) {
		return 1;
	}

	if (lb_uses_fast_isel()) {
		lb_lower_for_fast_isel(wd->m);
	}
	if (build_context.metrics.os == TargetOs_windows) {
		lb_pad_zero_sized_globals(wd->m);
	}

	if (wd->profile_enabled) {
		wd->profile_ticks = time_stamp_time_now()-start;
		lb_llvm_profile_module_stats(wd->m->mod,
			&wd->function_count,
			&wd->global_count,
			&wd->basic_block_count,
			&wd->instruction_count);
		wd->m->post_pass_instruction_count = wd->instruction_count;
	} else if (wd->m->mod != nullptr) {
		wd->m->post_pass_instruction_count = lb_module_cost(wd->m);
	}
	if (LLVM_IGNORE_VERIFICATION) {
		return 0;
	}

	if (wd->do_threading) {
		thread_pool_add_task(lb_llvm_module_verification_worker_proc, wd->m);
	} else {
		lb_llvm_module_verification_worker_proc(wd->m);
	}

	return 0;
}



gb_internal i32 lb_module_kind_order(lbModule *m) {
	lbGenerator *gen = m->gen;
	if (m == &gen->default_module) {
		return 0;
	}
	if (m == gen->equal_module) {
		return 1;
	}
	for (lbModule *t : gen->type_info_modules) {
		if (t == m) {
			return 2;
		}
	}
	return 3;
}

// NOTE(bill): a total order of the modules which never looks at timing or an address (the keys of `gen->modules`).
gb_internal int lb_module_cmp(lbModule *x, lbModule *y) {
	if (x == y) {
		return 0;
	}
	int cmp = gb_strcmp(x->module_name, y->module_name);
	if (cmp) {
		return cmp;
	}
	
	cmp = string_compare(x->pkg ? x->pkg->fullpath : String{}, y->pkg ? y->pkg->fullpath : String{});
	if (cmp) {
		return cmp;
	}
	
	cmp = string_compare(x->file ? x->file->fullpath : String{}, y->file ? y->file->fullpath : String{});
	if (cmp) {
		return cmp;
	}
	
	cmp = i32_cmp(x->split_part, y->split_part);
	if (cmp) {
		return cmp;
	}
	
	cmp = i32_cmp(x->polymorphic_module == x, y->polymorphic_module == y);
	if (cmp) {
		return cmp;
	}
	
	cmp = i32_cmp(x->is_debug_types_module, y->is_debug_types_module);
	if (cmp) {
		return cmp;
	}
	
	cmp = i32_cmp(lb_module_kind_order(x), lb_module_kind_order(y));
	GB_ASSERT_MSG(cmp != 0, "Two modules cannot be told apart: %s", x->module_name);
	return cmp;
}

gb_internal Array<lbModule *> lb_modules_in_order(lbGenerator *gen, gbAllocator allocator) {
	auto modules = array_make<lbModule *>(allocator, 0, gen->modules.count);
	for (auto const &entry : gen->modules) {
		array_add(&modules, entry.value);
	}
	array_sort(modules, [](void const *a, void const *b) -> int {
		return lb_module_cmp(*cast(lbModule **)a, *cast(lbModule **)b);
	});
	return modules;
}

gb_internal Array<lbModule *> lb_modules_by_cost(lbGenerator *gen) {
	auto modules = array_make<lbModule *>(temporary_allocator(), 0, gen->modules.count);
	for (auto const &entry : gen->modules) {
		array_add(&modules, entry.value);
	}
	array_sort(modules, [](void const *a, void const *b) -> int {
		lbModule *x = *cast(lbModule **)a;
		lbModule *y = *cast(lbModule **)b;
		if (x->estimated_cost != y->estimated_cost) {
			return x->estimated_cost > y->estimated_cost ? -1 : +1;
		}
		return lb_module_cmp(x, y);
	});
	return modules;
}

gb_internal Array<lbModule *> lb_modules_by_post_pass_cost(lbGenerator *gen) {
	auto modules = array_make<lbModule *>(heap_allocator(), 0, gen->modules.count);
	for (auto const &entry : gen->modules) {
		array_add(&modules, entry.value);
	}
	array_sort(modules, [](void const *a, void const *b) -> int {
		lbModule *x = *cast(lbModule **)a;
		lbModule *y = *cast(lbModule **)b;
		i64 x_cost = x->post_pass_instruction_count > 0 ? x->post_pass_instruction_count : x->estimated_cost;
		i64 y_cost = y->post_pass_instruction_count > 0 ? y->post_pass_instruction_count : y->estimated_cost;
		if (x_cost != y_cost) {
			return x_cost > y_cost ? -1 : +1;
		}
		return gb_strcmp(x->module_name, y->module_name);
	});
	return modules;
}

gb_internal i64 lb_module_cost(lbModule *m) {
	i64 cost = 0;
	for (LLVMValueRef f = LLVMGetFirstFunction(m->mod); f != nullptr; f = LLVMGetNextFunction(f)) {
		for (LLVMBasicBlockRef b = LLVMGetFirstBasicBlock(f); b != nullptr; b = LLVMGetNextBasicBlock(b)) {
			for (LLVMValueRef i = LLVMGetFirstInstruction(b); i != nullptr; i = LLVMGetNextInstruction(i)) {
				cost += 1;
			}
		}
	}
	for (LLVMValueRef g = LLVMGetFirstGlobal(m->mod); g != nullptr; g = LLVMGetNextGlobal(g)) {
		cost += 1;
	}
	return cost;
}

gb_internal WORKER_TASK_PROC(lb_generate_procedures_worker_proc) {
	lbModule *m = cast(lbModule *)data;
	if (m->pre_ir_cache_hit || m->mod == nullptr) {
		return 0;
	}
	for (lbGlobalVariable *var : m->global_variables) {
		lb_create_global_variable(m, var);
	}
	if (m == &m->gen->default_module || m->type_info_members != nullptr) {
		lb_setup_type_info_data(m);
	}
	for (lbProcedure *p = nullptr; mpsc_dequeue(&m->procedures_to_generate, &p); /**/) {
		lb_generate_procedure(p->module, p);
	}
	return 0;
}

gb_internal void lb_generate_procedures(lbGenerator *gen, bool do_threading) {
	if (do_threading) {
		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			m->estimated_cost = m->procedures_to_generate.count.load(std::memory_order_relaxed) + m->global_variables.count;
		}
		gen->default_module.estimated_cost = I64_MAX;
		for (lbModule *m : gen->type_info_modules) {
			m->estimated_cost = I64_MAX;
		}
		for (lbModule *m : lb_modules_by_cost(gen)) {
			thread_pool_add_task(lb_generate_procedures_worker_proc, m);
		}

		thread_pool_wait();
	} else {
		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			lb_generate_procedures_worker_proc(m);
		}
	}

	lb_exit_if_worker_failed();
}

gb_internal WORKER_TASK_PROC(lb_generate_queued_procedures_worker_proc) {
	lbModule *m = cast(lbModule *)data;
	if (m->pre_ir_cache_hit || m->mod == nullptr) {
		return 0;
	}
	for (lbProcedure *p = nullptr; mpsc_dequeue(&m->procedures_to_generate, &p); /**/) {
		lb_generate_procedure(m, p);
	}
	return 0;
}

gb_internal void lb_generate_queued_procedures(lbGenerator *gen, bool do_threading) {
	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		if (do_threading) {
			thread_pool_add_task(lb_generate_queued_procedures_worker_proc, m);
		} else {
			lb_generate_queued_procedures_worker_proc(m);
		}
	}
	thread_pool_wait();

	for (auto const &entry : gen->modules) {
		GB_ASSERT(entry.value->procedures_to_generate.count == 0);
	}
}

struct lbExcessiveInliningWarning {
	Token token;
	String name;
	isize body_instruction_count;
	isize call_count;
	isize estimated_instruction_count;
	isize instance_count;
	isize non_inlined_call_count;
	bool  has_branching;
	bool  has_pointer_or_memory_access;
};

struct lbLLVMFunctionMetrics {
	isize instruction_count;
	isize non_inlined_call_count;
	bool  has_branching;
	bool  has_pointer_or_memory_access;
};

gb_internal lbLLVMFunctionMetrics lb_llvm_function_metrics(LLVMValueRef function) {
	lbLLVMFunctionMetrics metrics = {};
	for (LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(function);
	     block != nullptr;
	     block = LLVMGetNextBasicBlock(block)) {
		for (LLVMValueRef instruction = LLVMGetFirstInstruction(block);
		     instruction != nullptr;
		     instruction = LLVMGetNextInstruction(instruction)) {
			metrics.instruction_count += 1;

			LLVMOpcode opcode = LLVMGetInstructionOpcode(instruction);
			switch (opcode) {
			case LLVMBr:
			case LLVMSwitch:
			case LLVMIndirectBr:
			case LLVMInvoke:
			case LLVMCallBr:
				metrics.has_branching = true;
				break;
			default:
				break;
			}

			switch (opcode) {
			case LLVMCall:
			case LLVMInvoke:
			case LLVMCallBr:
				metrics.non_inlined_call_count += 1;
				break;
			default:
				break;
			}

			switch (opcode) {
			case LLVMLoad:
			case LLVMStore:
			case LLVMFence:
			case LLVMAtomicRMW:
			case LLVMAtomicCmpXchg:
				metrics.has_pointer_or_memory_access = true;
				break;
			default:
				break;
			}
		}
	}
	return metrics;
}

gb_internal void lb_collect_llvm_call_counts(lbModule *m, StringMap<isize> *call_counts) {
	for (LLVMValueRef function = LLVMGetFirstFunction(m->mod);
	     function != nullptr;
	     function = LLVMGetNextFunction(function)) {
		for (LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(function);
		     block != nullptr;
		     block = LLVMGetNextBasicBlock(block)) {
			for (LLVMValueRef instruction = LLVMGetFirstInstruction(block);
			     instruction != nullptr;
			     instruction = LLVMGetNextInstruction(instruction)) {
				LLVMOpcode opcode = LLVMGetInstructionOpcode(instruction);
				if (opcode != LLVMCall && opcode != LLVMInvoke && opcode != LLVMCallBr) {
					continue;
				}

				LLVMValueRef called_value = LLVMGetCalledValue(instruction);
				if (called_value == nullptr) {
					continue;
				}

				size_t name_len = 0;
				char const *name = LLVMGetValueName2(called_value, &name_len);
				if (name == nullptr || name_len == 0) {
					continue;
				}

				String call_name = make_string(cast(u8 const *)name, cast(isize)name_len);
				isize *count = string_map_get(call_counts, call_name);
				if (count != nullptr) {
					*count += 1;
				} else {
					isize one = 1;
					string_map_set(call_counts, call_name, one);
				}
			}
		}
	}
}

gb_internal void lb_snapshot_force_inline_call_counts(lbGenerator *gen) {
	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		StringMap<isize> call_counts = {};
		string_map_init(&call_counts, 256);
		lb_collect_llvm_call_counts(m, &call_counts);

		for (auto const &procedure_entry : m->procedures) {
			lbProcedure *p = procedure_entry.value;
			if (p == nullptr) {
				continue;
			}
			p->force_inline_call_count = 0;
			if (isize *count = string_map_get(&call_counts, p->name)) {
				p->force_inline_call_count = *count;
			}
			Token token = p->body != nullptr ? ast_token(p->body) : (p->entity != nullptr ? p->entity->token : Token{});
			if (token.pos.file_id == 0 && p->entity != nullptr) {
				token = p->entity->token;
			}
			p->force_inline_token = token;
		}

		string_map_destroy(&call_counts);
	}
}

gb_internal GB_COMPARE_PROC(lb_excessive_inline_warning_cmp) {
	auto const *x = cast(lbExcessiveInliningWarning const *)a;
	auto const *y = cast(lbExcessiveInliningWarning const *)b;
	if (x->estimated_instruction_count != y->estimated_instruction_count) {
		return x->estimated_instruction_count > y->estimated_instruction_count ? -1 : 1;
	}
	if (x->body_instruction_count != y->body_instruction_count) {
		return x->body_instruction_count > y->body_instruction_count ? -1 : 1;
	}
	return string_compare(x->name, y->name);
}

gb_internal void lb_warn_excessive_force_inline(lbGenerator *gen) {
	if (!build_context.warn_excessive_inlining) {
		return;
	}

	// These thresholds describe generated LLVM IR, not source lines. Small leaf
	// helpers can be called many times intentionally; warn only when a body is
	// large and has structural cost that makes forced inlining expensive.
	enum {
		MinimumInstructionThreshold = 256,
		MinimumCallSiteCount        = 2,
		NonInlinedCallThreshold     = 2,
	};

	TEMPORARY_ALLOCATOR_GUARD();
	Array<lbExcessiveInliningWarning> warnings = {};
	array_init(&warnings, temporary_allocator());
	StringMap<isize> warning_indices = {};
	string_map_init(&warning_indices, 64);
	defer (string_map_destroy(&warning_indices));

	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		// Resolve each procedure again after the module pass. LLVM may replace
		// the original LLVMValueRef while retaining the function's link name.
		for (auto const &procedure_entry : m->procedures) {
			lbProcedure *p = procedure_entry.value;
			if (p == nullptr || p->entity == nullptr) {
				continue;
			}
			if (p->entity->Procedure.no_warn_excessive_inlining) {
				continue;
			}
			LLVMValueRef function = LLVMGetNamedFunction(m->mod,
				alloc_cstring(temporary_allocator(), p->name));
			if (function == nullptr) {
				continue;
			}
			if (!lb_proc_has_attribute(m, function, "alwaysinline")) {
				continue;
			}
			if (LLVMGetFirstBasicBlock(function) == nullptr) {
				continue;
			}
			if (lb_force_inline_function_disabled() || lb_force_inline_callsite_disabled()) {
				continue;
			}
			if (lb_force_inline_name_disabled(p->name)) {
				continue;
			}

			lbLLVMFunctionMetrics metrics = lb_llvm_function_metrics(function);
			isize body_instruction_count = metrics.instruction_count;
			isize call_count = p->force_inline_call_count;
			if (call_count == 0) {
				continue;
			}
			isize estimated_instruction_count = body_instruction_count * call_count;

			Token token = p->force_inline_token;
			if (token.pos.file_id == 0) {
				continue;
			}
			TokenPos pos = token.pos;
			String file_path = get_file_path_string(pos.file_id);
			gbString key_buffer = gb_string_make(temporary_allocator(), "");
			key_buffer = gb_string_append_fmt(key_buffer, "%.*s:%d:%d", LIT(file_path), pos.line, pos.column);
			String key = copy_string(temporary_allocator(), make_string(cast(u8 *)key_buffer, gb_string_length(key_buffer)));
			isize *warning_index = string_map_get(&warning_indices, key);
			if (warning_index != nullptr) {
				lbExcessiveInliningWarning &existing = warnings[*warning_index];
				existing.body_instruction_count = gb_max(existing.body_instruction_count, body_instruction_count);
				existing.call_count += call_count;
				existing.estimated_instruction_count += estimated_instruction_count;
				existing.instance_count += 1;
				existing.non_inlined_call_count = gb_max(existing.non_inlined_call_count, metrics.non_inlined_call_count);
				existing.has_branching |= metrics.has_branching;
				existing.has_pointer_or_memory_access |= metrics.has_pointer_or_memory_access;
				continue;
			}

			lbExcessiveInliningWarning warning = {};
			warning.token = token;
			warning.name = p->entity->token.string;
			warning.body_instruction_count = body_instruction_count;
			warning.call_count = call_count;
			warning.estimated_instruction_count = estimated_instruction_count;
			warning.instance_count = 1;
			warning.non_inlined_call_count = metrics.non_inlined_call_count;
			warning.has_branching = metrics.has_branching;
			warning.has_pointer_or_memory_access = metrics.has_pointer_or_memory_access;
			string_map_set(&warning_indices, key, cast(isize)warnings.count);
			array_add(&warnings, warning);
		}
	}

	array_sort(warnings, lb_excessive_inline_warning_cmp);
	isize report_order = warnings.count;
	for (lbExcessiveInliningWarning const &item : warnings) {
		if (item.call_count < MinimumCallSiteCount ||
		    item.body_instruction_count < MinimumInstructionThreshold ||
		    (!item.has_branching &&
		     !item.has_pointer_or_memory_access &&
		     item.non_inlined_call_count <= NonInlinedCallThreshold)) {
			continue;
		}
		warning_with_sort(item.token, report_order--,
			"#force_inline procedure '%.*s' has %td LLVM instructions after module optimization and %td pre-module call sites (estimated %td expanded instructions across %td generated instance(s)); final IR structural cost: branching=%s, pointer/memory access=%s, %td non-inlined call(s); remove '#force_inline' if this is not intentional, use '@(no_warn_excessive_inlining)' for a known false positive, or use '-no-warn-excessive-inlining'",
			LIT(item.name),
			item.body_instruction_count,
			item.call_count,
			item.estimated_instruction_count,
			item.instance_count,
			item.has_branching ? "yes" : "no",
			item.has_pointer_or_memory_access ? "yes" : "no",
			item.non_inlined_call_count);
	}
}

gb_internal WORKER_TASK_PROC(lb_debug_info_finalize_worker_proc) {
	lbModule *m = cast(lbModule *)data;
	if (m->debug_builder != nullptr) {
		LLVMDIBuilderFinalize(m->debug_builder);
	}
	return 0;
}

gb_internal void lb_debug_info_complete_types_and_finalize(lbGenerator *gen, bool do_threading) {
	for (lbModule *m : lb_modules_by_cost(gen)) {
		if (do_threading) {
			thread_pool_add_task(lb_debug_info_finalize_worker_proc, m);
		} else {
			lb_debug_info_finalize_worker_proc(m);
		}
	}
	thread_pool_wait();
}

gb_internal void lb_llvm_function_passes(lbGenerator *gen, bool do_threading) {
	if (do_threading) {
		for (lbModule *m : lb_modules_by_cost(gen)) {
			thread_pool_add_task(lb_llvm_function_pass_per_module, m);
		}
		thread_pool_wait();
	} else {
		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			lb_llvm_function_pass_per_module(m);
		}
	}

	lb_exit_if_worker_failed();
}


gb_internal void lb_release_procedure_codegen_memory(lbProcedure *p) {
	if (p == nullptr) {
		return;
	}
	array_free(&p->children);                gb_zero_item(&p->children);
	array_free(&p->defer_stmts);             gb_zero_item(&p->defer_stmts);
	array_free(&p->blocks);                  gb_zero_item(&p->blocks);
	array_free(&p->branch_blocks);           gb_zero_item(&p->branch_blocks);
	map_destroy(&p->direct_parameters);      gb_zero_item(&p->direct_parameters);
	array_free(&p->multi_assign_copy_slots); gb_zero_item(&p->multi_assign_copy_slots);
	array_free(&p->raw_input_parameters);    gb_zero_item(&p->raw_input_parameters);
	array_free(&p->variadic_reuses);         gb_zero_item(&p->variadic_reuses);
	array_free(&p->scope_stack);             gb_zero_item(&p->scope_stack);
	array_free(&p->debug_scope_metadata);    gb_zero_item(&p->debug_scope_metadata);
	array_free(&p->context_stack);           gb_zero_item(&p->context_stack);
	map_destroy(&p->selector_values);        gb_zero_item(&p->selector_values);
	map_destroy(&p->selector_addr);          gb_zero_item(&p->selector_addr);
	map_destroy(&p->tuple_fix_map);          gb_zero_item(&p->tuple_fix_map);
	map_destroy(&p->range_snapshot_bases);   gb_zero_item(&p->range_snapshot_bases);
	array_free(&p->asan_stack_locals);       gb_zero_item(&p->asan_stack_locals);
	array_free(&p->lifetime_locals);         gb_zero_item(&p->lifetime_locals);
	array_free(&p->lifetime_scopes);         gb_zero_item(&p->lifetime_scopes);
	array_free(&p->global_variables);        gb_zero_item(&p->global_variables);
	map_destroy(&p->uncaptured_arg_masks);   gb_zero_item(&p->uncaptured_arg_masks);
	array_free(&p->pending_copies);          gb_zero_item(&p->pending_copies);
	map_destroy(&p->any_boxes);              gb_zero_item(&p->any_boxes);
	array_free(&p->call_stack);              gb_zero_item(&p->call_stack);
}

gb_internal void lb_release_frontend_and_codegen_memory(lbGenerator *gen) {
	// All IR emission, debug info finalization, function passes, and pre-module
	// snapshots have finished, and worker threads are idle. Release dead LLVM
	// builder/pass state, dead codegen maps/arrays, all temporary arenas, and
	// the AST arenas before LLVM module optimization passes allocate their peak heap.
	lb_release_procedure_codegen_memory(gen->startup_runtime);
	lb_release_procedure_codegen_memory(gen->cleanup_runtime);
	lb_release_procedure_codegen_memory(gen->objc_names);

	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;

		for (lbProcedure *p : m->generated_procedures) {
			lb_release_procedure_codegen_memory(p);
		}
		for (auto const &pe : m->procedures) {
			lb_release_procedure_codegen_memory(pe.value);
		}
		for (auto const &pe : m->gen_procs) {
			lb_release_procedure_codegen_memory(pe.value);
		}

		for (i32 i = 0; i < lbFunctionPassManager_COUNT; i++) {
			if (m->function_pass_managers[i] != nullptr) {
				LLVMDisposePassManager(m->function_pass_managers[i]);
				m->function_pass_managers[i] = nullptr;
			}
		}
		if (m->const_dummy_builder != nullptr) {
			LLVMDisposeBuilder(m->const_dummy_builder);
			m->const_dummy_builder = nullptr;
		}
		if (m->debug_builder != nullptr) {
			LLVMDisposeDIBuilder(m->debug_builder);
			m->debug_builder = nullptr;
		}

		map_destroy(&m->types);                                 gb_zero_item(&m->types);
		map_destroy(&m->struct_field_remapping);                gb_zero_item(&m->struct_field_remapping);
		map_destroy(&m->func_raw_types);                        gb_zero_item(&m->func_raw_types);
		map_destroy(&m->values);                                gb_zero_item(&m->values);
		map_destroy(&m->soa_values);                            gb_zero_item(&m->soa_values);
		string_map_destroy(&m->members);                        gb_zero_item(&m->members);
		if (!build_context.warn_excessive_inlining) {
			string_map_destroy(&m->procedures);                 gb_zero_item(&m->procedures);
		}
		map_destroy(&m->procedure_values);                      gb_zero_item(&m->procedure_values);
		string_map_destroy(&m->const_strings);                  gb_zero_item(&m->const_strings);
		string16_map_destroy(&m->const_string16s);              gb_zero_item(&m->const_string16s);
		map_destroy(&m->function_type_map);                     gb_zero_item(&m->function_type_map);
		string_map_destroy(&m->gen_procs);                      gb_zero_item(&m->gen_procs);
		array_free(&m->global_procedures_to_create);            gb_zero_item(&m->global_procedures_to_create);
		array_free(&m->global_types_to_create);                 gb_zero_item(&m->global_types_to_create);
		array_free(&m->global_variables);                       gb_zero_item(&m->global_variables);
		if (!build_context.build_diagnostics) {
			array_free(&m->generated_procedures);               gb_zero_item(&m->generated_procedures);
		}
		map_destroy(&m->debug_values);                          gb_zero_item(&m->debug_values);
		array_free(&m->debug_type_frames);                      gb_zero_item(&m->debug_type_frames);
		string_map_destroy(&m->objc_classes);                   gb_zero_item(&m->objc_classes);
		string_map_destroy(&m->objc_selectors);                 gb_zero_item(&m->objc_selectors);
		string_map_destroy(&m->objc_ivars);                     gb_zero_item(&m->objc_ivars);
		map_destroy(&m->map_cell_info_map);                     gb_zero_item(&m->map_cell_info_map);
		map_destroy(&m->soa_field_sizes_map);                   gb_zero_item(&m->soa_field_sizes_map);
		map_destroy(&m->map_info_map);                          gb_zero_item(&m->map_info_map);
		map_destroy(&m->exact_value_compound_literal_addr_map); gb_zero_item(&m->exact_value_compound_literal_addr_map);
		array_free(&m->pad_types);                              gb_zero_item(&m->pad_types);
	}

	// Free raw #load(...) file bytes now that all LLVM IR constants are emitted;
	// paths and existence flags stay intact for -export-dependencies and build cache.
	if (gen->info != nullptr) {
		checker_info_free_load_file_cache_data(gen->info);
	}

	if (default_temporary_arena.temp_count == 0) {
		arena_free_all(&default_temporary_arena);
	}
	for (Thread &t : global_thread_pool.threads) {
		if (t.temporary_arena != nullptr && t.temporary_arena->temp_count == 0) {
			arena_free_all(t.temporary_arena);
		}
	}

	// Keep AST arenas only for post-codegen flags that inspect AST nodes directly.
	if (!build_context.show_import_graph && !build_context.build_diagnostics && !build_context.show_more_timings) {
		if (default_ast_arena.temp_count == 0) {
			arena_free_all(&default_ast_arena);
		}
		for (Thread &t : global_thread_pool.threads) {
			if (t.ast_arena != nullptr && t.ast_arena->temp_count == 0) {
				arena_free_all(t.ast_arena);
			}
		}
	}
}


gb_internal void lb_llvm_module_passes_and_verification(lbGenerator *gen, bool do_threading) {
	bool profile_enabled = lb_llvm_profile_enabled();
	Array<lbLLVMModulePassWorkerData *> profile_workers = {};
	if (profile_enabled) {
		array_init(&profile_workers, heap_allocator());
	}
	defer (array_free(&profile_workers));

	if (do_threading) {
		for (lbModule *m : lb_modules_by_cost(gen)) {
			auto wd = permanent_alloc_item<lbLLVMModulePassWorkerData>();
			wd->m = m;
			wd->target_machine = m->target_machine;
			wd->do_threading = true;
			wd->profile_enabled = profile_enabled;
			if (profile_enabled) {
				wd->filepath_obj = lb_filepath_obj_for_module(m);
				array_add(&profile_workers, wd);
			}

			thread_pool_add_task(lb_llvm_module_pass_worker_proc, wd);
		}
		thread_pool_wait();
	} else {
		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			auto wd = permanent_alloc_item<lbLLVMModulePassWorkerData>();
			wd->m = m;
			wd->target_machine = m->target_machine;
			wd->do_threading = false;
			wd->profile_enabled = profile_enabled;
			if (profile_enabled) {
				wd->filepath_obj = lb_filepath_obj_for_module(m);
				array_add(&profile_workers, wd);
			}
			lb_llvm_module_pass_worker_proc(wd);
		}
	}

	lb_exit_if_worker_failed();

	if (profile_enabled) {
		array_sort(profile_workers, lb_llvm_module_pass_worker_profile_cmp);
		f64 milliseconds_per_tick = 1000.0/cast(f64)time_stamp__freq();
		isize count = gb_min(profile_workers.count, 20);
		for (isize i = 0; i < count; i++) {
			lbLLVMModulePassWorkerData *wd = profile_workers[i];
			String short_name = remove_directory_from_path(wd->filepath_obj);
			gb_printf_err("LLVM module pass worker rank=%td ms=%.3f functions=%td globals=%td blocks=%td instructions=%td name=%.*s\n",
				i+1,
				cast(f64)wd->profile_ticks*milliseconds_per_tick,
				wd->function_count,
				wd->global_count,
				wd->basic_block_count,
				wd->instruction_count,
				LIT(short_name));
		}
	}
}

gb_internal String lb_filepath_ll_for_module(lbModule *m) {
	String path = concatenate_strings(permanent_allocator(),
		build_context.build_paths[BuildPath_Output].basename,
		STR_LIT("/")
	);

	GB_ASSERT(m->module_name != nullptr);
	String s = m->file_stem;
	String prefix = str_lit("odin_package-");
	if (string_starts_with(s, prefix)) {
		s.text += prefix.len;
		s.len  -= prefix.len;
	}
	if (s.len == 0) {
		// NOTE: `-out:<dir>` leaves the output name empty
		s = m->info->init_package->name;
	}

	path = concatenate3_strings(permanent_allocator(), path, s, STR_LIT(".ll"));
	return path;
}

gb_internal bool lb_object_is_intermediate(void) {
	switch (build_context.build_mode) {
	case BuildMode_Executable:
	case BuildMode_StaticLibrary:
	case BuildMode_DynamicLibrary:
		return !build_context.keep_object_files && !build_context.keep_temp_files;
	}
	return false;
}

gb_internal String lb_filepath_obj_for_module(lbModule *m) {
	String basename = build_context.build_paths[BuildPath_Output].basename;
	String name = build_context.build_paths[BuildPath_Output].name;

	// NOTE(bill): use a temporary directory
	bool use_temporary_directory = lb_object_is_intermediate();

	gbString path = gb_string_make(heap_allocator(), "");
	if (!use_temporary_directory) {
		path = gb_string_append_length(path, basename.text, basename.len);
		path = gb_string_appendc(path, "/");
	}

	bool output_is_directory = path_is_directory(build_context.build_paths[BuildPath_Output]);

	if (USE_SEPARATE_MODULES) {
		GB_ASSERT(m->module_name != nullptr);
		String s = m->file_stem;
		String prefix = str_lit("odin_package");
		if (string_starts_with(s, prefix)) {
			s.text += prefix.len;
			s.len  -= prefix.len;
		}

		path = gb_string_append_length(path, s.text, s.len);
	} else {
		if (name.len == 0) {
			// NOTE: `-out:<dir>` leaves the output name empty
			name = m->info->init_package->name;
		}
		path = gb_string_append_length(path, name.text, name.len);
	}
	
	String ext = {};

	if (build_context.lto_kind != LTO_None) {
		ext = STR_LIT("bc");
	} else if (build_context.build_mode == BuildMode_Assembly) {
		// Allow a user override for the asm extension.
		// If that's a directory, we force the `.S` extension
		ext = output_is_directory ? STR_LIT("S") : build_context.build_paths[BuildPath_Output].ext;
	} else if (build_context.build_mode == BuildMode_Object) {
		// Allow a user override for the object extension.
		// If that's a directory, we force the `.obj` extension
		ext = output_is_directory ? STR_LIT("obj") : build_context.build_paths[BuildPath_Output].ext;

	} else {
		ext = infer_object_extension_from_build_context();
	}

	path = gb_string_append_length(path, ".", 1);
	path = gb_string_append_length(path, ext.text, ext.len);

	String result = make_string(cast(u8 *)path, gb_string_length(path));
	if (use_temporary_directory) {
		result = build_temp_file(result);
		gb_string_free(path);
	}
	return result;
}

gb_internal void lb_add_foreign_library_paths(lbGenerator *gen) {
	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		for (Entity *e : m->info->required_foreign_imports_through_force) {
			lb_add_foreign_library_path(m, e);
		}

		if (lb_is_module_empty(m)) {
			continue;
		}
	}
}

gb_internal bool lb_llvm_object_generation(lbGenerator *gen, bool do_threading) {
	LLVMCodeGenFileType code_gen_file_type = LLVMObjectFile;
	if (build_context.build_mode == BuildMode_Assembly) {
		code_gen_file_type = LLVMAssemblyFile;
	}

	char *llvm_error = nullptr;
	defer (LLVMDisposeMessage(llvm_error));

	// NOTE(bill): the linker takes the objects in this order, and it decides the layout of the executable,
	// so it is a total order of the modules and never the order of `gen->modules` (whose keys are addresses)
	auto modules = lb_modules_in_order(gen, heap_allocator());
	defer (array_free(&modules));

	if (do_threading) {
		bool profile_enabled = lb_llvm_profile_enabled();
		Array<lbLLVMEmitWorker *> profile_workers = {};
		if (profile_enabled) {
			array_init(&profile_workers, heap_allocator());
		}
		defer (array_free(&profile_workers));
		Array<lbModule *> ordered_modules = lb_modules_by_post_pass_cost(gen);
		defer (array_free(&ordered_modules));
		for (lbModule *m : ordered_modules) {
			if (!m->is_non_empty) {
				lb_dispose_module_llvm_resources(m);
				continue;
			}
			if (m->cache_hit) {
				continue;
			}
			auto *wd = permanent_alloc_item<lbLLVMEmitWorker>();
			wd->target_machine = m->target_machine;
			wd->code_gen_file_type = code_gen_file_type;
			m->object_path = lb_filepath_obj_for_module(m);
			wd->filepath_obj = m->object_path;
			wd->m = m;
			wd->profile_enabled = profile_enabled;
			if (profile_enabled) {
				array_add(&profile_workers, wd);
			}
			thread_pool_add_task(lb_llvm_emit_worker_proc, wd);
		}

		thread_pool_wait(&global_thread_pool);
		lb_exit_if_worker_failed();
		// In module order, as before the object cache: a worker leaves its object either at the usual path or in
		// the cache (object_path).
		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			if (!m->is_non_empty) {
				continue;
			}
			array_add(&gen->output_object_paths, m->object_path);
		}
		lb_object_cache_finish();
		if (profile_enabled) {
			array_sort(profile_workers, lb_llvm_emit_worker_profile_cmp);
			f64 milliseconds_per_tick = 1000.0/cast(f64)time_stamp__freq();
			isize count = gb_min(profile_workers.count, 20);
			for (isize i = 0; i < count; i++) {
				lbLLVMEmitWorker *wd = profile_workers[i];
				String short_name = remove_directory_from_path(wd->filepath_obj);
				gb_printf_err("LLVM object worker rank=%td ms=%.3f name=%.*s\n",
					i+1,
					cast(f64)wd->profile_ticks*milliseconds_per_tick,
					LIT(short_name));
			}
		}
	} else {
		for (lbModule *m : modules) {
			if (!m->is_non_empty) {
				lb_dispose_module_llvm_resources(m);
				continue;
			}
			if (m->cache_hit) {
				array_add(&gen->output_object_paths, m->object_path);
				continue;
			}

			String filepath_obj = lb_filepath_obj_for_module(m);

			String short_name = remove_directory_from_path(filepath_obj);
			gbString section_name = gb_string_make(permanent_allocator(), "LLVM Generate Object: ");
			section_name = gb_string_append_length(section_name, short_name.text, short_name.len);

			TIME_SECTION_WITH_LEN(section_name, gb_string_length(section_name));

			lbLLVMEmitWorker wd = {};
			wd.target_machine = m->target_machine;
			wd.code_gen_file_type = code_gen_file_type;
			wd.filepath_obj = filepath_obj;
			wd.m = m;
			m->object_path = filepath_obj;

			wd.target_machine = lb_ensure_target_machine(m);
			if (build_context.lto_kind != LTO_None) {
				if (!lb_write_lto_bitcode(m, wd.target_machine, filepath_obj)) {
					gb_printf_err("Failed to write bitcode file: %.*s\n", LIT(filepath_obj));
					exit_with_errors();
					return false;
				}
			} else if (!lb_try_emit_cached_object(&wd) &&
			           LLVMTargetMachineEmitToFile(wd.target_machine, m->mod, cast(char *)filepath_obj.text, code_gen_file_type, &llvm_error)) {
				gb_printf_err("LLVM Error: %s\n", llvm_error);
				exit_with_errors();
				return false;
			}
			array_add(&gen->output_object_paths, m->object_path);
			lb_dispose_module_llvm_resources(m);
			debugf("Generated File: %.*s\n", LIT(m->object_path));
		}
		lb_object_cache_finish();
	}
	return true;
}



gb_internal lbProcedure *lb_create_main_procedure(lbModule *m, lbProcedure *startup_runtime, lbProcedure *cleanup_runtime) {
	LLVMPassManagerRef default_function_pass_manager = LLVMCreateFunctionPassManagerForModule(m->mod);
	LLVMFinalizeFunctionPassManager(default_function_pass_manager);

	Type *params  = alloc_type_tuple();
	Type *results = alloc_type_tuple();

	Type *t_argv = alloc_type_pointer(t_cstring);

	bool call_cleanup = true;

	bool has_args = false;
	bool is_dll_main = false;
	bool is_uefi = build_context.metrics.os == TargetOs_uefi;
	String name = str_lit("main");
	Type *t_result = t_i32;
	if (is_uefi) {
		name = str_lit("__$uefi_main");
	} else if (build_context.metrics.os == TargetOs_windows && build_context.build_mode == BuildMode_DynamicLibrary) {
		is_dll_main = true;
		name = str_lit("DllMain");
		slice_init(&params->Tuple.variables, permanent_allocator(), 3);
		params->Tuple.variables[0] = alloc_entity_param(nullptr, make_token_ident("hinstDLL"),   t_rawptr, false, true);
		params->Tuple.variables[1] = alloc_entity_param(nullptr, make_token_ident("fdwReason"),  t_u32,    false, true);
		params->Tuple.variables[2] = alloc_entity_param(nullptr, make_token_ident("lpReserved"), t_rawptr, false, true);
		call_cleanup = false;
	} else if (build_context.metrics.os == TargetOs_windows && build_context.no_crt) {
		name = str_lit("mainCRTStartup");
	} else if (build_context.metrics.os == TargetOs_windows) {
		name = str_lit("wmain");
		t_argv = alloc_type_pointer(t_cstring16);
		has_args = true;
		slice_init(&params->Tuple.variables, permanent_allocator(), 2);
		params->Tuple.variables[0] = alloc_entity_param(nullptr, make_token_ident("argc"), t_i32,  false, true);
		params->Tuple.variables[1] = alloc_entity_param(nullptr, make_token_ident("argv"), t_argv, false, true);
	} else if (is_arch_wasm()) {
		name = str_lit("_start");
		call_cleanup = false;
	} else {
		has_args = true;
		slice_init(&params->Tuple.variables, permanent_allocator(), 2);
		params->Tuple.variables[0] = alloc_entity_param(nullptr, make_token_ident("argc"), t_i32,  false, true);
		params->Tuple.variables[1] = alloc_entity_param(nullptr, make_token_ident("argv"), t_argv, false, true);
	}

	Type *proc_type = nullptr;
	if (is_uefi) {
		proc_type = alloc_type_proc(nullptr, nullptr, 0, nullptr, 0, false, ProcCC_Contextless);
	} else {
		slice_init(&results->Tuple.variables, permanent_allocator(), 1);
		results->Tuple.variables[0] = alloc_entity_param(nullptr, blank_token, t_result, false, true);

		proc_type = alloc_type_proc(nullptr,
			params, params->Tuple.variables.count,
			results, results->Tuple.variables.count, false, ProcCC_CDecl);
	}


	lbProcedure *p = lb_create_dummy_procedure(m, name, proc_type);
	p->is_startup = true;

	lb_begin_procedure_body(p);

	if (has_args) { // initialize `runtime.args__`
		lbValue argc = {LLVMGetParam(p->value, 0), t_i32};
		lbValue argv = {LLVMGetParam(p->value, 1), t_argv};
		LLVMSetValueName2(argc.value, "argc", 4);
		LLVMSetValueName2(argv.value, "argv", 4);
		argc = lb_emit_conv(p, argc, t_int);

		Type *t_args = alloc_type_slice(type_deref(t_argv));
		lbAddr args = lb_add_local_generated(p, t_args, false);
		lb_fill_slice(p, args, argv, argc);
		lbValue rt_args = lb_find_runtime_value(p->module, str_lit("args__"));
		lb_emit_store_union_variant(p, rt_args, lb_addr_load(p, args), t_args);
	}

	if (build_context.metrics.os == TargetOs_wasi) {
		lb_emit_runtime_call(p, "_wasi_setup_args", {});
	}

	lbValue startup_runtime_value = {startup_runtime->value, startup_runtime->type};
	lb_emit_call(p, startup_runtime_value, {}, ProcInlining_none, ProcTailing_none);

	if (build_context.command_kind == Command_test) {
		Type *t_Internal_Test = find_type_in_pkg(m->info, str_lit("testing"), str_lit("Internal_Test"));
		Type *array_type = alloc_type_array(t_Internal_Test, m->info->testing_procedures.count);
		Type *slice_type = alloc_type_slice(t_Internal_Test);
		lbAddr all_tests_array_addr = lb_add_global_generated_with_name(p->module, array_type, {}, str_lit("__$all_tests_array"));
		lbValue all_tests_array = lb_addr_get_ptr(p, all_tests_array_addr);

		LLVMValueRef indices[2] = {};
		indices[0] = LLVMConstInt(lb_type(m, t_i32), 0, false);

		isize testing_proc_index = 0;
		for (Entity *testing_proc : m->info->testing_procedures) {
			String name = testing_proc->token.string;

			String pkg_name = {};
			if (testing_proc->pkg != nullptr) {
				pkg_name = testing_proc->pkg->name;
			}
			lbValue v_pkg  = lb_find_or_add_entity_string(m, pkg_name, false);
			lbValue v_name = lb_find_or_add_entity_string(m, name,     false);
			lbValue v_proc = lb_find_procedure_value_from_entity(m, testing_proc);

			indices[1] = LLVMConstInt(lb_type(m, t_int), testing_proc_index++, false);

			LLVMValueRef vals[3] = {};
			vals[0] = v_pkg.value;
			vals[1] = v_name.value;
			vals[2] = v_proc.value;
			GB_ASSERT(LLVMIsConstant(vals[0]));
			GB_ASSERT(LLVMIsConstant(vals[1]));
			GB_ASSERT(LLVMIsConstant(vals[2]));

			LLVMValueRef dst = LLVMConstInBoundsGEP2(llvm_addr_type(m, all_tests_array), all_tests_array.value, indices, gb_count_of(indices));
			LLVMValueRef src = llvm_const_named_struct(m, t_Internal_Test, vals, gb_count_of(vals));

			LLVMBuildStore(p->builder, src, dst);
		}

		lbAddr all_tests_slice = lb_add_local_generated(p, slice_type, true);
		lb_fill_slice(p, all_tests_slice,
		              lb_array_elem(p, all_tests_array),
		              lb_const_int(m, t_int, m->info->testing_procedures.count));


		lbValue runner = lb_find_package_value(m, str_lit("testing"), str_lit("runner"));

		TEMPORARY_ALLOCATOR_GUARD();
		auto args = array_make<lbValue>(temporary_allocator(), 1);
		args[0] = lb_addr_load(p, all_tests_slice);
		lbValue result = lb_emit_call(p, runner, args);

		// NOTE: When linked against the CRT, return the status so that the CRT calls `exit`, which runs the
		// `atexit` handlers (e.g. the sanitizer runtimes' finalisers) that `runtime.exit` may skip
		bool return_status = !build_context.no_crt && !is_dll_main && !is_arch_wasm() &&
		                     build_context.metrics.os != TargetOs_freestanding;
		if (return_status) {
			lbValue status = lb_emit_select(p, result, lb_const_int(m, t_i32, 0), lb_const_int(m, t_i32, 1));
			LLVMBuildRet(p->builder, status.value);
		} else {
			lbValue exit_runner = {};
			{
				AstPackage *pkg = get_runtime_package(m->info);

				String name = str_lit("exit");
				Entity *e = scope_lookup_current(pkg->scope, string_interner_insert(name));
				if (e == nullptr) {
					compiler_error("Could not find type declaration for '%.*s.%.*s'\n", LIT(pkg->name), LIT(name));
				}
				exit_runner = lb_find_value_from_entity(m, e);
			}

			auto exit_args = array_make<lbValue>(temporary_allocator(), 1);
			exit_args[0] = lb_emit_select(p, result, lb_const_int(m, t_int, 0), lb_const_int(m, t_int, 1));
			lb_emit_call(p, exit_runner, exit_args, ProcInlining_none, ProcTailing_none);
		}
	} else {
		if (m->info->entry_point != nullptr) {
			lbValue entry_point = lb_find_procedure_value_from_entity(m, m->info->entry_point);
			lb_emit_call(p, entry_point, {}, ProcInlining_no_inline, ProcTailing_none);
		}

		if (call_cleanup) {
			lbValue cleanup_runtime_value = {cleanup_runtime->value, cleanup_runtime->type};
			lb_emit_call(p, cleanup_runtime_value, {}, ProcInlining_none, ProcTailing_none);
		}

		if (is_uefi) {
			LLVMBuildRetVoid(p->builder);
		} else {
			LLVMBuildRet(p->builder, LLVMConstInt(lb_type(m, t_result), is_dll_main, false));
		}
	}

	lb_end_procedure_body(p);


	LLVMSetLinkage(p->value, is_uefi ? LLVMInternalLinkage : LLVMExternalLinkage);
	if (is_arch_wasm()) {
		lb_set_wasm_export_attributes(p->value, p->name);
	}


	lb_verify_function(m, p);

	lb_run_function_pass_manager(default_function_pass_manager, p, lbFunctionPassManager_default);

	if (is_uefi) {
		Type *efi_params  = alloc_type_tuple();
		Type *efi_results = alloc_type_tuple();
		slice_init(&efi_params->Tuple.variables, permanent_allocator(), 2);
		efi_params->Tuple.variables[0] = alloc_entity_param(nullptr, make_token_ident("image"),        t_rawptr, false, true);
		efi_params->Tuple.variables[1] = alloc_entity_param(nullptr, make_token_ident("system_table"), t_rawptr, false, true);
		slice_init(&efi_results->Tuple.variables, permanent_allocator(), 1);
		efi_results->Tuple.variables[0] = alloc_entity_param(nullptr, blank_token, t_uint, false, true);

		Type *efi_type = alloc_type_proc(nullptr, efi_params, 2, efi_results, 1, false, ProcCC_CDecl);
		lbProcedure *efi = lb_create_dummy_procedure(m, str_lit("efi_main"), efi_type);
		efi->is_startup = true;

		lb_begin_procedure_body(efi);
		auto setup_args = array_make<lbValue>(temporary_allocator(), 2);
		setup_args[0] = {LLVMGetParam(efi->value, 0), t_rawptr};
		setup_args[1] = {LLVMGetParam(efi->value, 1), t_rawptr};
		lb_emit_runtime_call(efi, "_uefi_setup", setup_args);
		auto stack_args = array_make<lbValue>(temporary_allocator(), 1);
		stack_args[0] = {p->value, proc_type};
		lb_emit_runtime_call(efi, "_uefi_call_on_own_stack", stack_args);
		LLVMBuildRet(efi->builder, LLVMConstInt(lb_type(m, t_uint), 0, false));
		lb_end_procedure_body(efi);

		LLVMSetLinkage(efi->value, LLVMExternalLinkage);
		lb_verify_function(m, efi);
		lb_run_function_pass_manager(default_function_pass_manager, efi, lbFunctionPassManager_default);
	}
	return p;
}

// NOTE(bill, 2026-11-28): `#no_alias` on a slice-like parameter promises its data, and only a pointer parameter can tell LLVM.
// The signature stays (the flag is not part of the type): an always-inline helper gets the body and the data pointers as `noalias` parameters.
// Below -o:size nothing uses the alias scopes this makes: the promise is ignored, and stepping stays as written.

gb_internal unsigned lb_no_alias_data_pointers(Entity *e) {
	if (e->kind != Entity_Variable) {
		return 0;
	}
	if ((e->flags & EntityFlag_NoAlias) == 0) {
		return 0;
	}
	if (!is_type_no_alias_data(e->type)) {
		return 0;
	}
	if (e->token.string.len == 0 || is_blank_ident(e->token)) {
		return 0;
	}

	if (is_type_soa_struct(e->type)) {
		return cast(unsigned)soa_field_count(e->type);
	}
	return 1;
}

gb_internal unsigned lb_no_alias_split_count(lbProcedure *p) {
	Entity *e  = p->entity;
	Type   *pt = p->type;

	if (build_context.optimization_level < OptimizationLevel_Size) {
		return 0;
	}
	// NOTE(bill): Neither `optnone` nor memcpy-like bodies are inlined
	if (e->Procedure.optimization_mode == ProcedureOptimizationMode_None) {
		return 0;
	}
	if (e->Procedure.is_memcpy_like) {
		return 0;
	}
	if (pt->Proc.param_count == 0) {
		return 0;
	}
	if (pt->Proc.c_vararg) {
		return 0;
	}
	if (pt->Proc.calling_convention == ProcCC_Naked) {
		return 0;
	}

	unsigned count = 0;
	for (Entity *param : pt->Proc.params->Tuple.variables) {
		count += lb_no_alias_data_pointers(param);
	}
	return count;
}

gb_internal void lb_emit_wasm_export_startup(lbModule *m, lbProcedure *p) {
	bool needs_wasm_no_entry_startup =
		build_context.no_entry_point &&
		is_arch_wasm() &&
		p->entity != nullptr &&
		p->entity->kind == Entity_Procedure &&
		p->entity->pkg != nullptr &&
		(p->entity->pkg->kind == Package_Normal || p->entity->pkg->kind == Package_Init) &&
		p->entity->Procedure.is_export &&
		!p->entity->Procedure.is_foreign &&
		m->gen->startup_runtime != nullptr;
	if (needs_wasm_no_entry_startup) {
		lbValue startup_runtime_value = {m->gen->startup_runtime->value, m->gen->startup_runtime->type};
		lb_emit_call(p, startup_runtime_value, {}, ProcInlining_none, ProcTailing_none);
	}
}

gb_internal void lb_generate_no_alias_split(lbModule *m, lbProcedure *p, unsigned data_count) {
	auto const &params = p->type->Proc.params->Tuple.variables;

	// NOTE(bill): The data pointers go before `context`: it must stay last
	unsigned param_count = LLVMCountParams(p->value);
	unsigned first_data  = p->type->Proc.calling_convention == ProcCC_Odin ? param_count-1 : param_count;
	unsigned count       = param_count + data_count;

	LLVMValueRef *args  = temporary_alloc_array<LLVMValueRef>(count);
	LLVMTypeRef  *types = temporary_alloc_array<LLVMTypeRef>(count);
	for (unsigned i = 0; i < param_count; i++) {
		unsigned slot = i < first_data ? i : i + data_count;
		args[slot]  = LLVMGetParam(p->value, i);
		types[slot] = LLVMTypeOf(args[slot]);
	}
	for (unsigned i = first_data; i < first_data + data_count; i++) {
		types[i] = LLVMPointerTypeInContext(m->ctx, 0);
	}
	LLVMTypeRef type = LLVMFunctionType(LLVMGetReturnType(LLVMGlobalGetValueType(p->value)), types, count, false);

	lbProcedure *h = permanent_alloc_item<lbProcedure>();
	gb_memmove(h, p, gb_size_of(lbProcedure));
	h->name  = concatenate_strings(permanent_allocator(), p->name, str_lit("$no_alias"));
	h->value = LLVMAddFunction(m->mod, alloc_cstring(temporary_allocator(), h->name), type);
	LLVMSetLinkage(h->value, LLVMInternalLinkage);
	LLVMSetFunctionCallConv(h->value, LLVMGetFunctionCallConv(p->value));

	// NOTE(bill): The read-only call scan finds a body by its name
	rw_mutex_lock(&m->values_mutex);
	string_map_set(&m->procedures, h->name, h);
	rw_mutex_unlock(&m->values_mutex);

	unsigned          attribute_count = LLVMGetAttributeCountAtIndex(p->value, LLVMAttributeIndex_FunctionIndex);
	LLVMAttributeRef *attributes      = temporary_alloc_array<LLVMAttributeRef>(attribute_count);
	LLVMGetAttributesAtIndex(p->value, LLVMAttributeIndex_FunctionIndex, attributes);
	for (unsigned i = 0; i < attribute_count; i++) {
		LLVMAddAttributeAtIndex(h->value, LLVMAttributeIndex_FunctionIndex, attributes[i]);
	}
	// NOTE(bill): The procedure keeps `noinline` and the instrumentation
	lb_remove_attribute_from_proc(m, h->value, "noinline");
	lb_add_attribute_to_proc(m, h->value, "alwaysinline");
	char const *instrumentation[] = {"instrument-function-entry", "instrument-function-exit"};
	for (char const *key : instrumentation) {
		LLVMRemoveStringAttributeAtIndex(h->value, LLVMAttributeIndex_FunctionIndex, key, cast(unsigned)gb_strlen(key));
	}
	for (unsigned i = first_data; i < first_data + data_count; i++) {
		lb_add_proc_attribute_at_index(h, 1+i, "noalias");
	}
	if (p->debug_info != nullptr) {
		lb_add_procedure_debug_info(m, h, p->name);
	}

	lb_begin_procedure_body(p);
	lb_emit_wasm_export_startup(m, p);
	unsigned slot = first_data;
	for (Entity *e : params) {
		unsigned n = lb_no_alias_data_pointers(e);
		if (n == 0) {
			continue;
		}
		lbValue ptr = lb_find_value_from_entity(m, e);
		for (unsigned k = 0; k < n; k++) {
			args[slot++] = lb_emit_load(p, lb_emit_struct_ep(p, ptr, cast(i32)k)).value;
		}
	}
	LLVMValueRef call = LLVMBuildCall2(p->builder, type, h->value, args, count, "");
	LLVMSetInstructionCallConv(call, LLVMGetFunctionCallConv(p->value));
	if (LLVMGetTypeKind(LLVMTypeOf(call)) == LLVMVoidTypeKind) {
		LLVMBuildRetVoid(p->builder);
	} else {
		LLVMBuildRet(p->builder, call);
	}
	lb_end_procedure_body(p);

	m->curr_procedure = h;
	lb_begin_procedure_body(h);
	slot = first_data;
	for (Entity *e : params) {
		unsigned n = lb_no_alias_data_pointers(e);
		if (n == 0) {
			continue;
		}
		lbAddr local = lb_add_local_generated(h, e->type, false);
		lb_addr_store(h, local, lb_emit_load(h, lb_find_value_from_entity(m, e)));
		for (unsigned k = 0; k < n; k++) {
			LLVMBuildStore(h->builder, LLVMGetParam(h->value, slot++), lb_emit_struct_ep(h, local.addr, cast(i32)k).value);
		}
		lb_add_entity(m, e, local.addr);
		map_remove(&h->direct_parameters, e);
	}
	lb_build_stmt(h, h->body);
	lb_end_procedure_body(h);

	MUTEX_GUARD(&m->generated_procedures_mutex);
	array_add(&m->generated_procedures, h);
}

gb_internal void lb_generate_procedure(lbModule *m, lbProcedure *p) {
	MUTEX_GUARD(&m->procedure_mutex);
	if (p->is_done.load(std::memory_order_relaxed)) {
		return;
	}

	TEMPORARY_ALLOCATOR_GUARD();

	if (p->body != nullptr) { // Build Procedure
		m->curr_procedure = p;
		if (p->entity != nullptr && (p->entity->flags & EntityFlag_Disabled) != 0) {
			// Disabled procedures skip body checking; emit a no-op stub when their value is taken.
			lb_begin_procedure_body(p);
			lb_end_procedure_body(p);
		} else {
			unsigned data_count = lb_no_alias_split_count(p);
			if (data_count != 0) {
				lb_generate_no_alias_split(m, p, data_count);
			} else {
				lb_begin_procedure_body(p);
				lb_emit_wasm_export_startup(m, p);
				lb_build_stmt(p, p->body);
				lb_end_procedure_body(p);
			}
		}
		p->is_done.store(true, std::memory_order_relaxed);
		m->curr_procedure = nullptr;
	} else if (p->generate_body != nullptr) {
		p->generate_body(m, p);
	}

	// Add Flags
	if (p->entity && p->entity->kind == Entity_Procedure && p->entity->Procedure.is_memcpy_like) {
		p->flags |= lbProcedureFlag_WithoutMemcpyPass;
	}

	MUTEX_GUARD(&m->generated_procedures_mutex);
	array_add(&m->generated_procedures, p);
}

gb_internal WORKER_TASK_PROC(lb_verify_generated_procedures_worker_proc) {
	lbModule *m = cast(lbModule *)data;
	if (m->pre_ir_cache_hit || m->mod == nullptr) {
		return 0;
	}
	if (!LLVMVerifyModule(m->mod, LLVMReturnStatusAction, nullptr)) {
		return 0;
	}
	for (lbProcedure *p : m->generated_procedures) {
		lb_verify_function(m, p, true);
	}
	lb_llvm_module_verification_worker_proc(m);
	return 0;
}

gb_internal void lb_verify_generated_procedures(lbGenerator *gen, bool do_threading) {
	if (LLVM_IGNORE_VERIFICATION) {
		return;
	}
	for (lbModule *m : lb_modules_by_cost(gen)) {
		if (m->debug_builder != nullptr) {
			continue;
		}
		if (do_threading) {
			thread_pool_add_task(lb_verify_generated_procedures_worker_proc, m);
		} else {
			lb_verify_generated_procedures_worker_proc(m);
		}
	}
	thread_pool_wait();
	lb_exit_if_worker_failed();
}


gb_internal bool lb_generate_code(lbGenerator *gen, CodeGenGlobalPlan const &plan) {
	TIME_SECTION("LLVM Initializtion");

	isize thread_count = gb_max(build_context.thread_count, 1);
	isize worker_count = thread_count-1;

	bool do_threading = !!(LLVMIsMultithreaded() && USE_SEPARATE_MODULES && MULTITHREAD_OBJECT_GENERATION && worker_count > 0);

	lbModule *default_module = &gen->default_module;
	CheckerInfo *info = gen->info;

#if LLVM_VERSION_MAJOR >= 22
	if (build_context.ODIN_DEBUG) {
		// NOTE(bill): the files are hashed for their debug info on the thread pool, while the stages below are mostly on one thread.
		// Nothing waits for them: a file not hashed yet when its debug info is made is hashed then.
		for (auto const &entry : info->packages) {
			for (AstFile *f : entry.value->files) {
				thread_pool_add_task(lb_debug_file_checksum_worker_proc, f);
			}
		}
	}
#endif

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
	case TargetArch_wasm32:
	case TargetArch_wasm64p32:
		LLVMInitializeWebAssemblyTargetInfo();
		LLVMInitializeWebAssemblyTarget();
		LLVMInitializeWebAssemblyTargetMC();
		LLVMInitializeWebAssemblyAsmPrinter();
		LLVMInitializeWebAssemblyAsmParser();
		LLVMInitializeWebAssemblyDisassembler();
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
	default:
		GB_PANIC("Unimplemented LLVM target initialization");
		break;
	}

	
	if (build_context.microarch == "native") {
		LLVMInitializeNativeTarget();
	}

	char const *target_triple = alloc_cstring(permanent_allocator(), build_context.metrics.target_triplet);
	for (auto const &entry : gen->modules) {
		LLVMSetTarget(entry.value->mod, target_triple);
	}

	LLVMTargetRef target = {};
	char *llvm_error = nullptr;
	LLVMGetTargetFromTriple(target_triple, &target, &llvm_error);
	GB_ASSERT(target != nullptr);



	TIME_SECTION("LLVM Create Target Machine");

	LLVMCodeModel code_mode = LLVMCodeModelDefault;
	if (is_arch_wasm()) {
		code_mode = LLVMCodeModelJITDefault;
		debugf("LLVM code mode: LLVMCodeModelJITDefault\n");
	} else if (is_arch_x86() && build_context.metrics.os == TargetOs_freestanding) {
		code_mode = LLVMCodeModelKernel;
		debugf("LLVM code mode: LLVMCodeModelKernel\n");
	}

	if (code_mode == LLVMCodeModelDefault) {
		debugf("LLVM code mode: LLVMCodeModelDefault\n");
	}

	String llvm_cpu = get_final_microarchitecture();
	gen->target_cpu = copy_string(permanent_allocator(), llvm_cpu);
	gen->tune_cpu = get_tune_microarchitecture();

	gbString llvm_features = gb_string_make(temporary_allocator(), "");
	String_Iterator it = {build_context.target_features_string, 0};
	String str = {};
	bool first = true;
	while (string_split_iterator_next(&it, ',', &str)) {
		if (!first) {
			llvm_features = gb_string_appendc(llvm_features, ",");
		}
		first = false;

		if (*str.text != '+' && *str.text != '-') {
			llvm_features = gb_string_appendc(llvm_features, "+");
		}

		llvm_features = gb_string_append_length(llvm_features, str.text, str.len);
	}
	if (lb_x86_features_need_evex512(build_context.target_features_string)) {
		llvm_features = gb_string_appendc(llvm_features, first ? "+evex512" : ",+evex512");
	}
	gen->target_features = copy_string(permanent_allocator(), make_string_c(llvm_features));

	debugf("CPU: %.*s, Tune: %.*s, Features: %s\n", LIT(llvm_cpu), LIT(gen->tune_cpu), llvm_features);

	// GB_ASSERT_MSG(LLVMTargetHasAsmBackend(target));

	LLVMCodeGenOptLevel code_gen_level = LLVMCodeGenLevelNone;
	switch (build_context.optimization_level) {
	default:/*fallthrough*/
	case 0: code_gen_level = LLVMCodeGenLevelNone;       break;
	case 1: code_gen_level = LLVMCodeGenLevelLess;       break;
	case 2: code_gen_level = LLVMCodeGenLevelDefault;    break;
	case 3: code_gen_level = LLVMCodeGenLevelAggressive; break;
	}
	lb_object_cache_init(target_triple, llvm_cpu, llvm_features, code_gen_level, code_mode);

	// NOTE(bill): Target Machine Creation
	// NOTE(bill, 2021-05-04): Target machines must be unique to each module because they are not thread safe.
	// Create one temporary TargetMachine here solely to compute the shared DataLayout string; each module
	// creates its own TargetMachine lazily on cache miss in lb_llvm_module_pass_worker_proc / object emission.
	gen->target               = target;
	gen->target_triple        = target_triple;
	gen->target_cpu_cstr      = alloc_cstring(permanent_allocator(), llvm_cpu);
	gen->target_features_cstr = alloc_cstring(permanent_allocator(), gen->target_features);
	gen->code_gen_level       = code_gen_level;
	gen->reloc_mode           = get_reloc_mode();
	gen->code_mode            = code_mode;

	{
		LLVMTargetMachineRef layout_tm = LLVMCreateTargetMachine(
			gen->target, gen->target_triple, gen->target_cpu_cstr,
			gen->target_features_cstr,
			gen->code_gen_level,
			gen->reloc_mode,
			gen->code_mode);
		LLVMTargetDataRef data_layout = LLVMCreateTargetDataLayout(layout_tm);
		char *layout_string = LLVMCopyStringRepOfTargetData(data_layout);
		LLVMDisposeTargetData(data_layout);
		LLVMDisposeTargetMachine(layout_tm);
		// LLVM aligns a vector to its size, but Odin caps at max_simd_align (lb_alignof);
		// listing wider vectors with the capped ABI alignment makes LLVM's defaults (load/store, sret) claim that
		gbString layout = gb_string_make(heap_allocator(), layout_string);
		LLVMDisposeMessage(layout_string);
		i64 cap_bits = 8*build_context.max_simd_align;
		i64 max_bits = 8*LB_MAX_VECTOR_SIZE;
		for (i64 bits = cap_bits+8; bits <= max_bits; bits += 8) {
			// v<bits>:<abi>:<preferred>; the preferred alignment stays natural (for LLVM's own stack slots)
			layout = gb_string_append_fmt(layout, "-v%lld:%lld:%lld", cast(long long)bits, cast(long long)cap_bits, cast(long long)(8*next_pow2(bits/8)));
		}
		gen->data_layout_string = alloc_cstring(permanent_allocator(), make_string(cast(u8 *)layout, gb_string_length(layout)));
		gb_string_free(layout);
	}

	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		if (m->mod != nullptr) {
			LLVMSetDataLayout(m->mod, gen->data_layout_string);
		}
	}

	for (auto const &entry : gen->modules) {
		lbModule *m = entry.value;
		if (m->debug_builder) { // Debug Info
			TEMPORARY_ALLOCATOR_GUARD();

			gbString producer = gb_string_make(temporary_allocator(), "odin");
			// producer = gb_string_append_fmt(producer, " version %.*s", LIT(ODIN_VERSION));
			// #ifdef NIGHTLY
			// producer = gb_string_appendc(producer, "-nightly");
			// #endif
			// #ifdef GIT_SHA
			// producer = gb_string_append_fmt(producer, "-%s", GIT_SHA);
			// #endif

			gbString split_name = gb_string_make(temporary_allocator(), "");

			LLVMBool is_optimized = build_context.optimization_level > 0;
			AstFile *init_file = m->file;
			if (init_file == nullptr && m->pkg != nullptr && m->pkg->files.count > 0) {
				init_file = m->pkg->files[0];
			}
			if (init_file == nullptr && m->info->init_package != nullptr && m->info->init_package->files.count > 0) {
				init_file = m->info->init_package->files[0];
			}
			if (init_file == nullptr) {
				if (info->files.count > 0) {
					init_file = info->files.entries[0].value;
				}
			}
			if (init_file == nullptr) {
				continue;
			}

			if (Entity *entry_point = m->info->entry_point) {
				if (Ast *ident = entry_point->identifier.load()) {
					if (ident->file_id) {
						init_file = ident->file();
					}
				}
			}

			if (init_file == nullptr && m->info->runtime_package != nullptr && m->info->runtime_package->files.count > 0) {
				// every file of the initial package was excluded by its build tags, as can be done for `odin test`;
				// a real file keeps the line table's checksums
				init_file = m->info->runtime_package->files[0];
			}
			LLVMMetadataRef init_file_metadata = lb_get_file_metadata(m, init_file);

			LLVMBool split_debug_inlining = build_context.build_mode == BuildMode_Assembly;
			LLVMBool debug_info_for_profiling = false;

			LLVMDWARFEmissionKind emission_kind = build_context.debug_line_tables_only ? LLVMDWARFEmissionLineTablesOnly : LLVMDWARFEmissionFull;
			m->debug_compile_unit = LLVMDIBuilderCreateCompileUnit(m->debug_builder, LLVMDWARFSourceLanguageC99,
				init_file_metadata,
				producer, gb_string_length(producer),
				is_optimized, "", 0,
				1, split_name, gb_string_length(split_name),
				emission_kind,
				0, split_debug_inlining,
				debug_info_for_profiling,
				"", 0, // sys_root
				"", 0  // SDK
			);
			GB_ASSERT(m->debug_compile_unit != nullptr);
		}
	}

	TIME_SECTION("LLVM Global Variables");

	if (!build_context.no_rtti) {
		lbModule *m = default_module;

		{ // Add type info data
			// GB_ASSERT_MSG(info->minimum_dependency_type_info_index_map.count == info->type_info_types.count, "%tu vs %tu", info->minimum_dependency_type_info_index_map.count, info->type_info_types.count);

			// isize max_type_info_count = info->minimum_dependency_type_info_index_map.count+1;
			isize max_type_info_count = info->type_info_types_hash_map.count;
			Type *t = alloc_type_array(t_type_info_ptr, max_type_info_count);

			// IMPORTANT NOTE(bill): As LLVM does not have a union type, an array of unions cannot be initialized
			// at compile time without cheating in some way. This means to emulate an array of unions is to use
			// a giant packed struct of "corrected" data types.

			LLVMTypeRef internal_llvm_type = lb_type(m, t);

			LLVMValueRef g = LLVMAddGlobal(m->mod, internal_llvm_type, LB_TYPE_INFO_DATA_NAME);
			LLVMSetInitializer(g, LLVMConstNull(internal_llvm_type));
			LLVMSetLinkage(g, USE_SEPARATE_MODULES ? LLVMExternalLinkage : LLVMInternalLinkage);
			LLVMSetUnnamedAddress(g, LLVMGlobalUnnamedAddr);
			LLVMSetGlobalConstant(g, true);

			lbValue value = {};
			value.value = g;
			value.type = alloc_type_pointer(t);

			lb_global_type_info_data_entity = alloc_entity_variable(nullptr, make_token_ident(LB_TYPE_INFO_DATA_NAME), t, EntityState_Resolved);
			lb_set_separate_modules_visibility(g, lb_global_type_info_data_entity);
			lb_add_entity(m, lb_global_type_info_data_entity, value);

		}
		{ // Type info member buffer
			// NOTE(bill): Removes need for heap allocation by making it global memory
			// for each module which defines type info entries
			isize part_count = gen->type_info_modules.count;

			struct MemberCounts {
				isize types;
				isize names;
				isize offsets;
				isize field_flags;
				isize tags;
				isize empty_field_flags;
				isize empty_tags;
				isize enum_indices;
			};
			auto counts = array_make<MemberCounts>(heap_allocator(), part_count);
			defer (array_free(&counts));

			for (auto const &tt : m->info->type_info_types_hash_map) {
				Type *t = tt.type;
				if (t == nullptr) {
					continue;
				}
				isize index = lb_type_info_index(m->info, t, false);
				if (index < 0) {
					continue;
				}

				MemberCounts &c = counts[index % part_count];
				switch (t->kind) {
				case Type_Union:
					c.types += t->Union.variants.count;
					break;
				case Type_Struct: {
					isize n = t->Struct.fields.count;
					c.types   += n;
					c.names   += n;
					c.offsets += n;
					if (lb_type_info_struct_has_field_flags(t)) {
						c.field_flags += n;
					} else {
						c.empty_field_flags = gb_max(c.empty_field_flags, n);
					}
					if (lb_type_info_has_tags(t)) {
						c.tags += n;
					} else {
						c.empty_tags = gb_max(c.empty_tags, n);
					}
					break;
				}
				case Type_Tuple:
					c.types += t->Tuple.variables.count;
					c.names += t->Tuple.variables.count;
					break;
				case Type_BitField: {
					isize n = t->BitField.fields.count;
					c.types   += n;
					c.names   += n;
					c.offsets += 2*n; // bit_sizes and bit_offsets
					if (lb_type_info_has_tags(t)) {
						c.tags += n;
					} else {
						c.empty_tags = gb_max(c.empty_tags, n);
					}
					break;
				}
				case Type_Enum:
					if (lb_type_info_enum_values_are_indices(t)) {
						c.enum_indices = gb_max(c.enum_indices, t->Enum.fields.count);
					}
					break;
				}
			}

			auto const global_type_info_make = [](lbModule *m, char const *name, Type *elem_type, i64 count) -> lbAddr {
				Type *t = alloc_type_array(elem_type, count);
				LLVMValueRef g = LLVMAddGlobal(m->mod, lb_type(m, t), name);
				LLVMSetInitializer(g, LLVMConstNull(lb_type(m, t)));
				LLVMSetLinkage(g, LLVMInternalLinkage);
				lb_make_global_private_const(g);
				lb_set_odin_rtti_section(g);
				return lb_addr({g, alloc_type_pointer(t)});
			};

			for (lbModule *tm : gen->type_info_modules) {
				MemberCounts const &c = counts[tm->type_info_part];
				lbTypeInfoMembers *members = permanent_alloc_item<lbTypeInfoMembers>();
				members->types       = global_type_info_make(tm, LB_TYPE_INFO_TYPES_NAME,       t_type_info_ptr, c.types);
				members->names       = global_type_info_make(tm, LB_TYPE_INFO_NAMES_NAME,       t_string,        c.names);
				members->offsets     = global_type_info_make(tm, LB_TYPE_INFO_OFFSETS_NAME,     t_uintptr,       c.offsets);
				members->field_flags = global_type_info_make(tm, LB_TYPE_INFO_FIELD_FLAGS_NAME, t_u8,            c.empty_field_flags + c.field_flags);
				members->tags        = global_type_info_make(tm, LB_TYPE_INFO_TAGS_NAME,        t_string,        c.empty_tags        + c.tags);

				members->empty_field_flags_count = c.empty_field_flags;
				members->empty_tags_count        = c.empty_tags;
				members->field_flags_index       = c.empty_field_flags;
				members->tags_index              = c.empty_tags;

				if (c.enum_indices > 0) {
					members->enum_indices       = global_type_info_make(tm, LB_TYPE_INFO_ENUM_INDICES_NAME, t_type_info_enum_value, c.enum_indices);
					members->enum_indices_count = c.enum_indices;

					LLVMValueRef *values = gb_alloc_array(temporary_allocator(), LLVMValueRef, c.enum_indices);
					for (isize i = 0; i < c.enum_indices; i++) {
						values[i] = lb_const_int(tm, t_type_info_enum_value, i).value;
					}
					LLVMSetInitializer(members->enum_indices.addr.value, llvm_const_array(tm, lb_type(tm, t_type_info_enum_value), values, c.enum_indices));
				}

				tm->type_info_members = members;
			}
		}
	}


	bool already_has_entry_point = false;

	for (Entity *e : info->entities) {
		String name = e->token.string;

		if (e->kind == Entity_Procedure) {
			if ((e->scope->flags&ScopeFlag_Init) && name == "main") {
				GB_ASSERT(e == info->entry_point);
			}
			if (build_context.command_kind == Command_test &&
			    (e->Procedure.is_export || entity_procedure_cold(e)->link_name.len > 0)) {
				String link_name = entity_procedure_cold(e)->link_name;
				if (e->pkg->kind == Package_Runtime) {
					if (link_name == "main"           ||
					    link_name == "_main"          ||
					    link_name == "wmain"          ||
					    link_name == "DllMain"        ||
					    link_name == "WinMain"        ||
					    link_name == "wWinMain"       ||
					    link_name == "mainCRTStartup" ||
					    link_name == "efi_main"       ||
					    link_name == "_start") {
						already_has_entry_point = true;
					}
				}
			}
		}
	}

	// `lb_setup_type_info_data` sets its initializer
	Entity *type_table = scope_lookup_current(info->runtime_package->scope, string_interner_insert(str_lit("type_table")));

	for (DeclInfo *d : info->variable_init_order) {
		Entity *e = d->entity;

		if ((e->scope->flags & ScopeFlag_File) == 0) {
			continue;
		}

		if (e->min_dep_count.load(std::memory_order_relaxed) == 0) {
			continue;
		}

		DeclInfo *decl = decl_info_of_entity(e);
		if (decl == nullptr) {
			continue;
		}
		GB_ASSERT(e->kind == Entity_Variable);

		lbModule *m = lb_module_of_entity(gen, e, default_module);
		if (e == type_table) {
			m = default_module;
		}
		e->code_gen_module = m;

		lbGlobalVariable *var = permanent_alloc_item<lbGlobalVariable>();
		var->decl = decl;
		array_add(&m->global_variables, var);

		if (decl->init_expr != nullptr && !lb_global_variable_has_constant_init(e, decl)) {
			lb_add_global_variable_to_initialize(m, var);
		}
	}

	if (build_context.ODIN_DEBUG && !build_context.debug_line_tables_only) {
		// NOTE(bill): gdb runs the pretty printers of `base/runtime/odin_debugger.py` from the `.debug_gdb_scripts` section of an ELF binary,
		// once the user trusts its directory; lldb reads no such section.
		// The section is written in assembly, as a global cannot be made a section that is never loaded into memory,
		// which is what keeps the linker from dropping it, and lets it merge the copies of several objects.
		if (!string_contains_string(build_context.metrics.target_triplet, str_lit("-windows")) && build_context.metrics.os != TargetOs_darwin && !is_arch_wasm()) {
			String path = concatenate_strings(temporary_allocator(), odin_root_dir(), str_lit("base/runtime/odin_debugger.py"));
			gbFileContents fc = gb_file_read_contents(heap_allocator(), false, alloc_cstring(temporary_allocator(), path));
			if (fc.data != nullptr) {
				// an entry of kind 4 is the script's name, a newline, then its text
				gbString s = gb_string_make(heap_allocator(), ".pushsection \".debug_gdb_scripts\", \"MS\", %progbits, 1\n.byte 4\n.ascii \"odin_debugger.py\\n\"\n.ascii \"");
				defer (gb_string_free(s));
				for (isize i = 0; i < fc.size; i++) {
					u8 c = (cast(u8 *)fc.data)[i];
					switch (c) {
					case '\r': break;
					case '\n': s = gb_string_appendc(s, "\\n\"\n.ascii \""); break;
					case '\t': s = gb_string_appendc(s, "\\t");  break;
					case '\\': s = gb_string_appendc(s, "\\\\"); break;
					case '"':  s = gb_string_appendc(s, "\\\""); break;
					default:
						if (c < 0x20 || c >= 0x7f) {
							s = gb_string_append_fmt(s, "\\%03o", c);
						} else {
							s = gb_string_append_length(s, &c, 1);
						}
						break;
					}
				}
				s = gb_string_appendc(s, "\"\n.byte 0\n.popsection\n");
				gb_file_free_contents(&fc);
				LLVMAppendModuleInlineAsm(default_module->mod, s, gb_string_length(s));
			}
		}

		// Custom `.raddbg` section for its debugger
		if (build_context.metrics.os == TargetOs_windows && !build_context.debug_line_tables_only) {
			lbModule *m = default_module;
			LLVMModuleRef mod = m->mod;
			LLVMContextRef ctx = m->ctx;

			{
				LLVMTypeRef type = LLVMArrayType(LLVMInt8TypeInContext(ctx), 1);
				LLVMValueRef global = LLVMAddGlobal(mod, type, "raddbg_is_attached_byte_marker");
				LLVMSetInitializer(global, LLVMConstNull(type));
				LLVMSetSection(global, ".raddbg");
			}

			if (gen->info->entry_point) {
				String mangled_name = lb_get_entity_name(m, gen->info->entry_point);
				char const *str = alloc_cstring(temporary_allocator(), mangled_name);
				lb_add_raddbg_string(m, "entry_point: \"", str, "\"");
			}
		}
	}

	TIME_SECTION("LLVM Runtime Objective-C Names Creation");
	gen->objc_names = lb_create_objc_names(default_module);

	TIME_SECTION("LLVM Runtime Startup Creation (Global Variables & @(init))");
	gen->startup_runtime = lb_create_startup_runtime(default_module, gen->objc_names);

	TIME_SECTION("LLVM Runtime Cleanup Creation & @(fini)");
	gen->cleanup_runtime = lb_create_cleanup_runtime(default_module);


	if (build_context.ODIN_DEBUG) {
		for (auto const &entry : builtin_pkg->scope->elements) {
			Entity *e = entry.value;
			if (e == nullptr || (e->flags & EntityFlag_Used) == 0) {
				continue;
			}
			lb_add_debug_info_for_global_constant_from_entity(gen, e);
		}
	}

	if (gen->modules.count <= 1) {
		do_threading = false;
	}

	TIME_SECTION("LLVM Global Procedures and Types");
	lb_create_global_procedures_and_types(gen, plan);

	TIME_SECTION("LLVM Procedure Generation");
	lb_generate_procedures(gen, do_threading);

	if (build_context.command_kind == Command_test && !already_has_entry_point) {
		TIME_SECTION("LLVM main");
		lb_create_main_procedure(default_module, gen->startup_runtime, gen->cleanup_runtime);
	}

	TIME_SECTION("LLVM Procedure Generation (queued)");
	lb_generate_queued_procedures(gen, do_threading);

	// NOTE(bill): With -internal-by-reference no copies are kept, but range loops may still need to know what their calls write
	TIME_SECTION("LLVM Drop Copies for Read-Only Calls");
	lb_drop_copies_for_read_only_calls(gen);

	TIME_SECTION("LLVM Share Copy Slots");
	lb_share_copy_slots(gen);

	if (gen->objc_names) {
		TIME_SECTION("Finalize objc names");
		lb_finalize_objc_names(gen, gen->objc_names);
	}

	if (gen->debug_types_modules.count != 0) {
		TIME_SECTION("LLVM Debug Types Modules");
		lb_debug_generate_types_modules(gen, do_threading);
	}

	if (build_context.ODIN_DEBUG) {
		TIME_SECTION("LLVM Debug Info Complete Types and Finalize");
		lb_debug_info_complete_types_and_finalize(gen, do_threading);

		// Custom `.raddbg` section for its debugger
		if (build_context.metrics.os == TargetOs_windows && !build_context.debug_line_tables_only) {
			lbModule *m = default_module;
			LLVMModuleRef mod = m->mod;
			LLVMContextRef ctx = m->ctx;

			lb_add_raddbg_string(m, "type_view: {type: \"[]?\",        expr: \"array(data, len)\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"string\",     expr: \"array(data, len)\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"string16\",   expr: \"array(data, len)\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"[dynamic]?\", expr: \"rows($, array(data, len), len, cap, allocator)\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"[dynamic;?]?\", expr: \"rows($, array(data, len), len)\"}");

			// big endian integers, see `lb_debug_type_basic_type`
			lb_add_raddbg_string(m, "type_view: {type: \"i16be\", expr: \"bswap $\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"u16be\", expr: \"bswap $\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"i32be\", expr: \"bswap $\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"u32be\", expr: \"bswap $\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"i64be\", expr: \"bswap $\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"u64be\", expr: \"bswap $\"}");

			// column major matrices
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[1, ?]?\",  expr: \"columns($.data, $[0])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[2, ?]?\",  expr: \"columns($.data, $[0], $[1])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[3, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[4, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[5, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[6, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[7, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[8, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[9, ?]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[10, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[11, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[12, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[13, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[14, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12], $[13])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[15, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12], $[13], $[14])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"matrix[16, ?]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12], $[13], $[14], $[15])\"}");

			// row major matrices
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 1]?\",  expr: \"columns($.data, $[0])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 2]?\",  expr: \"columns($.data, $[0], $[1])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 3]?\",  expr: \"columns($.data, $[0], $[1], $[2])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 4]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 5]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 6]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 7]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 8]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 9]?\",  expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 10]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 11]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 12]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 13]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 14]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12], $[13])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 15]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12], $[13], $[14])\"}");
			lb_add_raddbg_string(m, "type_view: {type: \"#row_major matrix[?, 16]?\", expr: \"columns($.data, $[0], $[1], $[2], $[3], $[4], $[5], $[6], $[7], $[8], $[9], $[10], $[11], $[12], $[13], $[14], $[15])\"}");


			TEMPORARY_ALLOCATOR_GUARD();
			for (RaddbgTypeView const &type_view : gen->info->raddbg_type_views) {
				if (type_view.type == nullptr) {
					continue;
				}

				if (type_view.view.len == 0) {
					continue;
				}

				String t_str = type_to_canonical_string(temporary_allocator(), type_view.type);

				gbString s = gb_string_make(temporary_allocator(), "");

				s = gb_string_appendc(s, "type_view: {type: \"");
				s = gb_string_append_length(s, t_str.text, t_str.len);
				s = gb_string_appendc(s, "\", expr: \"");
				s = gb_string_append_length(s, type_view.view.text, type_view.view.len);
				s = gb_string_appendc(s, "\"}");

				lb_add_raddbg_string(m, s);
			}

			{
				// NOTE(bill): the generated views come from many threads, so they are sorted to keep the section the same each build,
				// and they go last, as the first view matching a type is the one used, so that a user's own view wins
				auto generated = array_make<String>(heap_allocator(), 0, gen->raddebug_generated_views.count.load());
				defer (array_free(&generated));
				for (String str = {}; mpsc_dequeue(&gen->raddebug_generated_views, &str); /**/) {
					array_add(&generated, str);
				}
				array_sort(generated, string_cmp);
				for (String const &str : generated) {
					lb_add_raddbg_string(m, str);
				}
			}

			TEMPORARY_ALLOCATOR_GUARD();
			u32 global_name_index = 0;
			for (String str = {}; mpsc_dequeue(&gen->raddebug_section_strings, &str); /**/) {
				LLVMValueRef data = LLVMConstStringInContext(ctx, cast(char const *)str.text, cast(unsigned)str.len, false);
				LLVMTypeRef type = LLVMTypeOf(data);

				gbString global_name = gb_string_make(temporary_allocator(), "raddbg_data__");
				global_name = gb_string_append_fmt(global_name, "%u", global_name_index);
				global_name_index += 1;

				LLVMValueRef global = LLVMAddGlobal(mod, type, global_name);

				LLVMSetInitializer(global, data);
				LLVMSetAlignment(global, 1);

				LLVMSetSection(global, ".raddbg");
			}
		}
	}

	if (do_threading) {
		isize non_empty_module_count = 0;
		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			if (!lb_is_module_empty(m)) {
				non_empty_module_count += 1;
			}
		}
		if (non_empty_module_count <= 1) {
			do_threading = false;
		}
	}

	TIME_SECTION("LLVM Add Foreign Library Paths");
	lb_add_foreign_library_paths(gen);

	TIME_SECTION("LLVM Verify Procedures");
	lb_verify_generated_procedures(gen, do_threading);

	TIME_SECTION("LLVM Function Pass");
	lb_llvm_function_passes(gen, do_threading);

	// Correct cross-module linkage before removing unused internal definitions and
	// before pre-pass object caching/module passes so cross-module globals/procs
	// (including those referenced by pre-IR-cached modules) keep external/weak linkage.
	TIME_SECTION("LLVM Correct Entity Linkage");
	lb_correct_entity_linkage(gen);

	TIME_SECTION("LLVM Remove Unused Functions and Globals");
	lb_remove_unused_functions_and_globals(gen);

	TIME_SECTION("LLVM Force-Inline Call Counts");
	if (build_context.warn_excessive_inlining) {
		lb_snapshot_force_inline_call_counts(gen);
	}

	TIME_SECTION("Release Frontend and Codegen Memory");
	lb_release_frontend_and_codegen_memory(gen);

	TIME_SECTION("LLVM Module Pass and Verification");
	lb_llvm_module_passes_and_verification(gen, do_threading);

	TIME_SECTION("LLVM Excessive Force-Inline Warnings");
	lb_warn_excessive_force_inline(gen);

	if (build_context.build_diagnostics) {
		lb_do_build_diagnostics(gen);
	}

	llvm_error = nullptr;
	defer (LLVMDisposeMessage(llvm_error));

	if (build_context.keep_temp_files ||
	    build_context.build_mode == BuildMode_LLVM_IR) {
		TIME_SECTION("LLVM Print Module to File");

		for (auto const &entry : gen->modules) {
			lbModule *m = entry.value;
			if (lb_is_module_empty(m)) {
				continue;
			}
			String filepath_ll = lb_filepath_ll_for_module(m);
			if (LLVMPrintModuleToFile(m->mod, cast(char const *)filepath_ll.text, &llvm_error)) {
				gb_printf_err("LLVM Error: %s\n", llvm_error);
				exit_with_errors();
				return false;
			}
		}
		if (build_context.build_mode == BuildMode_LLVM_IR) {
			return true;
		}
	}


	////////////////////////////////////////////
	for (auto const &entry: gen->modules) {
		lbModule *m = entry.value;
		if (m->cache_hit) {
			m->is_non_empty = true;
		} else {
			m->is_non_empty = !lb_is_module_empty(m);
		}
		if (m->is_non_empty) {
			gen->used_module_count += 1;
		}
	}

	gbString label_object_generation = gb_string_make(heap_allocator(), "LLVM Object Generation");
	if (gen->used_module_count > 1) {
		label_object_generation = gb_string_append_fmt(label_object_generation, " (%td used modules)", gen->used_module_count);
	}
	TIME_SECTION_WITH_LEN(label_object_generation, gb_string_length(label_object_generation));
	
	if (build_context.ignore_llvm_build) {
		gb_printf_err("LLVM object generation has been ignored!\n");
		return false;
	}
	if (!lb_llvm_object_generation(gen, do_threading)) {
		return false;
	}


	if (build_context.sanitizer_flags & SanitizerFlag_Address) {
		switch (build_context.metrics.os) {
		case TargetOs_windows: {
			auto paths = array_make<String>(heap_allocator(), 0, 1);
			String path = concatenate_strings(permanent_allocator(), build_context.ODIN_ROOT, str_lit("\\bin\\llvm\\windows\\clang_rt.asan-x86_64.lib"));
			array_add(&paths, path);
			Entity *lib = alloc_entity_library_name(nullptr, make_token_ident("asan_lib"), nullptr, slice_from_array(paths), str_lit("asan_lib"));
			array_add(&gen->foreign_libraries, lib);
		} break;
		case TargetOs_darwin:
		case TargetOs_linux:
		case TargetOs_freebsd:
			if (!build_context.extra_linker_flags.text) {
				build_context.extra_linker_flags = str_lit("-fsanitize=address");
			} else {
				build_context.extra_linker_flags = concatenate_strings(permanent_allocator(), build_context.extra_linker_flags, str_lit(" -fsanitize=address"));
			}
			break;
		}
	}
	if (build_context.sanitizer_flags & SanitizerFlag_Memory) {
		switch (build_context.metrics.os) {
		case TargetOs_linux:
		case TargetOs_freebsd:
			if (!build_context.extra_linker_flags.text) {
				build_context.extra_linker_flags = str_lit("-fsanitize=memory");
			} else {
				build_context.extra_linker_flags = concatenate_strings(permanent_allocator(), build_context.extra_linker_flags, str_lit(" -fsanitize=memory"));
			}
			break;
		}
	}
	if (build_context.sanitizer_flags & SanitizerFlag_Thread) {
		switch (build_context.metrics.os) {
		case TargetOs_darwin:
		case TargetOs_linux:
		case TargetOs_freebsd:
			if (!build_context.extra_linker_flags.text) {
				build_context.extra_linker_flags = str_lit("-fsanitize=thread");
			} else {
				build_context.extra_linker_flags = concatenate_strings(permanent_allocator(), build_context.extra_linker_flags, str_lit(" -fsanitize=thread"));
			}
			break;
		}
	}

	array_sort(gen->foreign_libraries, foreign_library_cmp);

	return true;
}
