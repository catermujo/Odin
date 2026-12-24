# Catermujo Odin fork

This fork carries language extensions, correctness fixes, and platform support for the monorepo. We submit independent fixes upstream where possible.

## Language extensions

- `#no_copy` checks that code does not copy a struct that owns resources, such as a mutex or arena.
- `-emit-downcast-assert` checks integer casts that can lose data. Use `#no_downcast_assert` for intentional truncation.
- Fixed arrays use stack-safe lowering and SIMD where applicable. Compound assignments can also operate on slices.
- Dense enum arrays support additional literals, slicing, and struct-of-arrays operations.
- A single-result call to a procedure with `#optional_ok` or `#optional_allocator_error` asserts on failure. Read the status result to handle failure.
- The checker skips signatures, bodies, and call arguments of disabled procedures.
- A lambda captures values or references. For example, `lambda[&x]() { x += 1 }` captures `x` by reference.
- `#trigger_location` adds use and import locations to compile-time `#assert` and `#panic` diagnostics.
- File-level `#+when` conditions can use package constants and imported constants.
- A `with` statement calls a procedure that has a `@(deferred_*)` attribute (`deferred_none`, `deferred_in`, `deferred_out`, `deferred_in_out`, or the `_by_ptr` form of the last three), directly or as the right-hand side of a declaration or assignment such as `with f := open(path) { ... }`. Its deferred procedure runs when the statement's block ends. Without a block, it runs at the end of the enclosing scope, as a plain call would. `-vet-require-with` (or `#+vet require-with`) requires every call to such a procedure to use `with`.
- Escape analysis warns on pointers or slices invalidated by reallocating or freeing their `[dynamic]T` or `map` container, and on `context.temp_allocator` allocations stored in globals or used after `free_all(context.temp_allocator)`.
- `@(guarded_by=mutex)` on globals and `#guarded_by(mutex)` on struct fields check that the named mutex is held on reads and writes using `@(synchronizes=...)` tracking.

## Platform support

- The compiler supports the RP2040 subtarget and includes linker and startup tests.
- macOS arm64 defaults to `-microarch:apple-m1`. iOS keeps the `generic` default. Darwin LTO passes the selected CPU to the linker.
- Windows directory entries preserve the literal spelling of extended-length paths, including trailing dots or spaces.
- `core:os.rename_atomic` replaces a same-volume path. On Windows, existing readers that share DELETE access retain the old file. The call opens the final source entry without following reparse points. It returns an error when the file system rejects POSIX replacement. It does not flush file data.
- The PNG loader can decode Apple CgBI files with `.png_cgbi_as_stored`. This option returns the stored channel values.
- The fork includes fixes for Wasm foreign imports, startup, and Emscripten allocation.

## Build and test

Use the build instructions for your host. Hydrate Git LFS files when your build uses a bundled library.

On macOS, run:

```sh
./build_odin.sh release
./odin test tests/internal -all-packages
./tests/core/download_assets.sh
./odin test tests/core/normal.odin -file -all-packages -define:ODIN_TEST_SLIM=true
```

With `-use-separate-modules`, workers declare types and procedures in parallel across LLVM modules.
The linker receives objects in stable module order regardless of worker completion order.

Set `ODIN_OBJECT_CACHE=1` to reuse object files in separate-module builds on supported hosts.
Odin checks the cache after cross-module analysis so an edit to a callee can invalidate its callers.
A hit skips LLVM optimization and object emission for that module.
For `odin build`, process exit reclaims LLVM memory for cache hits. `odin run` and `odin test` release it
before linking so the compiler does not hold it while the program runs.
On Windows, CodeView uses compact names for exceptionally long generated type descriptions and splits large
synthetic debug type records. These limits apply to debug metadata. The compiler retains the original enum members,
types, and object cache.
