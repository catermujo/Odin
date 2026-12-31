mod cache;

use std::cell::RefCell;
use std::collections::{HashMap, HashSet};
use std::ffi::{CStr, CString};
use std::fs;
use std::hash::Hash;
use std::os::raw::c_char;
use std::path::{Path, PathBuf};
use std::ptr;
use std::slice;
use std::str::FromStr;
use std::sync::{Arc, Mutex, OnceLock};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};

use cranelift_codegen::Context;
use cranelift_codegen::control::ControlPlane;
use cranelift_codegen::ir::{
    self, AbiParam, ArgumentPurpose, AtomicRmwOp, Block, BlockArg, Function, GlobalValue,
    InstBuilder, JumpTableData, MachMemFlags, SigRef, Signature, SourceLoc, StackSlot,
    StackSlotData, StackSlotKind, TrapCode, Type, Value, types,
};
use cranelift_codegen::isa::{self, CallConv, TargetFrontendConfig};
use cranelift_codegen::settings::{self, Configurable};
use cranelift_codegen::ir::condcodes::{FloatCC, IntCC};
use cranelift_frontend::{FunctionBuilder, FunctionBuilderContext, Variable};
use cranelift_module::{DataDescription, DataId, FuncId, Linkage, Module, ModuleReloc};
use cranelift_object::{ObjectBuilder, ObjectModule};
use target_lexicon::Triple;

use cache::{
    CachedReloc, CachedSrcLoc, FastHash256, FuncCacheReader, Sha256,
    decode_and_replay_func_stencil, encode_func_stencil, rel_srcloc_bits, try_restore_module_cache,
    write_file_atomic, write_func_cache_path, write_module_cache,
};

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

#[repr(C)]
pub struct ClCacheStats {
    pub total_funcs: u64,
    pub reused_funcs: u64,
    pub compiled_funcs: u64,
    pub module_hit: bool,
}

/* -------------------------------------------------------------------------- */
/* Opaque Handle Structs                                                      */
/* -------------------------------------------------------------------------- */

pub(crate) struct CompiledSrcLoc {
    pub(crate) start: u32,
    pub(crate) file_id: u32,
    pub(crate) line: u32,
}

pub(crate) struct CompiledFunc {
    pub(crate) func_id: FuncId,
    pub(crate) alignment: u64,
    pub(crate) bytes: Vec<u8>,
    pub(crate) relocs: Vec<ModuleReloc>,
    pub(crate) code_len: u32,
    pub(crate) srclocs: Vec<CompiledSrcLoc>,
    pub(crate) winx64_unwind: Option<Vec<u8>>,
}

pub struct ClModule {
    module: ObjectModule,
    isa: Arc<dyn isa::TargetIsa>,
    isa_hash: [u8; 32],
    ptr_type: Type,
    default_cc: CallConv,
    pending_funcs: Vec<(FuncId, Function)>,
    debug_files: Vec<String>,
    debug_file_map: HashMap<String, u32>,
    is_macho: bool,
    is_coff: bool,
    is_x86_64: bool,
    tls_data_ids: HashSet<u32>,
    dllexport_syms: Vec<(String, bool)>,
    cache_dir: Option<PathBuf>,
    func_cache_path: Option<PathBuf>,
    cache_config_hash: u64,
    max_threads: usize,
    decl_hash: Sha256,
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

#[derive(Clone, PartialEq, Eq, Hash)]
struct IsaCacheKey {
    triple: String,
    features: String,
    opt_level: u32,
    is_pic: bool,
    preserve_frame_pointers: bool,
}

struct CachedIsa {
    isa: Arc<dyn isa::TargetIsa>,
    isa_base_hash: [u8; 32],
    is_macho: bool,
    is_coff: bool,
    is_x86_64: bool,
}

static ISA_CACHE: OnceLock<Mutex<HashMap<IsaCacheKey, Arc<CachedIsa>>>> = OnceLock::new();

const STENCIL_CACHE_SHARDS: usize = 16;
struct GlobalStencilCache {
    shards: [Mutex<HashMap<[u8; 32], Arc<Vec<u8>>>>; STENCIL_CACHE_SHARDS],
}

impl GlobalStencilCache {
    fn new() -> Self {
        Self {
            shards: std::array::from_fn(|_| Mutex::new(HashMap::new())),
        }
    }

    fn get(&self, key: &[u8; 32]) -> Option<Arc<Vec<u8>>> {
        let shard = &self.shards[(key[0] as usize) & (STENCIL_CACHE_SHARDS - 1)];
        shard.lock().unwrap().get(key).cloned()
    }

    fn insert(&self, key: [u8; 32], blob: Arc<Vec<u8>>) {
        let shard = &self.shards[(key[0] as usize) & (STENCIL_CACHE_SHARDS - 1)];
        let mut g = shard.lock().unwrap();
        g.entry(key).or_insert(blob);
    }
}

static GLOBAL_STENCILS: OnceLock<GlobalStencilCache> = OnceLock::new();

fn global_stencils() -> &'static GlobalStencilCache {
    GLOBAL_STENCILS.get_or_init(GlobalStencilCache::new)
}

thread_local! {
    static TL_COMPILE_STATE: RefCell<(Context, ControlPlane)> =
        RefCell::new((Context::new(), ControlPlane::default()));
}

