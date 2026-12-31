use std::collections::HashMap;
use std::fs::{self, File};
use std::hash::Hasher;
use std::io::{self, Read, Write};
use std::path::Path;
use std::sync::atomic::{AtomicUsize, Ordering};

use cranelift_codegen::binemit::Reloc;
use cranelift_codegen::ir::{
    ExternalName, Function, KnownSymbol, LibCall, RelSourceLoc, SourceLoc,
    UserExternalNameRef,
};
use cranelift_codegen::{MachReloc, RelocTarget};
use cranelift_module::{FuncId, ModuleReloc, ModuleRelocTarget};

use crate::{CompiledFunc, CompiledSrcLoc};

const MODULE_CACHE_MAGIC: &[u8; 8] = b"ODCLMOD1";
const FUNC_CACHE_MAGIC: &[u8; 8] = b"ODCLFNC1";
const MODULE_HEADER_LEN: usize = 8 + 32 + 8;
const FUNC_HEADER_LEN: usize = 8 + 4 + 4;
const FUNC_INDEX_ENTRY_LEN: usize = 32 + 8 + 4;

/* -------------------------------------------------------------------------- */
/* Pure-Rust SHA-256 (FIPS 180-4)                                             */
/* -------------------------------------------------------------------------- */

const SHA256_K: [u32; 64] = [
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
];

#[derive(Clone)]
pub struct Sha256 {
    state: [u32; 8],
    buf: [u8; 64],
    buf_len: usize,
    total_len: u64,
}

impl Sha256 {
    pub fn new() -> Self {
        Self {
            state: [
                0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
            ],
            buf: [0u8; 64],
            buf_len: 0,
            total_len: 0,
        }
    }

    #[inline]
    fn compress(state: &mut [u32; 8], block: &[u8; 64]) {
        let mut w = [0u32; 64];
        for i in 0..16 {
            let j = i * 4;
            w[i] = u32::from_be_bytes([block[j], block[j + 1], block[j + 2], block[j + 3]]);
        }
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16]
                .wrapping_add(s0)
                .wrapping_add(w[i - 7])
                .wrapping_add(s1);
        }

        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut h] = *state;
        for i in 0..64 {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ ((!e) & g);
            let t1 = h
                .wrapping_add(s1)
                .wrapping_add(ch)
                .wrapping_add(SHA256_K[i])
                .wrapping_add(w[i]);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let t2 = s0.wrapping_add(maj);

            h = g;
            g = f;
            f = e;
            e = d.wrapping_add(t1);
            d = c;
            c = b;
            b = a;
            a = t1.wrapping_add(t2);
        }

        state[0] = state[0].wrapping_add(a);
        state[1] = state[1].wrapping_add(b);
        state[2] = state[2].wrapping_add(c);
        state[3] = state[3].wrapping_add(d);
        state[4] = state[4].wrapping_add(e);
        state[5] = state[5].wrapping_add(f);
        state[6] = state[6].wrapping_add(g);
        state[7] = state[7].wrapping_add(h);
    }

    pub fn update(&mut self, mut data: &[u8]) {
        self.total_len = self.total_len.wrapping_add(data.len() as u64);
        if self.buf_len > 0 {
            let need = 64 - self.buf_len;
            if data.len() < need {
                self.buf[self.buf_len..self.buf_len + data.len()].copy_from_slice(data);
                self.buf_len += data.len();
                return;
            }
            self.buf[self.buf_len..64].copy_from_slice(&data[..need]);
            let block = self.buf;
            Self::compress(&mut self.state, &block);
            self.buf_len = 0;
            data = &data[need..];
        }
        while data.len() >= 64 {
            let block: &[u8; 64] = data[..64].try_into().unwrap();
            Self::compress(&mut self.state, block);
            data = &data[64..];
        }
        if !data.is_empty() {
            self.buf[..data.len()].copy_from_slice(data);
            self.buf_len = data.len();
        }
    }

    pub fn write_u32_le(&mut self, v: u32) {
        self.update(&v.to_le_bytes());
    }

    pub fn write_u64_le(&mut self, v: u64) {
        self.update(&v.to_le_bytes());
    }

    pub fn write_str_len(&mut self, s: &str) {
        self.write_u64_le(s.len() as u64);
        self.update(s.as_bytes());
    }

    pub fn finalize(mut self) -> [u8; 32] {
        let bit_len = self.total_len.wrapping_mul(8);
        self.buf[self.buf_len] = 0x80;
        self.buf_len += 1;
        if self.buf_len > 56 {
            self.buf[self.buf_len..64].fill(0);
            let block = self.buf;
            Self::compress(&mut self.state, &block);
            self.buf_len = 0;
        }
        self.buf[self.buf_len..56].fill(0);
        self.buf[56..64].copy_from_slice(&bit_len.to_be_bytes());
        let block = self.buf;
        Self::compress(&mut self.state, &block);

        let mut out = [0u8; 32];
        for (i, &word) in self.state.iter().enumerate() {
            out[i * 4..i * 4 + 4].copy_from_slice(&word.to_be_bytes());
        }
        out
    }

    pub fn finalize_clone(&self) -> [u8; 32] {
        self.clone().finalize()
    }
}

