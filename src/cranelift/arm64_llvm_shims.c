#if defined(__aarch64__) && defined(__APPLE__)
#include <arm_acle.h>
#include <arm_neon.h>
#include <stdint.h>

#define LLVM_SYM(name) __asm__("_" name)

uint32_t cl_llvm_crc32b(uint32_t crc, uint32_t data) LLVM_SYM("llvm.aarch64.crc32b");
uint32_t cl_llvm_crc32b(uint32_t crc, uint32_t data) {
	return __crc32b(crc, (uint8_t)data);
}

uint32_t cl_llvm_crc32h(uint32_t crc, uint32_t data) LLVM_SYM("llvm.aarch64.crc32h");
uint32_t cl_llvm_crc32h(uint32_t crc, uint32_t data) {
	return __crc32h(crc, (uint16_t)data);
}

uint32_t cl_llvm_crc32w(uint32_t crc, uint32_t data) LLVM_SYM("llvm.aarch64.crc32w");
uint32_t cl_llvm_crc32w(uint32_t crc, uint32_t data) {
	return __crc32w(crc, data);
}

uint32_t cl_llvm_crc32x(uint32_t crc, uint64_t data) LLVM_SYM("llvm.aarch64.crc32x");
uint32_t cl_llvm_crc32x(uint32_t crc, uint64_t data) {
	return __crc32d(crc, data);
}

uint32_t cl_llvm_crc32cb(uint32_t crc, uint32_t data) LLVM_SYM("llvm.aarch64.crc32cb");
uint32_t cl_llvm_crc32cb(uint32_t crc, uint32_t data) {
	return __crc32cb(crc, (uint8_t)data);
}

uint32_t cl_llvm_crc32ch(uint32_t crc, uint32_t data) LLVM_SYM("llvm.aarch64.crc32ch");
uint32_t cl_llvm_crc32ch(uint32_t crc, uint32_t data) {
	return __crc32ch(crc, (uint16_t)data);
}

uint32_t cl_llvm_crc32cw(uint32_t crc, uint32_t data) LLVM_SYM("llvm.aarch64.crc32cw");
uint32_t cl_llvm_crc32cw(uint32_t crc, uint32_t data) {
	return __crc32cw(crc, data);
}

uint32_t cl_llvm_crc32cx(uint32_t crc, uint64_t data) LLVM_SYM("llvm.aarch64.crc32cx");
uint32_t cl_llvm_crc32cx(uint32_t crc, uint64_t data) {
	return __crc32cd(crc, data);
}

__attribute__((target("dotprod")))
uint32x4_t cl_llvm_udot(uint32x4_t acc, uint8x16_t a, uint8x16_t b) LLVM_SYM("llvm.aarch64.neon.udot.v4i32.v16i8");
__attribute__((target("dotprod")))
uint32x4_t cl_llvm_udot(uint32x4_t acc, uint8x16_t a, uint8x16_t b) {
	return vdotq_u32(acc, a, b);
}

