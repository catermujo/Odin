use std::ffi::{CStr, CString};
use std::fs;
use std::os::raw::c_char;
use std::path::Path;
use std::ptr;
use std::slice;
use std::str::FromStr;

use cranelift_codegen::Context;
use cranelift_codegen::ir::{
    self, AbiParam, ArgumentPurpose, AtomicRmwOp, Block, BlockArg, Function, GlobalValue,
    InstBuilder, JumpTableData, MachMemFlags, SigRef, Signature, SourceLoc, StackSlot,
    StackSlotData, StackSlotKind, TrapCode, Type, Value, types,
};
use cranelift_codegen::isa::{self, CallConv, TargetFrontendConfig};
use cranelift_codegen::settings::{self, Configurable};
use cranelift_codegen::ir::condcodes::{FloatCC, IntCC};
use cranelift_frontend::{FunctionBuilder, FunctionBuilderContext, Variable};
use cranelift_module::{DataDescription, DataId, FuncId, Linkage, Module};
use cranelift_object::{ObjectBuilder, ObjectModule};
use target_lexicon::Triple;

/* -------------------------------------------------------------------------- */
/* Helpers                                                                    */
/* -------------------------------------------------------------------------- */

unsafe fn set_err(out_err: *mut *mut c_char, msg: String) {
    if out_err.is_null() {
        return;
    }
    let clean = msg.replace('\0', "?");
    if let Ok(cs) = CString::new(clean) {
        unsafe { *out_err = cs.into_raw() };
    }
}

unsafe fn cstr_to_str<'a>(s: *const c_char) -> &'a str {
    if s.is_null() {
        return "";
    }
    unsafe { CStr::from_ptr(s) }.to_str().unwrap_or("")
}

fn map_type(ty: u32) -> Option<Type> {
    match ty {
        0 => None,
        1 => Some(types::I8),
        2 => Some(types::I16),
        3 => Some(types::I32),
        4 => Some(types::I64),
        5 => Some(types::I128),
        6 => Some(types::F32),
        7 => Some(types::F64),
        8 => Some(types::I8X16),
        9 => Some(types::I16X8),
        10 => Some(types::I32X4),
        11 => Some(types::I64X2),
        12 => Some(types::F32X4),
        13 => Some(types::F64X2),
        _ => panic!("invalid ClType: {ty}"),
    }
}

fn type_to_id(ty: Type) -> u32 {
    match ty {
        types::I8 => 1,
        types::I16 => 2,
        types::I32 => 3,
        types::I64 => 4,
        types::I128 => 5,
        types::F32 => 6,
        types::F64 => 7,
        types::I8X16 => 8,
        types::I16X8 => 9,
        types::I32X4 => 10,
        types::I64X2 => 11,
        types::F32X4 => 12,
        types::F64X2 => 13,
        _ => 0,
    }
}

fn map_cc(cc: u32) -> CallConv {
    match cc {
        0 => CallConv::AppleAarch64,
        1 => CallConv::SystemV,
        2 => CallConv::WindowsFastcall,
        3 => CallConv::Fast,
        4 => CallConv::Tail,
        _ => panic!("invalid ClCallConv: {cc}"),
    }
}

fn cc_to_id(cc: CallConv) -> u32 {
    match cc {
        CallConv::AppleAarch64 => 0,
        CallConv::SystemV => 1,
        CallConv::WindowsFastcall => 2,
        CallConv::Fast => 3,
        CallConv::Tail => 4,
        _ => 1,
    }
}

fn map_linkage(l: u32) -> Linkage {
    match l {
        0 => Linkage::Import,
        1 => Linkage::Local,
        2 => Linkage::Export,
        3 => Linkage::Preemptible,
        4 => Linkage::Hidden,
        _ => panic!("invalid ClLinkage: {l}"),
    }
}

fn map_icc(cc: u32) -> IntCC {
    match cc {
        0 => IntCC::Equal,
        1 => IntCC::NotEqual,
        2 => IntCC::SignedLessThan,
        3 => IntCC::SignedGreaterThanOrEqual,
        4 => IntCC::SignedGreaterThan,
        5 => IntCC::SignedLessThanOrEqual,
        6 => IntCC::UnsignedLessThan,
        7 => IntCC::UnsignedGreaterThanOrEqual,
        8 => IntCC::UnsignedGreaterThan,
        9 => IntCC::UnsignedLessThanOrEqual,
        _ => panic!("invalid ClIntCC: {cc}"),
    }
}

fn map_fcc(cc: u32) -> FloatCC {
    match cc {
        0 => FloatCC::Equal,
        1 => FloatCC::NotEqual,
        2 => FloatCC::LessThan,
        3 => FloatCC::GreaterThanOrEqual,
        4 => FloatCC::GreaterThan,
        5 => FloatCC::LessThanOrEqual,
        6 => FloatCC::Ordered,
        7 => FloatCC::Unordered,
        8 => FloatCC::UnorderedOrEqual,
        9 => FloatCC::OrderedNotEqual,
        10 => FloatCC::UnorderedOrLessThan,
        11 => FloatCC::UnorderedOrLessThanOrEqual,
        12 => FloatCC::UnorderedOrGreaterThan,
        13 => FloatCC::UnorderedOrGreaterThanOrEqual,
        _ => panic!("invalid ClFloatCC: {cc}"),
    }
}

