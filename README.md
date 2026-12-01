# Odin Catermujo fork

This is an light fork of the compiler. Our goal is to get as much of the mods here merged in one way or the other and
try out ideas that work well for math-heavy code while getting as much safety as possible in debug builds.

## Features

- Reintroduction of #no_copy attribute which vets copying structs at compile-time. Very useful for mutexes and arenas
  which cannot be safely copied. (Won't be upstreamed)
- `-emit-downcast-assert` wraps every possible wrong integer cast so you get proper assertions when numbers don't fit
  nicely (can be bypassed using `#no_downcast_assert`, exports `ODIN_DOWNCAST_ASSERT` constant too).
- Better array programming: first we avoid copying arrays to the stack when doing broadcasting operations which allows
  you to use any array size you need. Bonus features: can do array-programming on slices + auto SIMD-unrolls in the compiler.
- Operator overloading (with `@(operator)` annotation). Supported ops: `+`, `-`, `*`, `/` and container getter `[]`,
  setter `[]=` and iteration `in`.
- `#optional_{ok,allocator_error}` emits assertions when the optional parameter is ignored.
- We completely skip checking `@(disabled)` procs when they are disabled. Allows more confident use of the feature.
- Clojure support `x: int; y := lambda[&x]() { x += 1 }`
- Better support for wasm and emscripten.
- More freedom to slice and do array programming with dense zero-start enum arrays
- Compile-time `#assert`/`#panic` traces.
- Minor improvements to comp-time (`where` expressions actually change what can be returned).
- Generic `#+when` for gating an entire file.
- Policy-driven scope exits (replaces `@(deferred_*)`): `.explicit` needs to create a scope with either `if`, `for` or
  `with` (new). `.implicit` keeps current behavior.
- macOS arm64 builds default to `-microarch:apple-m1`, as clang does: every arm64 Mac has an M1 or newer. iOS keeps
  `generic`. Darwin LTO links pass the final microarchitecture to the linker (`-Wl,-mcpu,<cpu>`). Without it, ld64 and
  ld64.lld generate the code for their own default CPU (`cyclone` on arm64), and `-microarch` has no effect on it.
- Many fixes, see tree from `upstream/master..origin/master`.
- `core:os.rename_atomic` replaces a same-volume pathname while existing DELETE-sharing Windows readers retain
  the old file. Windows uses `FileRenameInfoEx` POSIX replacement; unsupported OS/filesystem operations return errors
  without a retry or classic-rename fallback. This does not flush data. Native coverage currently verifies Windows
  with NTFS, including open readers, rejected non-DELETE-sharing readers, Unicode relative names, and long paths.
  The final source entry is opened without following reparse points; directory moves retain native restrictions.
  Native entry coverage verifies nonempty directory moves and file, dangling and directory symlinks with unchanged referents.
  Optional native symlink regression coverage requires existing symlink-creation privileges and is requested with
  `-define:TEST_WINDOWS_SYMLINK_RENAME=true`; unavailable privilege is a reported failure, never a skipped pass.
- On Windows, long paths ending in a dot or space keep that literal spelling. Directory entries under that
  component carry an extended `File_Info.fullpath` so callers can reopen the same file.
