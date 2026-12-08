# circc

`circc` is a work-in-progress CIR-to-C translator based on LLVM/ClangIR
23.1.2. The translator lowers a growing CIR subset through MLIR's EmitC dialect
and emits C11/C17/C23 or C++ source. C-compatible runtime code is the primary
output goal; the default remains C++17 for command-line compatibility.

## Toolchain

Pixi pins the bootstrap compiler, linker, and LLVM host tools to 23.1.2 on Windows
x86-64 and Linux x86-64. CMake selects the Pixi compilers and Python by
absolute path so host installations cannot leak into the build. CMake uses
Ninja and sccache.

```console
pixi install
```

Windows builds use the MSVC ABI and require the Visual Studio 2022 Build Tools
and a Windows SDK to be installed on the host.

## Build

For CIR development, build `circc` as an LLVM external project. The initial
cache enables Clang, MLIR, CIR, assertions, the host target, and sccache. Pixi's
LLD is used as the linker, but the LLD subproject is not built.

```console
pixi run build
```

The pinned LLVM checkout is stored in `.deps/llvm-project` and the build tree
in `build`. Both are intentionally ignored by Git. The resulting program is in
`build/bin`.

The tasks form a dependency chain, so `pixi run build` fetches and configures
LLVM when needed. The `fetch-llvm` and `configure` stages can also be run
individually. To reuse an existing LLVM checkout, place the `llvmorg-23.1.2`
tree at `.deps/llvm-project` before running any of the tasks.

To build a Clang that can generate CIR, use the same LLVM checkout and build
tree. The existing configuration enables CIR and uses sccache for both C and
C++ compilation:

```console
pixi run build-clang
pixi run clang-cir -fclangir -emit-cir -S input.c -o input.cir
```

`clang-cir` runs the locally built compiler in the Pixi environment. The
packaged Pixi Clang remains the bootstrap compiler used to build the project.

## Command line

`circc` uses subcommands and long options. The `translate` interface emits
source through MLIR's EmitC backend.
After building, run it through Pixi so its runtime libraries are available.

```console
pixi run circc help
pixi run circc help translate
pixi run circc version
pixi run circc translate --input=input.cir --output=output.c --language=c17
```

`--language` accepts `c11`, `c17`, `c23`, `c++11`, `c++14`, `c++17`, `c++20`,
`c++23`, and `c++26`. The default is `c++17`. The selected standard controls
identifier validation and boolean support. C11/C17 output includes
`<stdbool.h>`; null pointers use `NULL` with `<stddef.h>` in every mode.

## Translation coverage

Translation focuses on runtime behavior. Compile-time evaluation and branch
selection belong to the Clang/ClangIR frontend: emitted code uses computed
values and selected runtime branches, without reconstructing metaprogramming
syntax. Template support is deferred until symbol naming and mangling policy
have been agreed.

The supported subset includes fundamental 8/16/32/64-bit integers, booleans,
float/double, scalar pointers, globals, direct calls, scalar conversions,
arithmetic, comparisons, bitwise operations, and shifts. Integer operations
retain CIR wrapping semantics, including narrow integer multiplication.
Internal functions become `static` definitions and declarations, including
recursive calls. Source symbols named `v` followed only by decimal digits are
rejected because they can conflict with generated local names.

`void*` values and `void**` slots support ordinary scalar storage and operations,
including mutable null globals, record fields, and scope/conditional results.
Named incomplete record pointers also support scope/conditional results. Bare
void values and storage remain unsupported. Bitcasts accept supported data
pointers with an immediate `void` pointee at either endpoint or identical types;
they transport address bits. Memory accesses require live, compatible, naturally
aligned objects; endpoint checks do not validate provenance or aliasing. Function
pointer endpoints, other bitcasts, broader pointer reinterpretation/load models,
and pointer/integer casts remain unsupported.

Fixed one-dimensional arrays of fundamental integer, boolean, float, and double
elements support uninitialized local storage, typed finite constant-list global
definitions, canonical zero initialization, and external declarations. Ordinary
local constant initialization through a private immutable frontend backing global
and one initialization copy becomes typed element stores at that copy's original
location. Partial lists receive a typed zero suffix; long implicit suffixes use a
compact loop. General array values and array copies remain unsupported.

Fundamental signed/unsigned 8-bit array initializers also accept typed StringAttr
byte prefixes. The complete initializer must exactly match storage; the prefix
array must use the same element type and its extent must equal the decoded byte
count. The nonnegative signed zero suffix must exactly fill the remaining
extent. Bytes become numeric int8_t/uint8_t initializers and local stores, with
no transcoding or implicit terminator. Embedded NUL and high-byte bits are
preserved; signed high bytes use negative numeric values. Work and generated
initializer size depend on explicit payload, with omitted zeros handled by the
existing zero-initialization path.

Immutable private `.str` and canonical `.str.positive_decimal` byte-array
definitions with checked StringAttr or zero initializers retain one object per
surviving CIR global. Empty/all-NUL literals may use zero initialization.
Only exact flat, unflagged global addresses with the existing checked array
storage users are admitted; scalar pointers then use ordinary lowering.
Module/location metadata references, nested or unknown symbol scopes, and other
symbol uses are rejected before array mutation. On the owned clone, deterministic
`circc_string_N` internal storage names skip all original source symbols and
planned names. Storage remains constant with private IR visibility; dso_local
continues to follow the existing recompilation policy. Repeated references keep
the same object identity, distinct globals are not pooled, and unused literal
storage remains valid. These generated names identify internal storage only;
public source names and instantiated-symbol mangling gain no new policy.
CIR integer types do not retain plain-char or encoding-origin distinctions, and
scalar pointers do not recover source const qualification. Emitted storage is
constant; accesses must continue to obey immutable/live-object semantics.

