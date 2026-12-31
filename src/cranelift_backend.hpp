#ifndef ODIN_CRANELIFT_BACKEND_HPP
#define ODIN_CRANELIFT_BACKEND_HPP

#include "cranelift_odin.h"

enum { CB_MAX_SROA_LEAVES = 8 };
enum { CB_MAX_ODIN_DIRECT_LEAVES = 4 };
enum { CB_MAX_INLINE_DEPTH_FORCE = 8 };
enum { CB_MAX_INLINE_DEPTH_AUTO = 4 };
enum { CB_MAX_AUTO_INLINE_STMTS = 25 };

struct cbFlatLeaf {
	i64   byte_offset;
	u32   cl_type;
	Type *leaf_type;
};

struct cbFlatType {
	cbFlatLeaf leaves[CB_MAX_SROA_LEAVES];
	isize      count;
	bool       ok;
};

enum cbValueKind : u8 {
	cbVal_Empty = 0,
	cbVal_Scalar,
	cbVal_Scalars,
	cbVal_Addr,
	cbVal_Tuple, // multiple independent Odin values (e.g. multi-return)
};

struct cbValue {
	cbValueKind kind;
	Type       *type;
	union {
		ClValue scalar;
		struct {
			ClValue vals[CB_MAX_SROA_LEAVES];
			isize   count;
		} scalars;
		ClValue addr;
		struct {
			cbValue *elems;
			isize    count;
		} tuple;
	};
	bool    has_src_ptr;
	bool    is_unaligned;
	bool    owns_slot;
	ClValue src_ptr;
};

enum cbLocalKind : u8 {
	cbLocal_Empty = 0,
	cbLocal_Vars,
	cbLocal_Slot,
	cbLocal_Ref, // pointer stored in vars[0] (CL_I64), dereferenced on load/store (e.g. `for &x in arr`)
	cbLocal_SoaRef, // #soa pointer pair (sp in vars[0], idx in vars[1]) for `for &p in soa`
};

struct cbLocal {
	cbLocalKind kind;
	Type       *type;
	cbFlatType  flat;
	ClVar       vars[CB_MAX_SROA_LEAVES];
	ClStackSlot slot;
	Type       *soa_struct_type;
};

enum cbAddrKind : u8 {
	cbAddr_Invalid = 0,
	cbAddr_Empty,
	cbAddr_LocalVars,
	cbAddr_Mem,
	cbAddr_Swizzle,
	cbAddr_BitField,
	cbAddr_SoaElem,
};

struct cbAddr {
	cbAddrKind kind;
	Type      *type;
	cbLocal   *local;
	isize      leaf_start;
	isize      leaf_count;
	ClValue    ptr;
	// For cbAddr_Swizzle & cbAddr_BitField
	cbAddr    *base;
	u8         swizzle_count;
	u8         swizzle_indices[16];
	i64        bf_bit_offset;
	i64        bf_bit_size;
	Type      *bf_backing_type;
	// For cbAddr_SoaElem
	ClValue    soa_idx;
	Type      *soa_struct_type;
	i32        soa_col_offset;
	bool       unaligned;
	bool       is_temp;
};

enum cbAbiArgKind : u8 {
	cbAbi_Ignore = 0,
	cbAbi_Direct,      // 1 or more scalar leaves
	cbAbi_PackedInt,   // non-HFA <= 16B composite packed into 1-2 ints
	cbAbi_Indirect,    // pointer to caller memory
};

struct cbAbiArg {
	cbAbiArgKind kind;
	Type        *type;
	u32          cl_types[CB_MAX_ODIN_DIRECT_LEAVES];
	isize        cl_count;
	i64          byte_size;
	bool         needs_copy;
};

struct cbProcSig {
	ProcCallingConvention odin_cc;
	u32                   cl_cc;
	bool                  is_foreign;
	bool                  is_c_vararg;
	bool                  is_closure;
	bool                  has_context;
	bool                  has_sret;
	bool                  sret_after_first_arg;
	cbAbiArg              ret;
	Array<cbAbiArg>       params;
	ClSig                *cl_sig;
};

struct cbDefer {
	Ast    *stmt;
	isize   scope_depth;
	isize   inline_depth;
	Entity *deferred_proc;
	ClVar  *deferred_arg_vars;
	isize   deferred_arg_count;
	bool    saved_has_context;
	ClValue saved_context_ptr;
};

