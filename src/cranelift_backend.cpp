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
#include "cranelift_asm.cpp"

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

gb_internal bool cb_init_generator_common(cbGenerator *gen, Checker *c, bool init_linker_data) {
	gb_zero_item(gen);
	gen->checker = c;
	gen->info = &c->info;
	if (init_linker_data) {
		String init_fullpath = build_context.build_paths[BuildPath_Output].basename;
		linker_data_init(gen, gen->info, init_fullpath);
	} else {
		array_init(&gen->foreign_libraries, heap_allocator());
		ptr_set_init(&gen->foreign_libraries_set, 32);
	}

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
	gen->multi = nullptr;
	gen->module_index = -1;
	gen->trace_enabled = (gb_get_env("ODIN_CB_TRACE", temporary_allocator()) != nullptr);
	array_init(&gen->objc_requests, heap_allocator());
	array_init(&gen->inlined_deps, heap_allocator());
	array_init(&gen->rtti_deps, heap_allocator());
	map_init(&gen->inlined_dep_map);
	array_init(&gen->asm_thunks, heap_allocator());
	string_map_init(&gen->asm_thunk_funcs);
	ptr_set_init(&gen->asm_referenced_procs, 32);
	return true;
}

gb_internal bool cb_init_generator(cbGenerator *gen, Checker *c) {
	return cb_init_generator_common(gen, c, true);
}

