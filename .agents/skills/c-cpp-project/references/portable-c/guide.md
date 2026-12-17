---
name: portable-c
description: Porting legacy C/C++ code to portable ISO C11 with a clean module layout. Use when porting, splitting or restructuring a legacy file into modules, writing new C11 modules, or removing Windows-, MSVC- or compiler-specific code from C.
---

# Portable C11

Target: ISO C11, no compiler extensions. A module builds warning-free on gcc and clang on Linux, MinGW and
clang-cl for Windows, and `aarch64-linux-gnu-gcc` for the Raspberry Pi 5.

Use only local tools and documentation. Read [c-cpp](../c-cpp/guide.md) and [secure-c](../secure-c/guide.md) once for C ports.
For Arduino, apply this layout to the portable C core only. Keep the sketch and board adapters in the existing build.

## Module layout

```
<module>/
  CMakeLists.txt
  include/<module>/<module>.h   public API only: types, functions, ownership comments
  src/<module>.c                portable logic, no OS headers
  src/platform/<module>_win32.c   one file per platform, behind src/platform/<module>_platform.h
  src/platform/<module>_posix.c
  tests/test_<module>.cpp       GoogleTest via extern "C"
```

```cmake
add_library(<module> src/<module>.c $<IF:$<BOOL:${WIN32}>,src/platform/<module>_win32.c,src/platform/<module>_posix.c>)
target_include_directories(<module> PUBLIC include PRIVATE src)
set_target_properties(<module> PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_options(<module> PRIVATE "$<IF:$<C_COMPILER_ID:MSVC>,/W4,-Wall;-Wextra;-Wpedantic>")
```

## Porting steps (in order, one commit each where practical)

1. **Characterise**: write tests that pin down what the legacy code does today, including odd behaviour. Port
   first, fix bugs in separate commits.
2. **Isolate the platform**: move every OS, compiler or hardware call (Win32, vendor SDKs, serial, timers,
   threads) behind a small `*_platform.h` interface. The test build supplies a fake.
3. **Move** code into the layout above. Keep names and behaviour; renames come after the tests pass.
4. **Fix the types** with the rules below.
5. **Build on every target you can reach** with [local checks](../c-cpp/checks.md), then run the tests.

## Rules

- **Types**: `<stdint.h>` fixed-width integers for anything with a size on the wire or disk, `size_t` for sizes and
  indices, `<stdbool.h>` `bool`. No implicit `int`, no K&R declarations, a prototype for every function.
- **Linkage and state**: `static` for file-local functions and data. No mutable globals: state lives in a context
  struct the caller creates (`foo_create`/`foo_destroy` or `foo_init`/`foo_deinit`) and passes in.
- **Ownership** is written in the header beside each function: who allocates, who frees, and whether a pointer is
  borrowed or kept.
- **Errors**: return an `enum` status (`FOO_OK = 0`, ...). Results come back through out-parameters. Check every
  return value of the platform layer.
- **Memory and strings**: bounded functions only (`snprintf`, never `sprintf`/`strcpy`/`gets`). Check
  multiplication before `malloc(n * size)`. Prefer caller-owned storage. Use fixed capacity after initialization.
  Release resources in reverse order on every error path. Use a cleanup helper or structured branches instead of `goto`.
- **Wire data**: never `#pragma pack` a struct and cast a buffer to it. Read and write fields byte by byte with
  explicit byte order, behind `foo_read_u16_be()`-style helpers.
- **MSVC compatibility**: no VLAs (MSVC has none), no `<threads.h>` (use the platform layer), no GNU
  `__attribute__` or statement expressions. Export symbols through one `FOO_API` macro in an export header.
  clang-cl needs `/std:c11`.
- **Preprocessor**: `#if`/`#ifdef` only for the platform layer and the export macro. Constants are `enum` or
  `static const`, not `#define`, except where a constant expression is required in C.

## Done when

- Warning-free with `-Wall -Wextra -Wpedantic` on gcc and clang (Linux)
- MinGW compile check passes when MinGW is installed; otherwise say it was not run
- No OS header outside `src/platform/`; `include/` exposes no platform types
- Run clang-tidy and the [host checks](../c-cpp/checks.md) on characterization and new tests. Keep sanitizers out of firmware and release builds.
- Behaviour that only the real target can show (MSVC build, hardware, vendor SDKs) is listed as not
  verified