impl Hasher for Sha256 {
    fn write(&mut self, bytes: &[u8]) {
        self.update(bytes);
    }

    fn finish(&self) -> u64 {
        let d = self.finalize_clone();
        u64::from_le_bytes([d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]])
    }
}

fn fast_checksum64(data: &[u8]) -> u64 {
    let mut h: u64 = 0xcbf29ce484222325 ^ (data.len() as u64);
    let mut chunks = data.chunks_exact(8);
    for c in &mut chunks {
        let w = u64::from_le_bytes(c.try_into().unwrap());
        h ^= w;
        h = h.wrapping_mul(0x9e3779b97f4a7c15).rotate_left(27);
    }
    for &b in chunks.remainder() {
        h ^= b as u64;
        h = h.wrapping_mul(0x100000001b3);
    }
    h ^= h >> 33;
    h = h.wrapping_mul(0xff51afd7ed558ccd);
    h ^= h >> 33;
    h = h.wrapping_mul(0xc4ceb9fe1a85ec53);
    h ^ (h >> 33)
}

/* -------------------------------------------------------------------------- */
/* Fast 256-bit Non-Cryptographic Hasher for CLIF Stencil Keys                */
/* -------------------------------------------------------------------------- */

#[derive(Clone)]
pub struct FastHash256 {
    s: [u64; 4],
    total_len: u64,
}

impl FastHash256 {
    #[inline]
    pub fn new() -> Self {
        Self {
            s: [
                0x243f6a8885a308d3,
                0x13198a2e03707344,
                0xa4093822299f31d0,
                0x082efa98ec4e6c89,
            ],
            total_len: 0,
        }
    }

    #[inline(always)]
    fn mix_word(&mut self, w: u64) {
        let a = (self.s[0] ^ w).wrapping_mul(0x9e3779b97f4a7c15);
        let b = self.s[1].wrapping_add(w).wrapping_mul(0xbf58476d1ce4e5b9);
        let c = (self.s[2] ^ a.rotate_left(27)).wrapping_mul(0x94d049bb133111eb);
        let d = (self.s[3].wrapping_add(b.rotate_right(31))).wrapping_mul(0xff51afd7ed558ccd);
        self.s[0] = a ^ d.rotate_left(17);
        self.s[1] = b ^ a.rotate_right(23);
        self.s[2] = c ^ b.rotate_left(29);
        self.s[3] = d ^ c.rotate_right(19);
    }

    #[inline]
    pub fn update(&mut self, bytes: &[u8]) {
        self.total_len = self.total_len.wrapping_add(bytes.len() as u64);
        let mut chunks = bytes.chunks_exact(8);
        for c in &mut chunks {
            self.mix_word(u64::from_le_bytes(c.try_into().unwrap()));
        }
        let rem = chunks.remainder();
        if !rem.is_empty() {
            let mut tail = 0u64;
            for (i, &b) in rem.iter().enumerate() {
                tail |= (b as u64) << (i * 8);
            }
            tail ^= (rem.len() as u64) << 56;
            self.mix_word(tail);
        }
    }

    #[inline]
    pub fn finalize(mut self) -> [u8; 32] {
        let len = self.total_len;
        self.mix_word(len ^ 0x517cc1b727220a95);
        self.mix_word(len.rotate_left(32) ^ 0x2545f4914f6cdd1d);
        let mut out = [0u8; 32];
        for (i, &lane) in self.s.iter().enumerate() {
            let mut x = lane;
            x ^= x >> 30;
            x = x.wrapping_mul(0xbf58476d1ce4e5b9);
            x ^= x >> 27;
            x = x.wrapping_mul(0x94d049bb133111eb);
            x ^= x >> 31;
            out[i * 8..i * 8 + 8].copy_from_slice(&x.to_le_bytes());
        }
        out
    }
}