gb_internal void cb_destroy_worker_generator(cbGenerator *gen) {
	map_destroy(&gen->func_ids);
	map_destroy(&gen->anon_proc_ids);
	map_destroy(&gen->data_ids);
	map_destroy(&gen->proc_sigs);
	map_destroy(&gen->entity_names);
	map_destroy(&gen->map_cell_info_ids);
	map_destroy(&gen->map_info_ids);
	map_destroy(&gen->equal_proc_ids);
	map_destroy(&gen->hasher_proc_ids);
	map_destroy(&gen->soa_field_sizes_ids);
	string_map_destroy(&gen->string_literals);
	ptr_set_destroy(&gen->queued_procs);
	array_free(&gen->proc_queue);
	array_free(&gen->anon_procs);
	array_free(&gen->emitted_globals);
	array_free(&gen->nonconst_globals);
	string_map_destroy(&gen->objc_runtime_funcs);
	string_map_destroy(&gen->objc_selector_globals);
	array_free(&gen->objc_selector_names);
	string_map_destroy(&gen->objc_class_globals);
	array_free(&gen->objc_class_names);
	string_map_destroy(&gen->objc_class_impl_types);
	map_destroy(&gen->objc_ivar_globals);
	array_free(&gen->objc_ivar_types);
	map_destroy(&gen->debug_file_ids);
	if (gen->type_info_ids != nullptr) {
		gb_free(heap_allocator(), gen->type_info_ids);
		gen->type_info_ids = nullptr;
	}
	map_destroy(&gen->type_info_slot_by_hash);
	array_free(&gen->objc_requests);
	array_free(&gen->inlined_deps);
	array_free(&gen->rtti_deps);
	map_destroy(&gen->inlined_dep_map);
	for (cbAsmThunkRequest &req : gen->asm_thunks) {
		array_free(&req.params);
		array_free(&req.proc_refs);
	}
	array_free(&gen->asm_thunks);
	string_map_destroy(&gen->asm_thunk_funcs);
	ptr_set_destroy(&gen->asm_referenced_procs);
	array_free(&gen->foreign_libraries);
	ptr_set_destroy(&gen->foreign_libraries_set);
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
		u32 objc_init_linkage = (gen->multi != nullptr && !gen->is_objc_owner) ? CL_LINKAGE_IMPORT : CL_LINKAGE_LOCAL;
		gen->objc_init_id = cl_declare_func(gen->mod, "__$init_objc_names", objc_init_linkage, void_sig, &err);
	}

	ClSig *rt_sig = cl_sig_new(gen->default_cc);
	cl_sig_add_param(rt_sig, CL_I64, CL_PURPOSE_NORMAL);
	u32 rt_linkage = (gen->multi != nullptr) ? CL_LINKAGE_HIDDEN : CL_LINKAGE_LOCAL;
	ClFuncId startup_id = cl_declare_func(gen->mod, "__$startup_runtime", rt_linkage, rt_sig, &err);
	ClFuncId cleanup_id = cl_declare_func(gen->mod, "__$cleanup_runtime", rt_linkage, rt_sig, &err);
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
			if (gen->multi != nullptr && cb_entity_has_internal_dep(ge) && cb_entity_owner_index(gen, ge) != 0) {
				String tname = cb_nonconst_global_init_thunk_name(gen->multi, ge);
				char *tname_c = alloc_cstring(temporary_allocator(), tname);
				char *terr = nullptr;
				ClFuncId tfid = cl_declare_func(gen->mod, tname_c, CL_LINKAGE_IMPORT, rt_sig, &terr);
				if (tfid == CL_INVALID_ID) {
					cb_report_error("cl_declare_func(internal global init thunk) failed", terr);
					gen->had_error = true;
				} else {
					ClFuncRef tref = cl_import_func(gen->mod, p.func, tfid);
					cl_call(p.b, tref, &ctx_ptr, 1, nullptr, 0);
				}
				continue;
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

gb_internal void cb_add_platform_shims_and_libs(cbGenerator *gen) {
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
}

gb_internal bool cb_generate_code_single_module(cbGenerator *gen, CodeGenGlobalPlan const &plan, Fingerprint args_fingerprint) {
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

	// Pre-scan file-scope asm templates for procedure operands so they get hidden linkage.
	cb_collect_asm_referenced_procs(gen->info, &gen->asm_referenced_procs);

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
		if (gen->trace_enabled) gb_printf_err("[cb] emit type_info_data\n");
		cb_emit_type_info_data(gen);
		drain_queues();
	}
	if (!gen->had_error && cb_is_darwin_arm64()) {
		if (gen->trace_enabled) gb_printf_err("[cb] finalize objc_names\n");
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
	if (gen->trace_enabled) {
		gb_printf_err("[cb] finishing module to %.*s\n", LIT(obj_path));
	}
	char const *obj_path_c = alloc_cstring(temporary_allocator(), obj_path);
	ClCacheStats cache_stats = {};
	if (!cl_module_finish_to_file(gen->mod, obj_path_c, &cache_stats, &err)) {
		cb_report_error("cl_module_finish_to_file failed", err);
		return false;
	}
	if (gen->cache_enabled && (build_context.show_timings || build_context.show_debug_messages || gen->trace_enabled)) {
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
	if (gen->trace_enabled) {
		gb_printf_err("[cb] finished module ok\n");
	}

	array_add(&gen->output_object_paths, obj_path);
	if (gen->asm_thunks.count > 0) {
		String asm_obj_path = {};
		u64 asm_obj_hash = 0;
		if (!cb_emit_asm_thunks_object(gen, str_lit("main"), false, {}, &asm_obj_path, &asm_obj_hash)) {
			return false;
		}
		if (asm_obj_path.len > 0) {
			array_add(&gen->output_object_paths, asm_obj_path);
		}
	}
	cb_add_platform_shims_and_libs(gen);
	return true;
}

/* -------------------------------------------------------------------------- */
/* Multi-Module Semantic-Fingerprinted Cranelift Codegen                      */
/* -------------------------------------------------------------------------- */

struct cbManifestModule {
	u64                  module_id;
	u64                  key_hash;
	u64                  asm_object_hash;
	u32                  func_count;
	String               file_stem;
	Array<cbInlinedDep>  inlined_deps;
	Array<cbRttiDep>     rtti_deps;
	Array<cbObjcRequest> objc_requests;
};

struct cbMultiModule {
	i32                  index;
	u64                  module_id;
	String               file_stem;
	AstPackage          *pkg;
	i32                  shard_index;
	bool                 is_objc_module;
	Array<Entity *>      entities;

	Fingerprint          key;
	bool                 cached;
	String               obj_path;
	String               asm_obj_path;
	u64                  asm_object_hash;
	String               func_cache_path;
	u32                  func_count;
	ClCacheStats         cache_stats;
	f64                  lower_ms;
	f64                  finish_ms;
	f64                  elapsed_ms;
	i64                  sort_weight;
	bool                 had_error;

	Array<cbInlinedDep>  inlined_deps;
	Array<cbRttiDep>     rtti_deps;
	Array<cbObjcRequest> objc_requests;
	Array<Entity *>      discovered_foreign_libs;
};

struct cbMultiContext {
	Checker                  *checker;
	CheckerInfo              *info;
	CodeGenGlobalPlan const  *plan;
	char const               *triple;
	char const               *cpu_features;
	u32                       opt_level;
	bool                      emit_debug_lines;
	bool                      trace_enabled;
	i32                       objc_module_index;

	// Read-only ownership & deterministic naming maps during parallel lowering
	PtrMap<Entity *, i32>     entity_owner;
	PtrMap<Entity *, String>  entity_names;
	PtrMap<u64, Entity *>     entity_by_name_hash;
	PtrMap<u64, bool>         shared_rtti_equal_keys;
	PtrMap<u64, bool>         shared_rtti_hasher_keys;
	PtrMap<u64, bool>         shared_rtti_map_keys;

	Entity                   *type_table_entity;
	Entity                   *args_entity;
	Array<Entity *>           nonconst_globals;
	PtrMap<Entity *, Ast *>   global_init_exprs;
	PtrSet<Entity *>          static_global_set;
	PtrSet<Entity *>          asm_referenced_procs;

	Array<cbMultiModule *>    modules;
	Array<cbObjcRequest>      all_objc_requests;

	bool                      cache_enabled;
	String                    cache_dir;
	String                    manifest_path;
	gbFile                    cache_lock;
	bool                      cache_lock_open;
	bool                      need_sweep;
	u64                       config_hash;
	PtrMap<u64, cbManifestModule *> prev_manifest;
};

gb_internal String cb_lookup_multi_entity_name(cbMultiContext *multi, Entity *e) {
	if (multi == nullptr || e == nullptr) return {};
	if (String *found = map_get(&multi->entity_names, e)) {
		return *found;
	}
	return {};
}

gb_internal i32 cb_entity_owner_index(cbGenerator *gen, Entity *e) {
	if (gen == nullptr || gen->multi == nullptr || e == nullptr) return -1;
	if (i32 *found = map_get(&gen->multi->entity_owner, e)) {
		return *found;
	}
	return -1;
}

gb_internal bool cb_is_cross_module_callee(cbGenerator *gen, Entity *callee) {
	if (gen == nullptr || gen->multi == nullptr || callee == nullptr) return false;
	i32 owner = cb_entity_owner_index(gen, callee);
	return owner >= 0 && owner != gen->module_index;
}

gb_internal bool cb_multi_rtti_owns_equal(cbMultiContext *multi, u64 key) {
	if (multi == nullptr || key == 0) return false;
	return map_get(&multi->shared_rtti_equal_keys, key) != nullptr;
}

gb_internal bool cb_multi_rtti_owns_hasher(cbMultiContext *multi, u64 key) {
	if (multi == nullptr || key == 0) return false;
	return map_get(&multi->shared_rtti_hasher_keys, key) != nullptr;
}

gb_internal bool cb_multi_rtti_owns_map_info(cbMultiContext *multi, u64 key) {
	if (multi == nullptr || key == 0) return false;
	return map_get(&multi->shared_rtti_map_keys, key) != nullptr;
}

gb_internal bool cb_multi_has_asm_referenced_proc(cbMultiContext *multi, Entity *e) {
	if (multi == nullptr || e == nullptr) return false;
	return ptr_set_exists(&multi->asm_referenced_procs, e);
}

gb_internal String cb_nonconst_global_init_thunk_name(cbMultiContext *multi, Entity *ge) {
	String sym = cb_lookup_multi_entity_name(multi, ge);
	if (sym.len == 0) sym = cb_compute_deterministic_entity_name(ge, 0);
	gbString s = gb_string_make(permanent_allocator(), "__$init_g__");
	s = gb_string_append_length(s, sym.text, sym.len);
	return make_string(cast(u8 *)s, gb_string_length(s));
}

gb_internal u64 cb_callee_inline_fp(Entity *callee, bool emit_debug_lines) {
	if (callee == nullptr) return 0;
	DeclInfo *d = decl_info_of_entity(callee);
	DeclFingerprint *dfp = (d != nullptr) ? d->fingerprint : nullptr;
	Fingerprint h = {};
	fp_add(&h, dfp != nullptr ? dfp->hash : 0);
	if (emit_debug_lines) {
		fp_add(&h, dfp != nullptr ? dfp->locations : 0);
	}
	return h.hash;
}

gb_internal void cb_record_inlined_dep(cbGenerator *gen, Entity *callee) {
	if (!cb_is_cross_module_callee(gen, callee)) return;
	String name = cb_entity_name(gen, callee);
	u64 nh = wyhash(name.text, name.len, 0);
	if (map_get(&gen->inlined_dep_map, nh) != nullptr) return;
	u64 bfp = cb_callee_inline_fp(callee, gen->emit_debug_lines);
	map_set(&gen->inlined_dep_map, nh, bfp);
	array_add(&gen->inlined_deps, cbInlinedDep{nh, bfp});
}

// Pure read-only classifier matching cb_encode_const_bytes in cranelift_const.cpp.
// Guarantees package modules and default_module always agree on static vs runtime global init.
gb_internal bool cb_can_const_global_addr(Ast *expr, Type **out_type) {
	expr = unparen_expr(expr);
	if (expr == nullptr) return false;
	switch (expr->kind) {
	case Ast_Ident:
	case Ast_SelectorExpr: {
		if (expr->kind == Ast_SelectorExpr) {
			ast_node(se, SelectorExpr, expr);
			Entity *ve = entity_of_node(expr);
			if (ve != nullptr && ve->kind == Entity_Variable &&
			    ve->scope != nullptr &&
			    ((ve->scope->flags & (ScopeFlag_Global|ScopeFlag_File|ScopeFlag_Pkg)) != 0 || (ve->flags & EntityFlag_Static) != 0) &&
			    (ve->flags & EntityFlag_Using) == 0 &&
			    entity_variable_cold(ve)->thread_local_model.len == 0) {
				*out_type = ve->type;
				return *out_type != nullptr;
			}
			Type *base_t = nullptr;
			if (!cb_can_const_global_addr(se->expr, &base_t)) return false;
			Type *bt = base_type(base_t);
			if (bt->kind != Type_Struct || bt->Struct.is_raw_union || bt->Struct.soa_kind != StructSoa_None) {
				return false;
			}
			Selection sel = lookup_field(bt, se->selector->Ident.interned, false);
			if (sel.index.count == 0 || sel.indirect) return false;
			*out_type = sel.entity->type;
			return *out_type != nullptr;
		}
		Entity *ve = entity_of_node(expr);
		if (ve == nullptr || ve->kind != Entity_Variable) return false;
		if (ve->scope == nullptr ||
		    ((ve->scope->flags & (ScopeFlag_Global|ScopeFlag_File|ScopeFlag_Pkg)) == 0 && (ve->flags & EntityFlag_Static) == 0)) {
			return false;
		}
		if ((ve->flags & EntityFlag_Using) != 0 || entity_variable_cold(ve)->thread_local_model.len != 0) {
			return false;
		}
		*out_type = ve->type;
		return *out_type != nullptr;
	}
	case Ast_IndexExpr: {
		ast_node(ie, IndexExpr, expr);
		if (ie->index == nullptr || ie->index->tav.mode != Addressing_Constant) return false;
		Type *base_t = nullptr;
		if (!cb_can_const_global_addr(ie->expr, &base_t)) return false;
		Type *bt = base_type(base_t);
		if (bt->kind != Type_Array && bt->kind != Type_EnumeratedArray) return false;
		i64 count = bt->kind == Type_Array ? bt->Array.count : bt->EnumeratedArray.count;
		i64 idx = exact_value_to_i64(ie->index->tav.value());
		if (bt->kind == Type_EnumeratedArray) {
			idx -= exact_value_to_i64(*bt->EnumeratedArray.min_value);
		}
		if (idx < 0 || idx >= count) return false;
		*out_type = bt->kind == Type_Array ? bt->Array.elem : bt->EnumeratedArray.elem;
		return *out_type != nullptr;
	}
	}
	return false;
}

gb_internal bool cb_can_static_init_expr(Ast *expr, Type *type) {
	if (expr == nullptr || type == nullptr) return true;
	if (expr->kind == Ast_ParenExpr) {
		return cb_can_static_init_expr(expr->ParenExpr.expr, type);
	}
	Type *bt = base_type(type);
	if (expr->kind == Ast_SliceExpr && bt != nullptr && bt->kind == Type_Slice) {
		ast_node(se, SliceExpr, expr);
		Type *base_t = nullptr;
		if (!cb_can_const_global_addr(se->expr, &base_t)) return false;
		Type *abt = base_type(base_t);
		if (abt->kind != Type_Array && abt->kind != Type_EnumeratedArray) return false;
		i64 count = abt->kind == Type_Array ? abt->Array.count : abt->EnumeratedArray.count;
		i64 lo = 0;
		i64 hi = count;
		if (se->low != nullptr) {
			if (se->low->tav.mode != Addressing_Constant) return false;
			lo = exact_value_to_i64(se->low->tav.value());
		}
		if (se->high != nullptr) {
			if (se->high->tav.mode != Addressing_Constant) return false;
			hi = exact_value_to_i64(se->high->tav.value());
		}
		return lo >= 0 && lo <= hi && hi <= count;
	}
	if (expr->kind == Ast_UnaryExpr && expr->UnaryExpr.op.kind == Token_And && bt != nullptr && bt->kind == Type_Pointer) {
		Type *addr_t = nullptr;
		return cb_can_const_global_addr(expr->UnaryExpr.expr, &addr_t);
	}
	if (bt != nullptr && bt->kind == Type_Basic && bt->Basic.kind == Basic_any) {
		if (expr->tav.mode != Addressing_Constant) return false;
		ExactValue ev = expr->tav.value();
		Type *val_t = expr->tav.type;
		if (val_t == nullptr || is_type_any(val_t) || is_type_untyped(val_t)) {
			switch (ev.kind) {
			case ExactValue_Bool:     val_t = t_bool; break;
			case ExactValue_Integer:  val_t = t_int; break;
			case ExactValue_Float:
			case ExactValue_Rational: val_t = t_f64; break;
			case ExactValue_String:   val_t = t_string; break;
			case ExactValue_String16: val_t = t_string16; break;
			default:                  val_t = val_t != nullptr ? default_type(val_t) : nullptr; break;
			}
		}
		if (val_t == nullptr || ev.kind == ExactValue_Invalid) return true;
		return cb_can_static_init_expr(expr, val_t);
	}
	if (bt != nullptr && bt->kind == Type_Union) {
		if (expr->tav.mode != Addressing_Constant) return false;
		if (bt->Union.variants.count == 0) return true;
		ExactValue ev = expr->tav.value();
		Ast *val_expr = expr;
		while (ev.kind == ExactValue_Variant &&
		       (ev.variant_type == nullptr || are_types_identical(ev.variant_type, type))) {
			if (ev.value_variant == nullptr) return true;
			val_expr = ev.value_variant;
			ev = val_expr->tav.value();
		}
		Type *vt = ev.variant_type;
		if (vt == nullptr && ev.kind == ExactValue_Integer && big_int_cmp_zero(&ev.value_integer) == 0) return true;
		if (ev.kind == ExactValue_Invalid && (vt == nullptr || are_types_identical(vt, type))) return true;
		if (ev.kind == ExactValue_Compound && ev.value_compound != nullptr && ev.value_compound->kind == Ast_CompoundLit &&
		    (vt == nullptr || are_types_identical(vt, type)) &&
		    (ev.value_compound->tav.type == nullptr || are_types_identical(ev.value_compound->tav.type, type)) &&
		    ev.value_compound->CompoundLit.elems.count == 0) {
			return true;
		}
		if (ev.kind == ExactValue_Variant && ev.value_variant != nullptr) {
			val_expr = ev.value_variant;
			if (vt == nullptr || are_types_identical(vt, type)) {
				vt = type_of_expr(val_expr);
			}
			ev = val_expr->tav.value();
		}
		if (vt == t_untyped_nil) return true;
		if (vt == nullptr || are_types_identical(vt, type)) {
			if (ev.kind == ExactValue_Compound && ev.value_compound != nullptr && ev.value_compound->tav.type != nullptr &&
			    !are_types_identical(ev.value_compound->tav.type, type)) {
				vt = ev.value_compound->tav.type;
			} else if (val_expr != nullptr) {
				Type *st = type_of_expr(val_expr);
				if (st != nullptr && !are_types_identical(st, type)) {
					vt = st;
				}
			}
		}
		if (vt == nullptr || are_types_identical(vt, type)) {
			vt = cb_infer_union_variant_for_exact_value(bt, ev);
		}
		if (vt == nullptr) return false;
		if (vt == t_untyped_nil) return true;
		i64 tag_idx = cb_union_variant_index(bt, vt);
		if (tag_idx < 0) {
			Type *nv = cb_find_broadcast_or_nested_union_variant(bt, vt);
			if (nv == nullptr) return false;
			tag_idx = cb_union_variant_index(bt, nv);
			if (tag_idx < 0) return false;
			vt = nv;
		}
		if (val_expr->tav.mode != Addressing_Constant) return false;
		return cb_can_static_init_expr(val_expr, vt);
	}
	if (expr->tav.mode == Addressing_Constant) {
		ExactValue ev = expr->tav.value();
		if (bt->kind == Type_Array &&
		    (ev.kind == ExactValue_Bool || ev.kind == ExactValue_Integer || ev.kind == ExactValue_Float || ev.kind == ExactValue_Rational || ev.kind == ExactValue_Variant)) {
			return cb_can_static_init_expr(expr, bt->Array.elem);
		}
		switch (ev.kind) {
		case ExactValue_Bool:
		case ExactValue_Integer:
		case ExactValue_Float:
		case ExactValue_Rational:
		case ExactValue_String:
		case ExactValue_String16:
		case ExactValue_Pointer:
		case ExactValue_Typeid:
			return true;
		case ExactValue_Procedure:
			if (ev.value_procedure != nullptr && ev.value_procedure->kind == Ast_ProcLit) {
				Type *pt = type != nullptr ? type : ev.value_procedure->tav.type;
				Type *pbt = pt != nullptr ? base_type(pt) : nullptr;
				return pbt != nullptr && pbt->kind == Type_Proc;
			}
			return true;
		case ExactValue_Compound:
			if (ev.value_compound != nullptr && ev.value_compound->kind == Ast_CompoundLit) {
				Type *lit_t = ev.value_compound->tav.type;
				if (lit_t != nullptr && bt->kind == Type_Array &&
				    !are_types_identical(base_type(lit_t), bt)) {
					return false;
				}
				expr = ev.value_compound;
				break;
			}
			return false;
		default:
			return false;
		}
	}
	if (expr->kind == Ast_ProcLit) {
		Type *pt = type != nullptr ? type : expr->tav.type;
		Type *pbt = pt != nullptr ? base_type(pt) : nullptr;
		return pbt != nullptr && pbt->kind == Type_Proc;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Slice) {
		for (Ast *elem : expr->CompoundLit.elems) {
			if (!cb_can_static_init_expr(elem, bt->Slice.elem)) return false;
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_BitSet) {
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_BinaryExpr &&
			    (elem->BinaryExpr.op.kind == Token_RangeFull || elem->BinaryExpr.op.kind == Token_RangeHalf)) {
				if (elem->BinaryExpr.left->tav.mode != Addressing_Constant || elem->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
			} else if (elem->tav.mode != Addressing_Constant) {
				return false;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_BitField) {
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
			if (fi < 0 || fi >= bt->BitField.fields.count || vexpr->tav.mode != Addressing_Constant) return false;
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Matrix) {
		i64 total = bt->Matrix.row_count * bt->Matrix.column_count;
		for (isize i = 0; i < expr->CompoundLit.elems.count && i < total; i++) {
			if (!cb_can_static_init_expr(expr->CompoundLit.elems[i], bt->Matrix.elem)) return false;
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_EnumeratedArray) {
		i64 minv = exact_value_to_i64(*bt->EnumeratedArray.min_value);
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value()) - minv;
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value()) - minv;
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					if (lo <= hi && hi >= 0 && lo < bt->EnumeratedArray.count) {
						if (!cb_can_static_init_expr(elem->FieldValue.value, bt->EnumeratedArray.elem)) return false;
					}
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					if (!cb_can_static_init_expr(elem->FieldValue.value, bt->EnumeratedArray.elem)) return false;
					idx = exact_value_to_i64(fe->tav.value()) - minv + 1;
				} else {
					return false;
				}
			} else {
				if (idx < bt->EnumeratedArray.count) {
					if (!cb_can_static_init_expr(elem, bt->EnumeratedArray.elem)) return false;
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_SimdVector) {
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				if (elem->FieldValue.field->tav.mode != Addressing_Constant) return false;
				if (!cb_can_static_init_expr(elem->FieldValue.value, bt->SimdVector.elem)) return false;
				idx = exact_value_to_i64(elem->FieldValue.field->tav.value()) + 1;
			} else {
				if (idx < bt->SimdVector.count) {
					if (!cb_can_static_init_expr(elem, bt->SimdVector.elem)) return false;
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_FixedCapacityDynamicArray) {
		i64 cap = bt->FixedCapacityDynamicArray.capacity;
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					if (lo <= hi && lo < cap) {
						if (!cb_can_static_init_expr(elem->FieldValue.value, bt->FixedCapacityDynamicArray.elem)) return false;
					}
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					i64 k = exact_value_to_i64(fe->tav.value());
					if (k >= 0 && k < cap) {
						if (!cb_can_static_init_expr(elem->FieldValue.value, bt->FixedCapacityDynamicArray.elem)) return false;
					}
					idx = k + 1;
				} else {
					return false;
				}
			} else {
				if (idx < cap) {
					if (!cb_can_static_init_expr(elem, bt->FixedCapacityDynamicArray.elem)) return false;
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Array) {
		i64 idx = 0;
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
					i64 lo = exact_value_to_i64(fe->BinaryExpr.left->tav.value());
					i64 hi = exact_value_to_i64(fe->BinaryExpr.right->tav.value());
					if (fe->BinaryExpr.op.kind == Token_RangeHalf) hi -= 1;
					if (lo <= hi && hi >= 0 && lo < bt->Array.count) {
						if (!cb_can_static_init_expr(elem->FieldValue.value, bt->Array.elem)) return false;
					}
					idx = hi + 1;
				} else if (fe->tav.mode == Addressing_Constant) {
					if (!cb_can_static_init_expr(elem->FieldValue.value, bt->Array.elem)) return false;
					idx = exact_value_to_i64(fe->tav.value()) + 1;
				} else {
					return false;
				}
			} else {
				if (idx < bt->Array.count) {
					if (!cb_can_static_init_expr(elem, bt->Array.elem)) return false;
				}
				idx++;
			}
		}
		return true;
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Struct && bt->Struct.soa_kind == StructSoa_Fixed) {
		Type *elem_t = base_type(bt->Struct.soa_elem);
		for (Ast *elem : expr->CompoundLit.elems) {
			if (elem->kind == Ast_FieldValue) {
				Ast *fe = elem->FieldValue.field;
				if (!cb_can_static_init_expr(elem->FieldValue.value, elem_t)) return false;
				if (fe->kind == Ast_BinaryExpr && (fe->BinaryExpr.op.kind == Token_RangeFull || fe->BinaryExpr.op.kind == Token_RangeHalf)) {
					if (fe->BinaryExpr.left->tav.mode != Addressing_Constant || fe->BinaryExpr.right->tav.mode != Addressing_Constant) return false;
				} else if (fe->tav.mode != Addressing_Constant) {
					return false;
				}
			} else {
				if (!cb_can_static_init_expr(elem, elem_t)) return false;
			}
		}
		return true;
	}
	if ((expr->kind == Ast_CallExpr && expr->CallExpr.args.count == 1) || expr->kind == Ast_TypeCast) {
		Ast *arg = (expr->kind == Ast_CallExpr) ? expr->CallExpr.args[0] : expr->TypeCast.expr;
		Type *st = arg->tav.type != nullptr ? base_type(arg->tav.type) : nullptr;
		if (bt->kind == Type_Struct && bt->Struct.soa_kind == StructSoa_Fixed &&
		    st != nullptr && st->kind == Type_Array && bt->Struct.soa_count == st->Array.count) {
			return cb_can_static_init_expr(arg, st);
		}
		if (bt->kind == Type_Array &&
		    st != nullptr && st->kind == Type_Struct && st->Struct.soa_kind == StructSoa_Fixed &&
		    st->Struct.soa_count == bt->Array.count) {
			return cb_can_static_init_expr(arg, st);
		}
	}
	if (expr->kind == Ast_CompoundLit && bt->kind == Type_Struct && !bt->Struct.is_raw_union && bt->Struct.soa_kind == StructSoa_None) {
		for (isize i = 0; i < expr->CompoundLit.elems.count; i++) {
			Ast *elem = expr->CompoundLit.elems[i];
			if (elem->kind == Ast_FieldValue) {
				String fname = elem->FieldValue.field->Ident.token.string;
				Selection sel = lookup_field(bt, string_interner_insert(fname), false, true);
				if (sel.entity == nullptr) return false;
				if (!cb_can_static_init_expr(elem->FieldValue.value, sel.entity->type)) return false;
			} else if (i < bt->Struct.fields.count) {
				Entity *f = bt->Struct.fields[i];
				if (!cb_can_static_init_expr(elem, f->type)) return false;
			}
		}
		return true;
	}
	return false;
}

gb_internal bool cb_is_static_global(Entity *e, Ast *init_expr) {
	if (e == nullptr || e->Variable.is_foreign) return true;
	if (init_expr == nullptr || cb_is_zero_sized(e->type)) return true;
	return cb_can_static_init_expr(init_expr, e->type);
}

gb_internal bool cb_ensure_dir_recursive(String path) {
	if (path.len == 0) return false;
	if (cache_path_kind(path) == CachePath_Directory) return true;
	TEMPORARY_ALLOCATOR_GUARD();
	gbString cur = gb_string_make_reserve(temporary_allocator(), path.len + 1);
	for (isize i = 0; i < path.len; i++) {
		char ch = cast(char)path.text[i];
		cur = gb_string_append_length(cur, &ch, 1);
		if ((ch == '/' || ch == '\\') && i > 0) {
			String prefix = make_string(cast(u8 *)cur, gb_string_length(cur));
			if (cache_path_kind(prefix) == CachePath_Missing) {
				check_if_exists_directory_otherwise_create(prefix);
			}
		}
	}
	if (cache_path_kind(path) == CachePath_Missing) {
		check_if_exists_directory_otherwise_create(path);
	}
	return cache_path_kind(path) == CachePath_Directory;
}

gb_internal String cb_sanitize_stem(gbAllocator a, String s) {
	gbString out = gb_string_make_reserve(a, s.len + 1);
	for (isize i = 0; i < s.len; i++) {
		u8 c = s.text[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		          (c >= '0' && c <= '9') || c == '_' || c == '-';
		char r = ok ? cast(char)c : '_';
		out = gb_string_append_length(out, &r, 1);
	}
	if (gb_string_length(out) == 0) {
		out = gb_string_appendc(out, "pkg");
	}
	return make_string(cast(u8 *)out, gb_string_length(out));
}

gb_internal i32 cb_shard_count_for_pkg(isize proc_count) {
	if (proc_count <= 180) return 1;
	if (proc_count <= 360) return 2;
	if (proc_count <= 720) return 4;
	if (proc_count <= 1440) return 8;
	if (proc_count <= 2880) return 16;
	return 32;
}

gb_internal u64 cb_multi_config_hash(char const *triple, char const *cpu_features, u32 opt_level, Fingerprint args_fingerprint, String compiler_bytes) {
	Fingerprint compiler_fp = {};
	fp_add(&compiler_fp, compiler_bytes);

	Fingerprint cfg = {};
	fp_add(&cfg, str_lit("cranelift-multi-v1"));
	fp_add(&cfg, compiler_fp.hash);
	fp_add(&cfg, args_fingerprint.hash);
	fp_add(&cfg, make_string_c(triple));
	fp_add(&cfg, make_string_c(cpu_features));
	fp_add(&cfg, opt_level);
	fp_add(&cfg, build_context.optimization_level);
	fp_add(&cfg, build_context.ODIN_DEBUG);
	fp_add(&cfg, build_context.debug_line_tables_only);
	fp_add(&cfg, build_context.build_mode);
	fp_add(&cfg, build_context.command_kind);
	fp_add(&cfg, build_context.no_bounds_check);
	fp_add(&cfg, build_context.ODIN_DISABLE_ASSERT);
	fp_add(&cfg, build_context.no_rtti);
	fp_add(&cfg, build_context.no_crt);
	fp_add(&cfg, build_context.no_entry_point);
	fp_add(&cfg, build_context.no_type_assert);
	fp_add(&cfg, build_context.emit_downcast_assert);
	fp_add(&cfg, build_context.integer_division_by_zero_behaviour);
	fp_add(&cfg, build_context.max_simd_align);
	fp_add(&cfg, build_context.ODIN_VALGRIND_SUPPORT);
	fp_add(&cfg, build_context.sanitizer_flags);
	fp_add(&cfg, build_context.minimum_os_version_string);
	fp_add(&cfg, build_context.minimum_glibc_version);
	fp_add(&cfg, build_context.source_code_location_info);
	fp_add(&cfg, build_context.microarch);
	fp_add(&cfg, build_context.target_features_string);
	fp_add(&cfg, str_lit("cranelift-asm-v1"));
	if (build_context.metrics.os == TargetOs_darwin) {
		fp_add(&cfg, str_lit("darwin-objc-v1"));
	}
	return cfg.hash;
}

gb_internal String cb_cached_obj_filename(gbAllocator a, String stem, u64 key_hash) {
	char const *ext = (build_context.metrics.os == TargetOs_windows) ? "obj" : "o";
	gbString s = gb_string_make(a, "");
	s = gb_string_append_fmt(s, "object-%.*s-%016llx.%s", LIT(stem), cast(unsigned long long)key_hash, ext);
	return make_string(cast(u8 *)s, gb_string_length(s));
}

gb_internal String cb_cached_asm_obj_filename(gbAllocator a, String stem, u64 asm_hash) {
	char const *ext = (build_context.metrics.os == TargetOs_windows) ? "obj" : "o";
	gbString s = gb_string_make(a, "");
	s = gb_string_append_fmt(s, "object-%.*s-asm-%016llx.%s", LIT(stem), cast(unsigned long long)asm_hash, ext);
	return make_string(cast(u8 *)s, gb_string_length(s));
}

gb_internal String cb_cached_func_filename(gbAllocator a, String stem) {
	gbString s = gb_string_make(a, "");
	s = gb_string_append_fmt(s, "funcs-%.*s.clcache", LIT(stem));
	return make_string(cast(u8 *)s, gb_string_length(s));
}

gb_internal bool cb_file_exists_nonempty(String path) {
	if (cache_path_kind(path) != CachePath_File) return false;
	gbFile f = {};
	if (gb_file_open(&f, alloc_cstring(temporary_allocator(), path)) != gbFileError_None) {
		return false;
	}
	i64 sz = gb_file_size(&f);
	gb_file_close(&f);
	return sz > 0;
}

struct cbManifestHeader {
	char magic[4];
	u32  version;
	u64  checksum;
	u64  config_hash;
	u64  module_count;
};
GB_STATIC_ASSERT(gb_size_of(cbManifestHeader) == 32);

gb_internal bool cb_read_manifest(cbMultiContext *multi) {
	String data = cache_read_file(multi->manifest_path, 0, permanent_allocator());
	if (data.len < gb_size_of(cbManifestHeader)) return false;

	auto const *hdr = cast(cbManifestHeader const *)data.text;
	if (gb_memcompare(hdr->magic, "CLMC", 4) != 0 || hdr->version != 3) {
		return false;
	}
	if (hdr->config_hash != multi->config_hash) {
		return false;
	}
	u8 const *payload = data.text + 16;
	isize payload_len = data.len - 16;
	u64 expected_csum = wyhash(payload, payload_len, 0x434c4d43ull);
	if (hdr->checksum != expected_csum) {
		return false;
	}

	u8 const *p = data.text + gb_size_of(cbManifestHeader);
	u8 const *end = data.text + data.len;

	auto read_bytes = [&](void *dst, isize n) -> bool {
		if (n < 0 || end - p < n) return false;
		if (n > 0) gb_memmove(dst, p, cast(size_t)n);
		p += n;
		return true;
	};

	for (u64 mi = 0; mi < hdr->module_count; mi++) {
		u64 mod_id = 0, key_hash = 0, asm_object_hash = 0;
		u32 stem_len = 0, func_count = 0, inl_count = 0, rtti_count = 0, objc_count = 0;
		if (!read_bytes(&mod_id, 8) ||
		    !read_bytes(&key_hash, 8) ||
		    !read_bytes(&asm_object_hash, 8) ||
		    !read_bytes(&stem_len, 4) ||
		    !read_bytes(&func_count, 4) ||
		    !read_bytes(&inl_count, 4) ||
		    !read_bytes(&rtti_count, 4) ||
		    !read_bytes(&objc_count, 4)) {
			return false;
		}
		if (cast(isize)stem_len > end - p) return false;
		String stem = make_string(cast(u8 *)p, cast(isize)stem_len);
		p += stem_len;

		cbManifestModule *rec = permanent_alloc_item<cbManifestModule>();
		rec->module_id = mod_id;
		rec->key_hash = key_hash;
		rec->asm_object_hash = asm_object_hash;
		rec->func_count = func_count;
		rec->file_stem = stem;
		array_init(&rec->inlined_deps, heap_allocator(), 0, cast(isize)inl_count);
		array_init(&rec->rtti_deps, heap_allocator(), 0, cast(isize)rtti_count);
		array_init(&rec->objc_requests, heap_allocator(), 0, cast(isize)objc_count);

		for (u32 k = 0; k < inl_count; k++) {
			cbInlinedDep dep = {};
			if (!read_bytes(&dep.callee_name_hash, 8) || !read_bytes(&dep.callee_body_fp, 8)) {
				return false;
			}
			array_add(&rec->inlined_deps, dep);
		}
		for (u32 k = 0; k < rtti_count; k++) {
			u8 kind = 0;
			u64 tkey = 0;
			if (!read_bytes(&kind, 1) || !read_bytes(&tkey, 8)) {
				return false;
			}
			array_add(&rec->rtti_deps, cbRttiDep{cast(cbRttiDepKind)kind, tkey});
		}
		for (u32 k = 0; k < objc_count; k++) {
			u8 kind = 0;
			u32 nlen = 0;
			if (!read_bytes(&kind, 1) || !read_bytes(&nlen, 4)) return false;
			if (cast(isize)nlen > end - p) return false;
			String rname = make_string(cast(u8 *)p, cast(isize)nlen);
			p += nlen;
			array_add(&rec->objc_requests, cbObjcRequest{cast(cbObjcReqKind)kind, rname});
		}
		map_set(&multi->prev_manifest, mod_id, rec);
	}
	return p == end;
}

gb_internal bool cb_write_manifest(cbMultiContext *multi) {
	TEMPORARY_ALLOCATOR_GUARD();
	Array<u8> buf = {};
	array_init(&buf, temporary_allocator(), 0, 4096);

	auto push_bytes = [&](void const *src, isize n) {
		if (n <= 0) return;
		isize old = buf.count;
		array_resize(&buf, old + n);
		gb_memmove(buf.data + old, src, cast(size_t)n);
	};

	cbManifestHeader hdr = {};
	gb_memmove(hdr.magic, "CLMC", 4);
	hdr.version = 3;
	hdr.checksum = 0;
	hdr.config_hash = multi->config_hash;
	hdr.module_count = cast(u64)multi->modules.count;
	push_bytes(&hdr, gb_size_of(hdr));

	for (cbMultiModule *m : multi->modules) {
		u32 stem_len = cast(u32)m->file_stem.len;
		u32 func_count = m->func_count;
		u32 inl_count = cast(u32)m->inlined_deps.count;
		u32 rtti_count = cast(u32)m->rtti_deps.count;
		u32 objc_count = cast(u32)m->objc_requests.count;
		push_bytes(&m->module_id, 8);
		push_bytes(&m->key.hash, 8);
		push_bytes(&m->asm_object_hash, 8);
		push_bytes(&stem_len, 4);
		push_bytes(&func_count, 4);
		push_bytes(&inl_count, 4);
		push_bytes(&rtti_count, 4);
		push_bytes(&objc_count, 4);
		push_bytes(m->file_stem.text, m->file_stem.len);
		for (cbInlinedDep const &dep : m->inlined_deps) {
			push_bytes(&dep.callee_name_hash, 8);
			push_bytes(&dep.callee_body_fp, 8);
		}
		for (cbRttiDep const &rd : m->rtti_deps) {
			u8 kind = cast(u8)rd.kind;
			push_bytes(&kind, 1);
			push_bytes(&rd.type_key, 8);
		}
		for (cbObjcRequest const &req : m->objc_requests) {
			u8 kind = cast(u8)req.kind;
			u32 nlen = cast(u32)req.name.len;
			push_bytes(&kind, 1);
			push_bytes(&nlen, 4);
			push_bytes(req.name.text, req.name.len);
		}
	}

	u64 csum = wyhash(buf.data + 16, buf.count - 16, 0x434c4d43ull);
	gb_memmove(buf.data + 8, &csum, 8);

	String part = make_string(buf.data, buf.count);
	return file_write_atomic(multi->manifest_path, &part, 1);
}

gb_internal void cb_sweep_stale_cache_files(cbMultiContext *multi) {
	TEMPORARY_ALLOCATOR_GUARD();
	StringSet live = {};
	string_set_init(&live, gb_max(64, multi->modules.count * 2));
	defer (string_set_destroy(&live));

	for (cbMultiModule *m : multi->modules) {
		string_set_add(&live, cb_cached_obj_filename(temporary_allocator(), m->file_stem, m->key.hash));
		string_set_add(&live, cb_cached_func_filename(temporary_allocator(), m->file_stem));
		if (m->asm_object_hash != 0) {
			string_set_add(&live, cb_cached_asm_obj_filename(temporary_allocator(), m->file_stem, m->asm_object_hash));
		}
	}

	Array<FileInfo> files = {};
	defer (cache_free_directory(&files));
	if (read_directory(multi->cache_dir, &files) != ReadDirectory_None) {
		return;
	}
	for (FileInfo const &file : files) {
		if (file.is_dir) continue;
		if (string_set_exists(&live, file.name)) continue;
		bool removable = false;
		if (string_starts_with(file.name, str_lit("object-")) &&
		    (string_ends_with(file.name, str_lit(".o")) || string_ends_with(file.name, str_lit(".obj")))) {
			removable = true;
		} else if (string_starts_with(file.name, str_lit("funcs-")) &&
		           string_ends_with(file.name, str_lit(".clcache"))) {
			removable = true;
		} else if (string_ends_with(file.name, str_lit(".tmp")) ||
		           string_contains_string(file.name, str_lit(".tmp."))) {
			removable = true;
		}
		if (removable) {
			cache_remove_file(file.fullpath);
		}
	}
}

gb_internal void cb_open_multi_cache(cbMultiContext *multi, Fingerprint args_fingerprint) {
	if (build_context.fingerprint_mode != Fingerprint_ReuseObjects) return;
	if (fp_incomplete.load(std::memory_order_relaxed)) return;

	TEMPORARY_ALLOCATOR_GUARD();
	String root = build_context.fingerprint_dir;
	if (root.len == 0) {
		root = cache_base_directory();
	}
	String compiler = cache_read_file(odin_executable_path());
	if (compiler.len == 0) return;

	String input = multi->checker->parser->init_fullpath;
	Fingerprint id = {};
	fp_add(&id, str_lit("cranelift-multi"));
	fp_add(&id, input);
	fp_add(&id, multi->info->init_package != nullptr ? multi->info->init_package->is_single_file : false);
	fp_add(&id, build_context.command_kind);
	fp_add(&id, build_context.metrics.os);
	fp_add(&id, build_context.metrics.arch);
	fp_add(&id, build_context.build_mode);

	String name = path_last_element_spelled(input);
	if (name.len == 0 || name == "." || name == "..") {
		name = str_lit("project");
	}
	gbString dir_buf = gb_string_make(permanent_allocator(), "");
	dir_buf = gb_string_append_fmt(dir_buf, "%.*s/%.*s-%016llx", LIT(root), LIT(name), cast(unsigned long long)id.hash);
	multi->cache_dir = make_string(cast(u8 *)dir_buf, gb_string_length(dir_buf));

	if (!cb_ensure_dir_recursive(multi->cache_dir)) {
		return;
	}

	multi->manifest_path = concatenate_strings(permanent_allocator(), multi->cache_dir, str_lit("/manifest.clinc"));
	String lock_path = concatenate_strings(temporary_allocator(), multi->cache_dir, str_lit("/cache.lock"));
	if (!file_open_locked(&multi->cache_lock, lock_path)) {
		return;
	}
	multi->cache_lock_open = true;

	u8 dirty = 0;
	multi->need_sweep = !gb_file_read_at(&multi->cache_lock, &dirty, 1, 0) || dirty != 0;
	dirty = 1;
	if (!gb_file_write_at(&multi->cache_lock, &dirty, 1, 0)) {
		gb_file_close(&multi->cache_lock);
		multi->cache_lock_open = false;
		return;
	}

	multi->config_hash = cb_multi_config_hash(multi->triple, multi->cpu_features, multi->opt_level, args_fingerprint, compiler);
	multi->cache_enabled = true;
	map_init(&multi->prev_manifest);
	if (!cb_read_manifest(multi)) {
		map_clear(&multi->prev_manifest);
		multi->need_sweep = true;
	}
}

gb_internal void cb_close_multi_cache(cbMultiContext *multi, bool success) {
	if (multi->cache_lock_open) {
		if (success) {
			u8 clean = 0;
			gb_file_write_at(&multi->cache_lock, &clean, 1, 0);
		}
		gb_file_close(&multi->cache_lock);
		multi->cache_lock_open = false;
	}
}

gb_internal void cb_ensure_entity_fingerprinted(FingerprintContext *fpc, Entity *e) {
	if (e == nullptr) return;
	if (e->interface_fingerprint.load(std::memory_order_relaxed) == 0) {
		fp_interface(fpc, e);
	}
	DeclInfo *d = decl_info_of_entity(e);
	if (d != nullptr) {
		DeclFingerprint *fp = d->fingerprint;
		if (fp == nullptr || (fp->flags & DeclFingerprint_Sealed) == 0) {
			fp_declaration(fpc, d);
		}
	}
}

gb_internal bool cb_entity_has_internal_dep(Entity *e) {
	if (e == nullptr) return false;
	if ((e->flags & EntityFlag_CustomLinkage_Internal) != 0) return true;
	DeclInfo *d = decl_info_of_entity(e);
	if (d == nullptr) return false;
	if (d->fingerprint != nullptr && (d->fingerprint->flags & DeclFingerprint_InternalLinkage) != 0) {
		return true;
	}
	TEMPORARY_ALLOCATOR_GUARD();
	PtrSet<Entity *> visited = {};
	ptr_set_init(&visited, 16);
	defer (ptr_set_destroy(&visited));
	Array<DeclInfo *> stack = {};
	array_init(&stack, temporary_allocator(), 0, 16);
	array_add(&stack, d);
	while (stack.count > 0) {
		DeclInfo *cur = array_pop(&stack);
		FOR_PTR_SET(dep, cur->deps) {
			if (dep == nullptr) continue;
			if ((dep->flags & EntityFlag_CustomLinkage_Internal) != 0) {
				return true;
			}
			if (dep->kind != Entity_Procedure && dep->kind != Entity_Variable) {
				if (!ptr_set_update(&visited, dep)) {
					if (DeclInfo *dd = decl_info_of_entity(dep)) {
						array_add(&stack, dd);
					}
				}
			}
		}
	}
	return false;
}

gb_internal Entity *cb_find_enclosing_file_entity(Entity *e) {
	if (e == nullptr || e->decl_info == nullptr) return nullptr;
	for (DeclInfo *d = enclosing_proc_decl(e->decl_info); d != nullptr; d = enclosing_proc_decl(d)) {
		Entity *parent = d->entity.load(std::memory_order_relaxed);
		if (parent != nullptr && parent->scope != nullptr && (parent->scope->flags & ScopeFlag_File) != 0) {
			return parent;
		}
	}
	return nullptr;
}

gb_internal void cb_build_multi_plan(cbMultiContext *multi, cbGenerator *top_gen) {
	CheckerInfo *info = multi->info;
	map_init(&multi->entity_owner);
	map_init(&multi->entity_names);
	map_init(&multi->entity_by_name_hash);
	map_init(&multi->shared_rtti_equal_keys, 512);
	map_init(&multi->shared_rtti_hasher_keys, 256);
	map_init(&multi->shared_rtti_map_keys, 256);
	array_init(&multi->nonconst_globals, heap_allocator());
	map_init(&multi->global_init_exprs);
	ptr_set_init(&multi->static_global_set, 512);
	ptr_set_init(&multi->asm_referenced_procs, 32);
	array_init(&multi->modules, heap_allocator());
	array_init(&multi->all_objc_requests, heap_allocator());

	cb_collect_asm_referenced_procs(info, &multi->asm_referenced_procs);

	// 1. Collect all required foreign libraries up-front so cached modules never miss a link flag.
	for (Entity *lib : multi->plan->foreign_libraries) {
		cb_add_foreign_library(top_gen, lib);
	}
	for (Entity *lib : info->required_foreign_imports_through_force) {
		cb_add_foreign_library(top_gen, lib);
	}

	multi->type_table_entity = cb_find_runtime_entity(top_gen, str_lit("type_table"));
	multi->args_entity = cb_find_runtime_entity(top_gen, str_lit("args__"));

	// 2. Collect all planned file-scope entities (+ PolyConstArg nested procs + runtime helpers).
	PtrSet<Entity *> planned_set = {};
	ptr_set_init(&planned_set, 4096);
	defer (ptr_set_destroy(&planned_set));

	Array<Entity *> planned_entities = {};
	array_init(&planned_entities, heap_allocator(), 0, 4096);
	defer (array_free(&planned_entities));

	auto add_planned = [&](Entity *e) -> bool {
		if (e == nullptr) return false;
		if (e == multi->type_table_entity || e == multi->args_entity) return false;
		if (e->kind == Entity_Procedure) {
			if (e->Procedure.is_foreign) {
				cb_add_foreign_library(top_gen, entity_procedure_cold(e)->foreign_library);
				return false;
			}
			if (e->type != nullptr && is_type_polymorphic(e->type)) return false;
			// For executables with an entry point, default_module emits the C entry point
			// (main / wmain / mainCRTStartup) directly in cb_emit_startup_and_main.
			if (build_context.build_mode == BuildMode_Executable && !build_context.no_entry_point &&
			    e->pkg == info->runtime_package) {
				String ln = entity_procedure_cold(e)->link_name;
				if (ln == "main" || ln == "wmain" || ln == "mainCRTStartup") {
					return false;
				}
			}
		} else if (e->kind == Entity_Variable) {
			if (e->Variable.is_foreign) {
				cb_add_foreign_library(top_gen, entity_variable_cold(e)->foreign_library);
				return false;
			}
		} else {
			return false;
		}
		if (ptr_set_update(&planned_set, e)) return false;
		array_add(&planned_entities, e);
		return true;
	};

	// Scan all live entities from CheckerInfo
	for (Entity *e : info->entities) {
		if (e == nullptr) continue;
		if (e->kind == Entity_Procedure) {
			if (e->Procedure.is_foreign) {
				if (e->min_dep_count.load(std::memory_order_relaxed) != 0 || (e->flags & EntityFlag_Require) != 0) {
					cb_add_foreign_library(top_gen, entity_procedure_cold(e)->foreign_library);
				}
				continue;
			}
			bool is_file = (e->scope != nullptr && (e->scope->flags & ScopeFlag_File) != 0);
			bool is_poly_const_arg = ((e->flags & EntityFlag_PolyConstArg) != 0);
			if (!is_file && !is_poly_const_arg) continue;
			if (fp_is_live_declaration(e) ||
			    e->min_dep_count.load(std::memory_order_relaxed) != 0 ||
			    e->Procedure.is_export ||
			    (e->flags & EntityFlag_Require) != 0) {
				add_planned(e);
			}
		} else if (e->kind == Entity_Variable) {
			if (e->Variable.is_foreign) {
				if (e->min_dep_count.load(std::memory_order_relaxed) != 0 || (e->flags & EntityFlag_Require) != 0) {
					cb_add_foreign_library(top_gen, entity_variable_cold(e)->foreign_library);
				}
				continue;
			}
			if (e->scope == nullptr || (e->scope->flags & ScopeFlag_File) == 0) continue;
			if (!e->Variable.is_global) continue;
			if (fp_is_live_declaration(e) ||
			    e->min_dep_count.load(std::memory_order_relaxed) != 0 ||
			    e->Variable.is_export) {
				add_planned(e);
			}
		}
	}

	// Globals in variable_init_order: record init_expr and classify static vs non-const
	for (DeclInfo *d : info->variable_init_order) {
		if (d == nullptr) continue;
		Entity *e = d->entity;
		if (e == nullptr || e->kind != Entity_Variable) continue;
		if (e->scope == nullptr || (e->scope->flags & ScopeFlag_File) == 0) continue;
		if (e == multi->type_table_entity || e == multi->args_entity) continue;
		if (e->min_dep_count.load(std::memory_order_relaxed) == 0 && !e->Variable.is_export) continue;
		add_planned(e);
		if (d->init_expr != nullptr) {
			map_set(&multi->global_init_exprs, e, d->init_expr);
		}
		if (cb_is_static_global(e, d->init_expr)) {
			ptr_set_add(&multi->static_global_set, e);
		} else {
			array_add(&multi->nonconst_globals, e);
		}
	}

	// Explicitly include entry point, init/fini/test procs, and testing.runner
	if (build_context.command_kind == Command_test) {
		for (Entity *tp : info->testing_procedures) add_planned(tp);
		if (AstPackage *testing_pkg = get_core_package(info, str_lit("testing"))) {
			if (Entity *runner_ent = scope_lookup_current(testing_pkg->scope, string_interner_insert(str_lit("runner")))) {
				add_planned(runner_ent);
			}
		}
	} else if (info->entry_point != nullptr) {
		add_planned(info->entry_point);
	}
	for (Entity *ie : info->init_procedures) add_planned(ie);
	for (Entity *fe : info->fini_procedures) add_planned(fe);
	FOR_PTR_SET(ape, multi->asm_referenced_procs) {
		if (ape != nullptr && ape->kind == Entity_Procedure &&
		    ape->scope != nullptr && (ape->scope->flags & ScopeFlag_File) != 0) {
			add_planned(ape);
		}
	}

	// Explicitly include ALL base:runtime helpers that Cranelift can synthesize calls to,
	// plus their transitive checked dependencies.
	char const *const rt_helper_names[] = {
		"__init_context",
		"_windows_setup_args",
		"memory_equal",
		"cstring_len",
		"cstring16_len",
		"cstring16_eq",
		"map_seed_from_map_data",
		"__dynamic_map_get",
		"__dynamic_map_set",
		"default_hasher_string",
		"default_hasher_string16",
		"default_hasher_cstring",
		"default_hasher_cstring16",
		"default_hasher_f64",
		"default_hasher_complex128",
		"default_hasher_quaternion256",
		"divti3",
		"udivti3",
		"modti3",
		"umodti3",
		"floattidf",
		"floattidf_unsigned",
		"fixsfti",
		"fixunssfti",
		"fixdfti",
		"fixunsdfti",
		"optional_value_check_with_context",
		"optional_value_check_contextless",
		"array_len_mismatch_error",
		"unroll_tail_error_with_context",
		"unroll_tail_error_contextless",
		"string_decode_rune",
		"string_decode_last_rune",
		"string16_decode_rune",
		"string16_decode_last_rune",
		"__type_info_of",
		"mem_alloc_bytes",
		"mem_free",
	};

	Array<Entity *> rt_work = {};
	array_init(&rt_work, temporary_allocator());
	auto try_add_rt_helper = [&](Entity *e) {
		if (e == nullptr || e->kind != Entity_Procedure || e->Procedure.is_foreign) return;
		DeclInfo *d = decl_info_of_entity(e);
		bool is_checked = (e->min_dep_count.load(std::memory_order_relaxed) != 0) ||
		                  (d != nullptr && d->proc != nullptr &&
		                   d->proc->proc_checked_state.load(std::memory_order_relaxed) == ProcCheckedState_Checked);
		if (!is_checked) return;
		if (add_planned(e)) {
			array_add(&rt_work, e);
		}
	};
	for (isize i = 0; i < cast(isize)gb_count_of(rt_helper_names); i++) {
		try_add_rt_helper(cb_find_runtime_proc(top_gen, rt_helper_names[i]));
	}
	if (!build_context.no_bounds_check) {
		try_add_rt_helper(cb_find_runtime_proc(top_gen, "bounds_check_error_with_context"));
		try_add_rt_helper(cb_find_runtime_proc(top_gen, "bounds_check_error_contextless"));
		try_add_rt_helper(cb_find_runtime_proc(top_gen, "slice_expr_error_lo_hi_with_context"));
		try_add_rt_helper(cb_find_runtime_proc(top_gen, "slice_expr_error_lo_hi_contextless"));
	}
	if (build_context.emit_downcast_assert) {
		try_add_rt_helper(cb_find_runtime_proc(top_gen, "downcast_assertion_check_with_context"));
		try_add_rt_helper(cb_find_runtime_proc(top_gen, "downcast_assertion_check_contextless"));
	}
	if (char const *hfixed = runtime_default_hasher_fixed_name(info)) {
		try_add_rt_helper(cb_find_runtime_proc(top_gen, hfixed));
	}
	// Transitively include checked deps of any newly added runtime helpers
	for (isize wi = 0; wi < rt_work.count; wi++) {
		Entity *re = rt_work[wi];
		DeclInfo *d = decl_info_of_entity(re);
		if (d == nullptr) continue;
		FOR_PTR_SET(dep, d->deps) {
			if (dep == nullptr || dep->scope == nullptr || (dep->scope->flags & ScopeFlag_File) == 0) continue;
			if (dep->kind == Entity_Procedure) {
				try_add_rt_helper(dep);
			} else if (dep->kind == Entity_Variable && dep->Variable.is_global) {
				add_planned(dep);
			}
		}
	}

	// Ensure all planned entities have sealed fingerprints when incremental mode is active.
	if (build_context.fingerprint_mode == Fingerprint_ReuseObjects && !fp_incomplete.load(std::memory_order_relaxed)) {
		FingerprintContext fpc = {};
		fpc.info = info;
		map_init(&fpc.compounds);
		defer (map_destroy(&fpc.compounds));
		for (Entity *e : planned_entities) {
			cb_ensure_entity_fingerprinted(&fpc, e);
		}
		if (multi->type_table_entity != nullptr) cb_ensure_entity_fingerprinted(&fpc, multi->type_table_entity);
		if (multi->args_entity != nullptr) cb_ensure_entity_fingerprinted(&fpc, multi->args_entity);
	}

	// 3. Sort planned entities deterministically WITHOUT using token.pos.offset as primary key
	//    so blank-line shifts never reorder or rename symbols.
	auto entity_det_cmp = [](void const *ap, void const *bp) -> i32 {
		Entity *a = *cast(Entity *const *)ap;
		Entity *b = *cast(Entity *const *)bp;
		String apkg = (a->pkg != nullptr) ? a->pkg->fullpath : str_lit("");
		String bpkg = (b->pkg != nullptr) ? b->pkg->fullpath : str_lit("");
		i32 c = string_compare(apkg, bpkg);
		if (c != 0) return c;
		String af = (a->file != nullptr) ? a->file->fullpath : str_lit("");
		String bf = (b->file != nullptr) ? b->file->fullpath : str_lit("");
		c = string_compare(af, bf);
		if (c != 0) return c;
		c = string_compare(a->token.string, b->token.string);
		if (c != 0) return c;
		if (a->kind != b->kind) return a->kind < b->kind ? -1 : 1;
		Type *at = (a->kind == Entity_Procedure && proc_entity_full_type(a) != nullptr) ? proc_entity_full_type(a) : a->type;
		Type *bt = (b->kind == Entity_Procedure && proc_entity_full_type(b) != nullptr) ? proc_entity_full_type(b) : b->type;
		u64 ah = at != nullptr ? type_hash_canonical_type(default_type(at)) : 0;
		u64 bh = bt != nullptr ? type_hash_canonical_type(default_type(bt)) : 0;
		if (ah != bh) return ah < bh ? -1 : 1;
		u64 aifp = a->interface_fingerprint.load(std::memory_order_relaxed);
		u64 bifp = b->interface_fingerprint.load(std::memory_order_relaxed);
		if (aifp != bifp) return aifp < bifp ? -1 : 1;
		DeclInfo *ad = decl_info_of_entity(a);
		DeclInfo *bd = decl_info_of_entity(b);
		u64 adfp = (ad != nullptr && ad->fingerprint != nullptr) ? ad->fingerprint->hash : 0;
		u64 bdfp = (bd != nullptr && bd->fingerprint != nullptr) ? bd->fingerprint->hash : 0;
		if (adfp != bdfp) return adfp < bdfp ? -1 : 1;
		if (a->token.pos.offset != b->token.pos.offset) {
			return a->token.pos.offset < b->token.pos.offset ? -1 : 1;
		}
		return 0;
	};
	if (planned_entities.count > 1) {
		gb_sort_array(planned_entities.data, planned_entities.count, entity_det_cmp);
	}

	// 4. Compute deterministic unique symbol names for all planned entities (+ runtime.type_table / args__).
	StringSet used_names = {};
	string_set_init(&used_names, gb_max(256, planned_entities.count * 2));
	defer (string_set_destroy(&used_names));

	auto register_entity_name = [&](Entity *e) {
		if (e == nullptr) return;
		bool is_fixed_link = false;
		if (e->kind == Entity_Procedure) {
			is_fixed_link = e->Procedure.is_foreign || e->Procedure.is_export ||
			                (e->flags & (EntityFlag_CustomLinkName|EntityFlag_CustomLinkage_Strong|EntityFlag_Require)) != 0;
		} else if (e->kind == Entity_Variable) {
			is_fixed_link = e->Variable.is_foreign || e->Variable.is_export ||
			                (e->flags & EntityFlag_CustomLinkName) != 0;
		}
		String name = cb_compute_deterministic_entity_name(e, 0);
		if (!is_fixed_link) {
			u64 dis = 1;
			while (string_set_exists(&used_names, name)) {
				name = cb_compute_deterministic_entity_name(e, dis++);
			}
			string_set_add(&used_names, name);
		}
		map_set(&multi->entity_names, e, name);
		u64 nh = wyhash(name.text, name.len, 0);
		map_set(&multi->entity_by_name_hash, nh, e);
	};

	if (multi->type_table_entity != nullptr) register_entity_name(multi->type_table_entity);
	if (multi->args_entity != nullptr) register_entity_name(multi->args_entity);
	for (Entity *e : planned_entities) {
		register_entity_name(e);
	}

	// 5. Create module 0 (__$default) and optional Darwin __$objc_init module.
	cbMultiModule *def_mod = permanent_alloc_item<cbMultiModule>();
	def_mod->index = 0;
	def_mod->file_stem = str_lit("__$default");
	def_mod->module_id = wyhash(def_mod->file_stem.text, def_mod->file_stem.len, 0x1111ull);
	array_init(&def_mod->entities, heap_allocator());
	array_init(&def_mod->inlined_deps, heap_allocator());
	array_init(&def_mod->rtti_deps, heap_allocator());
	array_init(&def_mod->objc_requests, heap_allocator());
	array_init(&def_mod->discovered_foreign_libs, heap_allocator());
	array_add(&multi->modules, def_mod);

	multi->objc_module_index = -1;
	if (cb_is_darwin_arm64()) {
		cbMultiModule *objc_mod = permanent_alloc_item<cbMultiModule>();
		objc_mod->index = cast(i32)multi->modules.count;
		objc_mod->is_objc_module = true;
		objc_mod->file_stem = str_lit("__$objc_init");
		objc_mod->module_id = wyhash(objc_mod->file_stem.text, objc_mod->file_stem.len, 0x1112ull);
		array_init(&objc_mod->entities, heap_allocator());
		array_init(&objc_mod->inlined_deps, heap_allocator());
		array_init(&objc_mod->rtti_deps, heap_allocator());
		array_init(&objc_mod->objc_requests, heap_allocator());
		array_init(&objc_mod->discovered_foreign_libs, heap_allocator());
		array_add(&multi->modules, objc_mod);
		multi->objc_module_index = objc_mod->index;
	}

	if (multi->type_table_entity != nullptr) {
		map_set(&multi->entity_owner, multi->type_table_entity, 0);
	}
	if (multi->args_entity != nullptr) {
		map_set(&multi->entity_owner, multi->args_entity, 0);
	}

	// 6. Group file-scope planned entities by package (separating nested PolyConstArg procs to attach after).
	struct cbPkgGroup {
		AstPackage     *pkg;
		String          fullpath;
		Array<Entity *> entities;
		isize           proc_count;
	};
	PtrMap<AstPackage *, isize> pkg_group_idx = {};
	map_init(&pkg_group_idx);
	defer (map_destroy(&pkg_group_idx));

	Array<cbPkgGroup> pkg_groups = {};
	array_init(&pkg_groups, heap_allocator());
	defer ({
		for (auto &pg : pkg_groups) array_free(&pg.entities);
		array_free(&pkg_groups);
	});

	Array<Entity *> nested_poly_procs = {};
	array_init(&nested_poly_procs, temporary_allocator());

	for (Entity *e : planned_entities) {
		bool is_file = (e->scope != nullptr && (e->scope->flags & ScopeFlag_File) != 0);
		if (!is_file) {
			array_add(&nested_poly_procs, e);
			continue;
		}
		AstPackage *pkg = e->pkg;
		isize gidx = -1;
		if (isize *found = map_get(&pkg_group_idx, pkg)) {
			gidx = *found;
		} else {
			gidx = pkg_groups.count;
			cbPkgGroup pg = {};
			pg.pkg = pkg;
			pg.fullpath = (pkg != nullptr) ? pkg->fullpath : str_lit("");
			array_init(&pg.entities, heap_allocator());
			array_add(&pkg_groups, pg);
			map_set(&pkg_group_idx, pkg, gidx);
		}
		array_add(&pkg_groups[gidx].entities, e);
		if (e->kind == Entity_Procedure) {
			pkg_groups[gidx].proc_count++;
		}
	}

	// Sort packages deterministically by fullpath
	if (pkg_groups.count > 1) {
		gb_sort_array(pkg_groups.data, pkg_groups.count, [](void const *ap, void const *bp) -> i32 {
			cbPkgGroup const *a = cast(cbPkgGroup const *)ap;
			cbPkgGroup const *b = cast(cbPkgGroup const *)bp;
			return string_compare(a->fullpath, b->fullpath);
		});
	}

	// 7. Create package shards (modules 1..N) and populate entity_owner.
	PtrMap<AstPackage *, i32> pkg_first_module = {};
	map_init(&pkg_first_module);
	defer (map_destroy(&pkg_first_module));

	for (cbPkgGroup const &pg : pkg_groups) {
		if (pg.entities.count == 0) continue;
		i32 K = cb_shard_count_for_pkg(pg.proc_count);
		String raw_name = (pg.pkg != nullptr && pg.pkg->name.len != 0) ? pg.pkg->name : str_lit("pkg");
		String safe_name = cb_sanitize_stem(temporary_allocator(), raw_name);
		u64 pkg_hash = wyhash(pg.fullpath.text, pg.fullpath.len, 0x2222ull);

		i32 base_mod_idx = cast(i32)multi->modules.count;
		map_set(&pkg_first_module, pg.pkg, base_mod_idx);

		Array<cbMultiModule *> shards = {};
		array_init(&shards, temporary_allocator(), 0, K);
		for (i32 s = 0; s < K; s++) {
			cbMultiModule *m = permanent_alloc_item<cbMultiModule>();
			m->index = base_mod_idx + s;
			m->pkg = pg.pkg;
			m->shard_index = s;
			gbString stem = gb_string_make(permanent_allocator(), "");
			if (K == 1) {
				stem = gb_string_append_fmt(stem, "%.*s_%08llx", LIT(safe_name), cast(unsigned long long)(pkg_hash & 0xffffffffull));
			} else {
				stem = gb_string_append_fmt(stem, "%.*s_%08llx_s%d", LIT(safe_name), cast(unsigned long long)(pkg_hash & 0xffffffffull), s);
			}
			m->file_stem = make_string(cast(u8 *)stem, gb_string_length(stem));
			Fingerprint mid = {};
			fp_add(&mid, pg.fullpath);
			fp_add(&mid, cast(u64)s);
			fp_add(&mid, cast(u64)K);
			m->module_id = mid.hash;
			array_init(&m->entities, heap_allocator());
			array_init(&m->inlined_deps, heap_allocator());
			array_init(&m->rtti_deps, heap_allocator());
			array_init(&m->objc_requests, heap_allocator());
			array_init(&m->discovered_foreign_libs, heap_allocator());
			array_add(&shards, m);
			array_add(&multi->modules, m);
		}

		bool is_runtime_pkg = (pg.pkg == info->runtime_package);
		for (Entity *e : pg.entities) {
			i32 shard = 0;
			if (K > 1) {
				if (cb_entity_has_internal_dep(e)) {
					shard = 0;
				} else if (is_runtime_pkg && e->token.string.len != 0) {
					// Group polymorphic runtime helpers (append_elem, delete_dynamic_array, etc.)
					// by name so identical CLIF stencils deduplicate within the same shard.
					u64 nh = wyhash(e->token.string.text, e->token.string.len, 0x4444ull);
					shard = cast(i32)(nh % cast(u64)K);
				} else {
					String name = cb_lookup_multi_entity_name(multi, e);
					u64 nh = wyhash(name.text, name.len, 0x4444ull);
					shard = cast(i32)(nh % cast(u64)K);
				}
			}
			cbMultiModule *target = shards[shard];
			array_add(&target->entities, e);
			map_set(&multi->entity_owner, e, target->index);
		}
	}

	// 8. Attach nested PolyConstArg procs to the exact same module as their enclosing file-scope entity.
	for (Entity *e : nested_poly_procs) {
		Entity *owner_e = cb_find_enclosing_file_entity(e);
		i32 target_idx = -1;
		if (owner_e != nullptr) {
			if (i32 *found = map_get(&multi->entity_owner, owner_e)) {
				target_idx = *found;
			}
		}
		if (target_idx < 0 && e->pkg != nullptr) {
			if (i32 *found = map_get(&pkg_first_module, e->pkg)) {
				target_idx = *found;
			}
		}
		if (target_idx < 0) {
			target_idx = 0;
		}
		array_add(&multi->modules[target_idx]->entities, e);
		map_set(&multi->entity_owner, e, target_idx);
	}

	// 9. Precompute canonical keys of __$equal and __$hasher procs guaranteed emitted by default_module RTTI.
	if (!build_context.no_rtti && info->runtime_package != nullptr &&
	    t_type_info != nullptr && t_type_info_variant != nullptr &&
	    info->type_info_types_hash_map.count > 0) {
		auto record_equal = [&](auto &&self, Type *t) -> void {
			if (t == nullptr) return;
			Type *bt = base_type(t);
			u64 key = type_hash_canonical_type(default_type(bt));
			if (key == 0 || map_get(&multi->shared_rtti_equal_keys, key) != nullptr) return;
			map_set(&multi->shared_rtti_equal_keys, key, true);
			i64 sz = type_size_of(bt);
			if (sz == 0) return;
			if (bt->kind == Type_Struct && !bt->Struct.is_raw_union && !is_type_simple_compare(bt)) {
				for (isize i = 0; i < bt->Struct.fields.count; i++) {
					Entity *f = bt->Struct.fields[i];
					if (!cb_is_zero_sized(f->type)) self(self, f->type);
				}
			} else if ((bt->kind == Type_Array || bt->kind == Type_EnumeratedArray || bt->kind == Type_Matrix || bt->kind == Type_SimdVector) && !is_type_simple_compare(bt)) {
				Type *elem = nullptr;
				if (bt->kind == Type_Array) elem = bt->Array.elem;
				else if (bt->kind == Type_EnumeratedArray) elem = bt->EnumeratedArray.elem;
				else elem = base_array_type(bt);
				self(self, elem);
			} else if (bt->kind == Type_Union && !(is_type_union_maybe_pointer(bt) && is_type_simple_compare(bt))) {
				for (isize i = 0; i < bt->Union.variants.count; i++) {
					Type *vt = bt->Union.variants[i];
					if (!cb_is_zero_sized(vt)) self(self, vt);
				}
			}
		};
		auto record_hasher = [&](auto &&self, Type *t) -> void {
			if (t == nullptr) return;
			Type *ct = core_type(t);
			u64 key = type_hash_canonical_type(default_type(ct));
			if (key == 0 || map_get(&multi->shared_rtti_hasher_keys, key) != nullptr) return;
			map_set(&multi->shared_rtti_hasher_keys, key, true);
			if (type_size_of(ct) == 0 || is_type_simple_compare(ct)) return;
			if (ct->kind == Type_Struct) {
				for (isize i = 0; i < ct->Struct.fields.count; i++) {
					Entity *f = ct->Struct.fields[i];
					if (!cb_is_zero_sized(f->type)) self(self, f->type);
				}
			} else if (ct->kind == Type_Union) {
				if (is_type_union_maybe_pointer(ct)) {
					self(self, ct->Union.variants[0]);
				} else {
					for (isize i = 0; i < ct->Union.variants.count; i++) {
						Type *vt = ct->Union.variants[i];
						if (!cb_is_zero_sized(vt)) self(self, vt);
					}
				}
			} else if (ct->kind == Type_Array || ct->kind == Type_EnumeratedArray || ct->kind == Type_Matrix || ct->kind == Type_SimdVector) {
				Type *elem = nullptr;
				i64 count = 0;
				if (ct->kind == Type_Array) { elem = ct->Array.elem; count = ct->Array.count; }
				else if (ct->kind == Type_EnumeratedArray) { elem = ct->EnumeratedArray.elem; count = ct->EnumeratedArray.count; }
				else if (ct->kind == Type_Matrix) { elem = base_array_type(ct); count = matrix_type_total_internal_elems(ct); }
				else { elem = base_array_type(ct); count = ct->SimdVector.count; }
				if (count > 0 && type_size_of(elem) > 0) self(self, elem);
			}
		};

		isize count = info->type_info_types_hash_map.count;
		for (isize i = 0; i < count; i++) {
			auto const &tt = info->type_info_types_hash_map[i];
			Type *t = tt.type;
			if (t == nullptr || t == t_invalid || tt.hash == 0) continue;
			if ((t->kind == Type_Struct || t->kind == Type_Union) &&
			    is_type_comparable(t) && !is_type_simple_compare(t)) {
				record_equal(record_equal, t);
			} else if (t->kind == Type_Map) {
				u64 mkey = type_hash_canonical_type(default_type(t));
				if (mkey != 0) map_set(&multi->shared_rtti_map_keys, mkey, true);
				record_hasher(record_hasher, t->Map.key);
				record_equal(record_equal, t->Map.key);
			}
		}
	}
}

gb_internal void cb_compute_pkg_module_fingerprint(cbMultiContext *multi, cbMultiModule *m) {
	TEMPORARY_ALLOCATOR_GUARD();
	Fingerprint key = {};
	fp_add(&key, str_lit("cb-pkg-mod-v2"));
	fp_add(&key, m->module_id);
	fp_add(&key, cast(u64)m->entities.count);

	Array<u64> elem_hashes = {};
	array_init(&elem_hashes, temporary_allocator(), 0, m->entities.count);

	for (Entity *e : m->entities) {
		Fingerprint eh = {};
		String sym = cb_lookup_multi_entity_name(multi, e);
		fp_add(&eh, sym);
		fp_add(&eh, cast(u64)e->kind);
		fp_add(&eh, e->interface_fingerprint.load(std::memory_order_relaxed));

		DeclInfo *d = decl_info_of_entity(e);
		DeclFingerprint *dfp = (d != nullptr) ? d->fingerprint : nullptr;

		if (e->kind == Entity_Variable) {
			Ast **init_ptr = map_get(&multi->global_init_exprs, e);
			bool has_init = (init_ptr != nullptr && *init_ptr != nullptr);
			bool is_static = ptr_set_exists(&multi->static_global_set, e) || !has_init;
			bool is_internal_nonconst = !is_static && has_init && cb_entity_has_internal_dep(e);
			fp_add(&eh, cast(u64)((is_static ? 1 : 0) | (is_internal_nonconst ? 2 : 0)));
			if ((is_static || is_internal_nonconst) && has_init) {
				fp_add(&eh, dfp != nullptr ? dfp->hash : 0);
				if (multi->emit_debug_lines) {
					fp_add(&eh, dfp != nullptr ? dfp->locations : 0);
				}
			} else {
				// Non-const or zero global: owner module only emits zero-init with size/align/layout.
				fp_add(&eh, fp_optional_layout(e->type));
			}
		} else {
			fp_add(&eh, dfp != nullptr ? dfp->hash : 0);
			if (multi->emit_debug_lines) {
				fp_add(&eh, dfp != nullptr ? dfp->locations : 0);
			}
		}
		array_add(&elem_hashes, eh.hash);
	}
	fp_add_sorted_hashes(&key, elem_hashes);
	m->key = key;
}

gb_internal void cb_collect_all_objc_requests(cbMultiContext *multi) {
	array_clear(&multi->all_objc_requests);
	StringSet seen = {};
	string_set_init(&seen, 128);
	defer (string_set_destroy(&seen));

	for (cbMultiModule *m : multi->modules) {
		if (m->is_objc_module) continue;
		for (cbObjcRequest const &req : m->objc_requests) {
			gbString key_buf = gb_string_make(temporary_allocator(), "");
			key_buf = gb_string_append_fmt(key_buf, "%u:", cast(unsigned)req.kind);
			key_buf = gb_string_append_length(key_buf, req.name.text, req.name.len);
			String k = make_string(cast(u8 *)key_buf, gb_string_length(key_buf));
			if (!string_set_update(&seen, k)) {
				array_add(&multi->all_objc_requests, req);
			}
		}
	}
	if (multi->all_objc_requests.count > 1) {
		gb_sort_array(multi->all_objc_requests.data, multi->all_objc_requests.count, [](void const *ap, void const *bp) -> i32 {
			cbObjcRequest const *a = cast(cbObjcRequest const *)ap;
			cbObjcRequest const *b = cast(cbObjcRequest const *)bp;
			if (a->kind != b->kind) return a->kind < b->kind ? -1 : 1;
			return string_compare(a->name, b->name);
		});
	}
}

gb_internal void cb_compute_objc_module_fingerprint(cbMultiContext *multi) {
	if (multi->objc_module_index < 0) return;
	cbMultiModule *objc_mod = multi->modules[multi->objc_module_index];
	CheckerInfo *info = multi->info;
	Fingerprint key = {};
	fp_add(&key, str_lit("cb-objc-mod-v1"));
	fp_add(&key, objc_mod->module_id);

	auto hash_ent_ref = [&](Entity *e) {
		if (e == nullptr) {
			fp_add(&key, cast(u64)0);
			return;
		}
		fp_add(&key, cast(u64)1);
		String sym = cb_lookup_multi_entity_name(multi, e);
		if (sym.len == 0) sym = cb_compute_deterministic_entity_name(e, 0);
		fp_add(&key, sym);
		fp_add(&key, e->interface_fingerprint.load(std::memory_order_relaxed));
	};

	TEMPORARY_ALLOCATOR_GUARD();
	Array<Entity *> sorted_impls = {};
	array_init(&sorted_impls, temporary_allocator(), 0, info->objc_class_implementations.count);
	for (Entity *e : info->objc_class_implementations) array_add(&sorted_impls, e);
	if (sorted_impls.count > 1) {
		gb_sort_array(sorted_impls.data, sorted_impls.count, [](void const *ap, void const *bp) -> i32 {
			Entity *a = *cast(Entity *const *)ap;
			Entity *b = *cast(Entity *const *)bp;
			return string_compare(a->TypeName.objc_class_name, b->TypeName.objc_class_name);
		});
	}
	fp_add(&key, cast(u64)sorted_impls.count);
	for (Entity *e : sorted_impls) {
		fp_add(&key, e->TypeName.objc_class_name);
		if (e->TypeName.objc_superclass != nullptr) {
			fp_add(&key, e->TypeName.objc_superclass->Named.type_name->TypeName.objc_class_name);
		}
		if (e->TypeName.objc_ivar != nullptr) {
			fp_add(&key, fp_optional_layout(e->TypeName.objc_ivar));
		}
		hash_ent_ref(e->TypeName.objc_context_provider);
		if (Array<ObjcMethodData> *methods = map_get(&info->objc_method_implementations, e->type)) {
			fp_add(&key, cast(u64)methods->count);
			for (ObjcMethodData const &md : *methods) {
				fp_add(&key, md.ac.objc_name);
				fp_add(&key, md.ac.objc_selector);
				fp_add(&key, cast(u64)md.ac.objc_is_class_method);
				hash_ent_ref(md.proc_entity);
			}
		}
	}
	fp_add(&key, cast(u64)multi->all_objc_requests.count);
	for (cbObjcRequest const &req : multi->all_objc_requests) {
		fp_add(&key, cast(u64)req.kind);
		fp_add(&key, req.name);
	}
	objc_mod->key = key;
}

gb_internal void cb_compute_default_module_fingerprint(cbMultiContext *multi, cbGenerator *top_gen) {
	cbMultiModule *def = multi->modules[0];
	CheckerInfo *info = multi->info;
	Fingerprint key = {};
	fp_add(&key, str_lit("cb-default-mod-v1"));
	fp_add(&key, def->module_id);

	auto hash_ent_ref = [&](Entity *e) {
		if (e == nullptr) {
			fp_add(&key, cast(u64)0);
			return;
		}
		fp_add(&key, cast(u64)1);
		String sym = cb_lookup_multi_entity_name(multi, e);
		if (sym.len == 0) sym = cb_compute_deterministic_entity_name(e, 0);
		fp_add(&key, sym);
		fp_add(&key, e->interface_fingerprint.load(std::memory_order_relaxed));
	};

	hash_ent_ref(multi->type_table_entity);
	hash_ent_ref(multi->args_entity);
	hash_ent_ref(info->entry_point);

	// Well-known runtime procs called directly from default_module
	hash_ent_ref(cb_find_runtime_proc(top_gen, "__init_context"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "_windows_setup_args"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "memory_equal"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "cstring16_eq"));
	if (char const *hfixed = runtime_default_hasher_fixed_name(info)) {
		hash_ent_ref(cb_find_runtime_proc(top_gen, hfixed));
	}
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_string"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_string16"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_cstring"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_cstring16"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_f64"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_complex128"));
	hash_ent_ref(cb_find_runtime_proc(top_gen, "default_hasher_quaternion256"));

	// Command_test metadata
	if (build_context.command_kind == Command_test) {
		fp_add(&key, cast(u64)info->testing_procedures.count);
		for (Entity *tp : info->testing_procedures) {
			fp_add(&key, tp->pkg != nullptr ? tp->pkg->name : str_lit(""));
			fp_add(&key, tp->token.string);
			hash_ent_ref(tp);
		}
		if (AstPackage *testing_pkg = get_core_package(info, str_lit("testing"))) {
			Entity *runner_ent = scope_lookup_current(testing_pkg->scope, string_interner_insert(str_lit("runner")));
			hash_ent_ref(runner_ent);
		}
	}

	// @(init) and @(fini) procedures
	fp_add(&key, cast(u64)info->init_procedures.count);
	for (Entity *ie : info->init_procedures) hash_ent_ref(ie);
	fp_add(&key, cast(u64)info->fini_procedures.count);
	for (Entity *fe : info->fini_procedures) hash_ent_ref(fe);

	// Non-const global initializers in exact variable_init_order
	fp_add(&key, cast(u64)multi->nonconst_globals.count);
	for (Entity *ge : multi->nonconst_globals) {
		i32 *ow = map_get(&multi->entity_owner, ge);
		bool via_thunk = cb_entity_has_internal_dep(ge) && (ow == nullptr || *ow != 0);
		hash_ent_ref(ge);
		fp_add(&key, cast(u64)(via_thunk ? 1 : 0));
		if (!via_thunk) {
			DeclInfo *d = decl_info_of_entity(ge);
			DeclFingerprint *dfp = (d != nullptr) ? d->fingerprint : nullptr;
			fp_add(&key, dfp != nullptr ? dfp->hash : 0);
			if (multi->emit_debug_lines) {
				fp_add(&key, dfp != nullptr ? dfp->locations : 0);
			}
		}
	}

	// Any nested PolyConstArg procs owned by default_module
	fp_add(&key, cast(u64)def->entities.count);
	for (Entity *e : def->entities) {
		hash_ent_ref(e);
		DeclInfo *d = decl_info_of_entity(e);
		DeclFingerprint *dfp = (d != nullptr) ? d->fingerprint : nullptr;
		fp_add(&key, dfp != nullptr ? dfp->hash : 0);
		if (multi->emit_debug_lines) {
			fp_add(&key, dfp != nullptr ? dfp->locations : 0);
		}
	}

	// Type_Info table (sorted by canonical hash matching cb_emit_type_info_data)
	if (!build_context.no_rtti && info->runtime_package != nullptr &&
	    t_type_info != nullptr && t_type_info_variant != nullptr) {
		isize count = info->type_info_types_hash_map.count;
		fp_add(&key, cast(u64)count);
		struct cbTiFp { Type *type; u64 hash; };
		Array<cbTiFp> entries = {};
		array_init(&entries, temporary_allocator(), 0, count);
		for (isize i = 0; i < count; i++) {
			auto const &tt = info->type_info_types_hash_map[i];
			if (tt.type == nullptr || tt.type == t_invalid || tt.hash == 0) continue;
			array_add(&entries, cbTiFp{tt.type, tt.hash});
		}
		if (entries.count > 1) {
			gb_sort_array(entries.data, entries.count, [](void const *ap, void const *bp) -> i32 {
				cbTiFp const *a = cast(cbTiFp const *)ap;
				cbTiFp const *b = cast(cbTiFp const *)bp;
				if (a->hash != b->hash) return a->hash < b->hash ? -1 : 1;
				return 0;
			});
		}
		fp_add(&key, cast(u64)entries.count);
		for (cbTiFp const &te : entries) {
			Type *t = te.type;
			fp_add(&key, te.hash);
			fp_add(&key, fp_optional_layout(t));
			fp_add(&key, cast(u64)type_info_flags_of_type(t));
			switch (t->kind) {
			case Type_Named: {
				Entity *tn = t->Named.type_name;
				fp_add(&key, tn->token.string);
				fp_add(&key, tn->pkg ? tn->pkg->name : str_lit(""));
				if (DeclInfo *pd = tn->parent_proc_decl.load()) {
					Entity *pe = pd->entity.load();
					if (pe && pe->kind == Entity_Procedure) fp_add(&key, pe->token.string);
				}
				fp_position(&key, tn->token.pos);
				break;
			}
			case Type_Struct:
				fp_add(&key, cast(u64)t->Struct.fields.count);
				for (isize k = 0; k < t->Struct.fields.count; k++) {
					Entity *f = t->Struct.fields[k];
					fp_add(&key, f->token.string);
					fp_add(&key, cast(u64)cb_struct_field_flags(f));
					if (t->Struct.tags != nullptr) fp_add(&key, t->Struct.tags[k]);
				}
				break;
			case Type_BitField:
				fp_add(&key, cast(u64)t->BitField.fields.count);
				for (isize k = 0; k < t->BitField.fields.count; k++) {
					fp_add(&key, t->BitField.fields[k]->token.string);
					fp_add(&key, cast(u64)t->BitField.bit_sizes[k]);
					if (t->BitField.tags != nullptr) fp_add(&key, t->BitField.tags[k]);
				}
				break;
			case Type_Enum:
				fp_add(&key, cast(u64)t->Enum.fields.count);
				for (isize k = 0; k < t->Enum.fields.count; k++) {
					fp_add(&key, t->Enum.fields[k]->token.string);
					fp_add(&key, cast(u64)exact_value_to_i64(t->Enum.fields[k]->Constant.value));
				}
				break;
			}
		}
	}

	def->key = key;
}