struct cbLoopTarget {
	Ast    *label_node;
	String  label_name;
	ClBlock break_block;
	ClBlock continue_block;
	isize   defer_depth;
	isize   inline_depth;
	bool    label_only;
};

struct cbInlineFrame {
	Entity              *callee;
	Type                *ret_type;
	ClBlock              return_block;
	cbLocal             *ret_local; // nullptr if void
	isize                defer_depth;
	isize                loop_depth;
	bool                 has_prev_context;
	ClValue              prev_context;
	bool                 prev_ctx_is_param;
	isize                prev_ctx_copy_defer_count;
	Array<cbLocal *>     named_results;
	PtrMap<Entity *, cbLocal *> saved_locals;
};

struct cbBranchResult {
	ClBlock block;
	bool    is_or_return;
};

struct cbProcedure {
	struct cbGenerator *gen;
	Entity             *entity;
	Type               *type;
	String              name;
	cbProcSig           sig;
	ClFuncId            func_id;
	ClFunc             *func;
	ClBuilder          *b;

	ClBlock entry_block;
	ClBlock current_block;
	bool    block_terminated;

	bool    has_context;
	ClValue context_ptr;
	bool    context_is_param;
	isize   context_copy_defer_count;
	bool    mutates_context;
	ClValue closure_env_ptr;
	bool    has_sret;
	ClValue sret_ptr;
	bool        has_dyn_alloca;
	ClStackSlot alloca_head_slot;

	// Local variables & SROA state
	PtrSet<Entity *>            addr_taken;
	PtrMap<Entity *, cbLocal *> locals;
	Array<cbLocal *>            named_results;

	// Control flow & defer stacks
	Array<cbDefer>       defers;
	Array<cbLoopTarget>  loops;
	Array<cbInlineFrame> inline_frames;
	Array<Entity *>      inline_stack;
	isize                scope_depth;
	i32                  no_bounds_check_depth;
	bool                 downcast_assert;
	TokenPos             curr_pos;
	isize                inlined_stmts;
	bool                 in_global_init;
	TokenPos             branch_location_pos;

	// Per-function imported refs cache
	PtrMap<Entity *, ClFuncRef>     func_refs;
	PtrMap<Entity *, ClGlobalValue> data_refs;
	PtrMap<Type *, ClSigRef>        sig_refs;

	// SelectorCallExpr single-evaluation caches
	PtrMap<Ast *, cbValue> selector_val_cache;
	PtrMap<Ast *, cbAddr>  selector_addr_cache;
};

struct cbAnonProc {
	ClFuncId   func_id;
	Type      *type;
	String     name;
	cbProcSig *sig;
	Ast       *proc_lit;
};

enum cbObjcReqKind : u8 {
	cbObjcReq_Selector = 1,
	cbObjcReq_Class    = 2,
	cbObjcReq_Ivar     = 3,
};

struct cbObjcRequest {
	cbObjcReqKind kind;
	String        name;
};

struct cbInlinedDep {
	u64 callee_name_hash;
	u64 callee_body_fp;
};

enum cbRttiDepKind : u8 {
	cbRttiDep_Equal   = 1,
	cbRttiDep_Hasher  = 2,
	cbRttiDep_MapInfo = 3,
};

struct cbRttiDep {
	cbRttiDepKind kind;
	u64           type_key;
};

enum cbAsmParamKind : u8 {
	cbAsmParam_Runtime   = 0,
	cbAsmParam_Immediate = 1,
	cbAsmParam_TypeName  = 2,
	cbAsmParam_ZeroSized = 3,
};

struct cbAsmThunkParam {
	cbAsmParamKind kind;
	Type          *type;
	i64            buf_offset;
	ExactValue     imm_value;
};

struct cbAsmThunkRequest {
	String                 thunk_name;
	Entity                *tmpl;
	String                 target_features;
	Array<cbAsmThunkParam> params;
	Array<Entity *>        proc_refs;
};

struct cbMultiModule;
struct cbMultiContext;

struct cbGenerator : LinkerData {
	Checker     *checker;
	CheckerInfo *info;

	ClModule    *mod;
	u32          ptr_type;
	u32          default_cc;

	bool         had_error;