impl Hasher for FastHash256 {
    #[inline]
    fn write(&mut self, bytes: &[u8]) {
        self.update(bytes);
    }

    #[inline]
    fn write_u8(&mut self, i: u8) {
        self.total_len = self.total_len.wrapping_add(1);
        self.mix_word((i as u64) | (1u64 << 56));
    }

    #[inline]
    fn write_u16(&mut self, i: u16) {
        self.total_len = self.total_len.wrapping_add(2);
        self.mix_word((i as u64) | (2u64 << 56));
    }

    #[inline]
    fn write_u32(&mut self, i: u32) {
        self.total_len = self.total_len.wrapping_add(4);
        self.mix_word((i as u64) | (4u64 << 56));
    }

    #[inline]
    fn write_u64(&mut self, i: u64) {
        self.total_len = self.total_len.wrapping_add(8);
        self.mix_word(i);
    }

    #[inline]
    fn write_usize(&mut self, i: usize) {
        self.total_len = self.total_len.wrapping_add(8);
        self.mix_word(i as u64);
    }

    fn finish(&self) -> u64 {
        let d = self.clone().finalize();
        u64::from_le_bytes([d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]])
    }
}

/* -------------------------------------------------------------------------- */
/* Exhaustive Relocation & Symbol Codecs                                      */
/* -------------------------------------------------------------------------- */

fn reloc_to_u8(r: Reloc) -> u8 {
    match r {
        Reloc::Abs4 => 0,
        Reloc::Abs8 => 1,
        Reloc::X86PCRel4 => 2,
        Reloc::X86CallPCRel4 => 3,
        Reloc::X86CallPLTRel4 => 4,
        Reloc::X86GOTPCRel4 => 5,
        Reloc::X86SecRel => 6,
        Reloc::Arm32Call => 7,
        Reloc::Arm64Call => 8,
        Reloc::S390xPCRel32Dbl => 9,
        Reloc::S390xPLTRel32Dbl => 10,
        Reloc::ElfX86_64TlsGd => 11,
        Reloc::MachOX86_64Tlv => 12,
        Reloc::MachOAarch64TlsAdrPage21 => 13,
        Reloc::MachOAarch64TlsAdrPageOff12 => 14,
        Reloc::Aarch64TlsDescAdrPage21 => 15,
        Reloc::Aarch64TlsDescLd64Lo12 => 16,
        Reloc::Aarch64TlsDescAddLo12 => 17,
        Reloc::Aarch64TlsDescCall => 18,
        Reloc::Aarch64AdrGotPage21 => 19,
        Reloc::Aarch64AdrPrelPgHi21 => 20,
        Reloc::Aarch64AddAbsLo12Nc => 21,
        Reloc::Aarch64Ld64GotLo12Nc => 22,
        Reloc::RiscvCallPlt => 23,
        Reloc::RiscvTlsGdHi20 => 24,
        Reloc::RiscvPCRelLo12I => 25,
        Reloc::RiscvGotHi20 => 26,
        Reloc::RiscvPCRelHi20 => 27,
        Reloc::S390xTlsGd64 => 28,
        Reloc::S390xTlsGdCall => 29,
        Reloc::PulleyPcRel => 30,
        Reloc::PulleyCallIndirectHost => 31,
    }
}

fn u8_to_reloc(v: u8) -> Option<Reloc> {
    Some(match v {
        0 => Reloc::Abs4,
        1 => Reloc::Abs8,
        2 => Reloc::X86PCRel4,
        3 => Reloc::X86CallPCRel4,
        4 => Reloc::X86CallPLTRel4,
        5 => Reloc::X86GOTPCRel4,
        6 => Reloc::X86SecRel,
        7 => Reloc::Arm32Call,
        8 => Reloc::Arm64Call,
        9 => Reloc::S390xPCRel32Dbl,
        10 => Reloc::S390xPLTRel32Dbl,
        11 => Reloc::ElfX86_64TlsGd,
        12 => Reloc::MachOX86_64Tlv,
        13 => Reloc::MachOAarch64TlsAdrPage21,
        14 => Reloc::MachOAarch64TlsAdrPageOff12,
        15 => Reloc::Aarch64TlsDescAdrPage21,
        16 => Reloc::Aarch64TlsDescLd64Lo12,
        17 => Reloc::Aarch64TlsDescAddLo12,
        18 => Reloc::Aarch64TlsDescCall,
        19 => Reloc::Aarch64AdrGotPage21,
        20 => Reloc::Aarch64AdrPrelPgHi21,
        21 => Reloc::Aarch64AddAbsLo12Nc,
        22 => Reloc::Aarch64Ld64GotLo12Nc,
        23 => Reloc::RiscvCallPlt,
        24 => Reloc::RiscvTlsGdHi20,
        25 => Reloc::RiscvPCRelLo12I,
        26 => Reloc::RiscvGotHi20,
        27 => Reloc::RiscvPCRelHi20,
        28 => Reloc::S390xTlsGd64,
        29 => Reloc::S390xTlsGdCall,
        30 => Reloc::PulleyPcRel,
        31 => Reloc::PulleyCallIndirectHost,
        _ => return None,
    })
}

