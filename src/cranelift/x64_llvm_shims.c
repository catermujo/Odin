#if defined(_M_X64) || defined(__x86_64__)
#include <stdint.h>
#include <string.h>
#include <emmintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#include <tmmintrin.h>
#include <wmmintrin.h>
#endif

void cl_x86_cpuid(uint32_t ax, uint32_t cx, uint32_t out[4]) {
#if defined(_MSC_VER)
	int regs[4] = {0, 0, 0, 0};
	__cpuidex(regs, (int)ax, (int)cx);
	out[0] = (uint32_t)regs[0];
	out[1] = (uint32_t)regs[1];
	out[2] = (uint32_t)regs[2];
	out[3] = (uint32_t)regs[3];
#else
	uint32_t eax, ebx, ecx, edx;
	__asm__ __volatile__("cpuid"
		: "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
		: "a"(ax), "c"(cx));
	out[0] = eax;
	out[1] = ebx;
	out[2] = ecx;
	out[3] = edx;
#endif
}

uint64_t cl_x86_xgetbv(uint32_t cx) {
#if defined(_MSC_VER)
	return (uint64_t)_xgetbv(cx);
#else
	uint32_t eax, edx;
	__asm__ __volatile__("xgetbv" : "=a"(eax), "=d"(edx) : "c"(cx));
	return ((uint64_t)edx << 32) | (uint64_t)eax;
#endif
}

uint64_t cl_x86_rdtsc(void) {
#if defined(_MSC_VER)
	return (uint64_t)__rdtsc();
#else
	uint32_t lo, hi;
	__asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
	return ((uint64_t)hi << 32) | (uint64_t)lo;
#endif
}

#if defined(__linux__) && defined(__x86_64__)
uint64_t cl_linux_x64_syscall(
	uint64_t num,
	uint64_t a1,
	uint64_t a2,
	uint64_t a3,
	uint64_t a4,
	uint64_t a5,
	uint64_t a6
) {
	uint64_t ret;
	register uint64_t r10 __asm__("r10") = a4;
	register uint64_t r8  __asm__("r8")  = a5;
	register uint64_t r9  __asm__("r9")  = a6;
	__asm__ __volatile__(
		"syscall"
		: "=a"(ret)
		: "0"(num), "D"(a1), "S"(a2), "d"(a3), "r"(r10), "r"(r8), "r"(r9)
		: "rcx", "r11", "memory"
	);
	return ret;
}
#endif

#if !defined(_MSC_VER)
uint64_t cl_x86_valgrind_client_request(uint64_t default_ret, const uint64_t args[6]) {
	uint64_t res;
	__asm__ __volatile__(
		"rolq $3, %%rdi; rolq $13, %%rdi\n\t"
		"rolq $61, %%rdi; rolq $51, %%rdi\n\t"
		"xchgq %%rbx, %%rbx"
		: "=d"(res)
		: "0"(default_ret), "a"(args)
		: "cc", "memory"
	);
	return res;
}
#endif

void cl_x86_udiv128by64(uint64_t u1, uint64_t u0, uint64_t v, uint64_t out[2]) {
#if defined(_MSC_VER)
	uint64_t rem = 0;
	uint64_t q = _udiv128(u1, u0, v, &rem);
	out[0] = q;
	out[1] = rem;
#else
	unsigned __int128 num = (((unsigned __int128)u1) << 64) | (unsigned __int128)u0;
	out[0] = (uint64_t)(num / v);
	out[1] = (uint64_t)(num % v);
#endif
}

#if !defined(_MSC_VER)
static void cl_clmul64(uint64_t x, uint64_t y, uint64_t out[2]) {
	uint64_t lo = 0, hi = 0;
	for (int i = 0; i < 64; i++) {
		if ((y >> i) & 1ull) {
			lo ^= (x << i);
			if (i > 0) {
				hi ^= (x >> (64 - i));
			}
		}
	}
	out[0] = lo;
	out[1] = hi;
}
#endif

