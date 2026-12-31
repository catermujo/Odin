#include "cranelift_backend.hpp"
#include "cranelift_type.cpp"
#include "cranelift_abi.cpp"
#include "cranelift_const.cpp"
#include "cranelift_rtti.cpp"
#include "cranelift_sroa_inline.cpp"
#include "cranelift_expr.cpp"
#include "cranelift_stmt.cpp"
#include "cranelift_proc.cpp"
#include "cranelift_objc.cpp"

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
	map_init(&gen->anon_proc_ids);
	map_init(&gen->data_ids);
	map_init(&gen->proc_sigs);
	map_init(&gen->entity_names);
	map_init(&gen->map_cell_info_ids);
	map_init(&gen->map_info_ids);
	map_init(&gen->equal_proc_ids);
	map_init(&gen->hasher_proc_ids);
	map_init(&gen->soa_field_sizes_ids);
	string_map_init(&gen->string_literals);
	ptr_set_init(&gen->queued_procs, 1024);
	array_init(&gen->proc_queue, heap_allocator());
	array_init(&gen->anon_procs, heap_allocator());
	array_init(&gen->emitted_globals, heap_allocator());
	array_init(&gen->nonconst_globals, heap_allocator());
	gen->startup_id = CL_INVALID_ID;
	gen->cleanup_id = CL_INVALID_ID;
	gen->objc_init_id = CL_INVALID_ID;
	string_map_init(&gen->objc_runtime_funcs);
	string_map_init(&gen->objc_selector_globals);
	array_init(&gen->objc_selector_names, heap_allocator());
	string_map_init(&gen->objc_class_globals);
	array_init(&gen->objc_class_names, heap_allocator());
	string_map_init(&gen->objc_class_impl_types);
	map_init(&gen->objc_ivar_globals);
	array_init(&gen->objc_ivar_types, heap_allocator());
	gen->emit_debug_lines = build_context.ODIN_DEBUG || build_context.debug_line_tables_only;
	map_init(&gen->debug_file_ids);
	return true;
}

gb_internal void cb_set_srcloc(cbProcedure *p, TokenPos const &pos) {
	if (!p->gen->emit_debug_lines || pos.line <= 0) return;
	void *key = cast(void *)cast(uintptr)(pos.file_id + 1);
	u32 dbg_fid = 0;
	if (u32 *found = map_get(&p->gen->debug_file_ids, key)) {
		dbg_fid = *found;
	} else {
		String path = get_file_path_string(pos.file_id);
		if (path.len > 0) {
			char *cpath = alloc_cstring(temporary_allocator(), path);
			dbg_fid = cl_module_register_debug_file(p->gen->mod, cpath);
		}
		map_set(&p->gen->debug_file_ids, key, dbg_fid);
	}
	if (dbg_fid != 0) {
		cl_builder_set_srcloc(p->b, dbg_fid, cast(u32)pos.line);
	}
}

