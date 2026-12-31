#ifndef CRANELIFT_ODIN_H
#define CRANELIFT_ODIN_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ClModule ClModule;
typedef struct ClFunc ClFunc;
typedef struct ClBuilder ClBuilder;
typedef struct ClSig ClSig;

typedef uint32_t ClFuncId;
typedef uint32_t ClDataId;
typedef uint32_t ClFuncRef;
typedef uint32_t ClGlobalValue;
typedef uint32_t ClSigRef;
typedef uint32_t ClBlock;
typedef uint32_t ClValue;
typedef uint32_t ClVar;
typedef uint32_t ClStackSlot;
typedef uint32_t ClJumpTable;
typedef uint32_t ClConstId;

#define CL_INVALID_ID UINT32_MAX

enum ClOptLevel {
	CL_OPT_NONE = 0,
	CL_OPT_SPEED = 1,
	CL_OPT_SPEED_AND_SIZE = 2,
};

enum ClCallConv {
	CL_CC_APPLE_AARCH64 = 0,
	CL_CC_SYSTEM_V = 1,
	CL_CC_WINDOWS_FASTCALL = 2,
	CL_CC_FAST = 3,
	CL_CC_TAIL = 4,
};

enum ClLinkage {
	CL_LINKAGE_IMPORT = 0,
	CL_LINKAGE_LOCAL = 1,
	CL_LINKAGE_EXPORT = 2,
	CL_LINKAGE_PREEMPTIBLE = 3,
	CL_LINKAGE_HIDDEN = 4,
};

enum ClType {
	CL_VOID = 0,
	CL_I8 = 1,
	CL_I16 = 2,
	CL_I32 = 3,
	CL_I64 = 4,
	CL_I128 = 5,
	CL_F32 = 6,
	CL_F64 = 7,
	CL_I8X16 = 8,
	CL_I16X8 = 9,
	CL_I32X4 = 10,
	CL_I64X2 = 11,
	CL_F32X4 = 12,
	CL_F64X2 = 13,
};

enum ClParamPurpose {
	CL_PURPOSE_NORMAL = 0,
	CL_PURPOSE_SRET = 1,
};

enum ClIntCC {
	CL_ICC_EQ = 0,
	CL_ICC_NE = 1,
	CL_ICC_SLT = 2,
	CL_ICC_SGE = 3,
	CL_ICC_SGT = 4,
	CL_ICC_SLE = 5,
	CL_ICC_ULT = 6,
	CL_ICC_UGE = 7,
	CL_ICC_UGT = 8,
	CL_ICC_ULE = 9,
};

enum ClFloatCC {
	CL_FCC_EQ = 0,
	CL_FCC_NE = 1,
	CL_FCC_LT = 2,
	CL_FCC_GE = 3,
	CL_FCC_GT = 4,
	CL_FCC_LE = 5,
	CL_FCC_ORD = 6,
	CL_FCC_UNO = 7,
	CL_FCC_UEQ = 8,
	CL_FCC_ONE = 9,
	CL_FCC_ULT = 10,
	CL_FCC_ULE = 11,
	CL_FCC_UGT = 12,
	CL_FCC_UGE = 13,
};

enum ClMemFlag {
	CL_MEM_NORMAL = 0,
	CL_MEM_NOTRAP = 1 << 0,
	CL_MEM_ALIGNED = 1 << 1,
	CL_MEM_READONLY = 1 << 2,
	CL_MEM_VOLATILE = 1 << 3,
};

enum ClAtomicRmwOp {
	CL_ATOMIC_ADD = 0,
	CL_ATOMIC_SUB = 1,
	CL_ATOMIC_AND = 2,
	CL_ATOMIC_NAND = 3,
	CL_ATOMIC_OR = 4,
	CL_ATOMIC_XOR = 5,
	CL_ATOMIC_XCHG = 6,
	CL_ATOMIC_UMIN = 7,
	CL_ATOMIC_UMAX = 8,
	CL_ATOMIC_SMIN = 9,
	CL_ATOMIC_SMAX = 10,
};