__m128i cl_llvm_x86_pclmulqdq(__m128i a, __m128i b, uint8_t imm8) {
#if defined(_MSC_VER)
	switch (imm8 & 0x11u) {
	case 0x00u: return _mm_clmulepi64_si128(a, b, 0x00);
	case 0x01u: return _mm_clmulepi64_si128(a, b, 0x01);
	case 0x10u: return _mm_clmulepi64_si128(a, b, 0x10);
	default:    return _mm_clmulepi64_si128(a, b, 0x11);
	}
#else
	uint64_t aq[2], bq[2], rq[2];
	_mm_storeu_si128((__m128i *)aq, a);
	_mm_storeu_si128((__m128i *)bq, b);
	uint64_t x = (imm8 & 0x01u) ? aq[1] : aq[0];
	uint64_t y = (imm8 & 0x10u) ? bq[1] : bq[0];
	cl_clmul64(x, y, rq);
	return _mm_loadu_si128((const __m128i *)rq);
#endif
}

void cl_llvm_x86_pclmulqdq_256(uint8_t *out, const uint8_t *a, const uint8_t *b, uint8_t imm8) {
	__m128i lo = cl_llvm_x86_pclmulqdq(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b), imm8);
	__m128i hi = cl_llvm_x86_pclmulqdq(_mm_loadu_si128((const __m128i *)(a + 16)), _mm_loadu_si128((const __m128i *)(b + 16)), imm8);
	_mm_storeu_si128((__m128i *)out, lo);
	_mm_storeu_si128((__m128i *)(out + 16), hi);
}

__m128i cl_llvm_x86_ssse3_pshuf_b_128(__m128i a, __m128i b) {
#if defined(_MSC_VER)
	return _mm_shuffle_epi8(a, b);
#else
	uint8_t ab[16], bb[16], rb[16];
	_mm_storeu_si128((__m128i *)ab, a);
	_mm_storeu_si128((__m128i *)bb, b);
	for (int i = 0; i < 16; i++) {
		rb[i] = (bb[i] & 0x80u) ? 0u : ab[bb[i] & 0x0Fu];
	}
	return _mm_loadu_si128((const __m128i *)rb);
#endif
}

void cl_llvm_x86_avx2_psad_bw(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	uint64_t rq[4];
	for (int g = 0; g < 4; g++) {
		uint64_t sum = 0;
		for (int k = 0; k < 8; k++) {
			int d = (int)a[g * 8 + k] - (int)b[g * 8 + k];
			sum += (uint64_t)(d < 0 ? -d : d);
		}
		rq[g] = sum;
	}
	memcpy(out, rq, 32);
}

void cl_llvm_x86_avx2_pmadd_wd(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	int16_t aw[16], bw[16];
	int32_t rd[8];
	memcpy(aw, a, 32);
	memcpy(bw, b, 32);
	for (int i = 0; i < 8; i++) {
		rd[i] = (int32_t)aw[2 * i] * (int32_t)bw[2 * i] +
		        (int32_t)aw[2 * i + 1] * (int32_t)bw[2 * i + 1];
	}
	memcpy(out, rd, 32);
}

void cl_llvm_x86_avx2_pmadd_ub_sw(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	int16_t rw[16];
	for (int i = 0; i < 16; i++) {
		int32_t s = (int32_t)(uint8_t)a[2 * i] * (int32_t)(int8_t)b[2 * i] +
		            (int32_t)(uint8_t)a[2 * i + 1] * (int32_t)(int8_t)b[2 * i + 1];
		if (s > 32767) s = 32767;
		if (s < -32768) s = -32768;
		rw[i] = (int16_t)s;
	}
	memcpy(out, rw, 32);
}

static inline uint32_t cl_rotr32(uint32_t x, unsigned n) {
	return (x >> n) | (x << (32u - n));
}

static inline uint64_t cl_rotr64(uint64_t x, unsigned n) {
	return (x >> n) | (x << (64u - n));
}

__m128i cl_llvm_x86_sha256msg1(__m128i a, __m128i b) {
	uint32_t w[4], bw[4], r[4];
	_mm_storeu_si128((__m128i *)w, a);
	_mm_storeu_si128((__m128i *)bw, b);
	uint32_t src[4] = {w[1], w[2], w[3], bw[0]};
	for (int i = 0; i < 4; i++) {
		uint32_t x = src[i];
		uint32_t s0 = cl_rotr32(x, 7) ^ cl_rotr32(x, 18) ^ (x >> 3);
		r[i] = w[i] + s0;
	}
	return _mm_loadu_si128((const __m128i *)r);
}

