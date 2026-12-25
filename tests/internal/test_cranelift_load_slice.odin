package test_internal

import "core:testing"

@(private="file")
LOAD_CONST_BYTES :: #load("test_cranelift_load_slice.odin", []byte)

@(private="file")
LOAD_CONST_U32 :: #load("test_cranelift_load_slice.odin", []u32)

@(rodata, private="file")
load_ro_bytes := #load("test_cranelift_load_slice.odin", []byte)

@(private="file")
load_rw_bytes := #load("test_cranelift_load_slice.odin", []byte)

@(rodata, private="file")
load_ro_u32 := #load("test_cranelift_load_slice.odin", []u32)

@(private="file")
load_str := #load("test_cranelift_load_slice.odin", string)

@(private="file")
load_u8_arr: [5]u8 = "hello"

@(private="file")
Load_Holder :: struct {
	data: []byte,
	tag:  u32,
}

@(private="file")
load_holder := Load_Holder{
	data = #load("test_cranelift_load_slice.odin", []byte),
	tag  = 7,
}

@(test)
test_cranelift_load_slice_globals :: proc(t: ^testing.T) {
	const_bytes := LOAD_CONST_BYTES
	testing.expect(t, len(const_bytes) > 16)
	testing.expect_value(t, len(load_ro_bytes), len(const_bytes))
	testing.expect_value(t, len(load_rw_bytes), len(const_bytes))
	testing.expect_value(t, load_ro_bytes[0], const_bytes[0])
	testing.expect_value(t, load_rw_bytes[0], const_bytes[0])
	testing.expect_value(t, load_ro_bytes[len(load_ro_bytes) - 1], const_bytes[len(const_bytes) - 1])

	expected_u32_len := len(const_bytes) / 4
	testing.expect_value(t, len(LOAD_CONST_U32), expected_u32_len)
	testing.expect_value(t, len(load_ro_u32), expected_u32_len)
	testing.expect_value(t, uintptr(raw_data(LOAD_CONST_U32)) % 4, uintptr(0))
	testing.expect_value(t, uintptr(raw_data(load_ro_u32)) % 4, uintptr(0))

	expected_w0 := u32(const_bytes[0]) | (u32(const_bytes[1]) << 8) | (u32(const_bytes[2]) << 16) | (u32(const_bytes[3]) << 24)
	testing.expect_value(t, LOAD_CONST_U32[0], expected_w0)
	testing.expect_value(t, load_ro_u32[0], expected_w0)

	testing.expect_value(t, len(load_holder.data), len(const_bytes))
	testing.expect_value(t, load_holder.data[0], const_bytes[0])
	testing.expect_value(t, load_holder.tag, u32(7))

	testing.expect_value(t, len(load_str), len(const_bytes))
	testing.expect_value(t, load_str[0], const_bytes[0])
	testing.expect_value(t, string(load_u8_arr[:]), "hello")
}
