// Encoding/decoding and clobber verification for AVX2 integer additions and
// vmovdqu/vmovdqa memory-effect fixes.
// Expected byte sequences verified against `llvm-mc -triple=x86_64 -mattr=+avx2`.

package rexcode_x86_tests

import x86 "../"
import "core:fmt"

@(private="file")
bytes_eq :: proc(a, b: []u8) -> bool {
	if len(a) != len(b) { return false }
	for i in 0 ..< len(a) {
		if a[i] != b[i] { return false }
	}
	return true
}

@(private="file")
fmt_hex :: proc(b: []u8) -> string {
	s: string
	for x, i in b { s = fmt.tprintf("%s%s%02X", s, i > 0 ? " " : "", x) }
	return s
}

@(private="file")
expect_enc :: proc(name: string, inst: x86.Instruction, expected: []u8) {
	code: [16]u8
	relocs: [dynamic]x86.Relocation
	errs: [dynamic]x86.Error
	defer delete(relocs)
	defer delete(errs)

	insts := []x86.Instruction{inst}
	n, ok := x86.encode(insts, nil, code[:], &relocs, &errs)
	got := code[:n]

	if !ok {
		fmt.printf("%s[FAIL]%s %s - encode failed: %v\n", RED, RESET, name, errs)
		g_stats.failed += 1
		return
	}
	if !bytes_eq(got, expected) {
		fmt.printf("%s[FAIL]%s %s - got [%s] want [%s]\n", RED, RESET, name, fmt_hex(got), fmt_hex(expected))
		g_stats.failed += 1
		return
	}
	decoded: [dynamic]x86.Instruction
	info:    [dynamic]x86.Instruction_Info
	labels:  [dynamic]x86.Label_Definition
	derrs:   [dynamic]x86.Error
	defer delete(decoded)
	defer delete(info)
	defer delete(labels)
	defer delete(derrs)

	dn, dok := x86.decode(got, nil, &decoded, &info, &labels, &derrs)
	if !dok || len(decoded) != 1 || dn != n || decoded[0].mnemonic != inst.mnemonic {
		fmt.printf("%s[FAIL]%s %s - decode mismatch: ok=%v len=%d/%d count=%d errs=%v\n",
			RED, RESET, name, dok, dn, n, len(decoded), derrs)
		g_stats.failed += 1
		return
	}
	g_stats.passed += 1
}

@(private="file")
inst_v3 :: proc(m: x86.Mnemonic, d, s1, s2: x86.Register) -> x86.Instruction {
	return x86.Instruction{
		mnemonic      = m,
		operand_count = 3,
		ops           = {x86.op_reg(d), x86.op_reg(s1), x86.op_reg(s2), {}},
	}
}

@(private="file")
inst_v3_imm :: proc(m: x86.Mnemonic, d, s1: x86.Register, imm: u8) -> x86.Instruction {
	return x86.Instruction{
		mnemonic      = m,
		operand_count = 3,
		ops           = {x86.op_reg(d), x86.op_reg(s1), x86.op_imm8(i8(imm)), {}},
	}
}

@(private="file")
inst_v2_m :: proc(m: x86.Mnemonic, d: x86.Register, base: x86.Register, sz: u8) -> x86.Instruction {
	return x86.Instruction{
		mnemonic      = m,
		operand_count = 2,
		ops           = {x86.op_reg(d), x86.op_mem(x86.mem_base_only(base), sz), {}, {}},
	}
}