gb_internal bool cb_try_reuse_cached_module(cbMultiContext *multi, cbMultiModule *m) {
	if (!multi->cache_enabled) return false;
	cbManifestModule **rec_ptr = map_get(&multi->prev_manifest, m->module_id);
	if (rec_ptr == nullptr || *rec_ptr == nullptr) return false;
	cbManifestModule *rec = *rec_ptr;
	if (rec->key_hash != m->key.hash) return false;
	if (rec->file_stem != m->file_stem) return false;

	// Verify every recorded cross-module inlined callee still exists with exact same body fingerprint.
	for (cbInlinedDep const &dep : rec->inlined_deps) {
		Entity **ep = map_get(&multi->entity_by_name_hash, dep.callee_name_hash);
		if (ep == nullptr || *ep == nullptr) return false;
		u64 cur_fp = cb_callee_inline_fp(*ep, multi->emit_debug_lines);
		if (cur_fp != dep.callee_body_fp) return false;
	}
	// Verify every shared RTTI symbol imported from default_module is still emitted by default_module.
	for (cbRttiDep const &rd : rec->rtti_deps) {
		if (rd.kind == cbRttiDep_Equal) {
			if (map_get(&multi->shared_rtti_equal_keys, rd.type_key) == nullptr) return false;
		} else if (rd.kind == cbRttiDep_Hasher) {
			if (map_get(&multi->shared_rtti_hasher_keys, rd.type_key) == nullptr) return false;
		} else if (rd.kind == cbRttiDep_MapInfo) {
			if (map_get(&multi->shared_rtti_map_keys, rd.type_key) == nullptr) return false;
		} else {
			return false;
		}
	}

	TEMPORARY_ALLOCATOR_GUARD();
	String obj_name = cb_cached_obj_filename(temporary_allocator(), m->file_stem, m->key.hash);
	String obj_path = concatenate3_strings(permanent_allocator(), multi->cache_dir, str_lit("/"), obj_name);
	if (!cb_file_exists_nonempty(obj_path)) return false;

	String asm_obj_path = {};
	if (rec->asm_object_hash != 0) {
		String asm_name = cb_cached_asm_obj_filename(temporary_allocator(), m->file_stem, rec->asm_object_hash);
		asm_obj_path = concatenate3_strings(permanent_allocator(), multi->cache_dir, str_lit("/"), asm_name);
		String asm_bytes = cache_read_file(asm_obj_path, 0, temporary_allocator());
		if (asm_bytes.len <= 0 || cb_asm_hash_obj_bytes(asm_bytes.text, asm_bytes.len) != rec->asm_object_hash) {
			return false;
		}
	}

	m->cached = true;
	m->obj_path = obj_path;
	m->asm_obj_path = asm_obj_path;
	m->asm_object_hash = rec->asm_object_hash;
	m->func_count = rec->func_count;
	array_clear(&m->inlined_deps);
	for (cbInlinedDep const &dep : rec->inlined_deps) {
		array_add(&m->inlined_deps, dep);
	}
	array_clear(&m->rtti_deps);
	for (cbRttiDep const &rd : rec->rtti_deps) {
		array_add(&m->rtti_deps, rd);
	}
	array_clear(&m->objc_requests);
	for (cbObjcRequest const &req : rec->objc_requests) {
		array_add(&m->objc_requests, req);
	}
	return true;
}