fn libcall_to_u32(lc: LibCall) -> u32 {
    match lc {
        LibCall::Probestack => 0,
        LibCall::CeilF32 => 1,
        LibCall::CeilF64 => 2,
        LibCall::FloorF32 => 3,
        LibCall::FloorF64 => 4,
        LibCall::TruncF32 => 5,
        LibCall::TruncF64 => 6,
        LibCall::NearestF32 => 7,
        LibCall::NearestF64 => 8,
        LibCall::FmaF32 => 9,
        LibCall::FmaF64 => 10,
        LibCall::Memcpy => 11,
        LibCall::Memset => 12,
        LibCall::Memmove => 13,
        LibCall::Memcmp => 14,
        LibCall::ElfTlsGetAddr => 15,
        LibCall::ElfTlsGetOffset => 16,
        LibCall::X86Pshufb => 17,
    }
}

fn u32_to_libcall(v: u32) -> Option<LibCall> {
    Some(match v {
        0 => LibCall::Probestack,
        1 => LibCall::CeilF32,
        2 => LibCall::CeilF64,
        3 => LibCall::FloorF32,
        4 => LibCall::FloorF64,
        5 => LibCall::TruncF32,
        6 => LibCall::TruncF64,
        7 => LibCall::NearestF32,
        8 => LibCall::NearestF64,
        9 => LibCall::FmaF32,
        10 => LibCall::FmaF64,
        11 => LibCall::Memcpy,
        12 => LibCall::Memset,
        13 => LibCall::Memmove,
        14 => LibCall::Memcmp,
        15 => LibCall::ElfTlsGetAddr,
        16 => LibCall::ElfTlsGetOffset,
        17 => LibCall::X86Pshufb,
        _ => return None,
    })
}

fn known_symbol_to_u32(ks: KnownSymbol) -> u32 {
    match ks {
        KnownSymbol::ElfGlobalOffsetTable => 0,
        KnownSymbol::CoffTlsIndex => 1,
    }
}

fn u32_to_known_symbol(v: u32) -> Option<KnownSymbol> {
    Some(match v {
        0 => KnownSymbol::ElfGlobalOffsetTable,
        1 => KnownSymbol::CoffTlsIndex,
        _ => return None,
    })
}

/* -------------------------------------------------------------------------- */
/* Stencil-Level Cached Function Representation                               */
/* -------------------------------------------------------------------------- */

pub struct CachedReloc {
    pub offset: u32,
    pub kind: Reloc,
    pub target_tag: u8,
    pub target_val: u32,
    pub addend: i64,
}

impl CachedReloc {
    pub fn from_mach_reloc(r: &MachReloc) -> Option<Self> {
        let (target_tag, target_val) = match r.target {
            RelocTarget::ExternalName(ExternalName::User(reff)) => (0u8, reff.as_u32()),
            RelocTarget::ExternalName(ExternalName::LibCall(lc)) => (1u8, libcall_to_u32(lc)),
            RelocTarget::ExternalName(ExternalName::KnownSymbol(ks)) => {
                (2u8, known_symbol_to_u32(ks))
            }
            RelocTarget::Label(label) => (3u8, label.as_offset()),
            RelocTarget::ExternalName(ExternalName::TestCase(_)) => return None,
        };
        Some(Self {
            offset: r.offset,
            kind: r.kind,
            target_tag,
            target_val,
            addend: r.addend,
        })
    }
}

pub struct CachedSrcLoc {
    pub start: u32,
    pub rel_bits: u32,
}