gb_internal void cb_configure_object_cache(cbGenerator *gen, char const *triple, char const *cpu_features, u32 opt_level, Fingerprint args_fingerprint) {
	TEMPORARY_ALLOCATOR_GUARD();
	bool use_incremental = (build_context.fingerprint_mode == Fingerprint_ReuseObjects);
	char const *env_flag = gb_get_env("ODIN_OBJECT_CACHE", temporary_allocator());
	bool env_disabled = (env_flag != nullptr && env_flag[0] == '0' && env_flag[1] == '\0');
	bool env_enabled = (env_flag != nullptr && env_flag[0] != '\0' && !env_disabled);
	if (!use_incremental && !env_enabled) {
		return;
	}

	String root = {};
	if (use_incremental) {
		root = build_context.fingerprint_dir;
		if (root.len == 0) {
			root = cache_base_directory();
		}
	} else {
		if (char const *env_dir = gb_get_env("ODIN_OBJECT_CACHE_DIR", temporary_allocator())) {
			if (env_dir[0] != '\0') {
				root = make_string_c(env_dir);
			}
		}
		if (root.len == 0) {
			root = cache_base_directory();
		}
	}

	String compiler = cache_read_file(odin_executable_path());
	if (compiler.len == 0) {
		return;
	}
	Fingerprint compiler_fp = {};
	fp_add(&compiler_fp, compiler);

	String input = gen->checker->parser->init_fullpath;
	Fingerprint id = {};
	fp_add(&id, str_lit("cranelift"));
	fp_add(&id, input);
	fp_add(&id, gen->info->init_package != nullptr ? gen->info->init_package->is_single_file : false);
	fp_add(&id, build_context.command_kind);
	fp_add(&id, build_context.metrics.os);
	fp_add(&id, build_context.metrics.arch);
	fp_add(&id, build_context.build_mode);

	String name = path_last_element_spelled(input);
	if (name.len == 0 || name == "." || name == "..") {
		name = str_lit("project");
	}
	gbString dir_buf = gb_string_make(temporary_allocator(), "");
	dir_buf = gb_string_append_fmt(dir_buf, "%.*s/%.*s-%016llx", LIT(root), LIT(name), cast(unsigned long long)id.hash);

	Fingerprint cfg = {};
	fp_add(&cfg, str_lit("cranelift-inc-v1"));
	fp_add(&cfg, compiler_fp.hash);
	fp_add(&cfg, args_fingerprint.hash);
	fp_add(&cfg, make_string_c(triple));
	fp_add(&cfg, make_string_c(cpu_features));
	fp_add(&cfg, opt_level);
	fp_add(&cfg, build_context.ODIN_DEBUG);
	fp_add(&cfg, build_context.debug_line_tables_only);
	fp_add(&cfg, build_context.build_mode);
	fp_add(&cfg, build_context.command_kind);
	fp_add(&cfg, build_context.no_bounds_check);
	fp_add(&cfg, build_context.ODIN_DISABLE_ASSERT);
	fp_add(&cfg, build_context.no_rtti);
	fp_add(&cfg, build_context.no_crt);
	fp_add(&cfg, build_context.no_entry_point);
	fp_add(&cfg, build_context.emit_downcast_assert);
	fp_add(&cfg, build_context.sanitizer_flags);
	fp_add(&cfg, build_context.minimum_os_version_string);
	fp_add(&cfg, build_context.minimum_glibc_version);

	cl_module_set_object_cache(gen->mod, dir_buf, cfg.hash);
	gen->cache_enabled = true;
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
	if (build_context.metrics.arch == TargetArch_arm64 &&
	    build_context.metrics.os == TargetOs_darwin) {
		return true;
	}
	if (build_context.metrics.arch == TargetArch_amd64 &&
	    (build_context.metrics.os == TargetOs_windows || build_context.metrics.os == TargetOs_linux)) {
		return true;
	}
	return false;
}

