#+build arm64
package test_internal

import "core:testing"

// MOVZ/MOVN/MOVK store their shift operand as a 2-bit hw index (0..3),
// which must print as `lsl #0`, `lsl #16`, `lsl #32`, or `lsl #48`.
@(test)
test_asm_arm64_mov_wide :: proc(t: ^testing.T) {
	movz32_0 :: asm() -> (r: u32) { movz r, 0x1234, 0 }
	movz32_1 :: asm() -> (r: u32) { movz r, 0x1234, 1 }
	movn32_0 :: asm() -> (r: u32) { movn r, 0x00ff, 0 }
	movn32_1 :: asm() -> (r: u32) { movn r, 0x00ff, 1 }
	movk32   :: asm() -> (r: u32) {
		movz r, 0x5678, 0
		movk r, 0x1234, 1
	}

	movz64_0 :: asm() -> (r: u64) { movz r, 0x1234, 0 }
	movz64_1 :: asm() -> (r: u64) { movz r, 0x1234, 1 }
	movz64_2 :: asm() -> (r: u64) { movz r, 0x1234, 2 }
	movz64_3 :: asm() -> (r: u64) { movz r, 0x1234, 3 }
	movn64_0 :: asm() -> (r: u64) { movn r, 0x00ff, 0 }
	movn64_1 :: asm() -> (r: u64) { movn r, 0x00ff, 1 }
	movn64_2 :: asm() -> (r: u64) { movn r, 0x00ff, 2 }
	movn64_3 :: asm() -> (r: u64) { movn r, 0x00ff, 3 }
	movk64   :: asm() -> (r: u64) {
		movz r, 0xcdef, 0
		movk r, 0x89ab, 1
		movk r, 0x4567, 2
		movk r, 0x0123, 3
	}

	movz64_param :: asm($imm, $hw: u64) -> (r: u64) { movz r, imm, hw }
	movn64_param :: asm($imm, $hw: u64) -> (r: u64) { movn r, imm, hw }
	movk64_param :: asm($imm, $hw: u64) -> (r: u64) {
		movz r, 0x1111, 0
		movk r, imm, hw
	}

	testing.expect_value(t, movz32_0(), u32(0x0000_1234))
	testing.expect_value(t, movz32_1(), u32(0x1234_0000))
	testing.expect_value(t, movn32_0(), ~u32(0x0000_00ff))
	testing.expect_value(t, movn32_1(), ~u32(0x00ff_0000))
	testing.expect_value(t, movk32(),   u32(0x1234_5678))

	testing.expect_value(t, movz64_0(), u64(0x0000_0000_0000_1234))
	testing.expect_value(t, movz64_1(), u64(0x0000_0000_1234_0000))
	testing.expect_value(t, movz64_2(), u64(0x0000_1234_0000_0000))
	testing.expect_value(t, movz64_3(), u64(0x1234_0000_0000_0000))
	testing.expect_value(t, movn64_0(), ~u64(0x0000_0000_0000_00ff))
	testing.expect_value(t, movn64_1(), ~u64(0x0000_0000_00ff_0000))
	testing.expect_value(t, movn64_2(), ~u64(0x0000_00ff_0000_0000))
	testing.expect_value(t, movn64_3(), ~u64(0x00ff_0000_0000_0000))
	testing.expect_value(t, movk64(),   u64(0x0123_4567_89ab_cdef))

	testing.expect_value(t, movz64_param(0xabcd, 2), u64(0x0000_abcd_0000_0000))
	testing.expect_value(t, movn64_param(0x00ff, 3), ~u64(0x00ff_0000_0000_0000))
	testing.expect_value(t, movk64_param(0x2222, 1), u64(0x0000_0000_2222_1111))
}
