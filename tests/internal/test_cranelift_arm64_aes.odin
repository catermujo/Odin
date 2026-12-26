#+build darwin arm64
package test_internal

import simd_arm "core:simd/arm"
import "core:testing"

@(test, enable_target_feature = "aes")
test_cranelift_arm64_aes_shims :: proc(t: ^testing.T) {
	data := simd_arm.uint8x16_t{0x32, 0x43, 0xf6, 0xa8, 0x88, 0x5a, 0x30, 0x8d, 0x31, 0x31, 0x98, 0xa2, 0xe0, 0x37, 0x07, 0x34}
	key  := simd_arm.uint8x16_t{0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c}
	zero := simd_arm.uint8x16_t{}

	mixed := simd_arm.vaesmcq_u8(data)
	restored := simd_arm.vaesimcq_u8(mixed)
	testing.expect_value(t, transmute([16]u8)restored, transmute([16]u8)data)

	enc := simd_arm.vaeseq_u8(data, key)
	dec := simd_arm.vaesdq_u8(enc, zero)
	expected := transmute([16]u8)data
	key_bytes := transmute([16]u8)key
	for i in 0..<16 {
		expected[i] ~= key_bytes[i]
	}
	testing.expect_value(t, transmute([16]u8)dec, expected)
}