run_avx2_addition_tests :: proc() {
	before := g_stats.failed

	expect_enc("vpaddsb xmm0, xmm1, xmm2",  inst_v3(.VPADDSB,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xEC, 0xC2})
	expect_enc("vpaddsb ymm0, ymm1, ymm2",  inst_v3(.VPADDSB,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xEC, 0xC2})
	expect_enc("vpaddsw xmm0, xmm1, xmm2",  inst_v3(.VPADDSW,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xED, 0xC2})
	expect_enc("vpaddsw ymm0, ymm1, ymm2",  inst_v3(.VPADDSW,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xED, 0xC2})
	expect_enc("vpaddusb xmm0, xmm1, xmm2", inst_v3(.VPADDUSB, x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xDC, 0xC2})
	expect_enc("vpaddusb ymm0, ymm1, ymm2", inst_v3(.VPADDUSB, x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xDC, 0xC2})
	expect_enc("vpaddusw xmm0, xmm1, xmm2", inst_v3(.VPADDUSW, x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xDD, 0xC2})
	expect_enc("vpaddusw ymm0, ymm1, ymm2", inst_v3(.VPADDUSW, x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xDD, 0xC2})

	expect_enc("vpsubsb xmm0, xmm1, xmm2",  inst_v3(.VPSUBSB,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xE8, 0xC2})
	expect_enc("vpsubsb ymm0, ymm1, ymm2",  inst_v3(.VPSUBSB,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xE8, 0xC2})
	expect_enc("vpsubsw xmm0, xmm1, xmm2",  inst_v3(.VPSUBSW,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xE9, 0xC2})
	expect_enc("vpsubsw ymm0, ymm1, ymm2",  inst_v3(.VPSUBSW,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xE9, 0xC2})
	expect_enc("vpsubusb xmm0, xmm1, xmm2", inst_v3(.VPSUBUSB, x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xD8, 0xC2})
	expect_enc("vpsubusb ymm0, ymm1, ymm2", inst_v3(.VPSUBUSB, x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xD8, 0xC2})
	expect_enc("vpsubusw xmm0, xmm1, xmm2", inst_v3(.VPSUBUSW, x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xD9, 0xC2})
	expect_enc("vpsubusw ymm0, ymm1, ymm2", inst_v3(.VPSUBUSW, x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xD9, 0xC2})

	expect_enc("vpavgb xmm0, xmm1, xmm2",   inst_v3(.VPAVGB,   x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xE0, 0xC2})
	expect_enc("vpavgb ymm0, ymm1, ymm2",   inst_v3(.VPAVGB,   x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xE0, 0xC2})
	expect_enc("vpavgw xmm0, xmm1, xmm2",   inst_v3(.VPAVGW,   x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xE3, 0xC2})
	expect_enc("vpavgw ymm0, ymm1, ymm2",   inst_v3(.VPAVGW,   x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xE3, 0xC2})

	expect_enc("vpminsw xmm0, xmm1, xmm2",  inst_v3(.VPMINSW,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xEA, 0xC2})
	expect_enc("vpminsw ymm0, ymm1, ymm2",  inst_v3(.VPMINSW,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xEA, 0xC2})
	expect_enc("vpminub xmm0, xmm1, xmm2",  inst_v3(.VPMINUB,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xDA, 0xC2})
	expect_enc("vpminub ymm0, ymm1, ymm2",  inst_v3(.VPMINUB,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xDA, 0xC2})
	expect_enc("vpmaxsw xmm0, xmm1, xmm2",  inst_v3(.VPMAXSW,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xEE, 0xC2})
	expect_enc("vpmaxsw ymm0, ymm1, ymm2",  inst_v3(.VPMAXSW,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xEE, 0xC2})
	expect_enc("vpmaxub xmm0, xmm1, xmm2",  inst_v3(.VPMAXUB,  x86.XMM0, x86.XMM1, x86.XMM2), {0xC5, 0xF1, 0xDE, 0xC2})
	expect_enc("vpmaxub ymm0, ymm1, ymm2",  inst_v3(.VPMAXUB,  x86.YMM0, x86.YMM1, x86.YMM2), {0xC5, 0xF5, 0xDE, 0xC2})

	expect_enc("vpsrldq xmm0, xmm1, 5",     inst_v3_imm(.VPSRLDQ, x86.XMM0, x86.XMM1, 5), {0xC5, 0xF9, 0x73, 0xD9, 0x05})
	expect_enc("vpsrldq ymm0, ymm1, 5",     inst_v3_imm(.VPSRLDQ, x86.YMM0, x86.YMM1, 5), {0xC5, 0xFD, 0x73, 0xD9, 0x05})
	expect_enc("vpslldq xmm0, xmm1, 5",     inst_v3_imm(.VPSLLDQ, x86.XMM0, x86.XMM1, 5), {0xC5, 0xF9, 0x73, 0xF9, 0x05})
	expect_enc("vpslldq ymm0, ymm1, 5",     inst_v3_imm(.VPSLLDQ, x86.YMM0, x86.YMM1, 5), {0xC5, 0xFD, 0x73, 0xF9, 0x05})

	expect_enc("vpmovsxbq xmm0, [rax]:m16", inst_v2_m(.VPMOVSXBQ, x86.XMM0, x86.RAX, 2), {0xC4, 0xE2, 0x79, 0x22, 0x00})
	expect_enc("vpmovzxbq xmm0, [rax]:m16", inst_v2_m(.VPMOVZXBQ, x86.XMM0, x86.RAX, 2), {0xC4, 0xE2, 0x79, 0x32, 0x00})

	// Verify memory-operand form for vpaddsb.
	expect_enc("vpaddsb xmm0, xmm1, [rax]", x86.Instruction{
		mnemonic      = .VPADDSB,
		operand_count = 3,
		ops           = {x86.op_reg(x86.XMM0), x86.op_reg(x86.XMM1), x86.op_mem(x86.mem_base_only(x86.RAX), 16), {}},
	}, {0xC5, 0xF1, 0xEC, 0x00})
	expect_enc("vpaddsb ymm0, ymm1, [rax]", x86.Instruction{
		mnemonic      = .VPADDSB,
		operand_count = 3,
		ops           = {x86.op_reg(x86.YMM0), x86.op_reg(x86.YMM1), x86.op_mem(x86.mem_base_only(x86.RAX), 32), {}},
	}, {0xC5, 0xF5, 0xEC, 0x00})

	// Verify clobber metadata directly from the generated binary tables.
	runs := #load("../tables/x86.encode_runs.bin", []x86.Encode_Run)
	clobbers := #load("../tables/x86.clobber_forms.bin", []x86.Clobber)
	check_pair :: proc(name: string, m: x86.Mnemonic, runs: []x86.Encode_Run, clobbers: []x86.Clobber, expected_pairs: int) {
		r := runs[u16(m)]
		if int(r.count) != expected_pairs * 2 {
			fmt.printf("%s[FAIL]%s %s clobber count=%d want=%d\n", RED, RESET, name, r.count, expected_pairs * 2)
			g_stats.failed += 1
			return
		}
		for i in 0 ..< expected_pairs {
			ld := clobbers[r.start + u32(i*2)]
			st := clobbers[r.start + u32(i*2 + 1)]
			if !ld.reads_mem || ld.writes_mem {
				fmt.printf("%s[FAIL]%s %s[%d] load clobber rmem=%v wmem=%v want true/false\n",
					RED, RESET, name, i*2, ld.reads_mem, ld.writes_mem)
				g_stats.failed += 1
				return
			}
			if st.reads_mem || !st.writes_mem {
				fmt.printf("%s[FAIL]%s %s[%d] store clobber rmem=%v wmem=%v want false/true\n",
					RED, RESET, name, i*2 + 1, st.reads_mem, st.writes_mem)
				g_stats.failed += 1
				return
			}
		}
		g_stats.passed += 1
	}

	check_pair("vmovdqa",   .VMOVDQA,   runs, clobbers, 2)
	check_pair("vmovdqu",   .VMOVDQU,   runs, clobbers, 2)
	check_pair("vmovdqu8",  .VMOVDQU8,  runs, clobbers, 3)
	check_pair("vmovdqu16", .VMOVDQU16, runs, clobbers, 3)
	check_pair("vmovdqu32", .VMOVDQU32, runs, clobbers, 3)
	check_pair("vmovdqu64", .VMOVDQU64, runs, clobbers, 3)

	if g_stats.failed == before {
		fmt.printf("%s[PASS]%s AVX2 integer additions, vpmovsxbq/vpmovzxbq m16, and vmovdqu*/vmovdqa clobbers\n", GREEN, RESET)
	}
}