__m128i cl_llvm_x86_sha256msg2(__m128i a, __m128i b) {
	uint32_t aw[4], bw[4], r[4];
	_mm_storeu_si128((__m128i *)aw, a);
	_mm_storeu_si128((__m128i *)bw, b);
	uint32_t w14 = bw[2], w15 = bw[3];
	r[0] = aw[0] + (cl_rotr32(w14, 17) ^ cl_rotr32(w14, 19) ^ (w14 >> 10));
	r[1] = aw[1] + (cl_rotr32(w15, 17) ^ cl_rotr32(w15, 19) ^ (w15 >> 10));
	r[2] = aw[2] + (cl_rotr32(r[0], 17) ^ cl_rotr32(r[0], 19) ^ (r[0] >> 10));
	r[3] = aw[3] + (cl_rotr32(r[1], 17) ^ cl_rotr32(r[1], 19) ^ (r[1] >> 10));
	return _mm_loadu_si128((const __m128i *)r);
}

__m128i cl_llvm_x86_sha256rnds2(__m128i a, __m128i b, __m128i k) {
	uint32_t av[4], bv[4], kv[4], r[4];
	_mm_storeu_si128((__m128i *)av, a);
	_mm_storeu_si128((__m128i *)bv, b);
	_mm_storeu_si128((__m128i *)kv, k);
	uint32_t H = av[0], G = av[1], D = av[2], C = av[3];
	uint32_t F = bv[0], E = bv[1], B = bv[2], A = bv[3];
	for (int round = 0; round < 2; round++) {
		uint32_t s1 = cl_rotr32(E, 6) ^ cl_rotr32(E, 11) ^ cl_rotr32(E, 25);
		uint32_t ch = (E & F) ^ ((~E) & G);
		uint32_t t1 = H + s1 + ch + kv[round];
		uint32_t s0 = cl_rotr32(A, 2) ^ cl_rotr32(A, 13) ^ cl_rotr32(A, 22);
		uint32_t maj = (A & B) ^ (A & C) ^ (B & C);
		uint32_t t2 = s0 + maj;
		H = G; G = F; F = E; E = D + t1;
		D = C; C = B; B = A; A = t1 + t2;
	}
	r[0] = F; r[1] = E; r[2] = B; r[3] = A;
	return _mm_loadu_si128((const __m128i *)r);
}

void cl_llvm_x86_vsha512msg1(uint8_t *out, const uint8_t *a, __m128i b) {
	uint64_t aq[4], bq[2], rq[4];
	memcpy(aq, a, 32);
	_mm_storeu_si128((__m128i *)bq, b);
	uint64_t src[4] = {aq[1], aq[2], aq[3], bq[0]};
	for (int i = 0; i < 4; i++) {
		uint64_t x = src[i];
		uint64_t s0 = cl_rotr64(x, 1) ^ cl_rotr64(x, 8) ^ (x >> 7);
		rq[i] = aq[i] + s0;
	}
	memcpy(out, rq, 32);
}

void cl_llvm_x86_vsha512msg2(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	uint64_t aq[4], bq[4], rq[4];
	memcpy(aq, a, 32);
	memcpy(bq, b, 32);
	uint64_t w14 = bq[2], w15 = bq[3];
	rq[0] = aq[0] + (cl_rotr64(w14, 19) ^ cl_rotr64(w14, 61) ^ (w14 >> 6));
	rq[1] = aq[1] + (cl_rotr64(w15, 19) ^ cl_rotr64(w15, 61) ^ (w15 >> 6));
	rq[2] = aq[2] + (cl_rotr64(rq[0], 19) ^ cl_rotr64(rq[0], 61) ^ (rq[0] >> 6));
	rq[3] = aq[3] + (cl_rotr64(rq[1], 19) ^ cl_rotr64(rq[1], 61) ^ (rq[1] >> 6));
	memcpy(out, rq, 32);
}

void cl_llvm_x86_vsha512rnds2(uint8_t *out, const uint8_t *a, const uint8_t *b, __m128i k) {
	uint64_t aq[4], bq[4], kq[2], rq[4];
	memcpy(aq, a, 32);
	memcpy(bq, b, 32);
	_mm_storeu_si128((__m128i *)kq, k);
	uint64_t H = aq[0], G = aq[1], D = aq[2], C = aq[3];
	uint64_t F = bq[0], E = bq[1], B = bq[2], A = bq[3];
	for (int round = 0; round < 2; round++) {
		uint64_t s1 = cl_rotr64(E, 14) ^ cl_rotr64(E, 18) ^ cl_rotr64(E, 41);
		uint64_t ch = (E & F) ^ ((~E) & G);
		uint64_t t1 = H + s1 + ch + kq[round];
		uint64_t s0 = cl_rotr64(A, 28) ^ cl_rotr64(A, 34) ^ cl_rotr64(A, 39);
		uint64_t maj = (A & B) ^ (A & C) ^ (B & C);
		uint64_t t2 = s0 + maj;
		H = G; G = F; F = E; E = D + t1;
		D = C; C = B; B = A; A = t1 + t2;
	}
	rq[0] = F; rq[1] = E; rq[2] = B; rq[3] = A;
	memcpy(out, rq, 32);
}