__attribute__((target("crypto")))
int8x16_t cl_llvm_pmull64(uint64_t a, uint64_t b) LLVM_SYM("llvm.aarch64.neon.pmull64");
__attribute__((target("crypto")))
int8x16_t cl_llvm_pmull64(uint64_t a, uint64_t b) {
	return vreinterpretq_s8_p128(vmull_p64((poly64_t)a, (poly64_t)b));
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1c(uint32x4_t abcd, uint32_t e, uint32x4_t wk) LLVM_SYM("llvm.aarch64.crypto.sha1c");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1c(uint32x4_t abcd, uint32_t e, uint32x4_t wk) {
	return vsha1cq_u32(abcd, e, wk);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1p(uint32x4_t abcd, uint32_t e, uint32x4_t wk) LLVM_SYM("llvm.aarch64.crypto.sha1p");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1p(uint32x4_t abcd, uint32_t e, uint32x4_t wk) {
	return vsha1pq_u32(abcd, e, wk);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1m(uint32x4_t abcd, uint32_t e, uint32x4_t wk) LLVM_SYM("llvm.aarch64.crypto.sha1m");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1m(uint32x4_t abcd, uint32_t e, uint32x4_t wk) {
	return vsha1mq_u32(abcd, e, wk);
}

__attribute__((target("crypto")))
uint32_t cl_llvm_sha1h(uint32_t e) LLVM_SYM("llvm.aarch64.crypto.sha1h");
__attribute__((target("crypto")))
uint32_t cl_llvm_sha1h(uint32_t e) {
	return vsha1h_u32(e);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1su0(uint32x4_t w0_3, uint32x4_t w4_7, uint32x4_t w8_11) LLVM_SYM("llvm.aarch64.crypto.sha1su0");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1su0(uint32x4_t w0_3, uint32x4_t w4_7, uint32x4_t w8_11) {
	return vsha1su0q_u32(w0_3, w4_7, w8_11);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1su1(uint32x4_t tw0_3, uint32x4_t w12_15) LLVM_SYM("llvm.aarch64.crypto.sha1su1");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha1su1(uint32x4_t tw0_3, uint32x4_t w12_15) {
	return vsha1su1q_u32(tw0_3, w12_15);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256h(uint32x4_t abcd, uint32x4_t efgh, uint32x4_t wk) LLVM_SYM("llvm.aarch64.crypto.sha256h");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256h(uint32x4_t abcd, uint32x4_t efgh, uint32x4_t wk) {
	return vsha256hq_u32(abcd, efgh, wk);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256h2(uint32x4_t efgh, uint32x4_t abcd, uint32x4_t wk) LLVM_SYM("llvm.aarch64.crypto.sha256h2");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256h2(uint32x4_t efgh, uint32x4_t abcd, uint32x4_t wk) {
	return vsha256h2q_u32(efgh, abcd, wk);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256su0(uint32x4_t w0_3, uint32x4_t w4_7) LLVM_SYM("llvm.aarch64.crypto.sha256su0");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256su0(uint32x4_t w0_3, uint32x4_t w4_7) {
	return vsha256su0q_u32(w0_3, w4_7);
}

__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256su1(uint32x4_t tw0_3, uint32x4_t w8_11, uint32x4_t w12_15) LLVM_SYM("llvm.aarch64.crypto.sha256su1");
__attribute__((target("crypto")))
uint32x4_t cl_llvm_sha256su1(uint32x4_t tw0_3, uint32x4_t w8_11, uint32x4_t w12_15) {
	return vsha256su1q_u32(tw0_3, w8_11, w12_15);
}

__attribute__((target("crypto")))
uint8x16_t cl_llvm_aese(uint8x16_t data, uint8x16_t key) LLVM_SYM("llvm.aarch64.crypto.aese");
__attribute__((target("crypto")))
uint8x16_t cl_llvm_aese(uint8x16_t data, uint8x16_t key) {
	return vaeseq_u8(data, key);
}

__attribute__((target("crypto")))
uint8x16_t cl_llvm_aesd(uint8x16_t data, uint8x16_t key) LLVM_SYM("llvm.aarch64.crypto.aesd");
__attribute__((target("crypto")))
uint8x16_t cl_llvm_aesd(uint8x16_t data, uint8x16_t key) {
	return vaesdq_u8(data, key);
}

__attribute__((target("crypto")))
uint8x16_t cl_llvm_aesmc(uint8x16_t data) LLVM_SYM("llvm.aarch64.crypto.aesmc");
__attribute__((target("crypto")))
uint8x16_t cl_llvm_aesmc(uint8x16_t data) {
	return vaesmcq_u8(data);
}

__attribute__((target("crypto")))
uint8x16_t cl_llvm_aesimc(uint8x16_t data) LLVM_SYM("llvm.aarch64.crypto.aesimc");
__attribute__((target("crypto")))
uint8x16_t cl_llvm_aesimc(uint8x16_t data) {
	return vaesimcq_u8(data);
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_eor3u(uint64x2_t a, uint64x2_t b, uint64x2_t c) LLVM_SYM("llvm.aarch64.crypto.eor3u.v2i64");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_eor3u(uint64x2_t a, uint64x2_t b, uint64x2_t c) {
	return veor3q_u64(a, b, c);
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_bcaxu(uint64x2_t a, uint64x2_t b, uint64x2_t c) LLVM_SYM("llvm.aarch64.crypto.bcaxu.v2i64");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_bcaxu(uint64x2_t a, uint64x2_t b, uint64x2_t c) {
	return vbcaxq_u64(a, b, c);
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_rax1(uint64x2_t a, uint64x2_t b) LLVM_SYM("llvm.aarch64.crypto.rax1");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_rax1(uint64x2_t a, uint64x2_t b) {
	return vrax1q_u64(a, b);
}

uint64x2_t cl_llvm_xar(uint64x2_t a, uint64x2_t b, uint64_t n) LLVM_SYM("llvm.aarch64.crypto.xar");
uint64x2_t cl_llvm_xar(uint64x2_t a, uint64x2_t b, uint64_t n) {
	uint64x2_t x = veorq_u64(a, b);
	uint64_t s = n & 63u;
	uint64_t r0 = vgetq_lane_u64(x, 0);
	uint64_t r1 = vgetq_lane_u64(x, 1);
	r0 = s ? ((r0 >> s) | (r0 << (64u - s))) : r0;
	r1 = s ? ((r1 >> s) | (r1 << (64u - s))) : r1;
	uint64x2_t out = {r0, r1};
	return out;
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512h(uint64x2_t ed, uint64x2_t gf, uint64x2_t wk) LLVM_SYM("llvm.aarch64.crypto.sha512h");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512h(uint64x2_t ed, uint64x2_t gf, uint64x2_t wk) {
	return vsha512hq_u64(ed, gf, wk);
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512h2(uint64x2_t sum_ab, uint64x2_t hash_c, uint64x2_t hash_ab) LLVM_SYM("llvm.aarch64.crypto.sha512h2");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512h2(uint64x2_t sum_ab, uint64x2_t hash_c, uint64x2_t hash_ab) {
	return vsha512h2q_u64(sum_ab, hash_c, hash_ab);
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512su0(uint64x2_t w0_1, uint64x2_t w2) LLVM_SYM("llvm.aarch64.crypto.sha512su0");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512su0(uint64x2_t w0_1, uint64x2_t w2) {
	return vsha512su0q_u64(w0_1, w2);
}

__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512su1(uint64x2_t s01_s02, uint64x2_t w14_15, uint64x2_t w9_10) LLVM_SYM("llvm.aarch64.crypto.sha512su1");
__attribute__((target("sha3")))
uint64x2_t cl_llvm_sha512su1(uint64x2_t s01_s02, uint64x2_t w14_15, uint64x2_t w9_10) {
	return vsha512su1q_u64(s01_s02, w14_15, w9_10);
}

#endif
