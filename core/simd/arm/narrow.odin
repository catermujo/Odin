#+build arm64
package simd_arm

// Saturating unsigned narrow from signed 16-bit to unsigned 8-bit lanes.
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vqmovun_s16)
@(require_results, enable_target_feature = "neon")
vqmovun_s16 :: #force_inline proc "c" (a: int16x8_t) -> uint8x8_t {
	return _vqmovun_s16(a)
}

// Saturating unsigned narrow from signed 32-bit to unsigned 16-bit lanes.
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vqmovun_s32)
@(require_results, enable_target_feature = "neon")
vqmovun_s32 :: #force_inline proc "c" (a: int32x4_t) -> uint16x4_t {
	return _vqmovun_s32(a)
}

// Saturating signed narrow from signed 16-bit to signed 8-bit lanes.
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vqmovn_s16)
@(require_results, enable_target_feature = "neon")
vqmovn_s16 :: #force_inline proc "c" (a: int16x8_t) -> int8x8_t {
	return _vqmovn_s16(a)
}

// Saturating signed narrow from signed 32-bit to signed 16-bit lanes.
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vqmovn_s32)
@(require_results, enable_target_feature = "neon")
vqmovn_s32 :: #force_inline proc "c" (a: int32x4_t) -> int16x4_t {
	return _vqmovn_s32(a)
}

// Saturating unsigned narrow from unsigned 16-bit to unsigned 8-bit lanes.
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vqmovn_u16)
@(require_results, enable_target_feature = "neon")
vqmovn_u16 :: #force_inline proc "c" (a: uint16x8_t) -> uint8x8_t {
	return _vqmovn_u16(a)
}

// Saturating unsigned narrow from unsigned 32-bit to unsigned 16-bit lanes.
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vqmovn_u32)
@(require_results, enable_target_feature = "neon")
vqmovn_u32 :: #force_inline proc "c" (a: uint32x4_t) -> uint16x4_t {
	return _vqmovn_u32(a)
}

@(private, default_calling_convention = "none")
foreign _ {
	@(link_name = "llvm.aarch64.neon.sqxtun.v8i8")
	_vqmovun_s16 :: proc(a: int16x8_t) -> uint8x8_t ---
	@(link_name = "llvm.aarch64.neon.sqxtun.v4i16")
	_vqmovun_s32 :: proc(a: int32x4_t) -> uint16x4_t ---
	@(link_name = "llvm.aarch64.neon.sqxtn.v8i8")
	_vqmovn_s16 :: proc(a: int16x8_t) -> int8x8_t ---
	@(link_name = "llvm.aarch64.neon.sqxtn.v4i16")
	_vqmovn_s32 :: proc(a: int32x4_t) -> int16x4_t ---
	@(link_name = "llvm.aarch64.neon.uqxtn.v8i8")
	_vqmovn_u16 :: proc(a: uint16x8_t) -> uint8x8_t ---
	@(link_name = "llvm.aarch64.neon.uqxtn.v4i16")
	_vqmovn_u32 :: proc(a: uint32x4_t) -> uint16x4_t ---
}