fn map_mem_flags(flags: u32) -> MachMemFlags {
    let mut mf = MachMemFlags::new();
    if flags & (1 << 0) != 0 {
        mf = mf.with_notrap();
    }
    if flags & (1 << 1) != 0 {
        mf = mf.with_aligned(true);
    }
    if flags & (1 << 2) != 0 {
        mf = mf.with_readonly(true);
    }
    if flags & (1 << 3) != 0 {
        mf = mf.with_volatile(true);
    }
    mf
}

fn map_atomic_op(op: u32) -> AtomicRmwOp {
    match op {
        0 => AtomicRmwOp::Add,
        1 => AtomicRmwOp::Sub,
        2 => AtomicRmwOp::And,
        3 => AtomicRmwOp::Nand,
        4 => AtomicRmwOp::Or,
        5 => AtomicRmwOp::Xor,
        6 => AtomicRmwOp::Xchg,
        7 => AtomicRmwOp::Umin,
        8 => AtomicRmwOp::Umax,
        9 => AtomicRmwOp::Smin,
        10 => AtomicRmwOp::Smax,
        _ => panic!("invalid ClAtomicRmwOp: {op}"),
    }
}

unsafe fn slice_vals(ptr: *const u32, count: usize) -> Vec<Value> {
    if ptr.is_null() || count == 0 {
        return Vec::new();
    }
    unsafe { slice::from_raw_parts(ptr, count) }
        .iter()
        .map(|&id| Value::from_u32(id))
        .collect()
}

unsafe fn slice_block_args(ptr: *const u32, count: usize) -> Vec<BlockArg> {
    if ptr.is_null() || count == 0 {
        return Vec::new();
    }
    unsafe { slice::from_raw_parts(ptr, count) }
        .iter()
        .map(|&id| BlockArg::Value(Value::from_u32(id)))
        .collect()
}

#[repr(C)]
pub struct ClDataReloc {
    pub offset: u32,
    pub kind: u32,
    pub target: u32,
    pub addend: i64,
}

/* -------------------------------------------------------------------------- */
/* Opaque Handle Structs                                                      */
/* -------------------------------------------------------------------------- */

pub struct ClModule {
    module: ObjectModule,
    ctx: Context,
    ptr_type: Type,
    default_cc: CallConv,
}

pub struct ClSig {
    sig: Signature,
}

pub struct ClFunc {
    func: Function,
    fb_ctx: FunctionBuilderContext,
}

pub struct ClBuilder {
    fb_ptr: *mut FunctionBuilder<'static>,
    frontend_config: TargetFrontendConfig,
    // Keep Func/fb_ctx alive externally; builder is finalized before cl_func_free/cl_define_func.
}

impl ClBuilder {
    unsafe fn as_mut<'a>(&'a mut self) -> &'a mut FunctionBuilder<'a> {
        unsafe { &mut *self.fb_ptr.cast::<FunctionBuilder<'a>>() }
    }
    unsafe fn as_ref<'a>(&'a self) -> &'a FunctionBuilder<'a> {
        unsafe { &*self.fb_ptr.cast::<FunctionBuilder<'a>>() }
    }
}

/* -------------------------------------------------------------------------- */
/* Memory Helpers                                                             */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_free_string(s: *mut c_char) {
    if !s.is_null() {
        drop(unsafe { CString::from_raw(s) });
    }
}