gb_internal void cb_assign_active_module_paths(cbMultiContext *multi, cbMultiModule *m) {
	TEMPORARY_ALLOCATOR_GUARD();
	if (multi->cache_enabled) {
		String obj_name = cb_cached_obj_filename(temporary_allocator(), m->file_stem, m->key.hash);
		m->obj_path = concatenate3_strings(permanent_allocator(), multi->cache_dir, str_lit("/"), obj_name);
		String fc_name = cb_cached_func_filename(temporary_allocator(), m->file_stem);
		m->func_cache_path = concatenate3_strings(permanent_allocator(), multi->cache_dir, str_lit("/"), fc_name);
	} else {
		char const *ext = (build_context.metrics.os == TargetOs_windows) ? "obj" : "o";
		gbString tname = gb_string_make(temporary_allocator(), "");
		tname = gb_string_append_fmt(tname, "cranelift_%.*s.%s", LIT(m->file_stem), ext);
		m->obj_path = build_temp_file(make_string(cast(u8 *)tname, gb_string_length(tname)));
		m->func_cache_path = {};
	}
}

struct cbModuleWorkerTask {
	cbMultiContext *multi;
	cbMultiModule  *mod;
	u32             max_threads;
};

gb_internal f64 cb_now_ms(void) {
	u64 freq = time_stamp__freq();
	if (freq == 0) return 0.0;
	return cast(f64)time_stamp_time_now() * 1000.0 / cast(f64)freq;
}