static inline uint32_t cl_rotl32(uint32_t x, unsigned n) {
	return (x << n) | (x >> (32u - n));
}

__m128i cl_llvm_x86_sha1msg1(__m128i a, __m128i b) {
	uint32_t aw[4], bw[4], r[4];
	_mm_storeu_si128((__m128i *)aw, a);
	_mm_storeu_si128((__m128i *)bw, b);
	r[3] = aw[3] ^ aw[1];
	r[2] = aw[2] ^ aw[0];
	r[1] = aw[1] ^ bw[3];
	r[0] = aw[0] ^ bw[2];
	return _mm_loadu_si128((const __m128i *)r);
}

__m128i cl_llvm_x86_sha1msg2(__m128i a, __m128i b) {
	uint32_t aw[4], bw[4], r[4];
	_mm_storeu_si128((__m128i *)aw, a);
	_mm_storeu_si128((__m128i *)bw, b);
	r[3] = cl_rotl32(aw[3] ^ bw[2], 1);
	r[2] = cl_rotl32(aw[2] ^ bw[1], 1);
	r[1] = cl_rotl32(aw[1] ^ bw[0], 1);
	r[0] = cl_rotl32(aw[0] ^ r[3], 1);
	return _mm_loadu_si128((const __m128i *)r);
}

__m128i cl_llvm_x86_sha1nexte(__m128i a, __m128i b) {
	uint32_t aw[4], bw[4], r[4];
	_mm_storeu_si128((__m128i *)aw, a);
	_mm_storeu_si128((__m128i *)bw, b);
	r[0] = bw[0]; r[1] = bw[1]; r[2] = bw[2];
	r[3] = cl_rotl32(aw[3], 30) + bw[3];
	return _mm_loadu_si128((const __m128i *)r);
}

__m128i cl_llvm_x86_sha1rnds4(__m128i a, __m128i b, int8_t func) {
	uint32_t aw[4], bw[4], r[4];
	_mm_storeu_si128((__m128i *)aw, a);
	_mm_storeu_si128((__m128i *)bw, b);
	uint32_t A = aw[3], B = aw[2], C = aw[1], D = aw[0];
	uint32_t E = 0;
	uint32_t w[4] = {bw[3], bw[2], bw[1], bw[0]};
	static const uint32_t K[4] = {0x5A827999u, 0x6ED9EBA1u, 0x8F1BBCDCu, 0xCA62C1D6u};
	unsigned fn = ((unsigned)func) & 3u;
	for (int i = 0; i < 4; i++) {
		uint32_t f;
		if (fn == 0) f = (B & C) ^ ((~B) & D);
		else if (fn == 2) f = (B & C) ^ (B & D) ^ (C & D);
		else f = B ^ C ^ D;
		uint32_t next_a = cl_rotl32(A, 5) + f + (i == 0 ? w[0] : (E + w[i])) + K[fn];
		E = D; D = C; C = cl_rotl32(B, 30); B = A; A = next_a;
	}
	r[3] = A; r[2] = B; r[1] = C; r[0] = D;
	return _mm_loadu_si128((const __m128i *)r);
}

static const uint8_t cl_aes_sbox[256] = {
	0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
	0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
	0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
	0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
	0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
	0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
	0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
	0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
	0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
	0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
	0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
	0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
	0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
	0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
	0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
	0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16,
};

static const uint8_t cl_aes_inv_sbox[256] = {
	0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
	0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
	0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
	0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
	0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
	0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
	0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
	0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
	0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
	0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
	0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
	0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
	0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
	0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
	0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
	0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d,
};

#if !defined(_MSC_VER)
static inline uint8_t cl_gf_mul(uint8_t a, uint8_t b) {
	uint8_t r = 0;
	for (int i = 0; i < 8; i++) {
		if (b & 1u) r ^= a;
		uint8_t hi = (uint8_t)(a & 0x80u);
		a = (uint8_t)(a << 1);
		if (hi) a ^= 0x1Bu;
		b >>= 1;
	}
	return r;
}

