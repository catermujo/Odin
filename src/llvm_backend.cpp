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
#if defined(GB_SYSTEM_WINDOWS)
#include "llvm_backend_coff.cpp"
#include "llvm_backend_pe.cpp"
#endif
#include "llvm_backend_cache.cpp"
#include "llvm_backend_profile.cpp"
#include "llvm_backend_overlay.cpp"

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
	if (other_module == nullptr || other_module->cached) {
		return;
	}
	char const *cname = alloc_cstring(permanent_allocator(), name);
	mpsc_enqueue(&other_module->gen->entities_to_correct_linkage, lbEntityCorrection{other_module, e, cname});
}

gb_internal void lb_correct_entity_linkage(lbGenerator *gen) {
	for (lbEntityCorrection ec = {}; mpsc_dequeue(&gen->entities_to_correct_linkage, &ec); /**/) {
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

gb_internal String lb_objc_method_encoding(ObjcMethodData const &md) {
	auto &proc = md.proc_entity->type->Proc;
	GB_ASSERT(proc.result_count <= 1);

	String encoding = str_lit("v");
	if (proc.result_count != 0) {
		encoding = lb_get_objc_type_encoding(proc.results->Tuple.variables[0]->type);
	}

	String receiver = md.ac.objc_is_class_method ? str_lit("#:") : str_lit("@:");
	encoding = concatenate_strings(temporary_allocator(), encoding, receiver);

	for (isize i = md.ac.objc_is_class_method ? 0 : 1;
	     i < proc.param_count; i++) {
		String param = lb_get_objc_type_encoding(proc.params->Tuple.variables[i]->type);
		encoding = concatenate_strings(temporary_allocator(), encoding, param);
	}

	return encoding;
}

struct lbObjCGlobalClass {
	lbObjCGlobal g;
	union {
		lbValue      class_value;    // Local registered class value
		lbAddr       class_global;   // Global class pointer. Placeholder for class implementations which are registered in order of definition.
	};
};

gb_internal lbAddr lb_objc_global_addr(lbModule *m, lbObjCGlobal const &g) {
	if (lbValue *found = string_map_get(&m->members, g.global_name)) {
		return lb_addr(*found);
	}

	// A different module requested the global. Define it here in the startup module.
	LLVMTypeRef t = lb_type(m, g.type);
	lbValue v = {};
	v.value = LLVMAddGlobal(m->mod, t, g.global_name);
	v.type = alloc_type_pointer(g.type);
	LLVMSetInitializer(v.value, LLVMConstNull(t));
	return lb_addr(v);
}

gb_internal void lb_register_objc_class(
	lbProcedure *p,
	StringSet &handled,
	Array<lbValue> &args,
	Array<lbObjCGlobalClass> &class_impls,
	StringMap<lbObjCGlobalClass> &class_map,
	lbObjCGlobalClass &cls
) {
	auto const &g = cls.g;
	if (string_set_update(&handled, g.name)) {
		return;
	}

	lbModule *m = p->module;
	lbAddr addr = lb_objc_global_addr(m, g);
	if (g.class_impl_type == nullptr) {
		args.count = 1;
		args[0] = lb_const_value(m, t_cstring, exact_value_string(g.name));
		cls.class_value = lb_emit_runtime_call(p, "objc_lookUpClass", args);
		lb_addr_store(p, addr, cls.class_value);
		return;
	}

	// Superclasses must be registered before their subclasses.
	Type *superclass = g.class_impl_type->Named.type_name->TypeName.objc_superclass;
	if (superclass != nullptr) {
		auto &parent = string_map_must_get(&class_map, superclass->Named.type_name->TypeName.objc_class_name);
		lb_register_objc_class(p, handled, args, class_impls, class_map, parent);
	}

	cls.class_global = addr;
	array_add(&class_impls, cls);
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

gb_internal Array<lbObjCGlobal> lb_collect_objc_globals(MPSCQueue<lbObjCGlobal> *queue) {
	auto globals = array_make<lbObjCGlobal>(temporary_allocator(), 0, queue->count);
	for (lbObjCGlobal g = {}; mpsc_dequeue(queue, &g); /**/) {
		array_add(&globals, g);
	}
	array_sort(globals, objc_global_cmp);

	isize count = 0;
	for (auto const &g : globals) {
		if (count == 0 || globals[count-1].name != g.name) {
			globals[count++] = g;
		}
	}
	globals.count = count;
	return globals;
}

gb_internal GB_COMPARE_PROC(objc_class_type_cmp) {
	Type *x = *cast(Type **)a;
	Type *y = *cast(Type **)b;
	return entity_source_order_cmp(x->Named.type_name, y->Named.type_name);
}

gb_internal void lb_fp_objc_startup(CheckerInfo *info, Fingerprint *h) {
	FingerprintContext c = {};
	c.info = info;

	map_init(&c.compounds);
	defer (map_destroy(&c.compounds));

	for (Entity *e : info->objc_class_implementations) {
		auto &tn = e->TypeName;
		fp_add(h, fp_interface(&c, e));
		fp_add(h, fp_interface(&c, tn.objc_context_provider));
		if (tn.objc_ivar != nullptr) {
			fp_add(h, type_size_of(tn.objc_ivar));
			fp_add(h, type_align_of(tn.objc_ivar));
		}

		auto *methods = map_get(&info->objc_method_implementations, e->type);
		if (methods == nullptr) {
			continue;
		}
		for (auto const &md : *methods) {
			fp_add(h, fp_interface(&c, md.proc_entity));
			fp_add(h, md.ac.objc_name);
			fp_add(h, lb_objc_method_encoding(md));
		}
	}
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
	for (Entity *e : gen->info->objc_class_implementations) {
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
		lb_register_objc_class(p, handled, args, class_impls, global_class_map, kv.value);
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

	// Class and selector names occupy separate namespaces.
	for (auto const &g : lb_collect_objc_globals(&gen->objc_selectors)) {
		lbAddr addr = lb_objc_global_addr(m, g);
		args.count = 1;
		args[0] = lb_const_value(m, t_cstring, exact_value_string(g.name));
		lb_addr_store(p, addr, lb_emit_runtime_call(p, "sel_registerName", args));
	}

	// Emit method wrapper implementations and registration
	auto wrapper_args     = array_make<Type *>(temporary_allocator(), 2, 8);
	auto get_context_args = array_make<lbValue>(temporary_allocator(), 1);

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

			// Class and instance methods can have the same name.
			String kind = md.ac.objc_is_class_method ? str_lit("::+") : str_lit("::-");
			String proc_name = concatenate4_strings(permanent_allocator(), str_lit("__$objc_method::"), g.name, kind, md.ac.objc_name);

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

			String method_encoding = lb_objc_method_encoding(md);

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

	// A method wrapper can be the first user of an ivar through its context provider.
	for (auto const &g : lb_collect_objc_globals(&gen->objc_ivars)) {
		lbAddr ivar_addr = lb_objc_global_addr(m, g);
		lbValue class_value = string_map_must_get(&global_class_map, g.name).class_value;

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
			Entity *e = g.class_impl_type->Named.type_name;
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
		lbValue init = {};
		if (!is_type_any(e->type)) {
			lbConstContext cc = {false, e->Variable.is_rodata, entity_variable_cold(e)->link_section};
			lbValue const_init = {};
			if (lb_try_build_const_global_expr(m, e->type, init_expr, cc, &const_init) &&
			    const_init.value != nullptr && lb_is_const_or_global(const_init)) {
				if (!var.is_initialized) {
					if (is_type_proc(const_init.type) && !is_type_closure(const_init.type)) {
						const_init.value = LLVMConstPointerCast(const_init.value, lb_type(p->module, const_init.type));
					}
					LLVMSetInitializer(var.var.value, const_init.value);
					var.is_initialized = true;
					if (e->Variable.is_rodata) {
						LLVMSetGlobalConstant(var.var.value, true);
					}
					return true;
				}
			}
		}
		init = lb_build_expr(p, init_expr);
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
					m->curr_global = var;
					lbValue init = lb_const_value(m, e->type, v, tav.type, cc, decl->init_expr);
					m->curr_global = nullptr;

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
				String link_name = lb_value_name(g.value);
				name = gb_string_append_length(name, link_name.text, link_name.len);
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
		m->curr_global = var;
		lb_init_global_var(m, p, var->decl->entity, var->decl->init_expr, *var);
		m->curr_global = nullptr;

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
		String first = lb_get_entity_name(m, var->decl->entity);
		String name = concatenate_strings(permanent_allocator(), str_lit(LB_STARTUP_RUNTIME_PROC_NAME "$"), first);

		if (m->cached) {
			// Startup still declares and calls this run in its original position.
			p = permanent_alloc_item<lbProcedure>();
			p->name   = name;
			p->module = m;
			p->type   = alloc_type_proc(nullptr, nullptr, 0, nullptr, 0, false, ProcCC_Odin);
		} else {
			p = lb_create_startup_procedure(m, name);
			array_init(&p->global_variables, heap_allocator());
			p->generate_body = lb_global_init_procedure_generate_body;
			string_map_set(&m->gen_procs, p->name, p);
			mpsc_enqueue(&m->procedures_to_generate, p);
		}
		array_add(&gen->global_init_procedures, p);
	}
	if (!m->cached) {
		array_add(&p->global_variables, var);
	}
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

	// NOTE(bill): The `@(fini)` procedures run at most once.
	// A return from `main`, `runtime.exit`, and a manual `runtime._cleanup_runtime` call can all reach here.
	LLVMTypeRef done_type = LLVMInt8TypeInContext(main_module->ctx);
	LLVMValueRef done = LLVMAddGlobal(main_module->mod, done_type, "__$cleanup_runtime_done");
	LLVMSetInitializer(done, LLVMConstNull(done_type));
	LLVMSetLinkage(done, LLVMInternalLinkage);

	LLVMValueRef was_done = LLVMBuildAtomicRMW(p->builder, LLVMAtomicRMWBinOpXchg, done, LLVMConstInt(done_type, 1, false), LLVMAtomicOrderingSequentiallyConsistent, false);

	lbBlock *run_block  = lb_create_block(p, "cleanup.run");
	lbBlock *done_block = lb_create_block(p, "cleanup.done");
	lb_emit_if(p, {LLVMBuildIsNull(p->builder, was_done, ""), t_llvm_bool}, run_block, done_block);

	lb_start_block(p, run_block);

	CheckerInfo *info = main_module->gen->info;

	for (Entity *e : info->fini_procedures) {
		lbValue value = lb_find_procedure_value_from_entity(main_module, e);
		lb_emit_call(p, value, {}, ProcInlining_none, ProcTailing_none);
	}

	lb_emit_jump(p, done_block);
	lb_start_block(p, done_block);

	lb_end_procedure_body(p);

	lb_verify_function(main_module, p);
	return p;
}


gb_internal WORKER_TASK_PROC(lb_generate_procedures_and_types_per_module) {
	lbModule *m = cast(lbModule *)data;
	for (Entity *e : m->global_types_to_create) {
		(void)lb_get_entity_name(m, e);
		(void)lb_type(m, e->type);
	}

	for (Entity *e : m->global_procedures_to_create) {
		(void)lb_get_entity_name(m, e);
		mpsc_enqueue(&m->procedures_to_generate, lb_create_procedure(m, e));
	}
	return 0;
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
	if (cmp != 0) {
		return cmp;
	}
	// Instances share their declaration's token. Nested helpers can also
	// share a type when only the enclosing specialization differs.
	cmp = lb_entity_type_cmp(x, y);
	if (cmp != 0 || x->kind != Entity_Procedure || (x->scope->flags & ScopeFlag_File) != 0) {
		return cmp;
	}

	TEMPORARY_ALLOCATOR_GUARD();
	gbString a_name = string_canonical_entity_name(temporary_allocator(), x);
	gbString b_name = string_canonical_entity_name(temporary_allocator(), y);
	return string_compare(make_string_c(a_name), make_string_c(b_name));
}

gb_internal Array<lbModule *> lb_modules_by_cost(lbGenerator *gen);

gb_internal void lb_create_global_procedures_and_types(lbGenerator *gen, CheckerInfo *info, bool do_threading) {
	for (Entity *e : info->entities) {
		String  name  = e->token.string;
		Scope * scope = e->scope;

		if ((scope->flags & ScopeFlag_File) == 0) {
			if (e->kind != Entity_Procedure || (e->flags & EntityFlag_PolyConstArg) == 0) {
				continue;
			}
		} else {
			GB_ASSERT(scope->parent->flags & ScopeFlag_Pkg);
		}

		switch (e->kind) {
		case Entity_Variable:
			// NOTE(bill): Handled above as it requires a specific load order
			continue;
		case Entity_ProcGroup:
			continue;

		case Entity_TypeName:
		case Entity_Procedure:
			break;
		case Entity_Constant:
			if (build_context.ODIN_DEBUG) {
				lb_add_debug_info_for_global_constant_from_entity(gen, e);
			}
			break;
		}

		bool polymorphic_struct = false;
		if (e->type != nullptr && e->kind == Entity_TypeName) {
			Type *bt = base_type(e->type);
			if (bt->kind == Type_Struct) {
				polymorphic_struct = is_type_polymorphic(bt);
			}
		}

		if (!polymorphic_struct && e->min_dep_count.load(std::memory_order_relaxed) == 0) {
			// NOTE(bill): Nothing depends upon it so doesn't need to be built
			continue;
		}

		// if (!polymorphic_struct && !ptr_set_exists(min_dep_set, e)) {
		// 	// NOTE(bill): Nothing depends upon it so doesn't need to be built
		// 	continue;
		// }

		Entity *codegen_entity = e;
		if (e->kind == Entity_Procedure) {
			codegen_entity = strip_entity_wrapping(e);
			if (codegen_entity == nullptr) {
				continue;
			}
		}

		lbModule *m = &gen->default_module;
		if (USE_SEPARATE_MODULES) {
			m = lb_module_of_entity(gen, codegen_entity);
		}
		GB_ASSERT(m != nullptr);
		if (m->cached) {
			continue;
		}

		if (e->kind == Entity_Procedure) {
			if (e->Procedure.is_foreign && e->Procedure.is_objc_impl_or_import) {
				// Track usage of Objective-C frameworks when an imported Objective-C method is used.
				lb_add_foreign_library_path(m, entity_procedure_cold(e)->foreign_library);

				// Do not generate declarations for foreign Objective-C methods. These are called indirectly through the Objective-C runtime.
				continue;
			}

			array_add(&m->global_procedures_to_create, codegen_entity);
		} else if (e->kind == Entity_TypeName) {
			array_add(&m->global_types_to_create, e);
		}
	}

	for (lbModule *m : gen->active_modules) {
		array_sort(m->global_types_to_create, llvm_global_entity_cmp);
		array_sort(m->global_procedures_to_create, llvm_global_entity_cmp);
		m->estimated_cost = m->global_types_to_create.count + m->global_procedures_to_create.count;
	}

	gen->modules_in_parallel = true;
	if (do_threading) {
		for (lbModule *m : lb_modules_by_cost(gen)) {
			thread_pool_add_task(lb_generate_procedures_and_types_per_module, m);
		}
	} else {
		for (lbModule *m : gen->active_modules) {
			lb_generate_procedures_and_types_per_module(m);
		}

	}

	thread_pool_wait();
}

gb_internal void lb_generate_procedure(lbModule *m, lbProcedure *p);


gb_internal bool lb_is_module_empty(lbModule *m) {
	// A timestamp used only in a file-scope when still has a debugger
	// constant, even if this module has no globals or procedure bodies.
	if (build_context.ODIN_DEBUG && m == m->gen->volatile_module) {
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

gb_internal LLVMTargetMachineRef lb_ensure_target_machine(lbModule *m);

gb_internal bool lb_write_lto_bitcode(lbModule *m) {
	char const *path = cast(char const *)m->object_path.text;
	lb_add_lto_target_attributes(m);
	if (!lb_lto_bitcode_has_summary()) {
		return LLVMWriteBitcodeToFile(m->mod, path) == 0;
	}

	LLVMPassBuilderOptionsRef pb_options = LLVMCreatePassBuilderOptions();
	defer (LLVMDisposePassBuilderOptions(pb_options));
	LLVMErrorRef llvm_err = LLVMRunPasses(m->mod, "embed-bitcode<thinlto;emit-summary>", lb_ensure_target_machine(m), pb_options);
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

gb_internal LLVMTargetMachineRef lb_ensure_target_machine(lbModule *m);
gb_internal bool lb_object_is_intermediate(void);

gb_internal bool lb_can_emit_directly_to_cache(lbGenerator *gen) {
	return gen != nullptr &&
	       gen->cache != nullptr &&
	       build_context.lto_kind == LTO_None &&
	       build_context.fingerprint_mode == Fingerprint_ReuseObjects &&
	       build_context.overlay_mode == OverlayMode_Disabled &&
	       lb_object_is_intermediate();
}

gb_internal bool lb_emit_llvm_memory_buffer(lbModule *m, LLVMMemoryBufferRef *out_buf) {
	char *error = nullptr;
	LLVMTargetMachineRef tm = lb_ensure_target_machine(m);
	if (LLVMTargetMachineEmitToMemoryBuffer(tm, m->mod, LLVMObjectFile, &error, out_buf)) {
		gb_printf_err("LLVM Error: %s\n", error);
		LLVMDisposeMessage(error);
		return false;
	}
	return true;
}

gb_internal bool lb_emit_llvm_file(lbModule *m) {
	LLVMCodeGenFileType kind = build_context.build_mode == BuildMode_Assembly ? LLVMAssemblyFile : LLVMObjectFile;

	char *error = nullptr;
	LLVMTargetMachineRef tm = lb_ensure_target_machine(m);
	if (LLVMTargetMachineEmitToFile(tm, m->mod, cast(char *)m->object_path.text, kind, &error)) {
		gb_printf_err("LLVM Error: %s\n", error);
		LLVMDisposeMessage(error);
		return false;
	}

	return true;
}

gb_internal bool lb_emit_to_file(lbModule *m) {
	bool ok = false;
	if (build_context.lto_kind != LTO_None) {
		ok = lb_write_lto_bitcode(m);
		if (!ok) {
			gb_printf_err("Failed to write bitcode file: %.*s\n", LIT(m->object_path));
		}
	} else if (m->gen->cache != nullptr) {
		ok = lb_emit_cached_object(m);
	} else if (build_context.fingerprint_mode == Fingerprint_Diagnostics) {
		ok = lb_emit_diagnostic_object(m);
	} else {
		ok = lb_emit_llvm_file(m);
	}

	if (ok) {
		debugf("Generated File: %.*s\n", LIT(m->object_path));
	}

	return ok;
}

struct lbLLVMEmitWorker {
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
	if (m == nullptr || build_context.overlay_mode >= OverlayMode_VerifyObjects) {
		return;
	}
	if (m->target_machine != nullptr) {
		LLVMDisposeTargetMachine(m->target_machine);
		m->target_machine = nullptr;
	}
	if (m->mod != nullptr) {
		LLVMDisposeModule(m->mod);
		m->mod = nullptr;
	}
	if (m->ctx != nullptr) {
		LLVMContextDispose(m->ctx);
		m->ctx = nullptr;
	}
}
gb_internal WORKER_TASK_PROC(lb_llvm_emit_worker_proc) {
	GB_ASSERT(MULTITHREAD_OBJECT_GENERATION);

	auto wd = cast(lbLLVMEmitWorker *)data;
	u64 start = wd->profile_enabled ? time_stamp_time_now() : 0;
	if (!lb_emit_to_file(wd->m)) {
		lb_record_worker_failure();
		return 1;
	}
	lb_dispose_module_llvm_resources(wd->m);
	if (wd->profile_enabled) {
		wd->profile_ticks = time_stamp_time_now()-start;
	}
	return 0;
}


gb_internal void lb_llvm_function_pass_per_function_internal(lbModule *module, lbProcedure *p, lbFunctionPassManagerKind pass_manager_kind = lbFunctionPassManager_default) {
	LLVMPassManagerRef pass_manager = module->function_pass_managers[pass_manager_kind];
	lb_run_function_pass_manager(pass_manager, p, pass_manager_kind);
}

gb_internal i64 lb_module_cost(lbModule *m);

gb_internal WORKER_TASK_PROC(lb_llvm_function_pass_per_module) {
	lbModule *m = cast(lbModule *)data;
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
	for (lbModule *m : gen->active_modules) {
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
	u64 start = wd->profile_enabled ? time_stamp_time_now() : 0;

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
#if LLVM_VERSION_MAJOR >= 21
			array_add(&sanitizers, "asan<use-after-scope>");
#else
			array_add(&sanitizers, "asan");
#endif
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
		if (wd->m->load_file == nullptr) {
			wd->m->estimated_cost = wd->instruction_count + wd->basic_block_count + wd->global_count;
		}
	} else if (wd->m->load_file == nullptr) {
		wd->m->estimated_cost = lb_module_cost(wd->m);
	}
	if (wd->m == &wd->m->gen->default_module && wd->m->estimated_cost > 0) {
		// default_module carries startup/main relocation tables whose ObjGen cost is heavier per IR op.
		wd->m->estimated_cost *= 4;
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

// NOTE(bill): a total order of the modules which never looks at timing or an address.
gb_internal int lb_module_cmp(lbModule *x, lbModule *y) {
	if (x == y) {
		return 0;
	}
	int cmp = gb_strcmp(x->module_name, y->module_name);
	if (cmp == 0 && x->load_file != nullptr && y->load_file != nullptr) {
		// Resolve path hash collisions in the same order on every build.
		return string_compare(x->load_file->path, y->load_file->path);
	}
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

gb_internal Array<lbModule *> lb_modules_by_cost(lbGenerator *gen) {
	auto modules = array_clone(temporary_allocator(), gen->active_modules);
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

gb_internal i64 lb_module_cost(lbModule *m) {
	if (m->load_file != nullptr) {
		return m->load_file->data.len;
	}
	i64 cost = 0;
	for (LLVMValueRef f = LLVMGetFirstFunction(m->mod); f != nullptr; f = LLVMGetNextFunction(f)) {
		for (LLVMBasicBlockRef b = LLVMGetFirstBasicBlock(f); b != nullptr; b = LLVMGetNextBasicBlock(b)) {
			cost += 1;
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
	type_observer = m->type_observer;
	defer (type_observer = nullptr);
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
		for (lbModule *m : gen->active_modules) {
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
		for (lbModule *m : gen->active_modules) {
			lb_generate_procedures_worker_proc(m);
		}
	}

	lb_exit_if_worker_failed();
}

gb_internal WORKER_TASK_PROC(lb_generate_queued_procedures_worker_proc) {
	lbModule *m = cast(lbModule *)data;
	type_observer = m->type_observer;
	defer (type_observer = nullptr);
	for (;;) {
		for (lbProcedure *p = nullptr; mpsc_dequeue(&m->procedures_to_generate, &p); /**/) {
			lb_generate_procedure(m, p);
		}
		if (m->loop_imports.count == 0) {
			break;
		}
		lb_import_loop_bodies(m);
	}
	return 0;
}

gb_internal void lb_generate_queued_procedures(lbGenerator *gen, bool do_threading) {
	for (lbModule *m : gen->active_modules) {
		if (do_threading) {
			thread_pool_add_task(lb_generate_queued_procedures_worker_proc, m);
		} else {
			lb_generate_queued_procedures_worker_proc(m);
		}
	}
	thread_pool_wait();

	for (lbModule *m : gen->active_modules) {
		GB_ASSERT(m->procedures_to_generate.count == 0);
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
	for (lbModule *m : gen->active_modules) {
		if (m->cached || m->overlay_source != nullptr) {
			continue;
		}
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

	for (lbModule *m : gen->active_modules) {
		if (m->cached || m->overlay_source != nullptr) {
			continue;
		}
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
		for (lbModule *m : gen->active_modules) {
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
	ptr_set_destroy(&p->bce_verified_exprs); gb_zero_item(&p->bce_verified_exprs);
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

	for (lbModule *m : gen->active_modules) {
		if (m->cached || m->overlay_source != nullptr) {
			continue;
		}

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
		if (build_context.fingerprint_mode != Fingerprint_VerifyObjects) {
			map_destroy(&m->values);                            gb_zero_item(&m->values);
		}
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

	// Free raw #load(...) file bytes now that all LLVM IR constants are emitted,
	// unless the first incremental pass has cached modules that may still trigger a full retry.
	bool may_retry = build_uses_object_cache() &&
	                 gen->previous == nullptr &&
	                 gen->active_modules.count < gen->all_modules.count;
	bool keep_frontend_bytes = build_context.show_import_graph ||
	                           build_context.build_diagnostics ||
	                           may_retry;
	if (gen->info != nullptr && !keep_frontend_bytes) {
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

	// Keep AST arenas for post-codegen flags that inspect AST nodes directly,
	// and during the first incremental pass when cached modules may trigger a full retry.
	bool keep_ast = build_context.show_import_graph ||
	                build_context.build_diagnostics ||
	                build_context.show_more_timings ||
	                may_retry;
	if (!keep_ast) {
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
		for (lbModule *m : gen->active_modules) {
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
	lbModule *m = &gen->default_module;
	for (Entity *e : gen->info->required_foreign_imports_through_force) {
		lb_add_foreign_library_path(m, e);
	}
	if (gen->active_modules.count == gen->all_modules.count) {
		return;
	}
	for (Entity *e : gen->info->entities) {
		if (e->min_dep_count.load(std::memory_order_relaxed) == 0) {
			continue;
		}
		if (e->kind == Entity_Procedure && e->Procedure.is_foreign) {
			lb_add_foreign_library_path(m, entity_procedure_cold(e)->foreign_library);
		} else if (e->kind == Entity_Variable && e->Variable.is_foreign) {
			lb_add_foreign_library_path(m, entity_variable_cold(e)->foreign_library);
		}
	}
}

// NOTE(bill): -minimum-glibc-version pins each glibc reference of a module to the newest version at or below the floor,
// with `.symver name, name@GLIBC_<version>` in the module's asm. Unpinned, the linker binds a reference to the newest
// version of the build host's glibc. This runs after the passes, which may have added declarations of their own.
//
//   * A module pins the glibc names it declares, and the ones that are no declarations: the calls LLVM makes by itself
//     when it lowers instructions (`glibc_libcalls`), and `__libc_start_main`, which Odin's own `_start` calls.
//     Pinning more is no use: under LTO every name with a `.symver` is kept by the link, which can pull a member
//     out of an archive
//   * A name the program defines is never pinned, as `.symver` on a defined name defines `name@VERSION`,
//     and neither is a name bound to a library that is not glibc
//   * Always `@` and never `@@`, which is an error on an undefined name
//
// Below a 2.33 floor, it also hides base:runtime's stand-ins for what `libc_nonshared.a` held (`glibc_stat_wrappers`).
gb_internal void lb_add_glibc_symbol_versions(lbGenerator *gen) {
	u32 floor = build_context.minimum_glibc_version;

	// The glibc names the program defines itself, or binds to another library
	StringSet not_glibc = {};
	string_set_init(&not_glibc, 64);
	defer (string_set_destroy(&not_glibc));
	for (u64 index : gen->glibc_other_bindings) {
		string_set_add(&not_glibc, glibc_symbols[cast(isize)index].name);
	}
	for (lbModule *m : gen->all_modules) {
		if (m->cached) {
			for (u64 index : m->fingerprint->current.deps[lbCache_GlibcDefinitions]) {
				string_set_add(&not_glibc, glibc_symbols[cast(isize)index].name);
			}
			continue;
		}

		auto exclude = [&](LLVMValueRef v) {
			String name = lb_value_name(v);
			auto versions = glibc_symbol_versions(name);
			if (versions.count != 0) {
				string_set_add(&not_glibc, name);
				if (gen->cache != nullptr) {
					auto &defs = m->fingerprint->current.deps[lbCache_GlibcDefinitions];
					array_add(&defs, cast(u64)(versions.data - glibc_symbols.data));
				}
			}
		};
		LLVMModuleRef mod = m->mod;
		for (LLVMValueRef v = LLVMGetFirstFunction(mod); v != nullptr; v = LLVMGetNextFunction(v)) {
			if (!LLVMIsDeclaration(v)) {
				exclude(v);
			}
		}
		for (LLVMValueRef v = LLVMGetFirstGlobal(mod); v != nullptr; v = LLVMGetNextGlobal(v)) {
			if (!LLVMIsDeclaration(v)) {
				exclude(v);
			}
		}
		for (LLVMValueRef v = LLVMGetFirstGlobalAlias(mod); v != nullptr; v = LLVMGetNextGlobalAlias(v)) {
			exclude(v);
		}
		for (char const *name : glibc_stat_wrappers) {
			LLVMValueRef v = LLVMGetNamedFunction(mod, name);
			if (floor < 23300 && v != nullptr && !LLVMIsDeclaration(v)) {
				LLVMSetVisibility(v, LLVMHiddenVisibility);
			}
		}
	}

	// A changed definition can affect even an implicit libcall in an otherwise
	// unchanged module. Retry before emitting any objects.
	if (gen->cache != nullptr && lb_cache_union_changed(gen, lbCache_GlibcDefinitions)) {
		for (lbModule *m : gen->all_modules) {
			lb_cache_invalidate(m);
		}
		if (gen->retry) {
			return;
		}
	}

	for (lbModule *m : gen->active_modules) {
		if (lb_is_module_empty(m)) {
			continue;
		}

		StringSet pinned = {};
		string_set_init(&pinned, 64);
		defer (string_set_destroy(&pinned));

		gbString s = gb_string_make(heap_allocator(), "");
		defer (gb_string_free(s));

		auto pin = [&](String name) {
			if (string_set_exists(&not_glibc, name) || string_set_update(&pinned, name)) {
				return;
			}
			GlibcSymbol const *symbol = glibc_symbol_pin(glibc_symbol_versions(name));
			if (symbol != nullptr) {
				String v = glibc_version_to_string(symbol->version);
				s = gb_string_append_fmt(s, ".symver %.*s, %.*s@GLIBC_%.*s\n", LIT(name), LIT(name), LIT(v));
			}
		};

		if (m == &gen->default_module && glibc_has_own_start() && !build_context.chain_loader) {
			pin(str_lit("__libc_start_main")); // -chain-loader's `_start` reaches it through the stub
		}
		for (LLVMValueRef v = LLVMGetFirstFunction(m->mod); v != nullptr; v = LLVMGetNextFunction(v)) {
			if (LLVMIsDeclaration(v) && LLVMGetIntrinsicID(v) == 0) {
				pin(lb_value_name(v));
			}
		}
		for (LLVMValueRef v = LLVMGetFirstGlobal(m->mod); v != nullptr; v = LLVMGetNextGlobal(v)) {
			if (LLVMIsDeclaration(v)) {
				pin(lb_value_name(v));
			}
		}
		for (char const *name : glibc_libcalls) {
			pin(make_string_c(name));
		}

		if (gb_string_length(s) != 0) {
			LLVMAppendModuleInlineAsm(m->mod, s, gb_string_length(s));
		}
	}
}

gb_internal bool lb_llvm_object_generation(lbGenerator *gen, bool do_threading) {
	isize count = 0;
	TEMPORARY_ALLOCATOR_GUARD();

	bool direct_to_cache = lb_can_emit_directly_to_cache(gen);
	auto const &modules = gen->active_modules;
	for (lbModule *m : modules) {
		if (!lb_is_module_empty(m)) {
			m->is_non_empty = true;
			if (!direct_to_cache) {
				m->object_path = lb_filepath_obj_for_module(m);
			}
			count++;
		}
	}

	gbString label = gb_string_make(permanent_allocator(), "LLVM Object Generation");
	if (count > 1) {
		label = gb_string_append_fmt(label, " (%td used modules)", count);
	}
	TIME_SECTION_WITH_LEN(label, gb_string_length(label));

	if (do_threading) {
		bool profile_enabled = lb_llvm_profile_enabled();
		Array<lbLLVMEmitWorker *> profile_workers = {};
		if (profile_enabled) {
			array_init(&profile_workers, heap_allocator());
		}
		defer (array_free(&profile_workers));
		for (lbModule *m : lb_modules_by_cost(gen)) {
			if (!m->is_non_empty) {
				lb_dispose_module_llvm_resources(m);
				continue;
			}
			auto *wd = permanent_alloc_item<lbLLVMEmitWorker>();
			wd->filepath_obj = m->object_path.len != 0 ? m->object_path : m->file_stem;
			wd->m = m;
			wd->profile_enabled = profile_enabled;
			if (profile_enabled) {
				array_add(&profile_workers, wd);
			}
			thread_pool_add_task(lb_llvm_emit_worker_proc, wd);
		}

		thread_pool_wait(&global_thread_pool);
		lb_exit_if_worker_failed();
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

			String   short_name   = remove_directory_from_path(m->object_path.len != 0 ? m->object_path : m->file_stem);
			gbString section_name = gb_string_make(permanent_allocator(), "LLVM Generate Object: ");
			section_name = gb_string_append_length(section_name, short_name.text, short_name.len);
			TIME_SECTION_WITH_LEN(section_name, gb_string_length(section_name));

			if (!lb_emit_to_file(m)) {
				exit_with_errors();
				return false;
			}
			lb_dispose_module_llvm_resources(m);
		}
	}

	// Link directly from the cache unless the user requested object output.
	for (lbModule *m : gen->all_modules) {
		if (m->object_path.len == 0) {
			continue;
		}
		if (m->cached && !lb_object_is_intermediate()) {
			TEMPORARY_ALLOCATOR_GUARD();
			String object = cache_read_file(m->object_path);
			m->object_path = lb_filepath_obj_for_module(m);
			if (object.len == 0 || !file_write_parts(cast(char const *)m->object_path.text, &object, 1)) {
				gb_printf_err("Cannot restore object '%.*s'\n", LIT(m->object_path));
				return false;
			}
		}
		if (build_context.overlay_mode == OverlayMode_Reuse) {
			String patch = m->fingerprint->profile->overlay.patch_path;
			if (patch.len != 0) {
				array_add(&gen->output_object_paths, patch);
			}
		}
		array_add(&gen->output_object_paths, m->object_path);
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
			// NOTE(bill): Unlike `runtime.exit`, a return does not run the `@(fini)` procedures.
			lbValue cleanup_runtime_value = {cleanup_runtime->value, cleanup_runtime->type};
			lb_emit_call(p, cleanup_runtime_value, {}, ProcInlining_none, ProcTailing_none);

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

gb_internal lbProcedure *lb_generate_no_alias_split(lbModule *m, lbProcedure *p, unsigned data_count) {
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
	return h;
}

gb_internal void lb_generate_procedure(lbModule *m, lbProcedure *p) {
	MUTEX_GUARD(&m->procedure_mutex);
	if (p->is_done.load(std::memory_order_relaxed)) {
		return;
	}

	TEMPORARY_ALLOCATOR_GUARD();

	if (p->body != nullptr) { // Build Procedure
		m->curr_procedure = p;
		// Each copy of a $ argument's body depends on its resolved bindings
		// and source positions, even in a different specialization's module.
		if (build_uses_object_cache() && p->entity != nullptr && p->entity->Procedure.is_anonymous) {
			DeclFingerprint *fp = p->entity->decl_info->fingerprint;
			if (fp != nullptr && (fp->flags & DeclFingerprint_ConstantProcLiteral) != 0) {
				lb_cache_input(m, fp->locations);
			}
		}

		lbProcedureProfile *profile = collect_procedure_profiles() ? m->fingerprint->profile : nullptr;

		isize first = profile != nullptr ? profile->rtti.count : 0;
		u64 start = profile != nullptr ? time_stamp_time_now() : 0;

		LLVMValueRef last = use_overlay_cache() ? LLVMGetLastGlobal(m->mod) : nullptr;
		lbProcedure *helper = nullptr;
		if (p->entity != nullptr && (p->entity->flags & EntityFlag_Disabled) != 0) {
			// Disabled procedures skip body checking; emit a no-op stub when their value is taken.
			lb_begin_procedure_body(p);
			lb_end_procedure_body(p);
		} else {
			unsigned data_count = lb_no_alias_split_count(p);
			if (data_count != 0) {
				helper = lb_generate_no_alias_split(m, p, data_count);
			} else {
				lb_begin_procedure_body(p);
				lb_emit_wasm_export_startup(m, p);
				lb_build_stmt(p, p->body);
				lb_end_procedure_body(p);
			}
		}

		if (profile != nullptr) {
			lbProcedureSample sample = {p, helper, time_stamp_time_now()-start, first, profile->rtti.count};
			array_add(&profile->bodies, sample);
			#if defined(GB_SYSTEM_WINDOWS)
				if (use_overlay_cache()) {
					lb_overlay_record_storage(m, p, last);
				}
			#endif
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


gb_internal WORKER_TASK_PROC(lb_generate_overlay_procedures) {
	lbModule *m = cast(lbModule *)data;
	auto &plan = m->overlay_source->fingerprint->profile->overlay;

	for (auto const &entry : plan.procedures) {
		auto const &p = entry.value;
		if (p.owner == 0 && p.decision != lbOverlay_Keep) {
			array_add(&m->global_procedures_to_create, p.entity);
		}
	}
	array_sort(m->global_procedures_to_create, llvm_global_entity_cmp);
	for (Entity *e : m->global_procedures_to_create) {
		mpsc_enqueue(&m->procedures_to_generate, lb_create_procedure(m, e));
	}
	return lb_generate_queued_procedures_worker_proc(m);
}

gb_internal void lb_init_ir_modules(lbGenerator *gen, bool do_threading, String llvm_cpu, gbString llvm_features) {
	auto const &modules = gen->active_modules;
	for (lbModule *m : modules) {
		if (do_threading) {
			thread_pool_add_task(lb_init_module_context, m);
		} else {
			lb_init_module_context(m);
		}
	}
	thread_pool_wait();
	for (lbModule *m : modules) {
		map_set(&gen->modules_through_ctx, m->ctx, m);
	}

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
	for (lbModule *m : modules) {
		LLVMSetTarget(m->mod, target_triple);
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

	// GB_ASSERT_MSG(LLVMTargetHasAsmBackend(target));

	LLVMCodeGenOptLevel code_gen_level = LLVMCodeGenLevelNone;
	switch (build_context.optimization_level) {
	default:/*fallthrough*/
	case 0: code_gen_level = LLVMCodeGenLevelNone;       break;
	case 1: code_gen_level = LLVMCodeGenLevelLess;       break;
	case 2: code_gen_level = LLVMCodeGenLevelDefault;    break;
	case 3: code_gen_level = LLVMCodeGenLevelAggressive; break;
	}

	// NOTE(bill): Target Machine Creation
	// NOTE(bill, 2021-05-04): Target machines must be unique to each module because they are not thread safe.
	// Create one temporary TargetMachine here solely to compute the shared DataLayout string; each module
	// creates its own TargetMachine lazily on demand in module passes / object emission.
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

	for (lbModule *m : modules) {
		if (m->mod != nullptr) {
			LLVMSetDataLayout(m->mod, gen->data_layout_string);
		}
	}

	for (lbModule *m : modules) {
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
			AstFile *init_file = lb_debug_compile_unit_file(m);
			if (init_file == nullptr) {
				continue;
			}
			LLVMMetadataRef init_file_metadata = lb_get_file_metadata(m, init_file, true);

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
}

gb_internal void lb_run_ir_passes(lbGenerator *gen, bool do_threading) {
	TIME_SECTION("LLVM Verify Procedures");
	lb_verify_generated_procedures(gen, do_threading);

	TIME_SECTION("LLVM Function Pass");
	lb_llvm_function_passes(gen, do_threading);

	TIME_SECTION("LLVM Remove Unused Functions and Globals");
	lb_remove_unused_functions_and_globals(gen);

	if (build_context.overlay_mode == OverlayMode_Disabled) {
		TIME_SECTION("Release Frontend and Codegen Memory");
		lb_release_frontend_and_codegen_memory(gen);
	}

	TIME_SECTION("LLVM Module Pass and Verification");
	lb_llvm_module_passes_and_verification(gen, do_threading);
}

#if defined(GB_SYSTEM_WINDOWS)
gb_internal void lb_generate_independent_overlays(lbGenerator *gen, Array<lbModule *> patches, bool do_threading, String llvm_cpu, gbString llvm_features) {
	auto active = gen->active_modules;
	gen->active_modules = patches;
	defer (gen->active_modules = active);
	lb_init_ir_modules(gen, do_threading, llvm_cpu, llvm_features);
	for (lbModule *patch : patches) {
		thread_pool_add_task(lb_generate_overlay_procedures, patch);
	}
	thread_pool_wait();
	lb_exit_if_worker_failed();

	{
		TEMPORARY_ALLOCATOR_GUARD();
		lbReadOnlyCalls r = {};
		r.gen = gen;
		r.overlay = true;
		defer (map_destroy(&r.calls));
		lb_cache_analyze_calls(&r);
		lb_apply_read_only_calls(gen, r);
	}
	lb_share_copy_slots(gen);
	if (build_context.ODIN_DEBUG) {
		lb_debug_info_complete_types_and_finalize(gen, do_threading);
	}
	lb_run_ir_passes(gen, do_threading);
	for (lbModule *patch : patches) {
		thread_pool_add_task(lb_overlay_emit_patch, patch);
	}
	thread_pool_wait();
	lb_exit_if_worker_failed();
	for (lbModule *patch : patches) {
		map_destroy(&patch->fingerprint->read_only_decisions);
		map_remove(&gen->modules_through_ctx, patch->ctx);
		if (patch->debug_builder != nullptr) {
			LLVMDisposeDIBuilder(patch->debug_builder);
		}
		LLVMDisposeBuilder(patch->const_dummy_builder);
		LLVMDisposeModule(patch->mod);
		if (patch->target_machine != nullptr) {
			LLVMDisposeTargetMachine(patch->target_machine);
		}
		patch->mod = nullptr;
	}
}
#endif

gb_internal bool lb_finish_shared_modules(lbGenerator *gen) {
	lb_define_loads(gen);
	if (build_uses_object_cache()) {
		lb_cache_check_shared(gen);
	}
	return !gen->retry;
}

gb_internal bool lb_generate_ir(lbGenerator *gen, Array<lbModule *> patches, bool do_threading, String llvm_cpu, gbString llvm_features) {
	lbModule *default_module = &gen->default_module;
	CheckerInfo *info = gen->info;
	if (!build_context.no_rtti) {
		Type *t = alloc_type_array(t_type_info_ptr, info->type_info_types_hash_map.count);
		lb_global_type_info_data_entity = alloc_entity_variable(nullptr, make_token_ident(LB_TYPE_INFO_DATA_NAME), t, EntityState_Resolved);
	}

#if defined(GB_SYSTEM_WINDOWS)
	if (build_context.overlay_mode > OverlayMode_Shadow) {
		// Finish the patches before any reference module has an LLVM context.
		TIME_SECTION("LLVM Selective Procedure Generation");
		if (patches.count != 0) {
			lb_generate_independent_overlays(gen, patches, do_threading, llvm_cpu, llvm_features);
		}
		if (!lb_cache_check_fingerprints(gen)) {
			return false;
		}
		if (build_context.overlay_mode == OverlayMode_Reuse) {
			lb_overlay_reuse(gen);
			if (gen->active_modules.count == 0) {
				return true;
			}
		}
	}
#endif
	lb_init_ir_modules(gen, do_threading, llvm_cpu, llvm_features);
	TIME_SECTION("LLVM Global Variables");

	if (!build_context.no_rtti) {
		lbModule *m = default_module;

		{ // Add type info data
			Type *t = lb_global_type_info_data_entity->type;
			if (!m->cached) {
				LLVMTypeRef internal_llvm_type = lb_type(m, t);

				LLVMValueRef g = LLVMAddGlobal(m->mod, internal_llvm_type, LB_TYPE_INFO_DATA_NAME);
				LLVMSetInitializer(g, LLVMConstNull(internal_llvm_type));
				LLVMSetLinkage(g, USE_SEPARATE_MODULES ? LLVMExternalLinkage : LLVMInternalLinkage);
				LLVMSetUnnamedAddress(g, LLVMGlobalUnnamedAddr);
				LLVMSetGlobalConstant(g, true);

				lbValue value = {};
				value.value = g;
				value.type = alloc_type_pointer(t);

				lb_set_separate_modules_visibility(g, lb_global_type_info_data_entity);
				lb_add_entity(m, lb_global_type_info_data_entity, value);
			}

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
				if (tm->cached) {
					continue;
				}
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

		lbModule *m = lb_module_of_entity(gen, e);
		if (e == type_table) {
			m = default_module;
		}
		e->code_gen_module = m;

		lbGlobalVariable *var = permanent_alloc_item<lbGlobalVariable>();
		var->decl = decl;
		if (!m->cached) {
			array_add(&m->global_variables, var);
		}

		if (decl->init_expr != nullptr && !lb_global_variable_has_constant_init(e, decl)) {
			lb_add_global_variable_to_initialize(m, var);
		}
	}

	if (!default_module->cached) {
		if (glibc_has_own_start()) {
			gbString start = build_context.chain_loader ? chain_loader_start_asm() : glibc_start_asm();
			LLVMAppendModuleInlineAsm(default_module->mod, start, gb_string_length(start));
			gb_string_free(start);
		}

		if (build_context.ODIN_DEBUG && !build_context.debug_line_tables_only) {
			// NOTE(bill): gdb runs the pretty printers of `base/runtime/odin_debugger.py` from the `.debug_gdb_scripts` section of an ELF binary,
			// once the user trusts its directory; lldb reads no such section.
			// The section is written in assembly, as a global cannot be made a section that is never loaded into memory,
			// which is what keeps the linker from dropping it, and lets it merge the copies of several objects.
			if (gen->gdb_script.len != 0) {
				// an entry of kind 4 is the script's name, a newline, then its text
				gbString s = gb_string_make(heap_allocator(), ".pushsection \".debug_gdb_scripts\", \"MS\", %progbits, 1\n.byte 4\n.ascii \"odin_debugger.py\\n\"\n.ascii \"");
				defer (gb_string_free(s));
				for (isize i = 0; i < gen->gdb_script.len; i++) {
					u8 c = gen->gdb_script.text[i];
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
				LLVMAppendModuleInlineAsm(default_module->mod, s, gb_string_length(s));
			}

			// Custom `.raddbg` section for its debugger
			if (build_context.metrics.os == TargetOs_windows) {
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

		type_observer = default_module->type_observer;
		defer (type_observer = nullptr);

		TIME_SECTION("LLVM Runtime Objective-C Names Creation");
		gen->objc_names = lb_create_objc_names(default_module);

		TIME_SECTION("LLVM Runtime Startup Creation (Global Variables & @(init))");
		gen->startup_runtime = lb_create_startup_runtime(default_module, gen->objc_names);

		TIME_SECTION("LLVM Runtime Cleanup Creation & @(fini)");
		gen->cleanup_runtime = lb_create_cleanup_runtime(default_module);
	}

	if (build_context.ODIN_DEBUG) {
		for (auto const &entry : builtin_pkg->scope->elements) {
			Entity *e = entry.value;
			if (e == nullptr || (e->flags & EntityFlag_Used) == 0) {
				continue;
			}
			lb_add_debug_info_for_global_constant_from_entity(gen, e);
		}
	}

	if (gen->active_modules.count <= 1) {
		do_threading = false;
	}

	TIME_SECTION("LLVM Global Procedures and Types");
	lb_create_global_procedures_and_types(gen, info, do_threading);

	TIME_SECTION("LLVM Procedure Generation");
	lb_generate_procedures(gen, do_threading);

	if (!default_module->cached && build_context.command_kind == Command_test && !already_has_entry_point) {
		TIME_SECTION("LLVM main");
		type_observer = default_module->type_observer;
		defer (type_observer = nullptr);
		lb_create_main_procedure(default_module, gen->startup_runtime, gen->cleanup_runtime);
	}

	TIME_SECTION("LLVM Procedure Generation (queued)");
	lb_generate_queued_procedures(gen, do_threading);

	// NOTE(bill): With -internal-by-reference no copies are kept, but range loops may still need to know what their calls write
	TIME_SECTION("LLVM Drop Copies for Read-Only Calls");
	lb_drop_copies_for_read_only_calls(gen);

	TIME_SECTION("LLVM Share Copy Slots");
	lb_share_copy_slots(gen);

	if (build_context.metrics.os == TargetOs_darwin) {
		TIME_SECTION("Finalize objc names");
		if (gen->cache != nullptr || build_context.fingerprint_mode == Fingerprint_Diagnostics) {
			if (info->uses_objc.load(std::memory_order_relaxed) && !lb_cache_objc_startup(gen)) {
				return false;
			}
		}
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
		if (!default_module->cached && build_context.metrics.os == TargetOs_windows && !build_context.debug_line_tables_only) {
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

	if (build_context.fingerprint_mode != Fingerprint_Disabled && !lb_finish_shared_modules(gen)) {
		return false;
	}

	if (do_threading) {
		isize non_empty_module_count = 0;
		for (lbModule *m : gen->active_modules) {
			if (!lb_is_module_empty(m)) {
				non_empty_module_count += 1;
			}
		}
		if (non_empty_module_count <= 1) {
			do_threading = false;
		}
	}

	if (collect_procedure_profiles()) {
		TIME_SECTION("Profile emitted procedures");
		for (lbModule *m : gen->active_modules) {
			thread_pool_add_task(lb_profile_module, m);
		}
		thread_pool_wait();
	}

	TIME_SECTION("LLVM Force-Inline Call Counts");
	if (build_context.warn_excessive_inlining) {
		lb_snapshot_force_inline_call_counts(gen);
	}

	lb_run_ir_passes(gen, do_threading);

	TIME_SECTION("LLVM Excessive Force-Inline Warnings");
	lb_warn_excessive_force_inline(gen);

	TIME_SECTION("LLVM Correct Entity Linkage");
	lb_correct_entity_linkage(gen);

	if (glibc_version_is_given()) {
		TIME_SECTION("LLVM glibc Symbol Versions");
		lb_add_glibc_symbol_versions(gen);
		if (gen->retry) {
			return false;
		}
	}

	if (build_context.build_diagnostics) {
		lb_do_build_diagnostics(gen);
	}

	char *llvm_error = nullptr;
	defer (LLVMDisposeMessage(llvm_error));

	if (build_context.keep_temp_files ||
	    build_context.build_mode == BuildMode_LLVM_IR) {
		TIME_SECTION("LLVM Print Module to File");

		for (lbModule *m : gen->active_modules) {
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


	return true;
}

gb_internal bool lb_generate_code(lbGenerator *gen) {
	TIME_SECTION("LLVM Initializtion");

	defer (if (collect_procedure_profiles()) {
		for (lbModule *m : gen->all_modules) {
			auto *profile = m->fingerprint->profile;
			// lb_aggregate_layouts keys types by address on each worker.
			// Keep those addresses live until all reference code is generated.
			if (lbModule *patch = profile->overlay.patch) {
				if (!gen->retry) {
					LLVMContextDispose(patch->ctx);
				}
			}
			map_destroy(&profile->overlay.procedures);
			gb_string_free(profile->records);
		}
	});

	isize thread_count = gb_max(build_context.thread_count, 1);
	isize worker_count = thread_count-1;

	bool do_threading = !!(LLVMIsMultithreaded() && USE_SEPARATE_MODULES && MULTITHREAD_OBJECT_GENERATION && worker_count > 0);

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

	Array<lbModule *> patches = {};
	if (build_uses_object_cache()) {
		TIME_SECTION("Object Cache Lookup");
		lb_cache_plan(gen);
		if (build_context.overlay_mode != OverlayMode_Disabled) {
			TIME_SECTION("Plan procedure overlays");
			if (!lb_overlay_plan(gen, &patches)) {
				return false;
			}
		}
	}
	if (gen->active_modules.count != 0 && !lb_generate_ir(gen, patches, do_threading, llvm_cpu, llvm_features)) {
		return false;
	}
	// Removing the last consumer can change shared outputs even when every
	// surviving module was restored from the cache or an overlay.
	if (gen->removed_modules && gen->active_modules.count == 0) {
		if (gen->removed_objc_requests.count != 0 && !lb_cache_objc_startup(gen)) {
			return false;
		}
		if (!lb_finish_shared_modules(gen)) {
			return false;
		}
	}
	if (!lb_cache_check_fingerprints(gen)) {
		return false;
	}
	if (lb_show_object_cache_stats()) {
		gb_printf_err("LLVM modules: %td skipped, %td generated\n", gen->all_modules.count-gen->active_modules.count, cast(isize)gen->active_modules.count);
	}
	if (build_context.build_mode == BuildMode_LLVM_IR) {
		return true;
	}
	TIME_SECTION("LLVM Add Foreign Library Paths");
	lb_add_foreign_library_paths(gen);

	////////////////////////////////////////////
	if (build_context.ignore_llvm_build) {
		gb_printf_err("LLVM object generation has been ignored!\n");
		return false;
	}
	if (build_context.overlay_mode > OverlayMode_Shadow) {
		TIME_SECTION("Prepare procedure overlays");
		if (!lb_overlay_prepare(gen, do_threading)) {
			return false;
		}
	}

	if (!lb_llvm_object_generation(gen, do_threading)) {
		return false;
	}

	if (build_context.overlay_mode == OverlayMode_Shadow || build_context.overlay_mode >= OverlayMode_VerifyObjects) {
		if (!lb_overlay_verify(gen)) {
			return false;
		}
	}
	if (build_context.internal_profile_procedures && gen->cache != nullptr) {
		TIME_SECTION("Write procedure profile");
		lb_write_procedure_profile(gen);
	}

	if ((gen->cache != nullptr || build_context.fingerprint_mode == Fingerprint_Diagnostics) && !lb_report_fingerprints(gen)) {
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

#if defined(GB_SYSTEM_WINDOWS)
	if (build_context.overlay_mode >= OverlayMode_VerifyLinks) {
		// Verification generates every module. Publish only after both links agree.
		return lb_overlay_link(gen) && lb_cache_finish(gen, 0);
	}
#endif
	return true;
}

struct lbBuild {
	lbProjectCache *cache;
	LinkerData *    linker_data;
};

gb_internal void lb_build_close(lbBuild *build) {
	// The linker reads cached objects directly. A fallback can clear gen->cache,
	// so the build owns the lock until the linker has finished.
	if (build->cache != nullptr) {
		gb_file_close(&build->cache->lock);
	}
}

gb_internal lbGenerator *lb_prepare_generator(Checker *checker, Fingerprint args_fingerprint, lbGenerator *previous = nullptr) {
	lbGenerator *gen = permanent_alloc_item<lbGenerator>();
	if (previous != nullptr) {
		gen->previous = previous;
		gen->cache    = previous->cache;
		for (Entity *e : previous->info->entities) {
			e->code_gen_module = nullptr;
		}
	}

	if (!lb_init_generator(gen, checker)) {
		return nullptr;
	}
	if (build_context.fingerprint_mode != Fingerprint_Disabled) {
		if (previous == nullptr) {
			MAIN_TIME_SECTION("Fingerprint modules");
		}
		if (!lb_fingerprint_modules(gen, args_fingerprint)) {
			return nullptr;
		}
	}
	return gen;
}

gb_internal bool lb_build(lbBuild *build, Checker *checker, Fingerprint args_fingerprint) {
	lbGenerator *gen = lb_prepare_generator(checker, args_fingerprint);
	if (gen == nullptr) {
		return false;
	}

	if (build_uses_object_cache() && !fp_incomplete.load()) {
		auto *cache = permanent_alloc_item<lbProjectCache>();
		if (!lb_cache_open(cache, checker)) {
			return false;
		}
		build->cache = cache;
		gen->cache   = cache;
	}

	gbString label = gb_string_make(permanent_allocator(), "LLVM API Code Gen");
	if (gen->all_modules.count > 1) {
		label = gb_string_append_fmt(label, " ( %4td modules )", gen->all_modules.count);
	}
	MAIN_TIME_SECTION_WITH_LEN(label, gb_string_length(label));

	bool generated = lb_generate_code(gen);
	if (gen->retry) {
		if (gen->cache == nullptr || build_context.fingerprint_mode != Fingerprint_ReuseObjects) {
			return false;
		}
		gen = lb_prepare_generator(checker, args_fingerprint, gen);
		if (gen == nullptr) {
			return false;
		}
		generated = lb_generate_code(gen);
		if (gen->retry) {
			return false;
		}
	}

	// A normal build can intentionally stop before emitting objects.
	if (!generated) {
		return build_context.fingerprint_mode == Fingerprint_Disabled;
	}
	switch (build_context.build_mode) {
	case BuildMode_Executable:
	case BuildMode_StaticLibrary:
	case BuildMode_DynamicLibrary:
		build->linker_data = gen;
		break;
	}
	return true;
}