gb_internal bool cb_emit_single_multi_module(cbMultiContext *multi, cbMultiModule *m, u32 max_threads) {
	f64 t0 = cb_now_ms();
	TEMPORARY_ALLOCATOR_GUARD();
	cbGenerator wgen = {};
	cb_init_generator_common(&wgen, multi->checker, false);
	defer (cb_destroy_worker_generator(&wgen));

	wgen.multi = multi;
	wgen.module_index = m->index;
	wgen.is_objc_owner = m->is_objc_module;
	wgen.trace_enabled = multi->trace_enabled;
	wgen.type_table_entity = multi->type_table_entity;
	wgen.args_entity = multi->args_entity;

	char *err = nullptr;
	char const *mod_name_c = alloc_cstring(temporary_allocator(), m->file_stem);
	wgen.mod = cl_module_new(mod_name_c, multi->triple, multi->cpu_features, multi->opt_level, true, true, &err);
	if (wgen.mod == nullptr) {
		cb_report_error("cl_module_new failed", err);
		m->had_error = true;
		return false;
	}
	cl_module_set_max_threads(wgen.mod, max_threads);
	if (m->func_cache_path.len > 0) {
		char const *fc_c = alloc_cstring(temporary_allocator(), m->func_cache_path);
		cl_module_set_func_cache(wgen.mod, fc_c, multi->config_hash);
		wgen.cache_enabled = true;
	}
	wgen.ptr_type = cl_module_pointer_type(wgen.mod);
	wgen.default_cc = cl_module_default_cc(wgen.mod);

	isize proc_idx = 0;
	isize anon_idx = 0;
	auto drain_queues = [&]() {
		while (!wgen.had_error && (proc_idx < wgen.proc_queue.count || anon_idx < wgen.anon_procs.count)) {
			while (!wgen.had_error && proc_idx < wgen.proc_queue.count) {
				Entity *pe = wgen.proc_queue[proc_idx++];
				cb_emit_proc_body(&wgen, pe);
			}
			while (!wgen.had_error && anon_idx < wgen.anon_procs.count) {
				cbAnonProc ap = wgen.anon_procs[anon_idx++];
				cb_emit_anon_proc_body(&wgen, ap);
			}
		}
	};

	if (m->index == 0) {
		// Module 0 (__$default): startup/cleanup, main, type_table, args__, RTTI, nonconst globals
		if (wgen.args_entity != nullptr) {
			cb_define_zero_global(&wgen, wgen.args_entity);
		}
		bool will_emit_rtti = !build_context.no_rtti &&
		                      wgen.info != nullptr &&
		                      wgen.info->runtime_package != nullptr &&
		                      t_type_info != nullptr &&
		                      t_type_info_variant != nullptr &&
		                      wgen.info->type_info_types_hash_map.count > 0;
		if (wgen.type_table_entity != nullptr) {
			if (will_emit_rtti) {
				cb_declare_global(&wgen, wgen.type_table_entity);
			} else {
				cb_define_zero_global(&wgen, wgen.type_table_entity);
			}
		}

		for (Entity *ge : multi->nonconst_globals) {
			array_add(&wgen.nonconst_globals, ge);
		}
		for (Entity *e : m->entities) {
			if (e->kind == Entity_Procedure) {
				cb_declare_proc(&wgen, e);
			}
		}

		ClFuncId startup_id = CL_INVALID_ID;
		ClFuncId cleanup_id = CL_INVALID_ID;
		if (!cb_emit_startup_and_main(&wgen, &startup_id, &cleanup_id)) {
			cl_module_free(wgen.mod);
			m->had_error = true;
			return false;
		}
		drain_queues();
		if (!wgen.had_error && will_emit_rtti) {
			cb_emit_type_info_data(&wgen);
			drain_queues();
		}
	} else if (m->is_objc_module) {
		// Dedicated Darwin ObjC registration module (__$objc_init)
		ClSig *void_sig = cl_sig_new(wgen.default_cc);
		wgen.objc_init_id = cl_declare_func(wgen.mod, "__$init_objc_names", CL_LINKAGE_HIDDEN, void_sig, &err);
		cl_sig_free(void_sig);
		cb_objc_replay_requests(&wgen, multi->all_objc_requests);
		cb_finalize_objc_names(&wgen);
		drain_queues();
	} else {
		// Package shard module (1..N): define owned globals first, then queue & emit owned procs
		for (Entity *e : m->entities) {
			if (e->kind != Entity_Variable) continue;
			Ast **init_ptr = map_get(&multi->global_init_exprs, e);
			Ast *init_expr = (init_ptr != nullptr) ? *init_ptr : nullptr;
			if (init_expr != nullptr && ptr_set_exists(&multi->static_global_set, e) && !cb_is_zero_sized(e->type)) {
				if (!cb_try_define_static_global(&wgen, e, init_expr)) {
					cb_errorf(&wgen, "cranelift: static global init classification mismatch for '%.*s'", LIT(e->token.string));
				}
			} else {
				cb_define_zero_global(&wgen, e);
			}
		}
		for (Entity *e : m->entities) {
			if (e->kind != Entity_Procedure) continue;
			cb_declare_proc(&wgen, e);
		}
		// Emit CL_LINKAGE_HIDDEN init thunks for owned non-const globals that are or reference
		// @(linkage="internal") symbols, called from __$startup_runtime in variable_init_order.
		for (Entity *e : m->entities) {
			if (e->kind != Entity_Variable) continue;
			if (ptr_set_exists(&multi->static_global_set, e) || cb_is_zero_sized(e->type)) continue;
			Ast **init_ptr = map_get(&multi->global_init_exprs, e);
			Ast *init_expr = (init_ptr != nullptr) ? *init_ptr : nullptr;
			if (init_expr == nullptr || !cb_entity_has_internal_dep(e)) continue;

			String tname = cb_nonconst_global_init_thunk_name(multi, e);
			char *tname_c = alloc_cstring(temporary_allocator(), tname);
			ClSig *tsig = cl_sig_new(wgen.default_cc);
			cl_sig_add_param(tsig, CL_I64, CL_PURPOSE_NORMAL);
			ClFuncId tfid = cl_declare_func(wgen.mod, tname_c, CL_LINKAGE_HIDDEN, tsig, &err);
			if (tfid == CL_INVALID_ID) {
				cb_report_error("cl_declare_func(internal global init thunk) failed", err);
				wgen.had_error = true;
				cl_sig_free(tsig);
				break;
			}
			cbProcSig tps = {};
			tps.cl_cc = wgen.default_cc;
			tps.cl_sig = tsig;
			tps.has_context = true;
			tps.ret.kind = cbAbi_Ignore;

			cbProcedure tp = {};
			cb_init_proc(&tp, &wgen, nullptr, nullptr, tname, &tps, tfid);
			ClValue tctx = cl_block_param(tp.b, tp.entry_block, 0);
			tp.has_context = true;
			tp.context_ptr = tctx;
			tp.in_global_init = true;
			cbValue v = cb_emit_convert(&tp, cb_emit_expr(&tp, init_expr, e->type), e->type);
			ClGlobalValue gv = cb_import_global(&tp, e);
			cb_store_to_ptr(&tp, cl_symbol_value(tp.b, CL_I64, gv), v, e->type);
			cl_return(tp.b, nullptr, 0);
			tp.block_terminated = true;
			cb_finish_proc(&tp);
			cl_sig_free(tsig);
		}
		drain_queues();
	}

	if (wgen.had_error) {
		cl_module_free(wgen.mod);
		m->had_error = true;
		return false;
	}

	f64 t_finish = cb_now_ms();
	char const *obj_path_c = alloc_cstring(temporary_allocator(), m->obj_path);
	ClCacheStats stats = {};
	if (!cl_module_finish_to_file(wgen.mod, obj_path_c, &stats, &err)) {
		cb_report_error("cl_module_finish_to_file failed", err);
		m->had_error = true;
		return false;
	}

	m->asm_obj_path = {};
	m->asm_object_hash = 0;
	if (wgen.asm_thunks.count > 0) {
		if (!cb_emit_asm_thunks_object(&wgen, m->file_stem, multi->cache_enabled, multi->cache_dir, &m->asm_obj_path, &m->asm_object_hash)) {
			m->had_error = true;
			return false;
		}
	}
	f64 t_done = cb_now_ms();

	m->cache_stats = stats;
	m->func_count = cast(u32)stats.total_funcs;
	m->lower_ms = t_finish - t0;
	m->finish_ms = t_done - t_finish;
	m->elapsed_ms = t_done - t0;

	array_clear(&m->inlined_deps);
	for (cbInlinedDep const &dep : wgen.inlined_deps) {
		array_add(&m->inlined_deps, dep);
	}
	array_clear(&m->rtti_deps);
	for (cbRttiDep const &rd : wgen.rtti_deps) {
		array_add(&m->rtti_deps, rd);
	}
	array_clear(&m->objc_requests);
	for (cbObjcRequest const &req : wgen.objc_requests) {
		array_add(&m->objc_requests, req);
	}
	array_clear(&m->discovered_foreign_libs);
	for (Entity *lib : wgen.foreign_libraries) {
		array_add(&m->discovered_foreign_libs, lib);
	}
	return true;
}