static void cl_aes_enc_block(uint8_t out[16], const uint8_t s[16], const uint8_t rk[16], int mix) {
	static const uint8_t sr[16] = {0,5,10,15, 4,9,14,3, 8,13,2,7, 12,1,6,11};
	uint8_t t[16];
	for (int i = 0; i < 16; i++) t[i] = cl_aes_sbox[s[sr[i]]];
	if (mix) {
		for (int c = 0; c < 4; c++) {
			uint8_t a0 = t[4*c+0], a1 = t[4*c+1], a2 = t[4*c+2], a3 = t[4*c+3];
			out[4*c+0] = (uint8_t)(cl_gf_mul(2,a0) ^ cl_gf_mul(3,a1) ^ a2 ^ a3 ^ rk[4*c+0]);
			out[4*c+1] = (uint8_t)(a0 ^ cl_gf_mul(2,a1) ^ cl_gf_mul(3,a2) ^ a3 ^ rk[4*c+1]);
			out[4*c+2] = (uint8_t)(a0 ^ a1 ^ cl_gf_mul(2,a2) ^ cl_gf_mul(3,a3) ^ rk[4*c+2]);
			out[4*c+3] = (uint8_t)(cl_gf_mul(3,a0) ^ a1 ^ a2 ^ cl_gf_mul(2,a3) ^ rk[4*c+3]);
		}
	} else {
		for (int i = 0; i < 16; i++) out[i] = (uint8_t)(t[i] ^ rk[i]);
	}
}

static void cl_aes_inv_mix_cols(uint8_t out[16], const uint8_t s[16]) {
	for (int c = 0; c < 4; c++) {
		uint8_t a0 = s[4*c+0], a1 = s[4*c+1], a2 = s[4*c+2], a3 = s[4*c+3];
		out[4*c+0] = (uint8_t)(cl_gf_mul(0x0e,a0) ^ cl_gf_mul(0x0b,a1) ^ cl_gf_mul(0x0d,a2) ^ cl_gf_mul(0x09,a3));
		out[4*c+1] = (uint8_t)(cl_gf_mul(0x09,a0) ^ cl_gf_mul(0x0e,a1) ^ cl_gf_mul(0x0b,a2) ^ cl_gf_mul(0x0d,a3));
		out[4*c+2] = (uint8_t)(cl_gf_mul(0x0d,a0) ^ cl_gf_mul(0x09,a1) ^ cl_gf_mul(0x0e,a2) ^ cl_gf_mul(0x0b,a3));
		out[4*c+3] = (uint8_t)(cl_gf_mul(0x0b,a0) ^ cl_gf_mul(0x0d,a1) ^ cl_gf_mul(0x09,a2) ^ cl_gf_mul(0x0e,a3));
	}
}

static void cl_aes_dec_block(uint8_t out[16], const uint8_t s[16], const uint8_t rk[16], int mix) {
	static const uint8_t isr[16] = {0,13,10,7, 4,1,14,11, 8,5,2,15, 12,9,6,3};
	uint8_t t[16], m[16];
	for (int i = 0; i < 16; i++) t[i] = cl_aes_inv_sbox[s[isr[i]]];
	if (mix) {
		cl_aes_inv_mix_cols(m, t);
		for (int i = 0; i < 16; i++) out[i] = (uint8_t)(m[i] ^ rk[i]);
	} else {
		for (int i = 0; i < 16; i++) out[i] = (uint8_t)(t[i] ^ rk[i]);
	}
}
#endif

__m128i cl_llvm_x86_aesenc(__m128i a, __m128i b) {
#if defined(_MSC_VER)
	return _mm_aesenc_si128(a, b);
#else
	uint8_t ab[16], bb[16], rb[16];
	_mm_storeu_si128((__m128i *)ab, a); _mm_storeu_si128((__m128i *)bb, b);
	cl_aes_enc_block(rb, ab, bb, 1);
	return _mm_loadu_si128((const __m128i *)rb);
#endif
}

__m128i cl_llvm_x86_aesenclast(__m128i a, __m128i b) {
#if defined(_MSC_VER)
	return _mm_aesenclast_si128(a, b);
#else
	uint8_t ab[16], bb[16], rb[16];
	_mm_storeu_si128((__m128i *)ab, a); _mm_storeu_si128((__m128i *)bb, b);
	cl_aes_enc_block(rb, ab, bb, 0);
	return _mm_loadu_si128((const __m128i *)rb);
#endif
}