	// Declarations
	PtrMap<Entity *, ClFuncId>    func_ids;
	PtrMap<Ast *, ClFuncId>       anon_proc_ids;
	PtrMap<Entity *, ClDataId>    data_ids;
	PtrMap<Entity *, cbProcSig *> proc_sigs;
	PtrMap<Entity *, String>      entity_names;
	StringMap<ClDataId>           string_literals;
	u64                           anon_counter;
	u64                           str_counter;

	// Worklist of Odin procedures with bodies to emit
	PtrSet<Entity *>  queued_procs;
	Array<Entity *>   proc_queue;
	Array<cbAnonProc> anon_procs;
	Array<Entity *>   emitted_globals;
	Array<Entity *>   nonconst_globals;

	// Well-known data & RTTI caches
	ClDataId                  type_table_id;
	bool                      has_type_table;
	Entity                   *type_table_entity;
	Entity                   *args_entity;
	ClDataId                 *type_info_ids;
	isize                     type_info_count;
	PtrMap<u64, isize>        type_info_slot_by_hash;
	u64                       rodata_counter;
	PtrMap<u64, ClDataId>     map_cell_info_ids;
	PtrMap<u64, ClDataId>     map_info_ids;
	PtrMap<u64, ClFuncId>     equal_proc_ids;
	PtrMap<u64, ClFuncId>     hasher_proc_ids;
	PtrMap<u64, ClDataId>     soa_field_sizes_ids;

	// Startup/cleanup & Darwin Objective-C state
	ClFuncId                  startup_id;
	ClFuncId                  cleanup_id;
	ClFuncId                  objc_init_id;
	bool                      has_objc_usage;
	StringMap<ClFuncId>       objc_runtime_funcs;
	StringMap<ClDataId>       objc_selector_globals;
	Array<String>             objc_selector_names;
	StringMap<ClDataId>       objc_class_globals;
	Array<String>             objc_class_names;
	StringMap<Type *>         objc_class_impl_types;
	PtrMap<u64, ClDataId>     objc_ivar_globals;
	Array<Type *>             objc_ivar_types;

	// Debug line file table cache (Odin file_id -> Cranelift debug file_id)
	bool                      emit_debug_lines;
	PtrMap<void *, u32>       debug_file_ids;
	bool                      cache_enabled;

	// Multi-module state (multi == nullptr in single-module mode)
	cbMultiContext           *multi;
	i32                       module_index;
	bool                      is_objc_owner;
	bool                      trace_enabled;
	Array<cbObjcRequest>      objc_requests;
	Array<cbInlinedDep>       inlined_deps;
	Array<cbRttiDep>          rtti_deps;
	PtrMap<u64, u64>          inlined_dep_map;

	// Outlined inline-asm thunks emitted via libLLVM
	Array<cbAsmThunkRequest>  asm_thunks;
	StringMap<ClFuncId>       asm_thunk_funcs;
	PtrSet<Entity *>          asm_referenced_procs;
};

// Target helpers
static inline bool cb_is_darwin_arm64(void) {
	return build_context.metrics.arch == TargetArch_arm64 &&
	       build_context.metrics.os == TargetOs_darwin;
}
static inline bool cb_is_win64(void) {
	return build_context.metrics.arch == TargetArch_amd64 &&
	       (build_context.metrics.os == TargetOs_windows || build_context.metrics.abi == TargetABI_Win64);
}
static inline bool cb_is_sysv_x64(void) {
	return build_context.metrics.arch == TargetArch_amd64 && !cb_is_win64();
}

// Error reporting & debug lines
gb_internal void cb_report_error(char const *what, char *err);
gb_internal void cb_errorf(cbGenerator *gen, char const *fmt, ...);
gb_internal void cb_set_srcloc(cbProcedure *p, TokenPos const &pos);