gb_internal WORKER_TASK_PROC(cb_module_worker_proc) {
	cbModuleWorkerTask *task = cast(cbModuleWorkerTask *)data;
	cb_emit_single_multi_module(task->multi, task->mod, task->max_threads);
	return 0;
}

gb_internal bool cb_run_active_batch(cbMultiContext *multi, Array<cbMultiModule *> &active) {
	if (active.count == 0) return true;

	// Longest-processing-time-first ordering minimizes parallel tail latency on cold builds.
	if (active.count > 1) {
		for (cbMultiModule *m : active) {
			if (m->index == 0) {
				m->sort_weight = 100000000;
			} else {
				i64 w = 0;
				for (Entity *e : m->entities) {
					DeclInfo *d = decl_info_of_entity(e);
					if (d != nullptr && d->fingerprint != nullptr && d->fingerprint->procedure_weight > 0) {
						w += d->fingerprint->procedure_weight;
					} else {
						w += 32;
					}
				}
				m->sort_weight = w;
			}
		}
		gb_sort_array(active.data, active.count, [](void const *ap, void const *bp) -> i32 {
			cbMultiModule *a = *cast(cbMultiModule *const *)ap;
			cbMultiModule *b = *cast(cbMultiModule *const *)bp;
			if (a->sort_weight != b->sort_weight) return a->sort_weight > b->sort_weight ? -1 : 1;
			return a->index < b->index ? -1 : 1;
		});
	}

	u32 cl_max_threads = (active.count >= 4) ? 1 : 0;
	if (active.count == 1) {
		return cb_emit_single_multi_module(multi, active[0], 0);
	}

	Array<cbModuleWorkerTask> tasks = {};
	array_init(&tasks, temporary_allocator(), active.count);
	TaskGroup group = {};
	for (isize i = 0; i < active.count; i++) {
		tasks[i] = {multi, active[i], cl_max_threads};
		thread_pool_add_task(&group, cb_module_worker_proc, &tasks[i]);
	}
	thread_pool_wait(&group);

	for (cbMultiModule *m : active) {
		if (m->had_error) return false;
	}
	return true;
}

