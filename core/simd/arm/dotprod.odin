#+build arm64
package simd_arm

// Signed dot product (8-bit integers accumulated into 32-bit lanes).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vdot_s32)
@(require_results, enable_target_feature = "dotprod")
vdot_s32 :: #force_inline proc "c" (acc: int32x2_t, a, b: int8x8_t) -> int32x2_t {
	return _vdot_s32(acc, a, b)
}

// Signed dot product (8-bit integers accumulated into 32-bit lanes).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vdotq_s32)
@(require_results, enable_target_feature = "dotprod")
vdotq_s32 :: #force_inline proc "c" (acc: int32x4_t, a, b: int8x16_t) -> int32x4_t {
	return _vdotq_s32(acc, a, b)
}

// Unsigned dot product (8-bit integers accumulated into 32-bit lanes).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vdot_u32)
@(require_results, enable_target_feature = "dotprod")
vdot_u32 :: #force_inline proc "c" (acc: uint32x2_t, a, b: uint8x8_t) -> uint32x2_t {
	return _vdot_u32(acc, a, b)
}

// Unsigned dot product (8-bit integers accumulated into 32-bit lanes).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vdotq_u32)
@(require_results, enable_target_feature = "dotprod")
vdotq_u32 :: #force_inline proc "c" (acc: uint32x4_t, a, b: uint8x16_t) -> uint32x4_t {
	return _vdotq_u32(acc, a, b)
}

// Unsigned-by-signed dot product (8-bit integers accumulated into 32-bit lanes).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vusdot_s32)
@(require_results, enable_target_feature = "i8mm")
vusdot_s32 :: #force_inline proc "c" (acc: int32x2_t, a: uint8x8_t, b: int8x8_t) -> int32x2_t {
	return _vusdot_s32(acc, a, b)
}

// Unsigned-by-signed dot product (8-bit integers accumulated into 32-bit lanes).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vusdotq_s32)
@(require_results, enable_target_feature = "i8mm")
vusdotq_s32 :: #force_inline proc "c" (acc: int32x4_t, a: uint8x16_t, b: int8x16_t) -> int32x4_t {
	return _vusdotq_s32(acc, a, b)
}

// Unsigned-by-signed 8-bit matrix multiply-accumulate (2x8 * 8x2 -> 2x2).
//
// [Arm's documentation](https://developer.arm.com/architectures/instruction-sets/intrinsics/vusmmlaq_s32)
@(require_results, enable_target_feature = "i8mm")
vusmmlaq_s32 :: #force_inline proc "c" (acc: int32x4_t, a: uint8x16_t, b: int8x16_t) -> int32x4_t {
	return _vusmmlaq_s32(acc, a, b)
}

@(private, default_calling_convention = "none")
foreign _ {
	@(link_name = "llvm.aarch64.neon.sdot.v2i32.v8i8")
	_vdot_s32 :: proc(acc: int32x2_t, a, b: int8x8_t) -> int32x2_t ---
	@(link_name = "llvm.aarch64.neon.sdot.v4i32.v16i8")
	_vdotq_s32 :: proc(acc: int32x4_t, a, b: int8x16_t) -> int32x4_t ---
	@(link_name = "llvm.aarch64.neon.udot.v2i32.v8i8")
	_vdot_u32 :: proc(acc: uint32x2_t, a, b: uint8x8_t) -> uint32x2_t ---
	@(link_name = "llvm.aarch64.neon.udot.v4i32.v16i8")
	_vdotq_u32 :: proc(acc: uint32x4_t, a, b: uint8x16_t) -> uint32x4_t ---
	@(link_name = "llvm.aarch64.neon.usdot.v2i32.v8i8")
	_vusdot_s32 :: proc(acc: int32x2_t, a: uint8x8_t, b: int8x8_t) -> int32x2_t ---
	@(link_name = "llvm.aarch64.neon.usdot.v4i32.v16i8")
	_vusdotq_s32 :: proc(acc: int32x4_t, a: uint8x16_t, b: int8x16_t) -> int32x4_t ---
	@(link_name = "llvm.aarch64.neon.usmmla.v4i32.v16i8")
	_vusmmlaq_s32 :: proc(acc: int32x4_t, a: uint8x16_t, b: int8x16_t) -> int32x4_t ---
}