Extents and total element storage bytes must be positive and fit in signed 64
bits. Initializer copies additionally require a byte count representable by both
uint32_t and unsigned. Array storage accepts natural element alignment, or
alignment 16 for at least 16 bytes of elements. Aligned locals use a private
wrapper with an aligned native array field; only that real array is exposed to
element operations, so element stride and array size remain unchanged. A local
wrapper's padded storage size must also fit in signed 64 bits. Generated wrapper
tags encode the element type and extent; conflicting source symbols are rejected.
Array decay and element-address operations yield ordinary element pointers.
Element-address calculations use the same flat 64-bit address profile as pointer
arithmetic, without runtime bounds checks. Runtime indices must be 64-bit;
direct 8/16/32-bit integer literals are also supported.

Named, flat records with scalar/pointer or positive fixed rank-one primitive
array fields become C-compatible `struct` declarations. Array fields remain
native `T[N]` with natural element alignment, including fields of at least 16
bytes; standalone alignment-16 wrappers do not apply to fields. Complete record
layout bytes, including implicit padding, must fit both uint32_t and unsigned
before CIR size/offset queries. Checked direct array member addresses support
only decay and element addresses, then ordinary scalar element loads/stores.
Whole-array addresses cannot escape, and array members are not aggregate values.

Out-of-line nonvirtual methods and custom constructors become ordinary functions
with explicit object pointers. Scalar constructor body writes use the existing
operations; member aggregate constant stores, backing copies, and whole-array
member copies remain unsupported. Existing scalar field extraction and
whole-record values, loads/stores, calls, returns, and block arguments remain
supported. Whole-record copies use `memmove` of native sizeof, including padding
and self-copy. Record names encode the CIR kind and name; fields use storage
indices. This representation does not establish a template mangling policy.

Structured scopes, if/else, conditional expressions, while/do/for loops,
ordinary integer switches, break/continue, and early returns are normalized on
a copy of the input module.
Conditional expressions preserve short-circuit evaluation. The caller's module
is unchanged by translation. Non-escaping scalar const locals initialized from
literal values are folded before normalization. Proven immutable slots for
incoming pointer/reference parameters are replaced with their arguments, and
strictly validated frontend constructor aliases are resolved on the copy.

Switches accept fundamental 8/16/32/64-bit integer selectors and direct single,
grouped, and default cases. Dispatch preserves a single selector evaluation,
lexical fallthrough, and branch arguments. Break targets the nearest loop or
switch; continue targets a loop body across intervening switches. Range cases,
statements before cases, and indirect case labels remain unsupported.

Aggregate array values and general array copies, non-byte StringAttr storage,
other array shapes, and aggregate array member operations remain unsupported.
Constant-address GlobalView initializers, pointer-global string initializers,
byte intrinsics, and general libc bindings require separate support. Nested
records by value, unions, packed or over-aligned record layouts, visible bitfield
operations, nontrivial destruction, other const allocas, dynamic allocas,
indirect calls, and ABI-specific interfaces remain unsupported.
Inheritance, virtual dispatch, exceptions, and templates are outside the
implemented subset. Validation uses the surviving CIR; it cannot recover source
distinctions erased by the frontend. This is not yet general C++23 coverage.

The frontend input contract is the supported subset of the pinned compiler's
ordinary `-O0 -fclangir -emit-cir` output. Translation emits source for
recompilation; it does not preserve an original target's ABI, linker names, or
arbitrary target-specific attributes. DSO-local binding is selected again during
recompilation; the original non-preemption and relocation policy is not
preserved. Current layout checks assume conventional
64-bit scalar/pointer alignment. Explicit incompatible DLTI layouts are
rejected, as are inherited layouts on modules passed through the API. Pointer
stride and difference use unsigned address arithmetic rather than typed C
pointer arithmetic, preserving discarded out-of-bounds computations without
introducing eager undefined behavior. This assumes flat
integral 64-bit pointers/indices and implementation-defined conversions on the
recompilation target that preserve data pointer address bits through `uint64_t`,
including null and unused misaligned pointer conversions. Runtime stride counts
must be 64-bit; narrower literal counts are also supported. Record, array, void,
and function terminal pointees remain unsupported by pointer arithmetic,
including pointer chains such as `void**`.

The pinned ClangIR frontend does not implement the MSVC C++ ABI. Header-free
C++23 examples can be generated on Windows with an explicit Itanium target:

```console
pixi run build-clang
pixi run clang-cir --target=x86_64-unknown-linux-gnu -std=c++23 -fclangir -emit-cir input.cpp -o input.cir
pixi run circc translate --input=input.cir --output=output.c --language=c17
```

Run `pixi run tests` for the regression suite. When `build/bin/clang`
is available, the suite also runs C++23 frontend round trips, including
nonvirtual objects recompiled and executed as C11/C17/C23 and C++17/C++23. Build it
first with `pixi run build-clang` to enable those tests.

## Contributing

Development workflow and coding conventions are documented in
[AGENTS.md](./AGENTS.md). Human-facing contribution and commit-message policy
is in [CONTRIBUTING.md](./CONTRIBUTING.md).