enum ClRelocKind {
	CL_RELOC_DATA = 0,
	CL_RELOC_FUNC = 1,
};

typedef struct ClDataReloc {
	uint32_t offset;
	uint32_t kind;     /* ClRelocKind */
	uint32_t target;   /* ClDataId or ClFuncId */
	int64_t  addend;
} ClDataReloc;

typedef struct ClJumpTableEntry {
	ClBlock block;
	const ClValue *args;
	size_t arg_count;
} ClJumpTableEntry;

typedef struct ClCacheStats {
	uint64_t total_funcs;
	uint64_t reused_funcs;
	uint64_t compiled_funcs;
	bool     module_hit;
} ClCacheStats;

/* Memory helpers */
void cl_free_string(char *s);

/* Module lifecycle */
ClModule *cl_module_new(
	const char *name,
	const char *triple,
	const char *cpu_features,
	uint32_t opt_level,
	bool is_pic,
	bool preserve_frame_pointers,
	char **out_err
);
uint32_t cl_module_pointer_type(const ClModule *mod);
uint32_t cl_module_default_cc(const ClModule *mod);
void cl_module_set_object_cache(ClModule *mod, const char *cache_dir, uint64_t config_hash);
void cl_module_set_func_cache(ClModule *mod, const char *func_cache_path, uint64_t config_hash);
void cl_module_set_max_threads(ClModule *mod, uint32_t max_threads);
uint32_t cl_module_register_debug_file(ClModule *mod, const char *path);
void cl_module_add_dllexport(ClModule *mod, const char *name, bool is_data);
bool cl_module_finish_to_file(ClModule *mod, const char *obj_path, ClCacheStats *out_stats, char **out_err);
void cl_module_free(ClModule *mod);

/* Signatures */
ClSig *cl_sig_new(uint32_t cc);
void cl_sig_add_param(ClSig *sig, uint32_t ty, uint32_t purpose);
void cl_sig_add_return(ClSig *sig, uint32_t ty);
void cl_sig_free(ClSig *sig);

/* Declarations & Definitions */
ClFuncId cl_declare_func(
	ClModule *mod,
	const char *name,
	uint32_t linkage,
	const ClSig *sig,
	char **out_err
);
ClDataId cl_declare_data(
	ClModule *mod,
	const char *name,
	uint32_t linkage,
	bool writable,
	bool tls,
	char **out_err
);
bool cl_define_data(
	ClModule *mod,
	ClDataId data_id,
	const uint8_t *bytes,
	size_t len,
	bool zero_init,
	uint64_t align,
	const char *custom_section,
	const ClDataReloc *relocs,
	size_t reloc_count,
	char **out_err
);
bool cl_define_func(
	ClModule *mod,
	ClFuncId func_id,
	ClFunc *func,
	char **out_err
);

/* Function & Builder */
ClFunc *cl_func_new(const ClSig *sig);
void cl_func_free(ClFunc *func);
ClBuilder *cl_builder_new(ClModule *mod, ClFunc *func);
void cl_builder_finalize(ClBuilder *b);

ClFuncRef cl_import_func(ClModule *mod, ClFunc *func, ClFuncId func_id);
ClGlobalValue cl_import_data(ClModule *mod, ClFunc *func, ClDataId data_id);
ClSigRef cl_import_sig(ClFunc *func, const ClSig *sig);

/* Source locations */
void cl_set_srcloc(ClBuilder *b, uint32_t srcloc_id);
void cl_builder_set_srcloc(ClBuilder *b, uint32_t file_id, uint32_t line);

/* Blocks */
ClBlock cl_block_new(ClBuilder *b);
void cl_append_block_params_for_function_params(ClBuilder *b, ClBlock block);
ClValue cl_append_block_param(ClBuilder *b, ClBlock block, uint32_t ty);
size_t cl_block_param_count(const ClBuilder *b, ClBlock block);
ClValue cl_block_param(const ClBuilder *b, ClBlock block, size_t index);
void cl_switch_to_block(ClBuilder *b, ClBlock block);
void cl_seal_block(ClBuilder *b, ClBlock block);
void cl_seal_all_blocks(ClBuilder *b);
bool cl_is_current_block_filled(const ClBuilder *b);