// Types (cranelift_type.cpp)
gb_internal u32  cb_scalar_cl_type(Type *t);
gb_internal u32  cb_int_cl_type(i64 bytes);
gb_internal i64  cb_cl_type_size(u32 cl_type);
gb_internal u8   cb_align_shift(i64 align);
gb_internal bool cb_is_zero_sized(Type *t);
gb_internal bool cb_try_flatten_type(Type *t, cbFlatLeaf *leaves, isize *count);
gb_internal cbFlatType cb_flatten_type(Type *t);
gb_internal bool cb_is_hfa(Type *t, u32 *out_elem_cl, isize *out_count);
gb_internal bool cb_is_signed_type(Type *t);
gb_internal bool cb_is_float_type(Type *t);
gb_internal bool cb_is_int_type(Type *t);
gb_internal bool cb_is_bool_type(Type *t);
gb_internal bool cb_is_ptr_like_type(Type *t);
gb_internal cbValue cb_empty_value(Type *t);
gb_internal cbValue cb_scalar_value(ClValue v, Type *t);
gb_internal cbValue cb_zero_value(cbProcedure *p, Type *t);
gb_internal ClValue cb_as_scalar(cbProcedure *p, cbValue v);
gb_internal ClValue cb_value_to_ptr(cbProcedure *p, cbValue v);
gb_internal ClValue cb_alloc_temp_ptr(cbProcedure *p, i64 sz, i64 al);
gb_internal cbValue cb_load_from_ptr(cbProcedure *p, ClValue ptr, Type *t);
gb_internal cbValue cb_load_lvalue_from_ptr(cbProcedure *p, ClValue ptr, Type *t, bool unaligned = false, bool is_temp = false);
gb_internal void    cb_store_to_ptr(cbProcedure *p, ClValue ptr, cbValue v, Type *dst_type);
gb_internal ClValue cb_soa_col_elem_ptr(cbProcedure *p, Type *soa_t, ClValue soa_ptr, i32 col, ClValue soa_idx, Type *col_elem_t);
gb_internal void    cb_soa_load_elem_rec(cbProcedure *p, Type *soa_t, ClValue soa_ptr, ClValue soa_idx, i32 *col, ClValue dst_ptr, Type *elem_t);
gb_internal void    cb_soa_store_elem_rec(cbProcedure *p, Type *soa_t, ClValue soa_ptr, ClValue soa_idx, i32 *col, ClValue src_ptr, Type *elem_t);
gb_internal cbValue cb_load_addr(cbProcedure *p, cbAddr addr);
gb_internal void    cb_store_addr(cbProcedure *p, cbAddr addr, cbValue v);
gb_internal void    cb_zero_addr(cbProcedure *p, cbAddr addr);
gb_internal ClValue cb_addr_to_ptr(cbProcedure *p, cbAddr addr);
gb_internal ClValue cb_coerce_int(cbProcedure *p, ClValue v, u32 src_cl, u32 dst_cl, bool is_signed);
gb_internal ClValue cb_value_to_i64(cbProcedure *p, cbValue v);
gb_internal ClValue cb_ensure_i1_bool(cbProcedure *p, ClValue v, Type *t);
gb_internal ClValue cb_bool_to_type(cbProcedure *p, ClValue bval, Type *dst_type);
gb_internal void    cb_emit_memcpy(cbProcedure *p, ClValue dst, ClValue src, i64 size, i64 dst_align, i64 src_align);
gb_internal void    cb_emit_memset_zero(cbProcedure *p, ClValue dst, i64 size, i64 align);

// ABI & Declarations (cranelift_abi.cpp)
gb_internal String cb_entity_name(cbGenerator *gen, Entity *e);
gb_internal i32    cb_entity_owner_index(cbGenerator *gen, Entity *e);
gb_internal bool   cb_is_cross_module_callee(cbGenerator *gen, Entity *callee);
gb_internal bool   cb_multi_rtti_owns_equal(cbMultiContext *multi, u64 key);
gb_internal bool   cb_multi_rtti_owns_hasher(cbMultiContext *multi, u64 key);
gb_internal bool   cb_multi_rtti_owns_map_info(cbMultiContext *multi, u64 key);
gb_internal bool   cb_multi_has_asm_referenced_proc(cbMultiContext *multi, Entity *e);
gb_internal String cb_cached_asm_obj_filename(gbAllocator a, String stem, u64 asm_hash);
gb_internal bool   cb_entity_has_internal_dep(Entity *e);
gb_internal String cb_nonconst_global_init_thunk_name(cbMultiContext *multi, Entity *ge);
gb_internal void   cb_record_inlined_dep(cbGenerator *gen, Entity *callee);
gb_internal String cb_lookup_multi_entity_name(cbMultiContext *multi, Entity *e);
gb_internal String cb_compute_deterministic_entity_name(Entity *e, u64 disambiguator = 0);
gb_internal void   cb_add_foreign_library(cbGenerator *gen, Entity *lib);
gb_internal cbProcSig *cb_compute_proc_sig(cbGenerator *gen, Type *proc_type, bool is_foreign, bool is_export, bool is_c_vararg);
gb_internal ClFuncId cb_declare_proc(cbGenerator *gen, Entity *e);
gb_internal ClFuncId cb_declare_anon_proc(cbGenerator *gen, Ast *proc_lit, Type *proc_type);
gb_internal ClDataId cb_declare_global(cbGenerator *gen, Entity *e);
gb_internal ClFuncRef cb_import_proc(cbProcedure *p, Entity *e);
gb_internal ClGlobalValue cb_import_global(cbProcedure *p, Entity *e);
gb_internal void cb_queue_proc(cbGenerator *gen, Entity *e);