pub fn encode_func_stencil(
    alignment: u64,
    bytes: &[u8],
    relocs: &[CachedReloc],
    srclocs: &[CachedSrcLoc],
    winx64_unwind: Option<&[u8]>,
) -> Vec<u8> {
    let unwind_extra = winx64_unwind.map_or(0, |u| 4 + u.len());
    let cap = 8 + 4 + bytes.len() + 4 + relocs.len() * 18 + 4 + srclocs.len() * 8 + 1 + unwind_extra;
    let mut out = Vec::with_capacity(cap);
    out.extend_from_slice(&alignment.to_le_bytes());
    out.extend_from_slice(&(bytes.len() as u32).to_le_bytes());
    out.extend_from_slice(bytes);
    out.extend_from_slice(&(relocs.len() as u32).to_le_bytes());
    for r in relocs {
        out.extend_from_slice(&r.offset.to_le_bytes());
        out.push(reloc_to_u8(r.kind));
        out.push(r.target_tag);
        out.extend_from_slice(&r.target_val.to_le_bytes());
        out.extend_from_slice(&r.addend.to_le_bytes());
    }
    out.extend_from_slice(&(srclocs.len() as u32).to_le_bytes());
    for sl in srclocs {
        out.extend_from_slice(&sl.start.to_le_bytes());
        out.extend_from_slice(&sl.rel_bits.to_le_bytes());
    }
    if let Some(u) = winx64_unwind {
        out.push(1);
        out.extend_from_slice(&(u.len() as u32).to_le_bytes());
        out.extend_from_slice(u);
    } else {
        out.push(0);
    }
    out
}

struct Cursor<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> Cursor<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    fn take(&mut self, n: usize) -> Option<&'a [u8]> {
        let end = self.pos.checked_add(n)?;
        if end > self.data.len() {
            return None;
        }
        let s = &self.data[self.pos..end];
        self.pos = end;
        Some(s)
    }

    fn read_u8(&mut self) -> Option<u8> {
        Some(self.take(1)?[0])
    }

    fn read_u32(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }

    fn read_u64(&mut self) -> Option<u64> {
        Some(u64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }

    fn read_i64(&mut self) -> Option<i64> {
        Some(i64::from_le_bytes(self.take(8)?.try_into().ok()?))
    }

    fn is_eof(&self) -> bool {
        self.pos == self.data.len()
    }
}

pub fn decode_and_replay_func_stencil(
    blob: &[u8],
    func_id: FuncId,
    func: &Function,
    collect_srclocs: bool,
    collect_winx64_unwind: bool,
) -> Option<CompiledFunc> {
    let mut cur = Cursor::new(blob);
    let alignment = cur.read_u64()?;
    let code_len = cur.read_u32()?;
    let bytes = cur.take(code_len as usize)?.to_vec();

    let reloc_count = cur.read_u32()? as usize;
    let user_named = func.params.user_named_funcs();
    let mut relocs = Vec::with_capacity(reloc_count);
    for _ in 0..reloc_count {
        let offset = cur.read_u32()?;
        let kind = u8_to_reloc(cur.read_u8()?)?;
        let target_tag = cur.read_u8()?;
        let target_val = cur.read_u32()?;
        let addend = cur.read_i64()?;
        let name = match target_tag {
            0 => {
                let uref = UserExternalNameRef::from_u32(target_val);
                let uname = user_named.get(uref)?;
                ModuleRelocTarget::user(uname.namespace, uname.index)
            }
            1 => ModuleRelocTarget::LibCall(u32_to_libcall(target_val)?),
            2 => ModuleRelocTarget::KnownSymbol(u32_to_known_symbol(target_val)?),
            3 => ModuleRelocTarget::FunctionOffset(func_id, target_val),
            _ => return None,
        };
        relocs.push(ModuleReloc {
            offset,
            kind,
            name,
            addend,
        });
    }

    let srcloc_count = cur.read_u32()? as usize;
    let mut srclocs = if collect_srclocs {
        Vec::with_capacity(srcloc_count)
    } else {
        Vec::new()
    };
    let base_srcloc = func.params.base_srcloc();
    for _ in 0..srcloc_count {
        let start = cur.read_u32()?;
        let rel_bits = cur.read_u32()?;
        if collect_srclocs {
            let abs = RelSourceLoc::new(rel_bits).expand(base_srcloc);
            let bits = abs.bits();
            if !abs.is_default() && bits != 0 {
                let file_id = bits >> 20;
                let line = bits & 0xFFFFF;
                if file_id != 0 && line != 0 {
                    srclocs.push(CompiledSrcLoc {
                        start,
                        file_id,
                        line,
                    });
                }
            }
        }
    }

    let has_unwind = cur.read_u8()?;
    let winx64_unwind = match has_unwind {
        0 => None,
        1 => {
            let ulen = cur.read_u32()? as usize;
            let ubytes = cur.take(ulen)?;
            if collect_winx64_unwind {
                Some(ubytes.to_vec())
            } else {
                None
            }
        }
        _ => return None,
    };

    if !cur.is_eof() {
        return None;
    }

    Some(CompiledFunc {
        func_id,
        alignment,
        bytes,
        relocs,
        code_len,
        srclocs,
        winx64_unwind,
    })
}

