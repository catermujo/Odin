#include "cranelift_backend.hpp"
#include "cranelift_type.cpp"
#include "cranelift_abi.cpp"
#include "cranelift_const.cpp"
#include "cranelift_rtti.cpp"
#include "cranelift_sroa_inline.cpp"
#include "cranelift_expr.cpp"
#include "cranelift_stmt.cpp"
#include "cranelift_proc.cpp"

gb_internal void cb_report_error(char const *what, char *err) {
	if (err != nullptr) {
		gb_printf_err("Error (cranelift): %s: %s\n", what, err);
		cl_free_string(err);
	} else {
		gb_printf_err("Error (cranelift): %s\n", what);
	}
}

gb_internal void cb_errorf(cbGenerator *gen, char const *fmt, ...) {
	va_list va;
	va_start(va, fmt);
	gbString s = gb_string_make(temporary_allocator(), "");
	char buf[1024];
	gb_snprintf_va(buf, sizeof(buf) - 1, fmt, va);
	va_end(va);
	gb_printf_err("Error: %s\n", buf);
	gb_string_free(s);
	gen->had_error = true;
}

gb_internal bool cb_init_generator(cbGenerator *gen, Checker *c) {
	gb_zero_item(gen);
	gen->checker = c;
	gen->info = &c->info;
	String init_fullpath = build_context.build_paths[BuildPath_Output].basename;
	linker_data_init(gen, gen->info, init_fullpath);

	map_init(&gen->func_ids);
	map_init(&gen->data_ids);
	map_init(&gen->proc_sigs);
	map_init(&gen->entity_names);
	map_init(&gen->map_cell_info_ids);
	map_init(&gen->map_info_ids);
	map_init(&gen->equal_proc_ids);
	map_init(&gen->hasher_proc_ids);
	string_map_init(&gen->string_literals);
	ptr_set_init(&gen->queued_procs, 1024);
	array_init(&gen->proc_queue, heap_allocator());
	array_init(&gen->anon_procs, heap_allocator());
	array_init(&gen->emitted_globals, heap_allocator());
	array_init(&gen->nonconst_globals, heap_allocator());
	return true;
}

gb_internal u32 cb_opt_level(void) {
	switch (build_context.optimization_level) {
	case OptimizationLevel_None:
		return CL_OPT_NONE;
	case OptimizationLevel_Size:
		return CL_OPT_SPEED_AND_SIZE;
	case OptimizationLevel_Minimal:
	case OptimizationLevel_Speed:
	case OptimizationLevel_Aggressive:
	default:
		return CL_OPT_SPEED;
	}
}

gb_internal bool cb_is_supported_target(void) {
	return build_context.metrics.arch == TargetArch_arm64 &&
	       build_context.metrics.os == TargetOs_darwin;
}

