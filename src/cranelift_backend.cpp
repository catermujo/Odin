#include "cranelift_backend.hpp"

gb_internal bool cb_init_generator(cbGenerator *gen, Checker *c) {
	gen->checker = c;
	gen->info = &c->info;
	String init_fullpath = build_context.build_paths[BuildPath_Output].basename;
	linker_data_init(gen, gen->info, init_fullpath);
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

gb_internal void cb_report_error(char const *what, char *err) {
	if (err != nullptr) {
		gb_printf_err("Error (cranelift): %s: %s\n", what, err);
		cl_free_string(err);
	} else {
		gb_printf_err("Error (cranelift): %s\n", what);
	}
}

gb_internal bool cb_is_supported_target(void) {
	return build_context.metrics.arch == TargetArch_arm64 &&
	       build_context.metrics.os == TargetOs_darwin;
}

gb_internal bool cb_emit_m0_entry_stmt(
	ClModule *mod,
	ClFunc *func,
	ClBuilder *b,
	Ast *stmt,
	bool *did_exit,
	char **out_err
) {
	if (stmt == nullptr || stmt->kind == Ast_EmptyStmt) {
		return true;
	}
	if (stmt->kind == Ast_BlockStmt) {
		for (Ast *s : stmt->BlockStmt.stmts) {
			if (!cb_emit_m0_entry_stmt(mod, func, b, s, did_exit, out_err)) {
				return false;
			}
		}
		return true;
	}
	if (stmt->kind == Ast_ExprStmt) {
		Ast *expr = stmt->ExprStmt.expr;
		if (expr != nullptr && expr->kind == Ast_CallExpr) {
			Entity *callee = entity_of_node(expr->CallExpr.proc);
			if (callee != nullptr && callee->kind == Entity_Procedure && callee->Procedure.is_foreign) {
				String link_name = entity_procedure_cold(callee)->link_name.len != 0 ? entity_procedure_cold(callee)->link_name : callee->token.string;
				if (link_name == "exit" && expr->CallExpr.args.count == 1) {
					Ast *arg = expr->CallExpr.args[0];
					if (arg->tav.mode == Addressing_Constant && arg->tav.value().kind == ExactValue_Integer) {
						i64 code = exact_value_to_i64(arg->tav.value());
						ClSig *esig = cl_sig_new(CL_CC_APPLE_AARCH64);
						cl_sig_add_param(esig, CL_I32, CL_PURPOSE_NORMAL);
						char *cname = alloc_cstring(temporary_allocator(), link_name);
						ClFuncId fid = cl_declare_func(mod, cname, CL_LINKAGE_IMPORT, esig, out_err);
						cl_sig_free(esig);
						if (fid == CL_INVALID_ID) {
							return false;
						}
						ClFuncRef fref = cl_import_func(mod, func, fid);
						ClValue vcode = cl_iconst(b, CL_I32, code);
						cl_call(b, fref, &vcode, 1, nullptr, 0);
						cl_trap(b, 1);
						*did_exit = true;
						return true;
					}
				}
			}
		}
	}
	gb_printf_err("Error (cranelift M0): unsupported statement in entry procedure (kind=%d)\n", cast(int)stmt->kind);
	return false;
}

gb_internal bool cb_generate_code(cbGenerator *gen, CodeGenGlobalPlan const &plan) {
	gb_unused(plan);

	if (!cb_is_supported_target()) {
		gb_printf_err(
			"Error (cranelift): unsupported target '%.*s' (M0 supports darwin_arm64 only)\n",
			LIT(build_context.metrics.target_triplet)
		);
		return false;
	}

	if (build_context.build_mode != BuildMode_Executable &&
	    build_context.build_mode != BuildMode_Object) {
		gb_printf_err(
			"Error (cranelift M0): unsupported build mode %d (M0 supports exe and obj only)\n",
			cast(int)build_context.build_mode
		);
		return false;
	}

	char *err = nullptr;
	char const *triple = alloc_cstring(temporary_allocator(), build_context.metrics.target_triplet);
	ClModule *mod = cl_module_new("odin_main", triple, "", cb_opt_level(), true, true, &err);
	if (mod == nullptr) {
		cb_report_error("cl_module_new failed", err);
		return false;
	}

	ClSig *main_sig = cl_sig_new(CL_CC_APPLE_AARCH64);
	cl_sig_add_param(main_sig, CL_I32, CL_PURPOSE_NORMAL);
	cl_sig_add_param(main_sig, CL_I64, CL_PURPOSE_NORMAL);
	cl_sig_add_return(main_sig, CL_I32);

	ClFuncId main_id = cl_declare_func(mod, "main", CL_LINKAGE_EXPORT, main_sig, &err);
	if (main_id == CL_INVALID_ID) {
		cl_sig_free(main_sig);
		cl_module_free(mod);
		cb_report_error("cl_declare_func(main) failed", err);
		return false;
	}

	ClFunc *main_func = cl_func_new(main_sig);
	cl_sig_free(main_sig);

	ClBuilder *b = cl_builder_new(mod, main_func);
	ClBlock entry_blk = cl_block_new(b);
	cl_append_block_params_for_function_params(b, entry_blk);
	cl_switch_to_block(b, entry_blk);
	cl_seal_block(b, entry_blk);

	bool did_exit = false;
	Entity *entry = gen->info->entry_point;
	if (entry != nullptr) {
		DeclInfo *decl = decl_info_of_entity(entry);
		if (decl != nullptr && decl->proc_lit != nullptr && decl->proc_lit->ProcLit.body != nullptr) {
			if (!cb_emit_m0_entry_stmt(mod, main_func, b, decl->proc_lit->ProcLit.body, &did_exit, &err)) {
				cl_builder_finalize(b);
				cl_func_free(main_func);
				cl_module_free(mod);
				if (err != nullptr) {
					cb_report_error("failed while lowering entry procedure", err);
				}
				return false;
			}
		}
	}

	if (!did_exit) {
		ClValue zero = cl_iconst(b, CL_I32, 0);
		cl_return(b, &zero, 1);
	}

	cl_seal_all_blocks(b);
	cl_builder_finalize(b);

	if (!cl_define_func(mod, main_id, main_func, &err)) {
		cl_module_free(mod);
		cb_report_error("cl_define_func(main) failed", err);
		return false;
	}

	String obj_path = {};
	if (build_context.build_mode == BuildMode_Object) {
		obj_path = path_to_string(permanent_allocator(), build_context.build_paths[BuildPath_Output]);
	} else {
		obj_path = build_temp_file(str_lit("cranelift_main.o"));
	}
	char const *obj_path_c = alloc_cstring(temporary_allocator(), obj_path);
	if (!cl_module_finish_to_file(mod, obj_path_c, &err)) {
		cb_report_error("cl_module_finish_to_file failed", err);
		return false;
	}

	array_add(&gen->output_object_paths, obj_path);
	return true;
}