pub fn rel_srcloc_bits(base: SourceLoc, abs: SourceLoc) -> u32 {
    RelSourceLoc::from_base_offset(base, abs)
        .expand(SourceLoc::new(0))
        .bits()
}

/* -------------------------------------------------------------------------- */
/* Packed Disk Cache Files (module.clmod & funcs.clcache)                     */
/* -------------------------------------------------------------------------- */

fn atomic_write_file(dest: &Path, data: &[u8]) {
    let _ = write_file_atomic(dest, data);
}

pub fn write_file_atomic(dest: &Path, data: &[u8]) -> Result<(), String> {
    if let Some(parent) = dest.parent() {
        if !parent.as_os_str().is_empty() {
            fs::create_dir_all(parent)
                .map_err(|e| format!("failed to create dir '{}': {e}", parent.display()))?;
        }
    }
    static TMP_SEQ: AtomicUsize = AtomicUsize::new(0);
    let seq = TMP_SEQ.fetch_add(1, Ordering::Relaxed);
    let file_name = dest
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("file");
    let tmp = dest.with_file_name(format!("{file_name}.tmp.{}.{}", std::process::id(), seq));
    if let Err(e) = fs::write(&tmp, data) {
        let _ = fs::remove_file(&tmp);
        return Err(format!("failed to write temp file '{}': {e}", tmp.display()));
    }
    if let Err(e) = fs::rename(&tmp, dest) {
        let _ = fs::remove_file(&tmp);
        return Err(format!(
            "failed to rename '{}' -> '{}': {e}",
            tmp.display(),
            dest.display()
        ));
    }
    Ok(())
}

pub fn try_restore_module_cache(dir: &Path, module_key: &[u8; 32], dest_obj: &Path) -> bool {
    let path = dir.join("module.clmod");
    let Ok(mut f) = File::open(&path) else {
        return false;
    };
    let Ok(meta) = f.metadata() else {
        return false;
    };
    let file_len = meta.len();
    if file_len < MODULE_HEADER_LEN as u64 {
        return false;
    }
    let mut hdr = [0u8; MODULE_HEADER_LEN];
    if f.read_exact(&mut hdr).is_err() {
        return false;
    }
    if &hdr[0..8] != MODULE_CACHE_MAGIC || &hdr[8..40] != module_key {
        return false;
    }
    let obj_len = u64::from_le_bytes(hdr[40..48].try_into().unwrap());
    if file_len != (MODULE_HEADER_LEN as u64).saturating_add(obj_len) {
        return false;
    }
    let Ok(mut out) = File::create(dest_obj) else {
        return false;
    };
    match io::copy(&mut f, &mut out) {
        Ok(copied) if copied == obj_len => out.flush().is_ok(),
        _ => {
            let _ = fs::remove_file(dest_obj);
            false
        }
    }
}

pub fn write_module_cache(dir: &Path, module_key: &[u8; 32], obj_bytes: &[u8]) {
    let path = dir.join("module.clmod");
    let mut buf = Vec::with_capacity(MODULE_HEADER_LEN + obj_bytes.len());
    buf.extend_from_slice(MODULE_CACHE_MAGIC);
    buf.extend_from_slice(module_key);
    buf.extend_from_slice(&(obj_bytes.len() as u64).to_le_bytes());
    buf.extend_from_slice(obj_bytes);
    atomic_write_file(&path, &buf);
}

pub struct FuncCacheReader {
    data: Vec<u8>,
    index: HashMap<[u8; 32], (usize, usize)>,
}

impl FuncCacheReader {
    #[cfg(test)]
    pub fn load(dir: &Path) -> Option<Self> {
        Self::load_path(&dir.join("funcs.clcache"))
    }