/* -------------------------------------------------------------------------- */
/* Module Lifecycle                                                           */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_new(
    name: *const c_char,
    triple_c: *const c_char,
    cpu_features_c: *const c_char,
    opt_level: u32,
    is_pic: bool,
    preserve_frame_pointers: bool,
    out_err: *mut *mut c_char,
) -> *mut ClModule {
    let mod_name = unsafe { cstr_to_str(name) };
    let triple_str = unsafe { cstr_to_str(triple_c) };
    let features_str = unsafe { cstr_to_str(cpu_features_c) };

    let triple = match Triple::from_str(triple_str) {
        Ok(t) => t,
        Err(e) => {
            unsafe { set_err(out_err, format!("invalid target triple '{triple_str}': {e}")) };
            return ptr::null_mut();
        }
    };

    let mut flag_builder = settings::builder();
    let opt_str = match opt_level {
        0 => "none",
        1 => "speed",
        2 => "speed_and_size",
        _ => "speed",
    };
    let _ = flag_builder.set("opt_level", opt_str);
    let _ = flag_builder.set("is_pic", if is_pic { "true" } else { "false" });
    let _ = flag_builder.set("enable_alias_analysis", "true");
    let _ = flag_builder.set("enable_simd", "true");
    let _ = flag_builder.set(
        "preserve_frame_pointers",
        if preserve_frame_pointers { "true" } else { "false" },
    );
    let _ = flag_builder.set("enable_probestack", "false");
    match triple.binary_format {
        target_lexicon::BinaryFormat::Macho => {
            let _ = flag_builder.set("tls_model", "macho");
        }
        target_lexicon::BinaryFormat::Elf => {
            let _ = flag_builder.set("tls_model", "elf_gd");
        }
        _ => {}
    }

    let isa_builder = match isa::lookup(triple.clone()) {
        Ok(b) => b,
        Err(e) => {
            unsafe { set_err(out_err, format!("unsupported Cranelift target '{triple}': {e}")) };
            return ptr::null_mut();
        }
    };

    let mut isa_builder = isa_builder;
    for raw in features_str.split(',').map(str::trim).filter(|s| !s.is_empty()) {
        if let Some(name) = raw.strip_prefix('+') {
            let _ = isa_builder.set(name, "true");
        } else if let Some(name) = raw.strip_prefix('-') {
            let _ = isa_builder.set(name, "false");
        } else {
            let _ = isa_builder.set(raw, "true");
        }
    }

    let flags = settings::Flags::new(flag_builder);
    let isa = match isa_builder.finish(flags) {
        Ok(i) => i,
        Err(e) => {
            unsafe { set_err(out_err, format!("failed to finalize Cranelift ISA: {e}")) };
            return ptr::null_mut();
        }
    };

    let ptr_type = isa.pointer_type();
    let default_cc = isa.default_call_conv();

    let obj_builder = match ObjectBuilder::new(
        isa,
        mod_name,
        cranelift_module::default_libcall_names(),
    ) {
        Ok(b) => b,
        Err(e) => {
            unsafe { set_err(out_err, format!("failed to create ObjectBuilder: {e}")) };
            return ptr::null_mut();
        }
    };

    let module = ObjectModule::new(obj_builder);
    let ctx = module.make_context();

    Box::into_raw(Box::new(ClModule {
        module,
        ctx,
        ptr_type,
        default_cc,
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_pointer_type(mod_ptr: *const ClModule) -> u32 {
    let m = unsafe { &*mod_ptr };
    type_to_id(m.ptr_type)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_default_cc(mod_ptr: *const ClModule) -> u32 {
    let m = unsafe { &*mod_ptr };
    cc_to_id(m.default_cc)
}

fn panic_payload_to_string(payload: Box<dyn std::any::Any + Send>) -> String {
    if let Some(s) = payload.downcast_ref::<&str>() {
        (*s).to_string()
    } else if let Some(s) = payload.downcast_ref::<String>() {
        s.clone()
    } else {
        "unknown panic".to_string()
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_finish_to_file(
    mod_ptr: *mut ClModule,
    obj_path_c: *const c_char,
    out_err: *mut *mut c_char,
) -> bool {
    if mod_ptr.is_null() {
        return false;
    }
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let m = unsafe { Box::from_raw(mod_ptr) };
        let obj_path = unsafe { cstr_to_str(obj_path_c) };
        let product = m.module.finish();
        let bytes = product
            .emit()
            .map_err(|e| format!("failed to emit object file: {e}"))?;
        fs::write(Path::new(obj_path), bytes)
            .map_err(|e| format!("failed to write object file '{obj_path}': {e}"))?;
        Ok::<(), String>(())
    }));
    match res {
        Ok(Ok(())) => true,
        Ok(Err(e)) => {
            unsafe { set_err(out_err, e) };
            false
        }
        Err(p) => {
            unsafe { set_err(out_err, format!("cranelift panic in module_finish: {}", panic_payload_to_string(p))) };
            false
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_free(mod_ptr: *mut ClModule) {
    if !mod_ptr.is_null() {
        drop(unsafe { Box::from_raw(mod_ptr) });
    }
}

/* -------------------------------------------------------------------------- */
/* Signatures                                                                 */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_sig_new(cc: u32) -> *mut ClSig {
    Box::into_raw(Box::new(ClSig {
        sig: Signature::new(map_cc(cc)),
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_sig_add_param(sig: *mut ClSig, ty: u32, purpose: u32) {
    let s = unsafe { &mut *sig };
    let cl_ty = map_type(ty).expect("signature param cannot be CL_VOID");
    let p = match purpose {
        0 => ArgumentPurpose::Normal,
        1 => ArgumentPurpose::StructReturn,
        _ => panic!("invalid ClParamPurpose: {purpose}"),
    };
    s.sig.params.push(AbiParam::special(cl_ty, p));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_sig_add_return(sig: *mut ClSig, ty: u32) {
    let s = unsafe { &mut *sig };
    let cl_ty = map_type(ty).expect("signature return cannot be CL_VOID");
    s.sig.returns.push(AbiParam::new(cl_ty));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_sig_free(sig: *mut ClSig) {
    if !sig.is_null() {
        drop(unsafe { Box::from_raw(sig) });
    }
}

/* -------------------------------------------------------------------------- */
/* Declarations & Definitions                                                 */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_declare_func(
    mod_ptr: *mut ClModule,
    name_c: *const c_char,
    linkage: u32,
    sig: *const ClSig,
    out_err: *mut *mut c_char,
) -> u32 {
    let m = unsafe { &mut *mod_ptr };
    let name = unsafe { cstr_to_str(name_c) };
    let s = unsafe { &*sig };
    match m.module.declare_function(name, map_linkage(linkage), &s.sig) {
        Ok(id) => id.as_u32(),
        Err(e) => {
            unsafe { set_err(out_err, format!("declare_function('{name}') failed: {e}")) };
            u32::MAX
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_declare_data(
    mod_ptr: *mut ClModule,
    name_c: *const c_char,
    linkage: u32,
    writable: bool,
    tls: bool,
    out_err: *mut *mut c_char,
) -> u32 {
    let m = unsafe { &mut *mod_ptr };
    let name = unsafe { cstr_to_str(name_c) };
    match m.module.declare_data(name, map_linkage(linkage), writable, tls) {
        Ok(id) => id.as_u32(),
        Err(e) => {
            unsafe { set_err(out_err, format!("declare_data('{name}') failed: {e}")) };
            u32::MAX
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_define_data(
    mod_ptr: *mut ClModule,
    data_id: u32,
    bytes: *const u8,
    len: usize,
    zero_init: bool,
    align: u64,
    custom_section_c: *const c_char,
    relocs: *const ClDataReloc,
    reloc_count: usize,
    out_err: *mut *mut c_char,
) -> bool {
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let m = unsafe { &mut *mod_ptr };
        let mut desc = DataDescription::new();
        if zero_init {
            desc.define_zeroinit(len);
        } else if len > 0 {
            let slice = unsafe { slice::from_raw_parts(bytes, len) };
            desc.define(slice.to_vec().into_boxed_slice());
        } else {
            desc.define(Box::new([]));
        }
        if align > 0 {
            desc.set_align(align);
        }
        if !custom_section_c.is_null() {
            let sec = unsafe { cstr_to_str(custom_section_c) };
            if !sec.is_empty() {
                desc.set_custom_section(sec);
            }
        }
        if !relocs.is_null() && reloc_count > 0 {
            let rslice = unsafe { slice::from_raw_parts(relocs, reloc_count) };
            for r in rslice {
                if r.kind == 0 {
                    let gv = m.module.declare_data_in_data(DataId::from_u32(r.target), &mut desc);
                    desc.write_data_addr(r.offset, gv, r.addend);
                } else {
                    let fref = m.module.declare_func_in_data(FuncId::from_u32(r.target), &mut desc);
                    desc.write_function_addr(r.offset, fref);
                }
            }
        }
        m.module
            .define_data(DataId::from_u32(data_id), &desc)
            .map_err(|e| format!("define_data({data_id}) failed: {e}"))
    }));
    match res {
        Ok(Ok(())) => true,
        Ok(Err(e)) => {
            unsafe { set_err(out_err, e) };
            false
        }
        Err(p) => {
            unsafe { set_err(out_err, format!("cranelift panic in define_data({data_id}): {}", panic_payload_to_string(p))) };
            false
        }
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_define_func(
    mod_ptr: *mut ClModule,
    func_id: u32,
    func_ptr: *mut ClFunc,
    out_err: *mut *mut c_char,
) -> bool {
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let m = unsafe { &mut *mod_ptr };
        let mut f = unsafe { Box::from_raw(func_ptr) };
        m.ctx.clear();
        m.ctx.func = std::mem::replace(&mut f.func, Function::new());
        let r = m
            .module
            .define_function(FuncId::from_u32(func_id), &mut m.ctx)
            .map_err(|e| format!("define_function({func_id}) failed: {e:?}"));
        m.ctx.clear();
        r
    }));
    match res {
        Ok(Ok(())) => true,
        Ok(Err(e)) => {
            unsafe { set_err(out_err, e) };
            false
        }
        Err(p) => {
            unsafe { set_err(out_err, format!("cranelift panic in define_func({func_id}): {}", panic_payload_to_string(p))) };
            false
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Function & Builder                                                         */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_func_new(sig: *const ClSig) -> *mut ClFunc {
    let s = unsafe { &*sig };
    let func = Function::with_name_signature(ir::UserFuncName::default(), s.sig.clone());
    Box::into_raw(Box::new(ClFunc {
        func,
        fb_ctx: FunctionBuilderContext::new(),
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_func_free(func: *mut ClFunc) {
    if !func.is_null() {
        drop(unsafe { Box::from_raw(func) });
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_builder_new(mod_ptr: *mut ClModule, func_ptr: *mut ClFunc) -> *mut ClBuilder {
    let m = unsafe { &*mod_ptr };
    let frontend_config = m.module.isa().frontend_config();
    let f = unsafe { &mut *func_ptr };
    let fb: FunctionBuilder<'_> = FunctionBuilder::new(&mut f.func, &mut f.fb_ctx);
    let fb_static: FunctionBuilder<'static> = unsafe { std::mem::transmute(fb) };
    let boxed = Box::new(fb_static);
    Box::into_raw(Box::new(ClBuilder {
        fb_ptr: Box::into_raw(boxed),
        frontend_config,
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_builder_finalize(b_ptr: *mut ClBuilder) {
    if b_ptr.is_null() {
        return;
    }
    let b = unsafe { Box::from_raw(b_ptr) };
    let fb = unsafe { Box::from_raw(b.fb_ptr) };
    fb.finalize(b.frontend_config);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_import_func(
    mod_ptr: *mut ClModule,
    func_ptr: *mut ClFunc,
    func_id: u32,
) -> u32 {
    let m = unsafe { &mut *mod_ptr };
    let f = unsafe { &mut *func_ptr };
    m.module
        .declare_func_in_func(FuncId::from_u32(func_id), &mut f.func)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_import_data(
    mod_ptr: *mut ClModule,
    func_ptr: *mut ClFunc,
    data_id: u32,
) -> u32 {
    let m = unsafe { &mut *mod_ptr };
    let f = unsafe { &mut *func_ptr };
    m.module
        .declare_data_in_func(DataId::from_u32(data_id), &mut f.func)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_import_sig(func_ptr: *mut ClFunc, sig: *const ClSig) -> u32 {
    let f = unsafe { &mut *func_ptr };
    let s = unsafe { &*sig };
    f.func.import_signature(s.sig.clone()).as_u32()
}

/* -------------------------------------------------------------------------- */
/* Source locations                                                           */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_set_srcloc(b: *mut ClBuilder, srcloc_id: u32) {
    unsafe { (*b).as_mut() }.set_srcloc(SourceLoc::new(srcloc_id));
}

/* -------------------------------------------------------------------------- */
/* Blocks                                                                     */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_block_new(b: *mut ClBuilder) -> u32 {
    unsafe { (*b).as_mut() }.create_block().as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_append_block_params_for_function_params(b: *mut ClBuilder, block: u32) {
    unsafe { (*b).as_mut() }.append_block_params_for_function_params(Block::from_u32(block));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_append_block_param(b: *mut ClBuilder, block: u32, ty: u32) -> u32 {
    let cl_ty = map_type(ty).expect("block param cannot be CL_VOID");
    unsafe { (*b).as_mut() }
        .append_block_param(Block::from_u32(block), cl_ty)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_block_param_count(b: *const ClBuilder, block: u32) -> usize {
    unsafe { (*b).as_ref() }
        .block_params(Block::from_u32(block))
        .len()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_block_param(b: *const ClBuilder, block: u32, index: usize) -> u32 {
    unsafe { (*b).as_ref() }.block_params(Block::from_u32(block))[index].as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_switch_to_block(b: *mut ClBuilder, block: u32) {
    unsafe { (*b).as_mut() }.switch_to_block(Block::from_u32(block));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_seal_block(b: *mut ClBuilder, block: u32) {
    unsafe { (*b).as_mut() }.seal_block(Block::from_u32(block));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_seal_all_blocks(b: *mut ClBuilder) {
    unsafe { (*b).as_mut() }.seal_all_blocks();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_is_current_block_filled(b: *const ClBuilder) -> bool {
    let fb = unsafe { (*b).as_ref() };
    match fb.current_block() {
        Some(blk) => fb
            .func
            .layout
            .last_inst(blk)
            .is_some_and(|i| fb.func.dfg.insts[i].opcode().is_terminator()),
        None => true,
    }
}

/* -------------------------------------------------------------------------- */
/* Variables (SSA mem2reg)                                                    */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_declare_var(b: *mut ClBuilder, ty: u32) -> u32 {
    let cl_ty = map_type(ty).expect("var cannot be CL_VOID");
    unsafe { (*b).as_mut() }.declare_var(cl_ty).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_def_var(b: *mut ClBuilder, var: u32, val: u32) {
    unsafe { (*b).as_mut() }.def_var(Variable::from_u32(var), Value::from_u32(val));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_use_var(b: *mut ClBuilder, var: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .use_var(Variable::from_u32(var))
        .as_u32()
}

/* -------------------------------------------------------------------------- */
/* Stack slots                                                                */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_create_stack_slot(
    b: *mut ClBuilder,
    size: u32,
    align_shift: u8,
) -> u32 {
    unsafe { (*b).as_mut() }
        .create_sized_stack_slot(StackSlotData::new(
            StackSlotKind::ExplicitSlot,
            size,
            align_shift,
        ))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_stack_addr(
    b: *mut ClBuilder,
    ptr_ty: u32,
    slot: u32,
    offset: i32,
) -> u32 {
    let ty = map_type(ptr_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .stack_addr(ty, StackSlot::from_u32(slot), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_stack_load(
    b: *mut ClBuilder,
    ty: u32,
    slot: u32,
    offset: i32,
) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    let ptr_ty = unsafe { (*b).frontend_config.pointer_type() };
    unsafe { (*b).as_mut() }
        .ins()
        .stack_load(ptr_ty, cl_ty, StackSlot::from_u32(slot), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_stack_store(
    b: *mut ClBuilder,
    val: u32,
    slot: u32,
    offset: i32,
) {
    let ptr_ty = unsafe { (*b).frontend_config.pointer_type() };
    unsafe { (*b).as_mut() }
        .ins()
        .stack_store(ptr_ty, Value::from_u32(val), StackSlot::from_u32(slot), offset);
}

/* -------------------------------------------------------------------------- */
/* Constants                                                                  */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_iconst(b: *mut ClBuilder, ty: u32, val: i64) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    let fb = unsafe { (*b).as_mut() };
    if cl_ty == types::I128 {
        let vlo = fb.ins().iconst(types::I64, val);
        let vhi = fb.ins().iconst(types::I64, if val < 0 { -1 } else { 0 });
        return fb.ins().iconcat(vlo, vhi).as_u32();
    }
    let masked = match cl_ty {
        types::I8 => (val as u8) as i64,
        types::I16 => (val as u16) as i64,
        types::I32 => (val as u32) as i64,
        _ => val,
    };
    fb.ins().iconst(cl_ty, masked).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_iconst128(b: *mut ClBuilder, lo: u64, hi: u64) -> u32 {
    let fb = unsafe { (*b).as_mut() };
    let vlo = fb.ins().iconst(types::I64, lo as i64);
    let vhi = fb.ins().iconst(types::I64, hi as i64);
    fb.ins().iconcat(vlo, vhi).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_f32const(b: *mut ClBuilder, val: f32) -> u32 {
    unsafe { (*b).as_mut() }.ins().f32const(val).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_f64const(b: *mut ClBuilder, val: f64) -> u32 {
    unsafe { (*b).as_mut() }.ins().f64const(val).as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_vconst(b: *mut ClBuilder, ty: u32, bytes16: *const u8) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    let slice = unsafe { slice::from_raw_parts(bytes16, 16) };
    let fb = unsafe { (*b).as_mut() };
    let ch = fb.func.dfg.constants.insert(ir::ConstantData::from(slice));
    fb.ins().vconst(cl_ty, ch).as_u32()
}

/* -------------------------------------------------------------------------- */
/* Integer ops                                                                */
/* -------------------------------------------------------------------------- */

macro_rules! bin_int {
    ($name:ident, $op:ident) => {
        #[unsafe(no_mangle)]
        pub unsafe extern "C" fn $name(b: *mut ClBuilder, x: u32, y: u32) -> u32 {
            unsafe { (*b).as_mut() }
                .ins()
                .$op(Value::from_u32(x), Value::from_u32(y))
                .as_u32()
        }
    };
}

macro_rules! un_op {
    ($name:ident, $op:ident) => {
        #[unsafe(no_mangle)]
        pub unsafe extern "C" fn $name(b: *mut ClBuilder, x: u32) -> u32 {
            unsafe { (*b).as_mut() }
                .ins()
                .$op(Value::from_u32(x))
                .as_u32()
        }
    };
}

bin_int!(cl_iadd, iadd);
bin_int!(cl_isub, isub);
bin_int!(cl_imul, imul);
bin_int!(cl_smulhi, smulhi);
bin_int!(cl_umulhi, umulhi);
bin_int!(cl_sdiv, sdiv);
bin_int!(cl_udiv, udiv);
bin_int!(cl_srem, srem);
bin_int!(cl_urem, urem);
un_op!(cl_ineg, ineg);
un_op!(cl_iabs, iabs);
bin_int!(cl_band, band);
bin_int!(cl_bor, bor);
bin_int!(cl_bxor, bxor);
un_op!(cl_bnot, bnot);
bin_int!(cl_ishl, ishl);
bin_int!(cl_ushr, ushr);
bin_int!(cl_sshr, sshr);
bin_int!(cl_rotl, rotl);
bin_int!(cl_rotr, rotr);
un_op!(cl_clz, clz);
un_op!(cl_ctz, ctz);
un_op!(cl_popcnt, popcnt);
un_op!(cl_bswap, bswap);
un_op!(cl_bitrev, bitrev);
bin_int!(cl_smin, smin);
bin_int!(cl_smax, smax);
bin_int!(cl_umin, umin);
bin_int!(cl_umax, umax);

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_icmp(b: *mut ClBuilder, cc: u32, x: u32, y: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .icmp(map_icc(cc), Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

macro_rules! cvt_op {
    ($name:ident, $op:ident) => {
        #[unsafe(no_mangle)]
        pub unsafe extern "C" fn $name(b: *mut ClBuilder, to_ty: u32, x: u32) -> u32 {
            let ty = map_type(to_ty).unwrap();
            unsafe { (*b).as_mut() }
                .ins()
                .$op(ty, Value::from_u32(x))
                .as_u32()
        }
    };
}

cvt_op!(cl_sextend, sextend);
cvt_op!(cl_uextend, uextend);
cvt_op!(cl_ireduce, ireduce);

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_bitcast(b: *mut ClBuilder, to_ty: u32, x: u32) -> u32 {
    let ty = map_type(to_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .bitcast(ty, MachMemFlags::new().with_endianness(ir::Endianness::Little), Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_iconcat(b: *mut ClBuilder, lo: u32, hi: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .iconcat(Value::from_u32(lo), Value::from_u32(hi))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_isplit(
    b: *mut ClBuilder,
    x: u32,
    out_lo: *mut u32,
    out_hi: *mut u32,
) {
    let (lo, hi) = unsafe { (*b).as_mut() }.ins().isplit(Value::from_u32(x));
    unsafe {
        *out_lo = lo.as_u32();
        *out_hi = hi.as_u32();
    }
}

/* -------------------------------------------------------------------------- */
/* Float ops                                                                  */
/* -------------------------------------------------------------------------- */

bin_int!(cl_fadd, fadd);
bin_int!(cl_fsub, fsub);
bin_int!(cl_fmul, fmul);
bin_int!(cl_fdiv, fdiv);
un_op!(cl_fneg, fneg);
un_op!(cl_fabs, fabs);
un_op!(cl_sqrt, sqrt);
bin_int!(cl_fmin, fmin);
bin_int!(cl_fmax, fmax);
un_op!(cl_floor, floor);
un_op!(cl_ceil, ceil);
un_op!(cl_trunc, trunc);
un_op!(cl_nearest, nearest);
bin_int!(cl_fcopysign, fcopysign);

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_fma(b: *mut ClBuilder, x: u32, y: u32, z: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .fma(Value::from_u32(x), Value::from_u32(y), Value::from_u32(z))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_fcmp(b: *mut ClBuilder, cc: u32, x: u32, y: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .fcmp(map_fcc(cc), Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

cvt_op!(cl_fpromote, fpromote);
cvt_op!(cl_fdemote, fdemote);
cvt_op!(cl_fcvt_from_sint, fcvt_from_sint);
cvt_op!(cl_fcvt_from_uint, fcvt_from_uint);
cvt_op!(cl_fcvt_to_sint_sat, fcvt_to_sint_sat);
cvt_op!(cl_fcvt_to_uint_sat, fcvt_to_uint_sat);

/* -------------------------------------------------------------------------- */
/* Select & SIMD                                                              */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_select(b: *mut ClBuilder, cond: u32, x: u32, y: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .select(Value::from_u32(cond), Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_splat(b: *mut ClBuilder, vec_ty: u32, x: u32) -> u32 {
    let ty = map_type(vec_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .splat(ty, Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_extractlane(b: *mut ClBuilder, vec: u32, lane: u8) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .extractlane(Value::from_u32(vec), lane)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_insertlane(b: *mut ClBuilder, vec: u32, val: u32, lane: u8) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .insertlane(Value::from_u32(vec), Value::from_u32(val), lane)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_swizzle(b: *mut ClBuilder, x: u32, y: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .swizzle(Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_shuffle(
    b: *mut ClBuilder,
    x: u32,
    y: u32,
    lanes16: *const u8,
) -> u32 {
    let lanes = unsafe { slice::from_raw_parts(lanes16, 16) };
    let fb = unsafe { (*b).as_mut() };
    let imm = fb.func.dfg.immediates.push(ir::ConstantData::from(lanes));
    fb.ins()
        .shuffle(Value::from_u32(x), Value::from_u32(y), imm)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_bitselect(b: *mut ClBuilder, c: u32, x: u32, y: u32) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .bitselect(Value::from_u32(c), Value::from_u32(x), Value::from_u32(y))
        .as_u32()
}

un_op!(cl_vany_true, vany_true);
un_op!(cl_vall_true, vall_true);

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_vhigh_bits(b: *mut ClBuilder, to_ty: u32, x: u32) -> u32 {
    let ty = map_type(to_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .vhigh_bits(ty, Value::from_u32(x))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_raw_bitcast(b: *mut ClBuilder, to_ty: u32, x: u32) -> u32 {
    let ty = map_type(to_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .bitcast(ty, MachMemFlags::new().with_endianness(ir::Endianness::Little), Value::from_u32(x))
        .as_u32()
}

/* -------------------------------------------------------------------------- */
/* Memory & Atomics                                                           */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_load(
    b: *mut ClBuilder,
    ty: u32,
    addr: u32,
    offset: i32,
    mem_flags: u32,
) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .load(cl_ty, map_mem_flags(mem_flags), Value::from_u32(addr), offset)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_store(
    b: *mut ClBuilder,
    val: u32,
    addr: u32,
    offset: i32,
    mem_flags: u32,
) {
    unsafe { (*b).as_mut() }.ins().store(
        map_mem_flags(mem_flags),
        Value::from_u32(val),
        Value::from_u32(addr),
        offset,
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_symbol_value(b: *mut ClBuilder, ptr_ty: u32, gv: u32) -> u32 {
    let ty = map_type(ptr_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .symbol_value(ty, GlobalValue::from_u32(gv))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_func_addr(b: *mut ClBuilder, ptr_ty: u32, fref: u32) -> u32 {
    let ty = map_type(ptr_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .func_addr(ty, ir::FuncRef::from_u32(fref))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_tls_value(b: *mut ClBuilder, ptr_ty: u32, gv: u32) -> u32 {
    let ty = map_type(ptr_ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .tls_value(ty, GlobalValue::from_u32(gv))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_emit_small_memcpy(
    b: *mut ClBuilder,
    dst: u32,
    src: u32,
    size: u64,
    dst_align: u8,
    src_align: u8,
) {
    let cfg = unsafe { (*b).frontend_config };
    let fb = unsafe { (*b).as_mut() };
    fb.emit_small_memory_copy(
        cfg,
        Value::from_u32(dst),
        Value::from_u32(src),
        size,
        dst_align,
        src_align,
        true,
        MachMemFlags::new().into(),
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_emit_small_memset(
    b: *mut ClBuilder,
    dst: u32,
    val: u8,
    size: u64,
    align: u8,
) {
    let cfg = unsafe { (*b).frontend_config };
    let fb = unsafe { (*b).as_mut() };
    fb.emit_small_memset(
        cfg,
        Value::from_u32(dst),
        val,
        size,
        align,
        MachMemFlags::new().into(),
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_call_memcpy(
    b: *mut ClBuilder,
    mod_ptr: *mut ClModule,
    dst: u32,
    src: u32,
    size: u32,
    dst_align: u8,
    src_align: u8,
) {
    let fb = unsafe { (*b).as_mut() };
    let m = unsafe { &*mod_ptr };
    fb.call_memcpy(
        m.module.isa().frontend_config(),
        Value::from_u32(dst),
        Value::from_u32(src),
        Value::from_u32(size),
    );
    let _ = (dst_align, src_align);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_call_memset(
    b: *mut ClBuilder,
    mod_ptr: *mut ClModule,
    dst: u32,
    val: u32,
    size: u32,
    align: u8,
) {
    let fb = unsafe { (*b).as_mut() };
    let m = unsafe { &*mod_ptr };
    fb.call_memset(
        m.module.isa().frontend_config(),
        Value::from_u32(dst),
        Value::from_u32(val),
        Value::from_u32(size),
    );
    let _ = align;
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_atomic_load(
    b: *mut ClBuilder,
    ty: u32,
    addr: u32,
    mem_flags: u32,
) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .atomic_load(cl_ty, map_mem_flags(mem_flags), Value::from_u32(addr))
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_atomic_store(
    b: *mut ClBuilder,
    val: u32,
    addr: u32,
    mem_flags: u32,
) {
    unsafe { (*b).as_mut() }.ins().atomic_store(
        map_mem_flags(mem_flags),
        Value::from_u32(val),
        Value::from_u32(addr),
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_atomic_rmw(
    b: *mut ClBuilder,
    ty: u32,
    op: u32,
    addr: u32,
    val: u32,
    mem_flags: u32,
) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .atomic_rmw(
            cl_ty,
            map_mem_flags(mem_flags),
            map_atomic_op(op),
            Value::from_u32(addr),
            Value::from_u32(val),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_atomic_cas(
    b: *mut ClBuilder,
    addr: u32,
    expected: u32,
    replacement: u32,
    mem_flags: u32,
) -> u32 {
    unsafe { (*b).as_mut() }
        .ins()
        .atomic_cas(
            map_mem_flags(mem_flags),
            Value::from_u32(addr),
            Value::from_u32(expected),
            Value::from_u32(replacement),
        )
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_fence(b: *mut ClBuilder) {
    unsafe { (*b).as_mut() }.ins().fence();
}

/* -------------------------------------------------------------------------- */
/* Control Flow & Calls                                                       */
/* -------------------------------------------------------------------------- */

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_jump(
    b: *mut ClBuilder,
    target: u32,
    args: *const u32,
    arg_count: usize,
) {
    let bargs = unsafe { slice_block_args(args, arg_count) };
    unsafe { (*b).as_mut() }
        .ins()
        .jump(Block::from_u32(target), &bargs);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_brif(
    b: *mut ClBuilder,
    cond: u32,
    then_block: u32,
    then_args: *const u32,
    then_count: usize,
    else_block: u32,
    else_args: *const u32,
    else_count: usize,
) {
    let targs = unsafe { slice_block_args(then_args, then_count) };
    let eargs = unsafe { slice_block_args(else_args, else_count) };
    unsafe { (*b).as_mut() }.ins().brif(
        Value::from_u32(cond),
        Block::from_u32(then_block),
        &targs,
        Block::from_u32(else_block),
        &eargs,
    );
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_br_table(
    b: *mut ClBuilder,
    idx: u32,
    default_block: u32,
    targets: *const u32,
    target_count: usize,
) {
    let fb = unsafe { (*b).as_mut() };
    let tslice = if targets.is_null() || target_count == 0 {
        &[]
    } else {
        unsafe { slice::from_raw_parts(targets, target_count) }
    };
    let jt_blocks: Vec<ir::BlockCall> = tslice
        .iter()
        .map(|&blk| fb.func.dfg.block_call(Block::from_u32(blk), &[]))
        .collect();
    let default_call = fb.func.dfg.block_call(Block::from_u32(default_block), &[]);
    let jt = fb.create_jump_table(JumpTableData::new(default_call, &jt_blocks));
    fb.ins().br_table(Value::from_u32(idx), jt);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_return(b: *mut ClBuilder, vals: *const u32, count: usize) {
    let v = unsafe { slice_vals(vals, count) };
    unsafe { (*b).as_mut() }.ins().return_(&v);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_trap(b: *mut ClBuilder, trap_code: u8) {
    let code = TrapCode::user(trap_code).unwrap_or(TrapCode::unwrap_user(1));
    unsafe { (*b).as_mut() }.ins().trap(code);
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_debugtrap(b: *mut ClBuilder) {
    unsafe { (*b).as_mut() }.ins().debugtrap();
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_value_type(b: *const ClBuilder, val: u32) -> u32 {
    let ty = unsafe { (*b).as_ref() }
        .func
        .dfg
        .value_type(Value::from_u32(val));
    type_to_id(ty)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_call(
    b: *mut ClBuilder,
    fref: u32,
    args: *const u32,
    arg_count: usize,
    out_results: *mut u32,
    max_results: usize,
) -> usize {
    let a = unsafe { slice_vals(args, arg_count) };
    let fb = unsafe { (*b).as_mut() };
    let inst = fb.ins().call(ir::FuncRef::from_u32(fref), &a);
    let results = fb.inst_results(inst);
    let n = results.len().min(max_results);
    if !out_results.is_null() {
        for i in 0..n {
            unsafe { *out_results.add(i) = results[i].as_u32() };
        }
    }
    results.len()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_call_indirect(
    b: *mut ClBuilder,
    sig_ref: u32,
    callee: u32,
    args: *const u32,
    arg_count: usize,
    out_results: *mut u32,
    max_results: usize,
) -> usize {
    let a = unsafe { slice_vals(args, arg_count) };
    let fb = unsafe { (*b).as_mut() };
    let inst = fb
        .ins()
        .call_indirect(SigRef::from_u32(sig_ref), Value::from_u32(callee), &a);
    let results = fb.inst_results(inst);
    let n = results.len().min(max_results);
    if !out_results.is_null() {
        for i in 0..n {
            unsafe { *out_results.add(i) = results[i].as_u32() };
        }
    }
    results.len()
}