fn get_or_build_isa(
    triple_str: &str,
    features_str: &str,
    opt_level: u32,
    is_pic: bool,
    preserve_frame_pointers: bool,
) -> Result<Arc<CachedIsa>, String> {
    let key = IsaCacheKey {
        triple: triple_str.to_string(),
        features: features_str.to_string(),
        opt_level,
        is_pic,
        preserve_frame_pointers,
    };
    let map = ISA_CACHE.get_or_init(|| Mutex::new(HashMap::new()));
    if let Some(cached) = map.lock().unwrap().get(&key) {
        return Ok(cached.clone());
    }

    let triple = Triple::from_str(triple_str)
        .map_err(|e| format!("invalid target triple '{triple_str}': {e}"))?;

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
    let _ = flag_builder.set("enable_llvm_abi_extensions", "true");
    let _ = flag_builder.set("enable_multi_ret_implicit_sret", "true");
    let _ = flag_builder.set(
        "preserve_frame_pointers",
        if preserve_frame_pointers { "true" } else { "false" },
    );
    match triple.binary_format {
        target_lexicon::BinaryFormat::Macho => {
            let _ = flag_builder.set("enable_probestack", "false");
            let _ = flag_builder.set("tls_model", "macho");
        }
        target_lexicon::BinaryFormat::Elf => {
            let _ = flag_builder.set("enable_probestack", "false");
            let _ = flag_builder.set("tls_model", "elf_gd");
        }
        target_lexicon::BinaryFormat::Coff => {
            let _ = flag_builder.set("enable_probestack", "true");
            let _ = flag_builder.set("probestack_strategy", "inline");
            let _ = flag_builder.set("tls_model", "coff");
            let _ = flag_builder.set("unwind_info", "true");
        }
        _ => {
            let _ = flag_builder.set("enable_probestack", "false");
        }
    }

    let mut isa_builder = isa::lookup(triple.clone())
        .map_err(|e| format!("unsupported Cranelift target '{triple}': {e}"))?;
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
    let isa = isa_builder
        .finish(flags)
        .map_err(|e| format!("failed to finalize Cranelift ISA: {e}"))?;

    let is_macho = triple.binary_format == target_lexicon::BinaryFormat::Macho;
    let is_coff = triple.binary_format == target_lexicon::BinaryFormat::Coff;
    let is_x86_64 = triple.architecture == target_lexicon::Architecture::X86_64;

    let mut isa_hasher = Sha256::new();
    isa_hasher.update(b"ODIN_CL_ISA_V1");
    isa_hasher.write_str_len(cranelift_codegen::VERSION);
    isa_hasher.write_str_len(triple_str);
    isa_hasher.write_str_len(features_str);
    isa_hasher.write_u32_le(opt_level);
    isa_hasher.write_u32_le((is_pic as u32) | ((preserve_frame_pointers as u32) << 1));
    isa_hasher.write_str_len(isa.name());
    isa.triple().hash(&mut isa_hasher);
    isa.flags().hash(&mut isa_hasher);
    isa.isa_flags_hash_key().hash(&mut isa_hasher);
    let isa_base_hash = isa_hasher.finalize();

    let entry = Arc::new(CachedIsa {
        isa,
        isa_base_hash,
        is_macho,
        is_coff,
        is_x86_64,
    });
    map.lock().unwrap().insert(key, entry.clone());
    Ok(entry)
}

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

    let cached_isa = match get_or_build_isa(
        triple_str,
        features_str,
        opt_level,
        is_pic,
        preserve_frame_pointers,
    ) {
        Ok(c) => c,
        Err(e) => {
            unsafe { set_err(out_err, e) };
            return ptr::null_mut();
        }
    };

    let isa = cached_isa.isa.clone();
    let ptr_type = isa.pointer_type();
    let default_cc = isa.default_call_conv();
    let is_macho = cached_isa.is_macho;
    let is_coff = cached_isa.is_coff;
    let is_x86_64 = cached_isa.is_x86_64;

    let obj_builder = match ObjectBuilder::new(
        isa.clone(),
        mod_name,
        cranelift_module::default_libcall_names(),
    ) {
        Ok(b) => b,
        Err(e) => {
            unsafe { set_err(out_err, format!("failed to create ObjectBuilder: {e}")) };
            return ptr::null_mut();
        }
    };

    let isa_hash = cached_isa.isa_base_hash;
    let module = ObjectModule::new(obj_builder);

    Box::into_raw(Box::new(ClModule {
        module,
        isa,
        isa_hash,
        ptr_type,
        default_cc,
        pending_funcs: Vec::new(),
        debug_files: Vec::new(),
        debug_file_map: HashMap::new(),
        is_macho,
        is_coff,
        is_x86_64,
        tls_data_ids: HashSet::new(),
        dllexport_syms: Vec::new(),
        cache_dir: None,
        func_cache_path: None,
        cache_config_hash: 0,
        max_threads: 0,
        decl_hash: Sha256::new(),
    }))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_set_object_cache(
    mod_ptr: *mut ClModule,
    cache_dir_c: *const c_char,
    config_hash: u64,
) {
    let m = unsafe { &mut *mod_ptr };
    let dir = unsafe { cstr_to_str(cache_dir_c) };
    if dir.is_empty() {
        m.cache_dir = None;
    } else {
        m.cache_dir = Some(PathBuf::from(dir));
        m.func_cache_path = None;
        m.cache_config_hash = config_hash;
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_set_func_cache(
    mod_ptr: *mut ClModule,
    func_cache_path_c: *const c_char,
    config_hash: u64,
) {
    let m = unsafe { &mut *mod_ptr };
    let path = unsafe { cstr_to_str(func_cache_path_c) };
    if path.is_empty() {
        m.func_cache_path = None;
    } else {
        m.cache_dir = None;
        m.func_cache_path = Some(PathBuf::from(path));
        m.cache_config_hash = config_hash;
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_set_max_threads(mod_ptr: *mut ClModule, max_threads: u32) {
    let m = unsafe { &mut *mod_ptr };
    m.max_threads = max_threads as usize;
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_register_debug_file(
    mod_ptr: *mut ClModule,
    path_c: *const c_char,
) -> u32 {
    let m = unsafe { &mut *mod_ptr };
    let path = unsafe { cstr_to_str(path_c) };
    if path.is_empty() {
        return 0;
    }
    if let Some(&id) = m.debug_file_map.get(path) {
        return id;
    }
    let id = (m.debug_files.len() as u32) + 1;
    let s = path.to_string();
    m.debug_files.push(s.clone());
    m.debug_file_map.insert(s, id);
    id
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_add_dllexport(
    mod_ptr: *mut ClModule,
    name_c: *const c_char,
    is_data: bool,
) {
    let m = unsafe { &mut *mod_ptr };
    let name = unsafe { cstr_to_str(name_c) };
    if name.is_empty() {
        return;
    }
    if m.cache_dir.is_some() {
        m.decl_hash.write_u32_le(4);
        m.decl_hash.write_str_len(name);
        m.decl_hash.write_u32_le(is_data as u32);
    }
    m.dllexport_syms.push((name.to_string(), is_data));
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

struct ObjectRelocWriter {
    bytes: Vec<u8>,
    symbols: Vec<object::write::SymbolId>,
    relocs: Vec<(u64, object::write::SymbolId, i64)>,
}

impl ObjectRelocWriter {
    fn new() -> Self {
        Self {
            bytes: Vec::new(),
            symbols: Vec::new(),
            relocs: Vec::new(),
        }
    }

    fn intern_symbol(&mut self, sym: object::write::SymbolId) -> usize {
        let idx = self.symbols.len();
        self.symbols.push(sym);
        idx
    }
}

impl gimli::write::Writer for ObjectRelocWriter {
    type Endian = gimli::LittleEndian;

    fn endian(&self) -> Self::Endian {
        gimli::LittleEndian
    }

    fn len(&self) -> usize {
        self.bytes.len()
    }

    fn write(&mut self, bytes: &[u8]) -> gimli::write::Result<()> {
        self.bytes.extend_from_slice(bytes);
        Ok(())
    }

    fn write_at(&mut self, offset: usize, bytes: &[u8]) -> gimli::write::Result<()> {
        self.bytes[offset..offset + bytes.len()].copy_from_slice(bytes);
        Ok(())
    }

    fn write_address(&mut self, address: gimli::write::Address, size: u8) -> gimli::write::Result<()> {
        let offset = self.bytes.len() as u64;
        match address {
            gimli::write::Address::Constant(val) => self.write_udata(val, size),
            gimli::write::Address::Symbol { symbol, addend } => {
                let sym = self.symbols[symbol];
                self.relocs.push((offset, sym, addend));
                self.write_udata(0, size)
            }
        }
    }
}

fn emit_dwarf_debug_line(
    product: &mut cranelift_object::ObjectProduct,
    is_macho: bool,
    is_x86_64: bool,
    debug_files: &[String],
    compiled_funcs: &[CompiledFunc],
) -> Result<(), String> {
    use gimli::write::{
        Address, DebugLine, LineProgram, LineString, LineStringTable, StringTable,
    };
    use gimli::{Encoding, Format, LineEncoding};
    use object::write::{Relocation, SectionKind};
    use object::{RelocationEncoding, RelocationFlags, RelocationKind};

    let has_any_loc = compiled_funcs.iter().any(|cf| !cf.srclocs.is_empty());
    if debug_files.is_empty() || !has_any_loc {
        return Ok(());
    }

    let encoding = Encoding {
        format: Format::Dwarf32,
        version: 4,
        address_size: 8,
    };
    let line_encoding = LineEncoding {
        minimum_instruction_length: if is_x86_64 { 1 } else { 4 },
        maximum_operations_per_instruction: 1,
        default_is_stmt: true,
        line_base: -5,
        line_range: 14,
    };

    let mut program = LineProgram::new(
        encoding,
        line_encoding,
        LineString::String(b".".to_vec()),
        None,
        LineString::String(b"<unknown>".to_vec()),
        None,
    );
    let mut writer = ObjectRelocWriter::new();

    let mut dir_map: std::collections::HashMap<String, gimli::write::DirectoryId> =
        std::collections::HashMap::new();
    let mut file_ids: Vec<gimli::write::FileId> = Vec::with_capacity(debug_files.len());
    for full_path in debug_files {
        let p = Path::new(full_path);
        let dir_str = p
            .parent()
            .and_then(|d| d.to_str())
            .filter(|s| !s.is_empty())
            .unwrap_or(".");
        let file_name = p
            .file_name()
            .and_then(|f| f.to_str())
            .filter(|s| !s.is_empty())
            .unwrap_or(full_path.as_str());
        let dir_id = if let Some(&id) = dir_map.get(dir_str) {
            id
        } else {
            let id = program.add_directory(LineString::String(dir_str.as_bytes().to_vec()));
            dir_map.insert(dir_str.to_string(), id);
            id
        };
        let fid = program.add_file(LineString::String(file_name.as_bytes().to_vec()), dir_id, None);
        file_ids.push(fid);
    }

    for cf in compiled_funcs {
        if cf.srclocs.is_empty() {
            continue;
        }
        let sym = product.function_symbol(cf.func_id);
        let sym_idx = writer.intern_symbol(sym);
        program.begin_sequence(Some(Address::Symbol {
            symbol: sym_idx,
            addend: 0,
        }));
        let mut last_file = 0u32;
        let mut last_line = 0u32;
        for loc in &cf.srclocs {
            if loc.file_id == 0 || loc.file_id as usize > file_ids.len() || loc.line == 0 {
                continue;
            }
            if loc.file_id == last_file && loc.line == last_line {
                continue;
            }
            last_file = loc.file_id;
            last_line = loc.line;
            let row = program.row();
            row.address_offset = loc.start as u64;
            row.file = file_ids[(loc.file_id - 1) as usize];
            row.line = loc.line as u64;
            row.is_statement = true;
            program.generate_row();
        }
        program.end_sequence(cf.code_len as u64);
    }

    let mut debug_line = DebugLine::from(writer);
    let mut line_strings = LineStringTable::default();
    let mut strings = StringTable::default();
    program
        .write(&mut debug_line, encoding, &mut line_strings, &mut strings)
        .map_err(|e| format!("gimli debug_line write failed: {e}"))?;

    let writer = debug_line.0;
    let (seg, name) = if is_macho {
        (b"__DWARF".to_vec(), b"__debug_line".to_vec())
    } else {
        (Vec::new(), b".debug_line".to_vec())
    };
    let sec_id = product.object.add_section(seg, name, SectionKind::Debug);
    product.object.set_section_data(sec_id, writer.bytes, 1);
    for (offset, symbol, addend) in writer.relocs {
        product
            .object
            .add_relocation(
                sec_id,
                Relocation {
                    offset,
                    symbol,
                    addend,
                    flags: RelocationFlags::Generic {
                        kind: RelocationKind::Absolute,
                        encoding: RelocationEncoding::Generic,
                        size: 64,
                    },
                },
            )
            .map_err(|e| format!("debug_line relocation failed: {e}"))?;
    }
    Ok(())
}

fn compute_func_stencil_key(
    isa_hash: &[u8; 32],
    cache_config_hash: u64,
    collect_srclocs: bool,
    collect_winx64_unwind: bool,
    func: &Function,
) -> [u8; 32] {
    use std::hash::Hasher;
    let mut h = FastHash256::new();
    h.update(b"ODIN_CL_FUNC_V2");
    h.update(isa_hash);
    h.write_u64(cache_config_hash);
    h.write_u8((collect_srclocs as u8) | ((collect_winx64_unwind as u8) << 1));
    func.stencil.hash(&mut h);
    h.finalize()
}

fn effective_workers(max_threads: usize, work_items: usize) -> usize {
    if work_items <= 1 || max_threads == 1 {
        return 1;
    }
    let avail = std::thread::available_parallelism()
        .map(|n| n.get())
        .unwrap_or(1);
    let cap = if max_threads > 0 {
        avail.min(max_threads)
    } else {
        avail
    };
    cap.min(work_items).max(1)
}

fn compute_all_func_keys(
    isa_hash: &[u8; 32],
    cache_config_hash: u64,
    collect_srclocs: bool,
    collect_winx64_unwind: bool,
    pending: &[(FuncId, Function)],
    max_threads: usize,
) -> Vec<[u8; 32]> {
    let total = pending.len();
    if total == 0 {
        return Vec::new();
    }
    let mut keys = vec![[0u8; 32]; total];
    let n_workers = if total <= 8 {
        1
    } else {
        effective_workers(max_threads, total)
    };
    if n_workers <= 1 {
        for (slot, (_, func)) in keys.iter_mut().zip(pending.iter()) {
            *slot = compute_func_stencil_key(
                isa_hash,
                cache_config_hash,
                collect_srclocs,
                collect_winx64_unwind,
                func,
            );
        }
        return keys;
    }

    let chunk_size = (total + n_workers - 1) / n_workers;
    std::thread::scope(|scope| {
        for (chunk_keys, chunk_funcs) in keys.chunks_mut(chunk_size).zip(pending.chunks(chunk_size)) {
            scope.spawn(move || {
                for (slot, (_, func)) in chunk_keys.iter_mut().zip(chunk_funcs.iter()) {
                    *slot = compute_func_stencil_key(
                        isa_hash,
                        cache_config_hash,
                        collect_srclocs,
                        collect_winx64_unwind,
                        func,
                    );
                }
            });
        }
    });
    keys
}

fn compute_module_cache_key(m: &ClModule, func_keys: &[[u8; 32]]) -> [u8; 32] {
    let mut h = Sha256::new();
    h.update(b"ODIN_CL_MOD_V1");
    h.update(&m.isa_hash);
    h.write_u64_le(m.cache_config_hash);
    h.update(&m.decl_hash.finalize_clone());
    h.write_u64_le(m.debug_files.len() as u64);
    for path in &m.debug_files {
        h.write_str_len(path);
    }
    h.write_u64_le(m.pending_funcs.len() as u64);
    for ((fid, func), fkey) in m.pending_funcs.iter().zip(func_keys.iter()) {
        h.write_u32_le(fid.as_u32());
        h.update(fkey);
        h.write_u32_le(func.params.base_srcloc().bits());
        let unames = func.params.user_named_funcs();
        h.write_u32_le(unames.len() as u32);
        for (_, uname) in unames.iter() {
            h.write_u32_le(uname.namespace);
            h.write_u32_le(uname.index);
        }
    }
    h.finalize()
}

fn compile_single_function(
    isa: &Arc<dyn isa::TargetIsa>,
    ctx: &mut Context,
    ctrl_plane: &mut ControlPlane,
    func_id: FuncId,
    func: Function,
    collect_srclocs: bool,
    collect_winx64_unwind: bool,
    encode_stencil: bool,
) -> Result<(CompiledFunc, Option<Vec<u8>>), String> {
    ctx.clear();
    ctx.func = func;
    let fname = ctx.func.name.to_string();
    let res = match ctx.compile(&**isa, ctrl_plane) {
        Ok(r) => r,
        Err(e) => {
            let msg = format!("define_function({}) [{}] failed: {e:?}", func_id.as_u32(), fname);
            if std::env::var_os("ODIN_CB_DUMP_ERR").is_some() {
                eprintln!(
                    "=== FAILING CRANELIFT IR func_id={} ===\n{}",
                    func_id.as_u32(),
                    ctx.func.display()
                );
            }
            return Err(msg);
        }
    };
    let alignment = res.buffer.min_alignment as u64;
    let compiled = ctx.compiled_code().unwrap();
    let buffer = &compiled.buffer;
    let bytes = buffer.data().to_vec();
    let code_len = bytes.len() as u32;

    let mach_relocs = buffer.relocs();
    let mut relocs = Vec::with_capacity(mach_relocs.len());
    let mut cached_relocs = if encode_stencil {
        Some(Vec::with_capacity(mach_relocs.len()))
    } else {
        None
    };
    for r in mach_relocs {
        relocs.push(ModuleReloc::from_mach_reloc(r, &ctx.func, func_id));
        if let Some(ref mut cr) = cached_relocs {
            match CachedReloc::from_mach_reloc(r) {
                Some(c) => cr.push(c),
                None => cached_relocs = None,
            }
        }
    }

    let mut srclocs = Vec::new();
    let mut cached_srclocs = Vec::new();
    if collect_srclocs {
        let base_srcloc = ctx.func.params.base_srcloc();
        for sl in buffer.get_srclocs_sorted() {
            let abs = if sl.loc.is_rel() {
                sl.loc.relocate(base_srcloc)
            } else {
                sl.loc.as_abs()
            };
            let bits = abs.bits();
            if abs.is_default() || bits == 0 {
                continue;
            }
            let file_id = bits >> 20;
            let line = bits & 0xFFFFF;
            if file_id == 0 || line == 0 {
                continue;
            }
            srclocs.push(CompiledSrcLoc {
                start: sl.start,
                file_id,
                line,
            });
            if encode_stencil {
                cached_srclocs.push(CachedSrcLoc {
                    start: sl.start,
                    rel_bits: rel_srcloc_bits(base_srcloc, abs),
                });
            }
        }
    }

    let winx64_unwind = if collect_winx64_unwind {
        match compiled.create_unwind_info(&**isa) {
            Ok(Some(cranelift_codegen::isa::unwind::UnwindInfo::WindowsX64(info))) => {
                let mut ubytes = vec![0u8; info.emit_size()];
                info.emit(&mut ubytes);
                Some(ubytes)
            }
            _ => None,
        }
    } else {
        None
    };

    let blob = cached_relocs.map(|cr| {
        encode_func_stencil(
            alignment,
            &bytes,
            &cr,
            &cached_srclocs,
            winx64_unwind.as_deref(),
        )
    });

    ctx.clear();
    Ok((
        CompiledFunc {
            func_id,
            alignment,
            bytes,
            relocs,
            code_len,
            srclocs,
            winx64_unwind,
        },
        blob,
    ))
}

fn compile_pending_functions(
    isa: &Arc<dyn isa::TargetIsa>,
    pending: Vec<(FuncId, Function)>,
    collect_srclocs: bool,
    collect_winx64_unwind: bool,
    max_threads: usize,
) -> Result<Vec<CompiledFunc>, String> {
    let total = pending.len();
    if total == 0 {
        return Ok(Vec::new());
    }

    let n_workers = if total <= 4 {
        1
    } else {
        effective_workers(max_threads, total)
    };
    if n_workers <= 1 {
        return TL_COMPILE_STATE.with(|cell| {
            let mut state = cell.borrow_mut();
            let (ctx, ctrl_plane) = &mut *state;
            let mut out = Vec::with_capacity(total);
            for (fid, func) in pending {
                let (cf, _) = compile_single_function(
                    isa,
                    ctx,
                    ctrl_plane,
                    fid,
                    func,
                    collect_srclocs,
                    collect_winx64_unwind,
                    false,
                )?;
                out.push(cf);
            }
            Ok(out)
        });
    }

    let slots: Vec<Mutex<Option<(FuncId, Function)>>> = pending
        .into_iter()
        .map(|item| Mutex::new(Some(item)))
        .collect();
    let results: Vec<Mutex<Option<CompiledFunc>>> = (0..total).map(|_| Mutex::new(None)).collect();
    let next_idx = AtomicUsize::new(0);
    let failed = AtomicBool::new(false);
    let first_err: Mutex<Option<String>> = Mutex::new(None);
    const BATCH: usize = 4;

    std::thread::scope(|scope| {
        for _ in 0..n_workers {
            let _ = std::thread::Builder::new()
                .stack_size(8 * 1024 * 1024)
                .spawn_scoped(scope, || {
                    let mut ctx = Context::new();
                    let mut ctrl_plane = ControlPlane::default();
                    loop {
                        if failed.load(Ordering::Relaxed) {
                            break;
                        }
                        let start = next_idx.fetch_add(BATCH, Ordering::Relaxed);
                        if start >= total {
                            break;
                        }
                        let end = (start + BATCH).min(total);
                        for i in start..end {
                            if failed.load(Ordering::Relaxed) {
                                break;
                            }
                            let item = slots[i].lock().unwrap().take();
                            let Some((fid, func)) = item else { continue };
                            let r = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                                compile_single_function(
                                    isa,
                                    &mut ctx,
                                    &mut ctrl_plane,
                                    fid,
                                    func,
                                    collect_srclocs,
                                    collect_winx64_unwind,
                                    false,
                                )
                            }));
                            match r {
                                Ok(Ok((cf, _))) => {
                                    *results[i].lock().unwrap() = Some(cf);
                                }
                                Ok(Err(e)) => {
                                    failed.store(true, Ordering::Relaxed);
                                    let mut g = first_err.lock().unwrap();
                                    if g.is_none() {
                                        *g = Some(e);
                                    }
                                    break;
                                }
                                Err(p) => {
                                    failed.store(true, Ordering::Relaxed);
                                    let mut g = first_err.lock().unwrap();
                                    if g.is_none() {
                                        *g = Some(format!(
                                            "cranelift panic in parallel compile({}): {}",
                                            fid.as_u32(),
                                            panic_payload_to_string(p)
                                        ));
                                    }
                                    break;
                                }
                            }
                        }
                    }
                });
        }
    });

    if let Some(err) = first_err.into_inner().unwrap() {
        return Err(err);
    }
    let mut out = Vec::with_capacity(total);
    for slot in results {
        out.push(slot.into_inner().unwrap().expect("missing compiled function"));
    }
    Ok(out)
}

fn compile_pending_functions_cached(
    isa: &Arc<dyn isa::TargetIsa>,
    func_cache_path: &Path,
    pending: Vec<(FuncId, Function)>,
    func_keys: &[[u8; 32]],
    collect_srclocs: bool,
    collect_winx64_unwind: bool,
    max_threads: usize,
) -> Result<(Vec<CompiledFunc>, u64, u64), String> {
    let total = pending.len();
    if total == 0 {
        return Ok((Vec::new(), 0, 0));
    }

    let old_cache = FuncCacheReader::load_path(func_cache_path);
    let mem_cache = global_stencils();

    let mut pending_opts: Vec<Option<(FuncId, Function)>> =
        pending.into_iter().map(Some).collect();
    let mut results: Vec<Option<CompiledFunc>> = (0..total).map(|_| None).collect();
    let mut reused_ranges: Vec<Option<(usize, usize)>> = vec![None; total];
    let mut mem_blobs: Vec<Option<Arc<Vec<u8>>>> = vec![None; total];
    let mut compile_indices: Vec<usize> = Vec::new();
    let mut miss_leaders: HashMap<[u8; 32], usize> = HashMap::new();
    let mut dup_of: Vec<Option<usize>> = vec![None; total];

    let mut reused_count: u64 = 0;

    // Pass 1: Replay hits from old_cache or process-wide mem_cache, and deduplicate misses by func_key.
    for i in 0..total {
        let key = &func_keys[i];
        if let Some(ref reader) = old_cache {
            if let Some((off, len)) = reader.get_range(key) {
                let (fid, func) = pending_opts[i].as_ref().unwrap();
                if let Some(cf) = decode_and_replay_func_stencil(
                    reader.slice(off, len),
                    *fid,
                    func,
                    collect_srclocs,
                    collect_winx64_unwind,
                ) {
                    results[i] = Some(cf);
                    reused_ranges[i] = Some((off, len));
                    pending_opts[i] = None;
                    reused_count += 1;
                    continue;
                }
            }
        }
        if let Some(arc_blob) = mem_cache.get(key) {
            let (fid, func) = pending_opts[i].as_ref().unwrap();
            if let Some(cf) = decode_and_replay_func_stencil(
                arc_blob.as_slice(),
                *fid,
                func,
                collect_srclocs,
                collect_winx64_unwind,
            ) {
                results[i] = Some(cf);
                mem_blobs[i] = Some(arc_blob);
                pending_opts[i] = None;
                reused_count += 1;
                continue;
            }
        }
        if let Some(&leader) = miss_leaders.get(key) {
            dup_of[i] = Some(leader);
        } else {
            miss_leaders.insert(*key, i);
            compile_indices.push(i);
        }
    }

    // Pass 2: Compile unique cache misses (re-checking mem_cache in case a sibling worker just compiled it).
    let n_compile = compile_indices.len();
    let mut new_blobs: Vec<Option<Arc<Vec<u8>>>> = vec![None; total];
    let mut compiled_count: u64 = 0;

    if n_compile > 0 {
        let n_workers = if n_compile <= 4 {
            1
        } else {
            effective_workers(max_threads, n_compile)
        };
        if n_workers <= 1 {
            TL_COMPILE_STATE.with(|cell| -> Result<(), String> {
                let mut state = cell.borrow_mut();
                let (ctx, ctrl_plane) = &mut *state;
                for &idx in &compile_indices {
                    let key = func_keys[idx];
                    if let Some(arc_blob) = mem_cache.get(&key) {
                        let (fid, func) = pending_opts[idx].as_ref().unwrap();
                        if let Some(cf) = decode_and_replay_func_stencil(
                            arc_blob.as_slice(),
                            *fid,
                            func,
                            collect_srclocs,
                            collect_winx64_unwind,
                        ) {
                            results[idx] = Some(cf);
                            new_blobs[idx] = Some(arc_blob);
                            pending_opts[idx] = None;
                            reused_count += 1;
                            continue;
                        }
                    }
                    let (fid, func) = pending_opts[idx].take().unwrap();
                    let (cf, blob) = compile_single_function(
                        isa,
                        ctx,
                        ctrl_plane,
                        fid,
                        func,
                        collect_srclocs,
                        collect_winx64_unwind,
                        true,
                    )?;
                    results[idx] = Some(cf);
                    if let Some(b) = blob {
                        let arc_b = Arc::new(b);
                        mem_cache.insert(key, arc_b.clone());
                        new_blobs[idx] = Some(arc_b);
                    }
                    compiled_count += 1;
                }
                Ok(())
            })?;
        } else {
            let work_slots: Vec<Mutex<Option<(usize, FuncId, Function)>>> = compile_indices
                .iter()
                .map(|&idx| {
                    let (fid, func) = pending_opts[idx].take().unwrap();
                    Mutex::new(Some((idx, fid, func)))
                })
                .collect();
            let work_results: Vec<Mutex<Option<(usize, CompiledFunc, Option<Arc<Vec<u8>>>, bool)>>> =
                (0..n_compile).map(|_| Mutex::new(None)).collect();
            let next_idx = AtomicUsize::new(0);
            let failed = AtomicBool::new(false);
            let first_err: Mutex<Option<String>> = Mutex::new(None);
            const BATCH: usize = 4;

            std::thread::scope(|scope| {
                for _ in 0..n_workers {
                    let _ = std::thread::Builder::new()
                        .stack_size(8 * 1024 * 1024)
                        .spawn_scoped(scope, || {
                            let mut ctx = Context::new();
                            let mut ctrl_plane = ControlPlane::default();
                            loop {
                                if failed.load(Ordering::Relaxed) {
                                    break;
                                }
                                let start = next_idx.fetch_add(BATCH, Ordering::Relaxed);
                                if start >= n_compile {
                                    break;
                                }
                                let end = (start + BATCH).min(n_compile);
                                for wi in start..end {
                                    if failed.load(Ordering::Relaxed) {
                                        break;
                                    }
                                    let item = work_slots[wi].lock().unwrap().take();
                                    let Some((idx, fid, func)) = item else { continue };
                                    let key = func_keys[idx];
                                    if let Some(arc_blob) = mem_cache.get(&key) {
                                        if let Some(cf) = decode_and_replay_func_stencil(
                                            arc_blob.as_slice(),
                                            fid,
                                            &func,
                                            collect_srclocs,
                                            collect_winx64_unwind,
                                        ) {
                                            *work_results[wi].lock().unwrap() =
                                                Some((idx, cf, Some(arc_blob), true));
                                            continue;
                                        }
                                    }
                                    let r = std::panic::catch_unwind(std::panic::AssertUnwindSafe(
                                        || {
                                            compile_single_function(
                                                isa,
                                                &mut ctx,
                                                &mut ctrl_plane,
                                                fid,
                                                func,
                                                collect_srclocs,
                                                collect_winx64_unwind,
                                                true,
                                            )
                                        },
                                    ));
                                    match r {
                                        Ok(Ok((cf, blob))) => {
                                            let arc_opt = blob.map(|b| {
                                                let arc_b = Arc::new(b);
                                                mem_cache.insert(key, arc_b.clone());
                                                arc_b
                                            });
                                            *work_results[wi].lock().unwrap() =
                                                Some((idx, cf, arc_opt, false));
                                        }
                                        Ok(Err(e)) => {
                                            failed.store(true, Ordering::Relaxed);
                                            let mut g = first_err.lock().unwrap();
                                            if g.is_none() {
                                                *g = Some(e);
                                            }
                                            break;
                                        }
                                        Err(p) => {
                                            failed.store(true, Ordering::Relaxed);
                                            let mut g = first_err.lock().unwrap();
                                            if g.is_none() {
                                                *g = Some(format!(
                                                    "cranelift panic in parallel compile({}): {}",
                                                    fid.as_u32(),
                                                    panic_payload_to_string(p)
                                                ));
                                            }
                                            break;
                                        }
                                    }
                                }
                            }
                        });
                }
            });

            if let Some(err) = first_err.into_inner().unwrap() {
                return Err(err);
            }
            for slot in work_results {
                let (idx, cf, blob, was_reused) =
                    slot.into_inner().unwrap().expect("missing compiled function");
                results[idx] = Some(cf);
                new_blobs[idx] = blob;
                if was_reused {
                    reused_count += 1;
                } else {
                    compiled_count += 1;
                }
            }
        }
    }

    // Pass 3: Replay duplicate misses from their compiled leaders.
    let mut fallback_ctx: Option<(Context, ControlPlane)> = None;
    for i in 0..total {
        let Some(leader) = dup_of[i] else { continue };
        let (fid, func) = pending_opts[i].take().unwrap();
        if let Some(ref blob) = new_blobs[leader] {
            if let Some(cf) = decode_and_replay_func_stencil(
                blob.as_slice(),
                fid,
                &func,
                collect_srclocs,
                collect_winx64_unwind,
            ) {
                results[i] = Some(cf);
                reused_count += 1;
                continue;
            }
        }
        let (ctx, ctrl_plane) =
            fallback_ctx.get_or_insert_with(|| (Context::new(), ControlPlane::default()));
        let (cf, _) = compile_single_function(
            isa,
            ctx,
            ctrl_plane,
            fid,
            func,
            collect_srclocs,
            collect_winx64_unwind,
            false,
        )?;
        results[i] = Some(cf);
        compiled_count += 1;
    }

    // Pass 4: Persist deduplicated active stencils to funcs.clcache when anything changed.
    let mut seen: HashSet<[u8; 32]> = HashSet::with_capacity(total);
    let mut entries: Vec<([u8; 32], &[u8])> = Vec::with_capacity(total);
    let mut used_mem_cache = false;
    for i in 0..total {
        let key = func_keys[i];
        if !seen.insert(key) {
            continue;
        }
        if let Some((off, len)) = reused_ranges[i] {
            if let Some(ref reader) = old_cache {
                entries.push((key, reader.slice(off, len)));
            }
        } else if let Some(ref blob) = mem_blobs[i] {
            used_mem_cache = true;
            entries.push((key, blob.as_slice()));
        } else if let Some(ref blob) = new_blobs[i] {
            used_mem_cache = true;
            entries.push((key, blob.as_slice()));
        }
    }

    let need_write = compiled_count > 0
        || used_mem_cache
        || old_cache.is_none()
        || old_cache.as_ref().is_some_and(|r| r.len() != entries.len());
    if need_write {
        write_func_cache_path(func_cache_path, &entries);
    }

    let out = results
        .into_iter()
        .map(|slot| slot.expect("missing compiled function"))
        .collect();
    Ok((out, reused_count, compiled_count))
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_module_finish_to_file(
    mod_ptr: *mut ClModule,
    obj_path_c: *const c_char,
    out_stats: *mut ClCacheStats,
    out_err: *mut *mut c_char,
) -> bool {
    if mod_ptr.is_null() {
        return false;
    }
    let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let mut m = unsafe { Box::from_raw(mod_ptr) };
        let obj_path = unsafe { cstr_to_str(obj_path_c) };
        let obj_p = Path::new(obj_path);

        let total_funcs = m.pending_funcs.len() as u64;
        let collect_srclocs = !m.debug_files.is_empty() && !m.is_coff;
        let collect_winx64_unwind = m.is_coff && m.is_x86_64;

        let mut module_key: Option<[u8; 32]> = None;
        let mut func_keys: Vec<[u8; 32]> = Vec::new();
        let effective_func_cache: Option<PathBuf> = if let Some(ref p) = m.func_cache_path {
            Some(p.clone())
        } else if let Some(ref dir) = m.cache_dir {
            Some(dir.join("funcs.clcache"))
        } else {
            None
        };

        if let Some(ref cache_dir) = m.cache_dir {
            func_keys = compute_all_func_keys(
                &m.isa_hash,
                m.cache_config_hash,
                collect_srclocs,
                collect_winx64_unwind,
                &m.pending_funcs,
                m.max_threads,
            );
            let mkey = compute_module_cache_key(&m, &func_keys);
            if try_restore_module_cache(cache_dir, &mkey, obj_p) {
                return Ok::<ClCacheStats, String>(ClCacheStats {
                    total_funcs,
                    reused_funcs: total_funcs,
                    compiled_funcs: 0,
                    module_hit: true,
                });
            }
            module_key = Some(mkey);
        } else if m.func_cache_path.is_some() {
            func_keys = compute_all_func_keys(
                &m.isa_hash,
                m.cache_config_hash,
                collect_srclocs,
                collect_winx64_unwind,
                &m.pending_funcs,
                m.max_threads,
            );
        }

        let pending = std::mem::take(&mut m.pending_funcs);
        let (compiled, reused_funcs, compiled_funcs) = if let Some(ref fc_path) = effective_func_cache {
            compile_pending_functions_cached(
                &m.isa,
                fc_path,
                pending,
                &func_keys,
                collect_srclocs,
                collect_winx64_unwind,
                m.max_threads,
            )?
        } else {
            let compiled = compile_pending_functions(
                &m.isa,
                pending,
                collect_srclocs,
                collect_winx64_unwind,
                m.max_threads,
            )?;
            (compiled, 0, total_funcs)
        };

        for cf in &compiled {
            m.module
                .define_function_bytes(cf.func_id, cf.alignment, &cf.bytes, &cf.relocs)
                .map_err(|e| format!("define_function_bytes({}) failed: {e}", cf.func_id.as_u32()))?;
        }

        let mut product = m.module.finish();
        if collect_srclocs {
            emit_dwarf_debug_line(&mut product, m.is_macho, m.is_x86_64, &m.debug_files, &compiled)?;
        }
        if collect_winx64_unwind {
            let has_any_unwind = compiled.iter().any(|cf| cf.winx64_unwind.is_some());
            if has_any_unwind {
                let xdata_sec = product.object.add_section(
                    Vec::new(),
                    b".xdata".to_vec(),
                    object::write::SectionKind::ReadOnlyData,
                );
                let pdata_sec = product.object.add_section(
                    Vec::new(),
                    b".pdata".to_vec(),
                    object::write::SectionKind::ReadOnlyData,
                );
                let xdata_sym = product.object.section_symbol(xdata_sec);
                let reloc_flags = object::RelocationFlags::Generic {
                    kind: object::RelocationKind::ImageOffset,
                    encoding: object::RelocationEncoding::Generic,
                    size: 32,
                };
                for cf in &compiled {
                    let Some(ref ubytes) = cf.winx64_unwind else { continue };
                    let func_sym = product.function_symbol(cf.func_id);
                    let xdata_off = product.object.append_section_data(xdata_sec, ubytes, 4);
                    let pdata_off = product.object.append_section_data(pdata_sec, &[0u8; 12], 4);
                    product
                        .object
                        .add_relocation(
                            pdata_sec,
                            object::write::Relocation {
                                offset: pdata_off,
                                symbol: func_sym,
                                addend: 0,
                                flags: reloc_flags,
                            },
                        )
                        .map_err(|e| format!("pdata begin reloc failed: {e}"))?;
                    product
                        .object
                        .add_relocation(
                            pdata_sec,
                            object::write::Relocation {
                                offset: pdata_off + 4,
                                symbol: func_sym,
                                addend: cf.code_len as i64,
                                flags: reloc_flags,
                            },
                        )
                        .map_err(|e| format!("pdata end reloc failed: {e}"))?;
                    product
                        .object
                        .add_relocation(
                            pdata_sec,
                            object::write::Relocation {
                                offset: pdata_off + 8,
                                symbol: xdata_sym,
                                addend: xdata_off as i64,
                                flags: reloc_flags,
                            },
                        )
                        .map_err(|e| format!("pdata unwind reloc failed: {e}"))?;
                }
            }
        }
        if m.is_coff && !m.dllexport_syms.is_empty() {
            let mut directives = String::new();
            for (sym, is_data) in &m.dllexport_syms {
                directives.push_str(" /EXPORT:");
                directives.push_str(sym);
                if *is_data {
                    directives.push_str(",DATA");
                }
            }
            let drectve = product.object.add_section(
                Vec::new(),
                b".drectve".to_vec(),
                object::write::SectionKind::Linker,
            );
            product
                .object
                .append_section_data(drectve, directives.as_bytes(), 1);
        }
        let bytes = product
            .emit()
            .map_err(|e| format!("failed to emit object file: {e}"))?;
        if m.func_cache_path.is_some() {
            write_file_atomic(obj_p, &bytes)?;
        } else {
            fs::write(obj_p, &bytes)
                .map_err(|e| format!("failed to write object file '{obj_path}': {e}"))?;
        }

        if let (Some(cache_dir), Some(mkey)) = (&m.cache_dir, &module_key) {
            write_module_cache(cache_dir, mkey, &bytes);
        }
        Ok::<ClCacheStats, String>(ClCacheStats {
            total_funcs,
            reused_funcs,
            compiled_funcs,
            module_hit: false,
        })
    }));
    match res {
        Ok(Ok(stats)) => {
            if !out_stats.is_null() {
                unsafe { *out_stats = stats };
            }
            true
        }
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
        Ok(id) => {
            if m.cache_dir.is_some() {
                m.decl_hash.write_u32_le(1);
                m.decl_hash.write_u32_le(id.as_u32());
                m.decl_hash.write_str_len(name);
                m.decl_hash.write_u32_le(linkage);
                s.sig.hash(&mut m.decl_hash);
            }
            id.as_u32()
        }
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
        Ok(id) => {
            if tls {
                m.tls_data_ids.insert(id.as_u32());
            }
            if m.cache_dir.is_some() {
                m.decl_hash.write_u32_le(2);
                m.decl_hash.write_u32_le(id.as_u32());
                m.decl_hash.write_str_len(name);
                m.decl_hash.write_u32_le(linkage);
                m.decl_hash.write_u32_le((writable as u32) | ((tls as u32) << 1));
            }
            id.as_u32()
        }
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
            if m.is_coff && m.tls_data_ids.contains(&data_id) {
                // COFF has no UninitializedTls (.tbss) section; emit explicit zero bytes into .tls$.
                desc.define(vec![0u8; len].into_boxed_slice());
            } else {
                desc.define_zeroinit(len);
            }
        } else if len > 0 {
            let slice = unsafe { slice::from_raw_parts(bytes, len) };
            desc.define(slice.to_vec().into_boxed_slice());
        } else {
            desc.define(Box::new([]));
        }
        let custom_section = if !custom_section_c.is_null() {
            let sec = unsafe { cstr_to_str(custom_section_c) };
            if !sec.is_empty() { Some(sec) } else { None }
        } else {
            None
        };
        if m.cache_dir.is_some() {
            m.decl_hash.write_u32_le(3);
            m.decl_hash.write_u32_le(data_id);
            m.decl_hash.write_u64_le(len as u64);
            m.decl_hash.write_u32_le(zero_init as u32);
            m.decl_hash.write_u64_le(align);
            if let Some(sec) = custom_section {
                m.decl_hash.write_u32_le(1);
                m.decl_hash.write_str_len(sec);
            } else {
                m.decl_hash.write_u32_le(0);
            }
            if !zero_init && len > 0 {
                let slice = unsafe { slice::from_raw_parts(bytes, len) };
                m.decl_hash.update(slice);
            }
            if !relocs.is_null() && reloc_count > 0 {
                let rslice = unsafe { slice::from_raw_parts(relocs, reloc_count) };
                m.decl_hash.write_u64_le(rslice.len() as u64);
                for r in rslice {
                    m.decl_hash.write_u32_le(r.offset);
                    m.decl_hash.write_u32_le(r.kind);
                    m.decl_hash.write_u32_le(r.target);
                    m.decl_hash.write_u64_le(r.addend as u64);
                }
            } else {
                m.decl_hash.write_u64_le(0);
            }
        }
        if align > 0 {
            desc.set_align(align);
        }
        if let Some(sec) = custom_section {
            desc.set_custom_section(sec);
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
        let f = unsafe { Box::from_raw(func_ptr) };
        m.pending_funcs.push((FuncId::from_u32(func_id), f.func));
        Ok::<(), String>(())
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

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_builder_set_srcloc(b: *mut ClBuilder, file_id: u32, line: u32) {
    if file_id == 0 || line == 0 {
        return;
    }
    let packed = (file_id << 20) | (line & 0xFFFFF);
    unsafe { (*b).as_mut() }.set_srcloc(SourceLoc::new(packed));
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

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_get_frame_pointer(b: *mut ClBuilder, ty: u32) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .get_frame_pointer(cl_ty)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_get_stack_pointer(b: *mut ClBuilder, ty: u32) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .get_stack_pointer(cl_ty)
        .as_u32()
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn cl_get_return_address(b: *mut ClBuilder, ty: u32) -> u32 {
    let cl_ty = map_type(ty).unwrap();
    unsafe { (*b).as_mut() }
        .ins()
        .get_return_address(cl_ty)
        .as_u32()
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