__m128i cl_llvm_x86_aesdec(__m128i a, __m128i b) {
#if defined(_MSC_VER)
	return _mm_aesdec_si128(a, b);
#else
	uint8_t ab[16], bb[16], rb[16];
	_mm_storeu_si128((__m128i *)ab, a); _mm_storeu_si128((__m128i *)bb, b);
	cl_aes_dec_block(rb, ab, bb, 1);
	return _mm_loadu_si128((const __m128i *)rb);
#endif
}

__m128i cl_llvm_x86_aesdeclast(__m128i a, __m128i b) {
#if defined(_MSC_VER)
	return _mm_aesdeclast_si128(a, b);
#else
	uint8_t ab[16], bb[16], rb[16];
	_mm_storeu_si128((__m128i *)ab, a); _mm_storeu_si128((__m128i *)bb, b);
	cl_aes_dec_block(rb, ab, bb, 0);
	return _mm_loadu_si128((const __m128i *)rb);
#endif
}

__m128i cl_llvm_x86_aesimc(__m128i a) {
#if defined(_MSC_VER)
	return _mm_aesimc_si128(a);
#else
	uint8_t ab[16], rb[16];
	_mm_storeu_si128((__m128i *)ab, a);
	cl_aes_inv_mix_cols(rb, ab);
	return _mm_loadu_si128((const __m128i *)rb);
#endif
}

__m128i cl_llvm_x86_aeskeygenassist(__m128i a, uint8_t rcon) {
	uint8_t ab[16];
	uint32_t r[4];
	_mm_storeu_si128((__m128i *)ab, a);
	uint32_t x1 = (uint32_t)cl_aes_sbox[ab[4]] | ((uint32_t)cl_aes_sbox[ab[5]] << 8) |
	              ((uint32_t)cl_aes_sbox[ab[6]] << 16) | ((uint32_t)cl_aes_sbox[ab[7]] << 24);
	uint32_t x3 = (uint32_t)cl_aes_sbox[ab[12]] | ((uint32_t)cl_aes_sbox[ab[13]] << 8) |
	              ((uint32_t)cl_aes_sbox[ab[14]] << 16) | ((uint32_t)cl_aes_sbox[ab[15]] << 24);
	r[0] = x1;
	r[1] = cl_rotr32(x1, 8) ^ (uint32_t)rcon;
	r[2] = x3;
	r[3] = cl_rotr32(x3, 8) ^ (uint32_t)rcon;
	return _mm_loadu_si128((const __m128i *)r);
}

void cl_llvm_x86_aesenc_256(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	_mm_storeu_si128((__m128i *)out, cl_llvm_x86_aesenc(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b)));
	_mm_storeu_si128((__m128i *)(out + 16), cl_llvm_x86_aesenc(_mm_loadu_si128((const __m128i *)(a + 16)), _mm_loadu_si128((const __m128i *)(b + 16))));
}

void cl_llvm_x86_aesenclast_256(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	_mm_storeu_si128((__m128i *)out, cl_llvm_x86_aesenclast(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b)));
	_mm_storeu_si128((__m128i *)(out + 16), cl_llvm_x86_aesenclast(_mm_loadu_si128((const __m128i *)(a + 16)), _mm_loadu_si128((const __m128i *)(b + 16))));
}

void cl_llvm_x86_aesdec_256(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	_mm_storeu_si128((__m128i *)out, cl_llvm_x86_aesdec(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b)));
	_mm_storeu_si128((__m128i *)(out + 16), cl_llvm_x86_aesdec(_mm_loadu_si128((const __m128i *)(a + 16)), _mm_loadu_si128((const __m128i *)(b + 16))));
}

void cl_llvm_x86_aesdeclast_256(uint8_t *out, const uint8_t *a, const uint8_t *b) {
	_mm_storeu_si128((__m128i *)out, cl_llvm_x86_aesdeclast(_mm_loadu_si128((const __m128i *)a), _mm_loadu_si128((const __m128i *)b)));
	_mm_storeu_si128((__m128i *)(out + 16), cl_llvm_x86_aesdeclast(_mm_loadu_si128((const __m128i *)(a + 16)), _mm_loadu_si128((const __m128i *)(b + 16))));
}
#endif