// Constants & Globals (cranelift_const.cpp)
gb_internal ClDataId cb_intern_string_literal(cbGenerator *gen, String s);
gb_internal void     cb_exact_int_to_bytes(ExactValue const &ev, u8 *buf, i64 sz);
gb_internal cbValue  cb_emit_const_value(cbProcedure *p, ExactValue const &ev, Type *type);
static inline bool cb_soa_has_inline_columns(Type *soa_t) {
	return soa_t != nullptr && soa_t->kind == Type_Struct &&
	       (soa_t->Struct.soa_kind == StructSoa_Fixed || soa_t->Struct.soa_kind == StructSoa_FixedCapacityDynamic);
}

gb_internal i64      cb_union_variant_index(Type *u, Type *v);
gb_internal bool     cb_try_define_static_global(cbGenerator *gen, Entity *e, Ast *init_expr);
gb_internal bool     cb_define_zero_global(cbGenerator *gen, Entity *e);

// RTTI, Map_Info, Equal/Hasher & Source_Code_Location (cranelift_rtti.cpp)
gb_internal Entity  *cb_find_runtime_entity(cbGenerator *gen, String name);
gb_internal Entity  *cb_find_runtime_proc(cbGenerator *gen, char const *name);
gb_internal ClDataId cb_intern_rodata_blob(cbGenerator *gen, void const *bytes, i64 len, i64 align, ClDataReloc const *relocs, isize reloc_count, char const *prefix);
gb_internal ClDataId cb_emit_source_code_location_data(cbGenerator *gen, String proc_name, TokenPos pos);
gb_internal cbValue  cb_emit_source_code_location(cbProcedure *p, String proc_name, TokenPos pos);
gb_internal ClFuncId cb_get_equal_proc_id(cbGenerator *gen, Type *type);
gb_internal ClFuncId cb_get_hasher_proc_id(cbGenerator *gen, Type *type);
gb_internal ClDataId cb_get_map_cell_info_data(cbGenerator *gen, Type *type);
gb_internal ClDataId cb_get_map_info_data(cbGenerator *gen, Type *map_type);
gb_internal void     cb_emit_type_info_data(cbGenerator *gen);

// SROA & Inliner (cranelift_sroa_inline.cpp)
gb_internal void     cb_collect_addr_taken(cbProcedure *p, Ast *node, Type *curr_proc_type = nullptr);
gb_internal ClValue  cb_emit_union_tag_load(cbProcedure *p, cbValue uval, Type *ut);
gb_internal bool     cb_ast_has_defer(Ast *node);
gb_internal cbLocal *cb_create_local(cbProcedure *p, Entity *e, Type *t, bool force_slot = false, bool zero_init = true);
gb_internal cbValue  cb_pack_named_results(cbProcedure *p, Type *ret_type, Array<cbLocal *> const *nres, ClValue *direct_dst = nullptr);
gb_internal cbLocal *cb_lookup_local(cbProcedure *p, Entity *e);
gb_internal isize    cb_count_stmts(Ast *node, isize limit);
gb_internal bool     cb_try_inline_call(cbProcedure *p, Ast *call_node, Entity *callee, cbValue *out_val);

