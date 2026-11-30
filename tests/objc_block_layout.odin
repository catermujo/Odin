// Calls blocks through the layout of the Apple Block ABI, as the Objective-C runtime does.
package main

import "base:intrinsics"
import "core:fmt"
import "core:os"
import NS "core:sys/darwin/Foundation"

foreign import system "system:System"

foreign system {
	_Block_copy    :: proc "c" (block: rawptr) -> rawptr ---
	_Block_release :: proc "c" (block: rawptr) ---
}

// The header that every block starts with.
Block_Header :: struct {
	isa:        rawptr,
	flags:      i32,
	reserved:   i32,
	invoke:     rawptr,
	descriptor: ^Block_Descriptor,
}

Block_Descriptor :: struct {
	reserved: uint,
	size:     uint,
}

Big :: struct {
	a, b, c: int,
}

plain :: proc "c" (x: i32) -> i32 {
	return x + 1
}

with_capture :: proc "c" (x: i32, delta: int) -> i32 {
	return x + i32(delta)
}

with_big_capture :: proc "c" (x: i32, big: Big) -> i32 {
	return x + i32(big.a + big.b + big.c)
}

with_context :: proc(x: i32, delta: int) -> i32 {
	return x + i32(delta) + i32(context.user_index)
}

with_object :: proc "c" (x: i32, object: ^NS.Object) -> i32 {
	return x + (object != nil ? 4 : 0)
}

call :: proc(block: rawptr, x: i32) -> i32 {
	header := (^Block_Header)(block)
	invoke := (proc "c" (block: rawptr, x: i32) -> i32)(header.invoke)
	return invoke(block, x)
}

retain_count :: proc(object: ^NS.Object) -> int {
	return int(intrinsics.objc_send(uint, object, "retainCount"))
}

failed := false

expect :: proc(name: string, got, want: int) {
	if got != want {
		fmt.printfln("FAIL %s: got %d, want %d", name, got, want)
		failed = true
	}
}

// The heap copy uses the size in the descriptor, so it proves that the size covers the captures.
check :: proc(name: string, block: rawptr, size: int, want: i32) {
	header := (^Block_Header)(block)
	expect(fmt.tprintf("%s size", name), int(header.descriptor.size), size)
	expect(fmt.tprintf("%s descriptor reserved", name), int(header.descriptor.reserved), 0)
	expect(fmt.tprintf("%s direct call", name), int(call(block, 40)), int(want))
	copied := _Block_copy(block)
	expect(fmt.tprintf("%s copied call", name), int(call(copied, 40)), int(want))
	_Block_release(copied)
}

main :: proc() {
	header := size_of(Block_Header)

	// A block from a plain procedure captures nothing, so the compiler emits it as a global literal.
	check("global", intrinsics.objc_block(plain), header, 41)

	delta := 2
	check("capture", intrinsics.objc_block(delta, with_capture), header + size_of(int), 42)

	big := Big{1, 2, 3}
	check("big capture", intrinsics.objc_block(big, with_big_capture), header + size_of(Big), 46)

	context.user_index = 5
	check(
		"context",
		intrinsics.objc_block(delta, with_context),
		header + size_of(context) + size_of(int),
		47,
	)

	// A captured object gives the descriptor copy and dispose helpers. The copy must hold the object.
	object := NS.Object.alloc()->init()
	before := retain_count(object)
	copied := _Block_copy(intrinsics.objc_block(object, with_object))
	expect("object held by copy", retain_count(object), before + 1)
	expect("object copied call", int(call(copied, 40)), 44)
	_Block_release(copied)
	expect("object released", retain_count(object), before)

	if failed {
		os.exit(1)
	}
	fmt.println("ok")
}