    pub fn load_path(path: &Path) -> Option<Self> {
        let data = fs::read(path).ok()?;
        if data.len() < FUNC_HEADER_LEN + 8 {
            return None;
        }
        if &data[0..8] != FUNC_CACHE_MAGIC {
            return None;
        }
        let body_len = data.len() - 8;
        let stored_checksum = u64::from_le_bytes(data[body_len..].try_into().ok()?);
        if fast_checksum64(&data[..body_len]) != stored_checksum {
            return None;
        }
        let entry_count = u32::from_le_bytes(data[8..12].try_into().ok()?) as usize;
        let index_bytes = entry_count.checked_mul(FUNC_INDEX_ENTRY_LEN)?;
        let payload_start = FUNC_HEADER_LEN.checked_add(index_bytes)?;
        if payload_start > body_len {
            return None;
        }
        let mut index = HashMap::with_capacity(entry_count);
        let mut pos = FUNC_HEADER_LEN;
        for _ in 0..entry_count {
            let key: [u8; 32] = data[pos..pos + 32].try_into().ok()?;
            let off = u64::from_le_bytes(data[pos + 32..pos + 40].try_into().ok()?) as usize;
            let len = u32::from_le_bytes(data[pos + 40..pos + 44].try_into().ok()?) as usize;
            pos += FUNC_INDEX_ENTRY_LEN;
            let end = off.checked_add(len)?;
            if off < payload_start || end > body_len {
                return None;
            }
            index.insert(key, (off, len));
        }
        Some(Self { data, index })
    }

    pub fn get_range(&self, key: &[u8; 32]) -> Option<(usize, usize)> {
        self.index.get(key).copied()
    }

    pub fn slice(&self, off: usize, len: usize) -> &[u8] {
        &self.data[off..off + len]
    }

    pub fn len(&self) -> usize {
        self.index.len()
    }
}

#[cfg(test)]
pub fn write_func_cache(dir: &Path, entries: &[([u8; 32], &[u8])]) {
    write_func_cache_path(&dir.join("funcs.clcache"), entries);
}

pub fn write_func_cache_path(path: &Path, entries: &[([u8; 32], &[u8])]) {
    let count = entries.len();
    let index_bytes = count * FUNC_INDEX_ENTRY_LEN;
    let payload_start = FUNC_HEADER_LEN + index_bytes;
    let payload_bytes: usize = entries.iter().map(|(_, b)| b.len()).sum();
    let mut buf = Vec::with_capacity(payload_start + payload_bytes + 8);

    buf.extend_from_slice(FUNC_CACHE_MAGIC);
    buf.extend_from_slice(&(count as u32).to_le_bytes());
    buf.extend_from_slice(&0u32.to_le_bytes());

    let mut cur_off = payload_start as u64;
    for (key, blob) in entries {
        buf.extend_from_slice(key);
        buf.extend_from_slice(&cur_off.to_le_bytes());
        buf.extend_from_slice(&(blob.len() as u32).to_le_bytes());
        cur_off += blob.len() as u64;
    }
    for (_, blob) in entries {
        buf.extend_from_slice(blob);
    }
    let csum = fast_checksum64(&buf);
    buf.extend_from_slice(&csum.to_le_bytes());
    atomic_write_file(path, &buf);
}

#[cfg(test)]
mod tests {
    use super::*;
    use cranelift_codegen::ir::UserExternalName;

    fn hex(bytes: &[u8]) -> String {
        let mut s = String::with_capacity(bytes.len() * 2);
        for b in bytes {
            use std::fmt::Write;
            let _ = write!(&mut s, "{b:02x}");
        }
        s
    }