// Expressions (cranelift_expr.cpp)
gb_internal cbValue cb_emit_expr(cbProcedure *p, Ast *expr, Type *type_hint = nullptr);
gb_internal cbValue cb_emit_param_value(cbProcedure *p, Type *param_type, ParameterValue *pv, Ast *call_node);
gb_internal cbValue cb_emit_comp_lit(cbProcedure *p, Ast *expr, Type *type_hint = nullptr);
gb_internal cbAddr  cb_emit_addr(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_emit_convert(cbProcedure *p, cbValue val, Type *dst_type);
gb_internal cbValue cb_broadcast_elem_to_array(cbProcedure *p, cbValue elem_val, Type *arr_type);
gb_internal cbValue cb_emit_binary_op(cbProcedure *p, TokenKind op, cbValue lhs, cbValue rhs, Type *result_type);
gb_internal cbValue cb_emit_call(cbProcedure *p, Ast *call_node, Type *type_hint = nullptr);
gb_internal cbValue cb_trim_optional_return(cbProcedure *p, cbValue val, Type *call_t, Ast *call_node, Type *bt);
gb_internal void    cb_unpack_tuple_value(cbProcedure *p, cbValue mv, Array<cbValue> *out);
gb_internal bool    cb_expr_may_have_side_effects(Ast *expr);
gb_internal cbValue cb_snapshot_if_addr(cbProcedure *p, cbValue v);
gb_internal void    cb_emit_bounds_check(cbProcedure *p, ClValue idx, ClValue len, Ast *node);

// Outlined inline assembly (cranelift_asm.cpp)
gb_internal void    cb_collect_asm_referenced_procs(CheckerInfo *info, PtrSet<Entity *> *out_set);
gb_internal bool    cb_is_asm_referenced_proc(cbGenerator *gen, Entity *e);
gb_internal u64     cb_asm_hash_obj_bytes(void const *data, isize len);
gb_internal cbValue cb_emit_asm_call(cbProcedure *p, Ast *call_node, Ast *proc_expr, Entity *callee, Type *bt);
gb_internal bool    cb_emit_asm_thunks_object(cbGenerator *gen, String mod_stem, bool write_to_cache, String cache_dir, String *out_path, u64 *out_hash);

// Statements (cranelift_stmt.cpp)
gb_internal void cb_emit_stmt(cbProcedure *p, Ast *stmt);
gb_internal void cb_ensure_writable_context(cbProcedure *p);
gb_internal void cb_emit_defers(cbProcedure *p, isize to_defer_depth, TokenPos branch_pos = {});
gb_internal void cb_emit_return_values(cbProcedure *p, cbValue val);
gb_internal void cb_start_block(cbProcedure *p, ClBlock blk);
gb_internal void cb_emit_jump(cbProcedure *p, ClBlock target);
gb_internal void cb_emit_brif(cbProcedure *p, ClValue cond, ClBlock then_blk, ClBlock else_blk);
gb_internal bool cb_curr_block_terminated(cbProcedure *p);
gb_internal cbLoopTarget *cb_find_loop_target(cbProcedure *p, Ast *label, bool is_continue = false);

// Procedures (cranelift_proc.cpp)
gb_internal void cb_init_proc(cbProcedure *p, cbGenerator *gen, Entity *e, Type *type, String name, cbProcSig *sig, ClFuncId fid);
gb_internal bool cb_finish_proc(cbProcedure *p);
gb_internal bool cb_emit_proc_body_node(cbGenerator *gen, Entity *e, Type *type, String name, cbProcSig *sig, ClFuncId fid, Ast *proc_lit);
gb_internal bool cb_emit_proc_body(cbGenerator *gen, Entity *e);
gb_internal bool cb_emit_anon_proc_body(cbGenerator *gen, cbAnonProc const &ap);

// Darwin Objective-C (cranelift_objc.cpp)
gb_internal ClValue cb_objc_call_runtime(cbProcedure *p, char const *name, u32 const *param_types, ClValue const *args, isize arg_count, u32 ret_ty);
gb_internal cbValue cb_handle_objc_ivar_for_ptr(cbProcedure *p, cbValue self_val);
gb_internal cbValue cb_handle_objc_ivar_get(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_find_selector(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_register_selector(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_find_class(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_register_class(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_super(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_send(cbProcedure *p, Ast *expr);
gb_internal cbValue cb_handle_objc_auto_send(cbProcedure *p, Ast *call_node, Entity *objc_method_ent, ObjcMsgData const &data);
gb_internal cbValue cb_handle_objc_block(cbProcedure *p, Ast *expr);
gb_internal void    cb_objc_record_request(cbGenerator *gen, cbObjcReqKind kind, String name);
gb_internal void    cb_objc_replay_requests(cbGenerator *gen, Array<cbObjcRequest> const &reqs);
gb_internal void    cb_finalize_objc_names(cbGenerator *gen);

#endif /* ODIN_CRANELIFT_BACKEND_HPP */