gb_internal bool cb_emit_startup_and_main(cbGenerator *gen, ClFuncId *out_startup, ClFuncId *out_cleanup) {
	char *err = nullptr;
	bool is_exe = (build_context.build_mode == BuildMode_Executable);

	// 1. __$startup_runtime (runs non-const global inits + @(init) procs)
	ClSig *void_sig = cl_sig_new(CL_CC_APPLE_AARCH64);
	ClFuncId startup_id = cl_declare_func(gen->mod, "__$startup_runtime", CL_LINKAGE_LOCAL, void_sig, &err);
	ClFuncId cleanup_id = cl_declare_func(gen->mod, "__$cleanup_runtime", CL_LINKAGE_LOCAL, void_sig, &err);
	*out_startup = startup_id;
	*out_cleanup = cleanup_id;

	cbProcSig ps = {};
	ps.cl_cc = CL_CC_APPLE_AARCH64;
	ps.cl_sig = void_sig;
	ps.ret.kind = cbAbi_Ignore;
	array_init(&ps.params, temporary_allocator());

	{
		cbProcedure p = {};
		cb_init_proc(&p, gen, nullptr, nullptr, str_lit("__$startup_runtime"), &ps, startup_id);
		// Allocate a zeroed stack runtime.Context for @(init) & global init expressions.
		i64 ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
		ClStackSlot ctx_slot = cl_create_stack_slot(p.b, cast(u32)ctx_sz, 3);
		ClValue ctx_ptr = cl_stack_addr(p.b, CL_I64, ctx_slot, 0);
		cb_emit_memset_zero(&p, ctx_ptr, ctx_sz, 8);
		p.has_context = true;
		p.context_ptr = ctx_ptr;
		p.in_global_init = true;

		for (Entity *ge : gen->nonconst_globals) {
			DeclInfo *decl = decl_info_of_entity(ge);
			if (decl == nullptr || decl->init_expr == nullptr) continue;
			if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) {
				gb_printf_err("[cb] startup global: %.*s\n", LIT(ge->token.string));
			}
			cbValue v = cb_emit_convert(&p, cb_emit_expr(&p, decl->init_expr, ge->type), ge->type);
			ClGlobalValue gv = cb_import_global(&p, ge);
			cb_store_to_ptr(&p, cl_symbol_value(p.b, CL_I64, gv), v, ge->type);
		}
		Entity *init_ctx_proc = cb_find_runtime_proc(gen, "__init_context");
		if (init_ctx_proc != nullptr) {
			ClFuncRef iref = cb_import_proc(&p, init_ctx_proc);
			cl_call(p.b, iref, &ctx_ptr, 1, nullptr, 0);
		}
		for (Entity *ie : gen->info->init_procedures) {
			if (ie == nullptr || ie->kind != Entity_Procedure) continue;
			ClFuncRef fref = cb_import_proc(&p, ie);
			cbProcSig *isig = *map_get(&gen->proc_sigs, ie);
			if (isig->has_context) {
				cl_call(p.b, fref, &ctx_ptr, 1, nullptr, 0);
			} else {
				cl_call(p.b, fref, nullptr, 0, nullptr, 0);
			}
		}
		cl_return(p.b, nullptr, 0);
		p.block_terminated = true;
		cb_finish_proc(&p);
	}

	// 2. __$cleanup_runtime (runs @(fini) procs)
	{
		cbProcedure p = {};
		cb_init_proc(&p, gen, nullptr, nullptr, str_lit("__$cleanup_runtime"), &ps, cleanup_id);
		i64 ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
		ClStackSlot ctx_slot = cl_create_stack_slot(p.b, cast(u32)ctx_sz, 3);
		ClValue ctx_ptr = cl_stack_addr(p.b, CL_I64, ctx_slot, 0);
		cb_emit_memset_zero(&p, ctx_ptr, ctx_sz, 8);
		p.has_context = true;
		p.context_ptr = ctx_ptr;

		Entity *init_ctx_proc = cb_find_runtime_proc(gen, "__init_context");
		if (init_ctx_proc != nullptr) {
			ClFuncRef iref = cb_import_proc(&p, init_ctx_proc);
			cl_call(p.b, iref, &ctx_ptr, 1, nullptr, 0);
		}
		for (Entity *fe : gen->info->fini_procedures) {
			if (fe == nullptr || fe->kind != Entity_Procedure) continue;
			ClFuncRef fref = cb_import_proc(&p, fe);
			cbProcSig *fsig = *map_get(&gen->proc_sigs, fe);
			if (fsig->has_context) {
				cl_call(p.b, fref, &ctx_ptr, 1, nullptr, 0);
			} else {
				cl_call(p.b, fref, nullptr, 0, nullptr, 0);
			}
		}
		cl_return(p.b, nullptr, 0);
		p.block_terminated = true;
		cb_finish_proc(&p);
	}
	cl_sig_free(void_sig);

	// 3. Exported C main(argc, argv) -> i32
	if (is_exe && !build_context.no_entry_point) {
		ClSig *main_sig = cl_sig_new(CL_CC_APPLE_AARCH64);
		cl_sig_add_param(main_sig, CL_I32, CL_PURPOSE_NORMAL);
		cl_sig_add_param(main_sig, CL_I64, CL_PURPOSE_NORMAL);
		cl_sig_add_return(main_sig, CL_I32);
		ClFuncId main_id = cl_declare_func(gen->mod, "main", CL_LINKAGE_EXPORT, main_sig, &err);

		ClFunc *main_func = cl_func_new(main_sig);
		cl_sig_free(main_sig);
		ClBuilder *b = cl_builder_new(gen->mod, main_func);
		ClBlock entry_blk = cl_block_new(b);
		cl_append_block_params_for_function_params(b, entry_blk);
		cl_switch_to_block(b, entry_blk);
		cl_seal_block(b, entry_blk);

		ClValue argc_val = cl_block_param(b, entry_blk, 0);
		ClValue argv_val = cl_block_param(b, entry_blk, 1);

		// Populate runtime.args__ = []cstring(argv[:argc]) (union #no_nil { []cstring, []cstring16 })
		if (gen->args_entity != nullptr) {
			ClDataId args_did = cb_declare_global(gen, gen->args_entity);
			ClGlobalValue args_gv = cl_import_data(gen->mod, main_func, args_did);
			ClValue args_ptr = cl_symbol_value(b, CL_I64, args_gv);
			cl_store(b, argv_val, args_ptr, 0, CL_MEM_NORMAL);
			cl_store(b, cl_sextend(b, CL_I64, argc_val), args_ptr, 8, CL_MEM_NORMAL);
			Type *args_bt = base_type(gen->args_entity->type);
			if (args_bt != nullptr && args_bt->kind == Type_Union && !is_type_union_maybe_pointer(args_bt)) {
				i64 ts = union_tag_size(args_bt);
				if (ts > 0) {
					i64 toff = align_formula(args_bt->Union.variant_block_size, ts);
					cl_store(b, cl_iconst(b, cb_int_cl_type(ts), 0), args_ptr, cast(i32)toff, CL_MEM_NORMAL);
				}
			}
		}

		ClFuncRef startup_ref = cl_import_func(gen->mod, main_func, startup_id);
		cl_call(b, startup_ref, nullptr, 0, nullptr, 0);

		ClValue exit_code = cl_iconst(b, CL_I32, 0);
		if (build_context.command_kind == Command_test) {
			AstPackage *testing_pkg = get_core_package(gen->info, str_lit("testing"));
			Entity *runner_ent = testing_pkg != nullptr
				? scope_lookup_current(testing_pkg->scope, string_interner_insert(str_lit("runner")))
				: nullptr;
			Type *t_Internal_Test = find_type_in_pkg(gen->info, str_lit("testing"), str_lit("Internal_Test"));
			isize test_count = gen->info->testing_procedures.count;
			if (runner_ent == nullptr || t_Internal_Test == nullptr) {
				cb_errorf(gen, "cranelift: could not locate testing.runner or testing.Internal_Test for Command_test");
				gen->had_error = true;
			} else {
				i64 elem_sz = gb_max(1, type_size_of(t_Internal_Test));
				i64 elem_al = gb_max(1, type_align_of(t_Internal_Test));
				i64 pkg_off  = type_offset_of(t_Internal_Test, 0);
				i64 name_off = type_offset_of(t_Internal_Test, 1);
				i64 proc_off = type_offset_of(t_Internal_Test, 2);

				i64 total_sz = gb_max(1, elem_sz * test_count);
				u8 *buf = gb_alloc_array(temporary_allocator(), u8, total_sz);
				gb_zero_size(buf, total_sz);
				Array<ClDataReloc> relocs = {};
				array_init(&relocs, temporary_allocator());

				for (isize i = 0; i < test_count; i++) {
					Entity *tp = gen->info->testing_procedures[i];
					String pkg_name = tp->pkg != nullptr ? tp->pkg->name : str_lit("");
					String tname = tp->token.string;
					i64 base_off = i * elem_sz;

					ClDataId pkg_did = cb_intern_string_literal(gen, pkg_name);
					ClDataReloc r_pkg = {cast(u32)(base_off + pkg_off), CL_RELOC_DATA, pkg_did, 0};
					array_add(&relocs, r_pkg);
					i64 pkg_len = pkg_name.len;
					gb_memmove(buf + base_off + pkg_off + 8, &pkg_len, 8);

					ClDataId name_did = cb_intern_string_literal(gen, tname);
					ClDataReloc r_name = {cast(u32)(base_off + name_off), CL_RELOC_DATA, name_did, 0};
					array_add(&relocs, r_name);
					i64 name_len = tname.len;
					gb_memmove(buf + base_off + name_off + 8, &name_len, 8);

					ClFuncId tp_fid = cb_declare_proc(gen, tp);
					ClDataReloc r_proc = {cast(u32)(base_off + proc_off), CL_RELOC_FUNC, tp_fid, 0};
					array_add(&relocs, r_proc);
				}

				ClDataId arr_did = cl_declare_data(gen->mod, "__$all_tests_array", CL_LINKAGE_LOCAL, false, false, &err);
				if (arr_did == CL_INVALID_ID) {
					cb_report_error("cl_declare_data(__$all_tests_array) failed", err);
					gen->had_error = true;
				} else if (!cl_define_data(gen->mod, arr_did, buf, cast(size_t)total_sz, false, cast(u64)elem_al, nullptr, relocs.data, cast(size_t)relocs.count, &err)) {
					cb_report_error("cl_define_data(__$all_tests_array) failed", err);
					gen->had_error = true;
				}

				ClGlobalValue arr_gv = cl_import_data(gen->mod, main_func, arr_did);
				ClValue slice_ptr = cl_symbol_value(b, CL_I64, arr_gv);
				ClValue slice_len = cl_iconst(b, CL_I64, test_count);

				ClFuncId runner_fid = cb_declare_proc(gen, runner_ent);
				cbProcSig *rsig = *map_get(&gen->proc_sigs, runner_ent);
				ClFuncRef runner_ref = cl_import_func(gen->mod, main_func, runner_fid);

				Array<ClValue> rargs = {};
				array_init(&rargs, temporary_allocator());
				array_add(&rargs, slice_ptr);
				array_add(&rargs, slice_len);
				if (rsig->has_context) {
					i64 ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
					ClStackSlot ctx_slot = cl_create_stack_slot(b, cast(u32)ctx_sz, 3);
					ClValue ctx_ptr = cl_stack_addr(b, CL_I64, ctx_slot, 0);
					if (ctx_sz <= 64) {
						cl_emit_small_memset(b, ctx_ptr, 0, cast(u64)ctx_sz, 8);
					} else {
						cl_call_memset(b, gen->mod, ctx_ptr, cl_iconst(b, CL_I8, 0), cl_iconst(b, CL_I64, ctx_sz), 8);
					}
					Entity *init_ctx_proc = cb_find_runtime_proc(gen, "__init_context");
					if (init_ctx_proc != nullptr) {
						ClFuncId ic_fid = cb_declare_proc(gen, init_ctx_proc);
						ClFuncRef ic_ref = cl_import_func(gen->mod, main_func, ic_fid);
						cl_call(b, ic_ref, &ctx_ptr, 1, nullptr, 0);
					}
					array_add(&rargs, ctx_ptr);
				}

				ClValue ok = cl_iconst(b, CL_I8, 0);
				cl_call(b, runner_ref, rargs.data, cast(size_t)rargs.count, &ok, 1);
				ClValue is_ok = cl_icmp(b, CL_ICC_NE, ok, cl_iconst(b, CL_I8, 0));
				exit_code = cl_select(b, is_ok, cl_iconst(b, CL_I32, 0), cl_iconst(b, CL_I32, 1));
			}
		} else {
			Entity *entry = gen->info->entry_point;
			if (entry != nullptr) {
				ClFuncId entry_fid = cb_declare_proc(gen, entry);
				cbProcSig *esig = *map_get(&gen->proc_sigs, entry);
				ClFuncRef entry_ref = cl_import_func(gen->mod, main_func, entry_fid);
				if (esig->has_context) {
					i64 ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
					ClStackSlot ctx_slot = cl_create_stack_slot(b, cast(u32)ctx_sz, 3);
					ClValue ctx_ptr = cl_stack_addr(b, CL_I64, ctx_slot, 0);
					if (ctx_sz <= 64) {
						cl_emit_small_memset(b, ctx_ptr, 0, cast(u64)ctx_sz, 8);
					} else {
						cl_call_memset(b, gen->mod, ctx_ptr, cl_iconst(b, CL_I8, 0), cl_iconst(b, CL_I64, ctx_sz), 8);
					}
					Entity *init_ctx_proc = cb_find_runtime_proc(gen, "__init_context");
					if (init_ctx_proc != nullptr) {
						ClFuncId ic_fid = cb_declare_proc(gen, init_ctx_proc);
						ClFuncRef ic_ref = cl_import_func(gen->mod, main_func, ic_fid);
						cl_call(b, ic_ref, &ctx_ptr, 1, nullptr, 0);
					}
					cl_call(b, entry_ref, &ctx_ptr, 1, nullptr, 0);
				} else {
					cl_call(b, entry_ref, nullptr, 0, nullptr, 0);
				}
			}
		}

		ClFuncRef cleanup_ref = cl_import_func(gen->mod, main_func, cleanup_id);
		cl_call(b, cleanup_ref, nullptr, 0, nullptr, 0);

		cl_return(b, &exit_code, 1);
		cl_seal_all_blocks(b);
		cl_builder_finalize(b);
		if (!cl_define_func(gen->mod, main_id, main_func, &err)) {
			cb_report_error("cl_define_func(main) failed", err);
			gen->had_error = true;
			return false;
		}
	}
	return !gen->had_error;
}