    #[test]
    fn sha256_nist_vectors() {
        assert_eq!(
            hex(&Sha256::new().finalize()),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        );
        let mut h = Sha256::new();
        h.update(b"abc");
        assert_eq!(
            hex(&h.finalize()),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
        let mut h2 = Sha256::new();
        h2.update(b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
        assert_eq!(
            hex(&h2.finalize()),
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
        );
    }

    #[test]
    fn func_stencil_roundtrip_and_reloc_remap() {
        let mut func = Function::new();
        let u0 = func.declare_imported_user_function(UserExternalName::new(0, 42));
        let u1 = func.declare_imported_user_function(UserExternalName::new(1, 99));
        let base1 = SourceLoc::new((1 << 20) | 10);
        func.params.ensure_base_srcloc(base1);

        let code = vec![0x90, 0x90, 0xc3, 0x00];
        let relocs = vec![
            CachedReloc {
                offset: 0,
                kind: Reloc::Arm64Call,
                target_tag: 0,
                target_val: u0.as_u32(),
                addend: 0,
            },
            CachedReloc {
                offset: 4,
                kind: Reloc::Aarch64AdrPrelPgHi21,
                target_tag: 0,
                target_val: u1.as_u32(),
                addend: 8,
            },
            CachedReloc {
                offset: 8,
                kind: Reloc::Arm64Call,
                target_tag: 1,
                target_val: libcall_to_u32(LibCall::Memcpy),
                addend: 0,
            },
            CachedReloc {
                offset: 12,
                kind: Reloc::Abs8,
                target_tag: 3,
                target_val: 16,
                addend: -4,
            },
        ];
        let srclocs = vec![CachedSrcLoc {
            start: 0,
            rel_bits: rel_srcloc_bits(base1, SourceLoc::new((1 << 20) | 15)),
        }];
        let blob = encode_func_stencil(16, &code, &relocs, &srclocs, Some(&[1, 2, 3, 4]));

        // Replay against a second Function with shifted FuncId/DataId and shifted line numbers.
        let mut func2 = Function::new();
        func2.declare_imported_user_function(UserExternalName::new(0, 777));
        func2.declare_imported_user_function(UserExternalName::new(1, 888));
        let base2 = SourceLoc::new((1 << 20) | 30);
        func2.params.ensure_base_srcloc(base2);

        let cf = decode_and_replay_func_stencil(&blob, FuncId::from_u32(55), &func2, true, true)
            .expect("decode should succeed");
        assert_eq!(cf.func_id, FuncId::from_u32(55));
        assert_eq!(cf.alignment, 16);
        assert_eq!(cf.bytes, code);
        assert_eq!(cf.relocs.len(), 4);
        assert!(matches!(
            cf.relocs[0].name,
            ModuleRelocTarget::User {
                namespace: 0,
                index: 777
            }
        ));
        assert!(matches!(
            cf.relocs[1].name,
            ModuleRelocTarget::User {
                namespace: 1,
                index: 888
            }
        ));
        assert_eq!(cf.relocs[1].addend, 8);
        assert!(matches!(
            cf.relocs[2].name,
            ModuleRelocTarget::LibCall(LibCall::Memcpy)
        ));
        assert!(matches!(
            cf.relocs[3].name,
            ModuleRelocTarget::FunctionOffset(fid, 16) if fid == FuncId::from_u32(55)
        ));
        assert_eq!(cf.srclocs.len(), 1);
        assert_eq!(cf.srclocs[0].file_id, 1);
        assert_eq!(cf.srclocs[0].line, 35);
        assert_eq!(cf.winx64_unwind.as_deref(), Some(&[1, 2, 3, 4][..]));

        // Truncated blob must be rejected cleanly.
        assert!(
            decode_and_replay_func_stencil(&blob[..blob.len() - 1], FuncId::from_u32(55), &func2, true, true)
                .is_none()
        );
    }

    #[test]
    fn packed_func_cache_roundtrip_and_corruption_rejection() {
        let dir = std::env::temp_dir().join(format!("odin_cl_cache_test_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        let k1 = [0x11u8; 32];
        let k2 = [0x22u8; 32];
        write_func_cache(&dir, &[(k1, b"alpha"), (k2, b"bravo-payload")]);

        let reader = FuncCacheReader::load(&dir).expect("valid cache should load");
        assert_eq!(reader.len(), 2);
        let (o1, l1) = reader.get_range(&k1).unwrap();
        assert_eq!(reader.slice(o1, l1), b"alpha");
        let (o2, l2) = reader.get_range(&k2).unwrap();
        assert_eq!(reader.slice(o2, l2), b"bravo-payload");

        // Corrupt a payload byte -> checksum must reject cleanly.
        let p = dir.join("funcs.clcache");
        let mut raw = fs::read(&p).unwrap();
        raw[FUNC_HEADER_LEN + 2] ^= 0xff;
        fs::write(&p, &raw).unwrap();
        assert!(FuncCacheReader::load(&dir).is_none());

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn fast_hash256_avalanche_and_determinism() {
        let mut h1 = FastHash256::new();
        h1.update(b"alpha");
        h1.write_u64(42);
        let d1 = h1.finalize();

        let mut h2 = FastHash256::new();
        h2.update(b"alpha");
        h2.write_u64(42);
        assert_eq!(d1, h2.finalize());

        let mut h3 = FastHash256::new();
        h3.update(b"alpha");
        h3.write_u64(43);
        assert_ne!(d1, h3.finalize());

        let mut h4 = FastHash256::new();
        h4.update(b"alphb");
        h4.write_u64(42);
        assert_ne!(d1, h4.finalize());
    }
}