gb_internal bool cb_generate_code_multi_module(cbGenerator *gen, CodeGenGlobalPlan const &plan, Fingerprint args_fingerprint) {
	cbMultiContext multi = {};
	multi.checker = gen->checker;
	multi.info = gen->info;
	multi.plan = &plan;
	multi.triple = alloc_cstring(permanent_allocator(), build_context.metrics.target_triplet);
	multi.cpu_features = (build_context.metrics.arch == TargetArch_amd64)
		? "has_sse3,has_ssse3,has_sse41,has_sse42,has_popcnt,has_cmpxchg16b"
		: "";
	multi.opt_level = cb_opt_level();
	multi.emit_debug_lines = gen->emit_debug_lines;
	multi.trace_enabled = gen->trace_enabled;

	bool ok = false;
	defer ({
		cb_close_multi_cache(&multi, ok);
		map_destroy(&multi.entity_owner);
		map_destroy(&multi.entity_names);
		map_destroy(&multi.entity_by_name_hash);
		map_destroy(&multi.shared_rtti_equal_keys);
		map_destroy(&multi.shared_rtti_hasher_keys);
		map_destroy(&multi.shared_rtti_map_keys);
		array_free(&multi.nonconst_globals);
		map_destroy(&multi.global_init_exprs);
		ptr_set_destroy(&multi.static_global_set);
		ptr_set_destroy(&multi.asm_referenced_procs);
		for (cbMultiModule *m : multi.modules) {
			array_free(&m->entities);
			array_free(&m->inlined_deps);
			array_free(&m->rtti_deps);
			array_free(&m->objc_requests);
			array_free(&m->discovered_foreign_libs);
		}
		array_free(&multi.modules);
		array_free(&multi.all_objc_requests);
		if (multi.cache_enabled) {
			for (auto const &entry : multi.prev_manifest) {
				if (entry.value != nullptr) {
					array_free(&entry.value->inlined_deps);
					array_free(&entry.value->rtti_deps);
					array_free(&entry.value->objc_requests);
				}
			}
			map_destroy(&multi.prev_manifest);
		}
	});

	bool cb_timings = (gb_get_env("ODIN_CB_TIMINGS", temporary_allocator()) != nullptr);
	f64 t_start = cb_now_ms();
	cb_build_multi_plan(&multi, gen);
	f64 t_plan = cb_now_ms();
	cb_open_multi_cache(&multi, args_fingerprint);

	// 1. Fingerprint module 0 (__$default) and all package modules, check cache before lowering.
	Array<cbMultiModule *> active_mods = {};
	array_init(&active_mods, temporary_allocator());

	cbMultiModule *def_mod = multi.modules[0];
	cb_compute_default_module_fingerprint(&multi, gen);
	if (!cb_try_reuse_cached_module(&multi, def_mod)) {
		cb_assign_active_module_paths(&multi, def_mod);
		array_add(&active_mods, def_mod);
	}
	for (isize i = 1; i < multi.modules.count; i++) {
		cbMultiModule *m = multi.modules[i];
		if (m->is_objc_module) continue;
		cb_compute_pkg_module_fingerprint(&multi, m);
		if (!cb_try_reuse_cached_module(&multi, m)) {
			cb_assign_active_module_paths(&multi, m);
			array_add(&active_mods, m);
		}
	}
	f64 t_fp = cb_now_ms();

	// 2. Lower & compile __$default + all active package modules together in ONE parallel batch.
	if (!cb_run_active_batch(&multi, active_mods)) {
		return false;
	}
	f64 t_batch = cb_now_ms();

	// 3. Emit tiny Darwin __$objc_init module if its aggregated requests or implementations changed.
	if (multi.objc_module_index >= 0) {
		cb_collect_all_objc_requests(&multi);
		cb_compute_objc_module_fingerprint(&multi);
		cbMultiModule *objc_mod = multi.modules[multi.objc_module_index];
		if (!cb_try_reuse_cached_module(&multi, objc_mod)) {
			cb_assign_active_module_paths(&multi, objc_mod);
			if (!cb_emit_single_multi_module(&multi, objc_mod, 0)) {
				return false;
			}
		}
	}
	f64 t_objc = cb_now_ms();

	// 4. Collect outputs, stats, and discovered foreign libraries.
	isize skipped_mods = 0;
	isize generated_mods = 0;
	u64 total_reused = 0;
	u64 total_compiled = 0;
	cbMultiModule *slowest = nullptr;
	for (cbMultiModule *m : multi.modules) {
		array_add(&gen->output_object_paths, m->obj_path);
		if (m->asm_obj_path.len > 0) {
			array_add(&gen->output_object_paths, m->asm_obj_path);
		}
		if (m->cached) {
			skipped_mods++;
			total_reused += m->func_count;
		} else {
			generated_mods++;
			total_reused += m->cache_stats.reused_funcs;
			total_compiled += m->cache_stats.compiled_funcs;
			if (slowest == nullptr || m->elapsed_ms > slowest->elapsed_ms) {
				slowest = m;
			}
			for (Entity *lib : m->discovered_foreign_libs) {
				cb_add_foreign_library(gen, lib);
			}
		}
	}
	u64 total_funcs = total_reused + total_compiled;

	// 5. Publish updated manifest and sweep stale cache files.
	if (multi.cache_enabled) {
		if (generated_mods > 0 || multi.need_sweep) {
			cb_write_manifest(&multi);
			cb_sweep_stale_cache_files(&multi);
		}
	}
	f64 t_end = cb_now_ms();

	if (cb_timings) {
		f64 sum_lower = 0.0, sum_finish = 0.0;
		for (cbMultiModule *m : multi.modules) {
			if (!m->cached) {
				sum_lower += m->lower_ms;
				sum_finish += m->finish_ms;
			}
		}
		gb_printf_err("[cb-timings] plan=%.1fms fp+cache=%.1fms batch=%.1fms (cpu: lower=%.0fms finish=%.0fms) objc=%.1fms manifest=%.1fms slowest=%.*s(%.1fms,%u funcs)\n",
			t_plan - t_start,
			t_fp - t_plan,
			t_batch - t_fp,
			sum_lower,
			sum_finish,
			t_objc - t_batch,
			t_end - t_objc,
			LIT(slowest ? slowest->file_stem : str_lit("none")),
			slowest ? slowest->elapsed_ms : 0.0,
			slowest ? slowest->func_count : 0u);
	}

	if (build_context.show_timings || build_context.show_debug_messages || multi.trace_enabled) {
		gb_printf_err("Cranelift modules: %td skipped, %td generated\n", skipped_mods, generated_mods);
		if (multi.cache_enabled) {
			if (generated_mods == 0) {
				gb_printf_err("Cranelift cache: module hit (%llu reused, 0 compiled)\n",
					cast(unsigned long long)total_funcs);
			} else {
				gb_printf_err("Cranelift cache: %llu reused, %llu compiled (total %llu)\n",
					cast(unsigned long long)total_reused,
					cast(unsigned long long)total_compiled,
					cast(unsigned long long)total_funcs);
			}
		}
	}

	cb_add_platform_shims_and_libs(gen);
	ok = true;
	return true;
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

	bool use_multi = !build_context.use_single_module &&
	                 (build_context.build_mode == BuildMode_Executable ||
	                  build_context.build_mode == BuildMode_DynamicLibrary);
	if (use_multi) {
		return cb_generate_code_multi_module(gen, plan, args_fingerprint);
	}
	return cb_generate_code_single_module(gen, plan, args_fingerprint);
}