/* Queries */
uint32_t cl_value_type(const ClBuilder *b, ClValue val);

/* Variables (SSA mem2reg) */
ClVar cl_declare_var(ClBuilder *b, uint32_t ty);
void cl_def_var(ClBuilder *b, ClVar var, ClValue val);
ClValue cl_use_var(ClBuilder *b, ClVar var);

/* Stack slots */
ClStackSlot cl_create_stack_slot(ClBuilder *b, uint32_t size, uint8_t align_shift);
ClValue cl_stack_addr(ClBuilder *b, uint32_t ptr_ty, ClStackSlot slot, int32_t offset);
ClValue cl_stack_load(ClBuilder *b, uint32_t ty, ClStackSlot slot, int32_t offset);
void cl_stack_store(ClBuilder *b, ClValue val, ClStackSlot slot, int32_t offset);

/* Constants */
ClValue cl_iconst(ClBuilder *b, uint32_t ty, int64_t val);
ClValue cl_iconst128(ClBuilder *b, uint64_t lo, uint64_t hi);
ClValue cl_f32const(ClBuilder *b, float val);
ClValue cl_f64const(ClBuilder *b, double val);
ClValue cl_vconst(ClBuilder *b, uint32_t ty, const uint8_t *bytes16);

/* Integer arithmetic / bitwise / casts / comparisons */
ClValue cl_iadd(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_isub(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_imul(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_smulhi(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_umulhi(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_sdiv(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_udiv(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_srem(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_urem(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_ineg(ClBuilder *b, ClValue x);
ClValue cl_iabs(ClBuilder *b, ClValue x);
ClValue cl_band(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_bor(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_bxor(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_bnot(ClBuilder *b, ClValue x);
ClValue cl_ishl(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_ushr(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_sshr(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_rotl(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_rotr(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_clz(ClBuilder *b, ClValue x);
ClValue cl_ctz(ClBuilder *b, ClValue x);
ClValue cl_popcnt(ClBuilder *b, ClValue x);
ClValue cl_bswap(ClBuilder *b, ClValue x);
ClValue cl_bitrev(ClBuilder *b, ClValue x);
ClValue cl_smin(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_smax(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_umin(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_umax(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_icmp(ClBuilder *b, uint32_t cc, ClValue x, ClValue y);
ClValue cl_sextend(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_uextend(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_ireduce(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_bitcast(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_iconcat(ClBuilder *b, ClValue lo, ClValue hi);
void cl_isplit(ClBuilder *b, ClValue x, ClValue *out_lo, ClValue *out_hi);

/* Float arithmetic / casts / comparisons */
ClValue cl_fadd(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_fsub(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_fmul(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_fdiv(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_fneg(ClBuilder *b, ClValue x);
ClValue cl_fabs(ClBuilder *b, ClValue x);
ClValue cl_sqrt(ClBuilder *b, ClValue x);
ClValue cl_fma(ClBuilder *b, ClValue x, ClValue y, ClValue z);
ClValue cl_fmin(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_fmax(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_floor(ClBuilder *b, ClValue x);
ClValue cl_ceil(ClBuilder *b, ClValue x);
ClValue cl_trunc(ClBuilder *b, ClValue x);
ClValue cl_nearest(ClBuilder *b, ClValue x);
ClValue cl_fcopysign(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_fcmp(ClBuilder *b, uint32_t cc, ClValue x, ClValue y);
ClValue cl_fpromote(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_fdemote(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_fcvt_from_sint(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_fcvt_from_uint(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_fcvt_to_sint_sat(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_fcvt_to_uint_sat(ClBuilder *b, uint32_t to_ty, ClValue x);

/* Select & SIMD */
ClValue cl_select(ClBuilder *b, ClValue cond, ClValue x, ClValue y);
ClValue cl_splat(ClBuilder *b, uint32_t vec_ty, ClValue x);
ClValue cl_extractlane(ClBuilder *b, ClValue vec, uint8_t lane);
ClValue cl_insertlane(ClBuilder *b, ClValue vec, ClValue val, uint8_t lane);
ClValue cl_swizzle(ClBuilder *b, ClValue x, ClValue y);
ClValue cl_shuffle(ClBuilder *b, ClValue x, ClValue y, const uint8_t *lanes16);
ClValue cl_bitselect(ClBuilder *b, ClValue c, ClValue x, ClValue y);
ClValue cl_vany_true(ClBuilder *b, ClValue x);
ClValue cl_vall_true(ClBuilder *b, ClValue x);
ClValue cl_vhigh_bits(ClBuilder *b, uint32_t to_ty, ClValue x);
ClValue cl_raw_bitcast(ClBuilder *b, uint32_t to_ty, ClValue x);

/* Memory & Atomics */
ClValue cl_load(ClBuilder *b, uint32_t ty, ClValue addr, int32_t offset, uint32_t mem_flags);
void cl_store(ClBuilder *b, ClValue val, ClValue addr, int32_t offset, uint32_t mem_flags);
ClValue cl_symbol_value(ClBuilder *b, uint32_t ptr_ty, ClGlobalValue gv);
ClValue cl_func_addr(ClBuilder *b, uint32_t ptr_ty, ClFuncRef fref);
ClValue cl_tls_value(ClBuilder *b, uint32_t ptr_ty, ClGlobalValue gv);
void cl_emit_small_memcpy(ClBuilder *b, ClValue dst, ClValue src, uint64_t size, uint8_t dst_align, uint8_t src_align);
void cl_emit_small_memset(ClBuilder *b, ClValue dst, uint8_t val, uint64_t size, uint8_t align);
void cl_call_memcpy(ClBuilder *b, ClModule *mod, ClValue dst, ClValue src, ClValue size, uint8_t dst_align, uint8_t src_align);
void cl_call_memset(ClBuilder *b, ClModule *mod, ClValue dst, ClValue val, ClValue size, uint8_t align);

ClValue cl_atomic_load(ClBuilder *b, uint32_t ty, ClValue addr, uint32_t mem_flags);
void cl_atomic_store(ClBuilder *b, ClValue val, ClValue addr, uint32_t mem_flags);
ClValue cl_atomic_rmw(ClBuilder *b, uint32_t ty, uint32_t op, ClValue addr, ClValue val, uint32_t mem_flags);
ClValue cl_atomic_cas(ClBuilder *b, ClValue addr, ClValue expected, ClValue replacement, uint32_t mem_flags);
void cl_fence(ClBuilder *b);
ClValue cl_get_frame_pointer(ClBuilder *b, uint32_t ty);
ClValue cl_get_stack_pointer(ClBuilder *b, uint32_t ty);
ClValue cl_get_return_address(ClBuilder *b, uint32_t ty);

/* Control flow & Calls */
void cl_jump(ClBuilder *b, ClBlock target, const ClValue *args, size_t arg_count);
void cl_brif(
	ClBuilder *b,
	ClValue cond,
	ClBlock then_block, const ClValue *then_args, size_t then_count,
	ClBlock else_block, const ClValue *else_args, size_t else_count
);
void cl_br_table(ClBuilder *b, ClValue idx, ClBlock default_block, const ClBlock *targets, size_t target_count);
void cl_return(ClBuilder *b, const ClValue *vals, size_t count);
void cl_trap(ClBuilder *b, uint8_t trap_code);
void cl_debugtrap(ClBuilder *b);

/* Returns number of results written into out_results (up to max_results). */
size_t cl_call(
	ClBuilder *b,
	ClFuncRef fref,
	const ClValue *args, size_t arg_count,
	ClValue *out_results, size_t max_results
);
size_t cl_call_indirect(
	ClBuilder *b,
	ClSigRef sig_ref,
	ClValue callee,
	const ClValue *args, size_t arg_count,
	ClValue *out_results, size_t max_results
);

#ifdef __cplusplus
}
#endif

#endif /* CRANELIFT_ODIN_H */