gb_internal bool cb_emit_startup_and_main(cbGenerator *gen, ClFuncId *out_startup, ClFuncId *out_cleanup) {
	char *err = nullptr;
	bool is_exe = (build_context.build_mode == BuildMode_Executable);
	bool is_darwin_arm64 = cb_is_darwin_arm64();
	bool is_windows = (build_context.metrics.os == TargetOs_windows);

	// 1. __$startup_runtime (runs ObjC registration + non-const global inits + @(init) procs)
	ClSig *void_sig = cl_sig_new(gen->default_cc);
	if (is_darwin_arm64) {
		gen->objc_init_id = cl_declare_func(gen->mod, "__$init_objc_names", CL_LINKAGE_LOCAL, void_sig, &err);
	}

	ClSig *rt_sig = cl_sig_new(gen->default_cc);
	cl_sig_add_param(rt_sig, CL_I64, CL_PURPOSE_NORMAL);
	ClFuncId startup_id = cl_declare_func(gen->mod, "__$startup_runtime", CL_LINKAGE_LOCAL, rt_sig, &err);
	ClFuncId cleanup_id = cl_declare_func(gen->mod, "__$cleanup_runtime", CL_LINKAGE_LOCAL, rt_sig, &err);
	gen->startup_id = startup_id;
	gen->cleanup_id = cleanup_id;
	*out_startup = startup_id;
	*out_cleanup = cleanup_id;

	ClDataId startup_guard_did = cl_declare_data(gen->mod, "__$startup_runtime_has_run", CL_LINKAGE_LOCAL, true, false, &err);
	cl_define_data(gen->mod, startup_guard_did, nullptr, 1, true, 1, nullptr, nullptr, 0, &err);
	ClDataId cleanup_guard_did = cl_declare_data(gen->mod, "__$cleanup_runtime_done", CL_LINKAGE_LOCAL, true, false, &err);
	cl_define_data(gen->mod, cleanup_guard_did, nullptr, 1, true, 1, nullptr, nullptr, 0, &err);

	cbProcSig ps = {};
	ps.cl_cc = gen->default_cc;
	ps.cl_sig = rt_sig;
	ps.has_context = true;
	ps.ret.kind = cbAbi_Ignore;
	array_init(&ps.params, temporary_allocator());

	{
		cbProcedure p = {};
		cb_init_proc(&p, gen, nullptr, nullptr, str_lit("__$startup_runtime"), &ps, startup_id);
		ClValue ctx_ptr = cl_block_param(p.b, p.entry_block, 0);
		p.has_context = true;
		p.context_ptr = ctx_ptr;
		p.in_global_init = true;

		// Run startup at most once (safe across multiple exported dylib entry points).
		ClGlobalValue sgv = cl_import_data(gen->mod, p.func, startup_guard_did);
		ClValue sptr = cl_symbol_value(p.b, CL_I64, sgv);
		ClValue already = cl_load(p.b, CL_I8, sptr, 0, CL_MEM_NORMAL);
		ClBlock run_blk = cl_block_new(p.b);
		ClBlock done_blk = cl_block_new(p.b);
		cb_emit_brif(&p, already, done_blk, run_blk);
		cb_start_block(&p, run_blk);
		cl_store(p.b, cl_iconst(p.b, CL_I8, 1), sptr, 0, CL_MEM_NORMAL);

		if (is_darwin_arm64 && gen->objc_init_id != CL_INVALID_ID) {
			ClFuncRef objc_ref = cl_import_func(gen->mod, p.func, gen->objc_init_id);
			cl_call(p.b, objc_ref, nullptr, 0, nullptr, 0);
		}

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
		cb_emit_jump(&p, done_blk);
		cb_start_block(&p, done_blk);
		cl_return(p.b, nullptr, 0);
		p.block_terminated = true;
		cb_finish_proc(&p);
	}

	// 2. __$cleanup_runtime (runs @(fini) procs at most once via atomic xchg)
	{
		cbProcedure p = {};
		cb_init_proc(&p, gen, nullptr, nullptr, str_lit("__$cleanup_runtime"), &ps, cleanup_id);
		ClValue ctx_ptr = cl_block_param(p.b, p.entry_block, 0);
		p.has_context = true;
		p.context_ptr = ctx_ptr;

		ClGlobalValue cgv = cl_import_data(gen->mod, p.func, cleanup_guard_did);
		ClValue cptr = cl_symbol_value(p.b, CL_I64, cgv);
		ClValue was_done = cl_atomic_rmw(p.b, CL_I8, CL_ATOMIC_XCHG, cptr, cl_iconst(p.b, CL_I8, 1), CL_MEM_NORMAL);
		ClBlock run_blk = cl_block_new(p.b);
		ClBlock done_blk = cl_block_new(p.b);
		cb_emit_brif(&p, was_done, done_blk, run_blk);
		cb_start_block(&p, run_blk);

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
		cb_emit_jump(&p, done_blk);
		cb_start_block(&p, done_blk);
		cl_return(p.b, nullptr, 0);
		p.block_terminated = true;
		cb_finish_proc(&p);
	}
	cl_sig_free(rt_sig);
	cl_sig_free(void_sig);

	// 3. Exported C main(argc, argv) -> i32 (or wmain / mainCRTStartup on Windows)
	if (is_exe && !build_context.no_entry_point) {
		bool is_win_nocrt = is_windows && build_context.no_crt;
		char const *entry_name = is_win_nocrt ? "mainCRTStartup" : (is_windows ? "wmain" : "main");
		ClSig *main_sig = cl_sig_new(gen->default_cc);
		if (!is_win_nocrt) {
			cl_sig_add_param(main_sig, CL_I32, CL_PURPOSE_NORMAL);
			cl_sig_add_param(main_sig, CL_I64, CL_PURPOSE_NORMAL);
		}
		cl_sig_add_return(main_sig, CL_I32);
		ClFuncId main_id = cl_declare_func(gen->mod, entry_name, CL_LINKAGE_EXPORT, main_sig, &err);

		ClFunc *main_func = cl_func_new(main_sig);
		cl_sig_free(main_sig);
		ClBuilder *b = cl_builder_new(gen->mod, main_func);
		ClBlock entry_blk = cl_block_new(b);
		cl_append_block_params_for_function_params(b, entry_blk);
		cl_switch_to_block(b, entry_blk);
		cl_seal_block(b, entry_blk);

		// Populate runtime.args__ = []cstring(argv[:argc]) or []cstring16(argv[:argc]) on Windows
		if (!is_win_nocrt && gen->args_entity != nullptr) {
			ClValue argc_val = cl_block_param(b, entry_blk, 0);
			ClValue argv_val = cl_block_param(b, entry_blk, 1);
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
					Type *slice_t = alloc_type_slice(is_windows ? t_cstring16 : t_cstring);
					i64 tag_idx = cb_union_variant_index(args_bt, slice_t);
					if (tag_idx < 0) tag_idx = is_windows ? 1 : 0;
					cl_store(b, cl_iconst(b, cb_int_cl_type(ts), tag_idx), args_ptr, cast(i32)toff, CL_MEM_NORMAL);
				}
			}
		} else if (is_win_nocrt) {
			if (Entity *setup_args = cb_find_runtime_proc(gen, "_windows_setup_args")) {
				ClFuncId sa_fid = cb_declare_proc(gen, setup_args);
				ClFuncRef sa_ref = cl_import_func(gen->mod, main_func, sa_fid);
				cl_call(b, sa_ref, nullptr, 0, nullptr, 0);
			}
		}

		i64 main_ctx_sz = t_context != nullptr ? gb_max(1, type_size_of(t_context)) : 128;
		ClStackSlot main_ctx_slot = cl_create_stack_slot(b, cast(u32)main_ctx_sz, 3);
		ClValue main_ctx_ptr = cl_stack_addr(b, CL_I64, main_ctx_slot, 0);
		if (main_ctx_sz <= 64) {
			cl_emit_small_memset(b, main_ctx_ptr, 0, cast(u64)main_ctx_sz, 8);
		} else {
			cl_call_memset(b, gen->mod, main_ctx_ptr, cl_iconst(b, CL_I8, 0), cl_iconst(b, CL_I64, main_ctx_sz), 8);
		}
		Entity *main_init_ctx_proc = cb_find_runtime_proc(gen, "__init_context");
		if (main_init_ctx_proc != nullptr) {
			ClFuncId ic_fid = cb_declare_proc(gen, main_init_ctx_proc);
			ClFuncRef ic_ref = cl_import_func(gen->mod, main_func, ic_fid);
			cl_call(b, ic_ref, &main_ctx_ptr, 1, nullptr, 0);
		}

		ClFuncRef startup_ref = cl_import_func(gen->mod, main_func, startup_id);
		cl_call(b, startup_ref, &main_ctx_ptr, 1, nullptr, 0);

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

				ClDataId arr_did = cl_declare_data(gen->mod, "__$all_tests_array", CL_LINKAGE_LOCAL, true, false, &err);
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
		cl_call(b, cleanup_ref, &main_ctx_ptr, 1, nullptr, 0);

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