gb_internal bool cb_generate_code(cbGenerator *gen, CodeGenGlobalPlan const &plan) {
	if (!cb_is_supported_target()) {
		gb_printf_err(
			"Error (cranelift): unsupported target '%.*s' (M1a supports darwin_arm64 only)\n",
			LIT(build_context.metrics.target_triplet)
		);
		return false;
	}

	if (build_context.build_mode != BuildMode_Executable &&
	    build_context.build_mode != BuildMode_Object &&
	    build_context.build_mode != BuildMode_DynamicLibrary) {
		gb_printf_err(
			"Error (cranelift M1a): unsupported build mode %d\n",
			cast(int)build_context.build_mode
		);
		return false;
	}

	char *err = nullptr;
	char const *triple = alloc_cstring(temporary_allocator(), build_context.metrics.target_triplet);
	gen->mod = cl_module_new("odin_main", triple, "", cb_opt_level(), true, true, &err);
	if (gen->mod == nullptr) {
		cb_report_error("cl_module_new failed", err);
		return false;
	}
	gen->ptr_type = cl_module_pointer_type(gen->mod);
	gen->default_cc = cl_module_default_cc(gen->mod);

	// Register required foreign libraries from the plan
	for (Entity *lib : plan.foreign_libraries) {
		cb_add_foreign_library(gen, lib);
	}

	// Track runtime.type_table & runtime.args__
	gen->type_table_entity = cb_find_runtime_entity(gen, str_lit("type_table"));
	gen->args_entity = cb_find_runtime_entity(gen, str_lit("args__"));
	if (!build_context.no_rtti && gen->type_table_entity != nullptr) {
		cb_declare_global(gen, gen->type_table_entity);
	}
	if (gen->args_entity != nullptr) {
		cb_define_zero_global(gen, gen->args_entity);
	}

	// Declare & define globals in deterministic variable_init_order
	for (DeclInfo *d : gen->info->variable_init_order) {
		if (d == nullptr) continue;
		Entity *e = d->entity;
		if (e == nullptr || e->kind != Entity_Variable) continue;
		if (e == gen->type_table_entity || e == gen->args_entity) continue;
		if (e->min_dep_count.load(std::memory_order_relaxed) == 0 && !e->Variable.is_export) {
			continue;
		}
		if (cb_is_zero_sized(e->type)) continue;
		if (!cb_try_define_static_global(gen, e, d->init_expr)) {
			cb_define_zero_global(gen, e);
			array_add(&gen->nonconst_globals, e);
		}
	}

	// Also emit any other used global variables not in variable_init_order (e.g. uninitialized globals)
	for (Entity *e : gen->info->entities) {
		if (e == nullptr || e->kind != Entity_Variable) continue;
		if (e == gen->type_table_entity || e == gen->args_entity) continue;
		if (!e->Variable.is_global) continue;
		if (e->min_dep_count.load(std::memory_order_relaxed) == 0 && !e->Variable.is_export) continue;
		if (cb_is_zero_sized(e->type)) continue;
		if (map_get(&gen->data_ids, e) != nullptr) continue;
		cb_define_zero_global(gen, e);
	}

	// Queue entry point, tests, and @(init)/@(fini) procs
	if (build_context.command_kind == Command_test) {
		for (Entity *tp : gen->info->testing_procedures) {
			cb_declare_proc(gen, tp);
		}
		if (AstPackage *testing_pkg = get_core_package(gen->info, str_lit("testing"))) {
			if (Entity *runner_ent = scope_lookup_current(testing_pkg->scope, string_interner_insert(str_lit("runner")))) {
				cb_declare_proc(gen, runner_ent);
			}
		}
	} else if (gen->info->entry_point != nullptr) {
		cb_declare_proc(gen, gen->info->entry_point);
	}
	for (Entity *ie : gen->info->init_procedures) {
		cb_declare_proc(gen, ie);
	}
	for (Entity *fe : gen->info->fini_procedures) {
		cb_declare_proc(gen, fe);
	}

	// Emit startup, cleanup, and C main
	ClFuncId startup_id = CL_INVALID_ID;
	ClFuncId cleanup_id = CL_INVALID_ID;
	if (!cb_emit_startup_and_main(gen, &startup_id, &cleanup_id)) {
		cl_module_free(gen->mod);
		return false;
	}

	// Drain reachable procedure and anonymous proc-literal worklists
	isize proc_idx = 0;
	isize anon_idx = 0;
	auto drain_queues = [&]() {
		while (!gen->had_error && (proc_idx < gen->proc_queue.count || anon_idx < gen->anon_procs.count)) {
			while (!gen->had_error && proc_idx < gen->proc_queue.count) {
				Entity *pe = gen->proc_queue[proc_idx++];
				cb_emit_proc_body(gen, pe);
			}
			while (!gen->had_error && anon_idx < gen->anon_procs.count) {
				cbAnonProc ap = gen->anon_procs[anon_idx++];
				cb_emit_anon_proc_body(gen, ap);
			}
		}
	};
	drain_queues();
	if (!gen->had_error) {
		cb_emit_type_info_data(gen);
		drain_queues();
	}

	if (gen->had_error) {
		cl_module_free(gen->mod);
		return false;
	}

	String obj_path = {};
	if (build_context.build_mode == BuildMode_Object) {
		obj_path = path_to_string(permanent_allocator(), build_context.build_paths[BuildPath_Output]);
	} else {
		obj_path = build_temp_file(str_lit("cranelift_main.o"));
	}
	if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) {
		gb_printf_err("[cb] finishing module to %.*s\n", LIT(obj_path));
	}
	char const *obj_path_c = alloc_cstring(temporary_allocator(), obj_path);
	if (!cl_module_finish_to_file(gen->mod, obj_path_c, &err)) {
		cb_report_error("cl_module_finish_to_file failed", err);
		return false;
	}
	if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) {
		gb_printf_err("[cb] finished module ok\n");
	}

	array_add(&gen->output_object_paths, obj_path);
	return true;
}