gb_internal bool cb_generate_code(cbGenerator *gen, CodeGenGlobalPlan const &plan, Fingerprint args_fingerprint) {
	if (!cb_is_supported_target()) {
		gb_printf_err(
			"Error (cranelift): unsupported target '%.*s' (supported: darwin_arm64, windows_amd64, linux_amd64)\n",
			LIT(build_context.metrics.target_triplet)
		);
		return false;
	}

	if (build_context.build_mode != BuildMode_Executable &&
	    build_context.build_mode != BuildMode_Object &&
	    build_context.build_mode != BuildMode_DynamicLibrary) {
		gb_printf_err(
			"Error (cranelift): unsupported build mode %d\n",
			cast(int)build_context.build_mode
		);
		return false;
	}

	char *err = nullptr;
	char const *triple = alloc_cstring(temporary_allocator(), build_context.metrics.target_triplet);
	char const *cpu_features = "";
	if (build_context.metrics.arch == TargetArch_amd64) {
		cpu_features = "has_sse3,has_ssse3,has_sse41,has_sse42,has_popcnt,has_cmpxchg16b";
	}
	u32 opt_level = cb_opt_level();
	gen->mod = cl_module_new("odin_main", triple, cpu_features, opt_level, true, true, &err);
	if (gen->mod == nullptr) {
		cb_report_error("cl_module_new failed", err);
		return false;
	}
	cb_configure_object_cache(gen, triple, cpu_features, opt_level, args_fingerprint);
	gen->ptr_type = cl_module_pointer_type(gen->mod);
	gen->default_cc = cl_module_default_cc(gen->mod);

	// Register required foreign libraries from the plan and @(require) foreign imports
	for (Entity *lib : plan.foreign_libraries) {
		cb_add_foreign_library(gen, lib);
	}
	for (Entity *lib : gen->info->required_foreign_imports_through_force) {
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
		if (e->scope == nullptr || (e->scope->flags & ScopeFlag_File) == 0) continue;
		if (e == gen->type_table_entity || e == gen->args_entity) continue;
		if (e->min_dep_count.load(std::memory_order_relaxed) == 0 && !e->Variable.is_export) {
			continue;
		}
		if (cb_is_zero_sized(e->type)) {
			cb_define_zero_global(gen, e);
			continue;
		}
		if (!cb_try_define_static_global(gen, e, d->init_expr)) {
			cb_define_zero_global(gen, e);
			array_add(&gen->nonconst_globals, e);
		}
	}

	// Also emit any other used global variables not in variable_init_order (e.g. uninitialized globals)
	auto cb_entity_cmp = [](void const *ap, void const *bp) -> i32 {
		Entity *a = *cast(Entity *const *)ap;
		Entity *b = *cast(Entity *const *)bp;
		String apkg = (a->pkg != nullptr) ? a->pkg->name : str_lit("");
		String bpkg = (b->pkg != nullptr) ? b->pkg->name : str_lit("");
		i32 c = string_compare(apkg, bpkg);
		if (c != 0) return c;
		if (a->token.pos.file_id != b->token.pos.file_id) {
			String af = get_file_path_string(a->token.pos.file_id);
			String bf = get_file_path_string(b->token.pos.file_id);
			c = string_compare(af, bf);
			if (c != 0) return c;
		}
		if (a->token.pos.offset != b->token.pos.offset) {
			return a->token.pos.offset < b->token.pos.offset ? -1 : 1;
		}
		c = string_compare(a->token.string, b->token.string);
		if (c != 0) return c;
		if (a->kind != b->kind) return a->kind < b->kind ? -1 : 1;
		Type *at = (a->kind == Entity_Procedure && proc_entity_full_type(a) != nullptr) ? proc_entity_full_type(a) : a->type;
		Type *bt = (b->kind == Entity_Procedure && proc_entity_full_type(b) != nullptr) ? proc_entity_full_type(b) : b->type;
		u64 ah = at != nullptr ? type_hash_canonical_type(default_type(at)) : 0;
		u64 bh = bt != nullptr ? type_hash_canonical_type(default_type(bt)) : 0;
		if (ah != bh) return ah < bh ? -1 : 1;
		return 0;
	};
	Array<Entity *> extra_globals = {};
	array_init(&extra_globals, temporary_allocator());
	for (Entity *e : gen->info->entities) {
		if (e == nullptr || e->kind != Entity_Variable) continue;
		if (e->scope == nullptr || (e->scope->flags & ScopeFlag_File) == 0) continue;
		if (e == gen->type_table_entity || e == gen->args_entity) continue;
		if (!e->Variable.is_global) continue;
		if (e->min_dep_count.load(std::memory_order_relaxed) == 0 && !e->Variable.is_export) continue;
		if (map_get(&gen->data_ids, e) != nullptr) continue;
		array_add(&extra_globals, e);
	}
	if (extra_globals.count > 1) {
		gb_sort_array(extra_globals.data, extra_globals.count, cb_entity_cmp);
	}
	for (Entity *e : extra_globals) {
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
	if (build_context.build_mode == BuildMode_DynamicLibrary || build_context.no_entry_point) {
		Array<Entity *> export_procs = {};
		array_init(&export_procs, temporary_allocator());
		for (Entity *e : gen->info->entities) {
			if (e != nullptr && e->kind == Entity_Procedure && !e->Procedure.is_foreign &&
			    (e->Procedure.is_export || (e->flags & EntityFlag_Require) != 0)) {
				array_add(&export_procs, e);
			}
		}
		if (export_procs.count > 1) {
			gb_sort_array(export_procs.data, export_procs.count, cb_entity_cmp);
		}
		for (Entity *e : export_procs) {
			cb_declare_proc(gen, e);
		}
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
		if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) gb_printf_err("[cb] emit type_info_data\n");
		cb_emit_type_info_data(gen);
		drain_queues();
	}
	if (!gen->had_error && cb_is_darwin_arm64()) {
		if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) gb_printf_err("[cb] finalize objc_names\n");
		cb_finalize_objc_names(gen);
		drain_queues();
	}

	if (gen->had_error) {
		cl_module_free(gen->mod);
		return false;
	}

	String obj_path = {};
	if (build_context.build_mode == BuildMode_Object) {
		Path out_p = build_context.build_paths[BuildPath_Output];
		if (out_p.name.len == 0) {
			out_p.name = build_context.ODIN_BUILD_PROJECT_NAME;
			out_p.ext  = infer_object_extension_from_build_context();
		}
		obj_path = path_to_string(permanent_allocator(), out_p);
	} else if (build_context.metrics.os == TargetOs_windows) {
		obj_path = build_temp_file(str_lit("cranelift_main.obj"));
	} else {
		obj_path = build_temp_file(str_lit("cranelift_main.o"));
	}
	if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) {
		gb_printf_err("[cb] finishing module to %.*s\n", LIT(obj_path));
	}
	char const *obj_path_c = alloc_cstring(temporary_allocator(), obj_path);
	ClCacheStats cache_stats = {};
	if (!cl_module_finish_to_file(gen->mod, obj_path_c, &cache_stats, &err)) {
		cb_report_error("cl_module_finish_to_file failed", err);
		return false;
	}
	if (gen->cache_enabled && (build_context.show_timings || build_context.show_debug_messages || gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr)) {
		if (cache_stats.module_hit) {
			gb_printf_err("Cranelift cache: module hit (%llu reused, 0 compiled)\n",
				cast(unsigned long long)cache_stats.total_funcs);
		} else {
			gb_printf_err("Cranelift cache: %llu reused, %llu compiled (total %llu)\n",
				cast(unsigned long long)cache_stats.reused_funcs,
				cast(unsigned long long)cache_stats.compiled_funcs,
				cast(unsigned long long)cache_stats.total_funcs);
		}
	}
	if (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr) {
		gb_printf_err("[cb] finished module ok\n");
	}

	array_add(&gen->output_object_paths, obj_path);
#if defined(GB_SYSTEM_OSX) && defined(__aarch64__)
	if (build_context.metrics.arch == TargetArch_arm64 && build_context.metrics.os == TargetOs_darwin) {
		String shim_obj = concatenate3_strings(permanent_allocator(), build_context.ODIN_ROOT, str_lit("/src/cranelift/arm64_llvm_shims.o"), str_lit(""));
		if (gb_file_exists(alloc_cstring(temporary_allocator(), shim_obj))) {
			array_add(&gen->output_object_paths, shim_obj);
		}
	}
#endif
	if (build_context.metrics.arch == TargetArch_amd64) {
		String shim_rel = build_context.metrics.os == TargetOs_windows
			? str_lit("\\src\\cranelift\\x64_llvm_shims.obj")
			: str_lit("/src/cranelift/x64_llvm_shims.o");
		String shim_obj = concatenate3_strings(permanent_allocator(), build_context.ODIN_ROOT, shim_rel, str_lit(""));
		if (gb_file_exists(alloc_cstring(temporary_allocator(), shim_obj))) {
			array_add(&gen->output_object_paths, shim_obj);
		}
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
		default:
			break;
		}
	}
	array_sort(gen->foreign_libraries, foreign_library_cmp);
	return true;
}
