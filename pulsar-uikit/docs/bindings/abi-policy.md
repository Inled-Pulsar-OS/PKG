# ABI and versioning policy

Three version numbers exist; they move independently.

| What | Where | Example | Changes when |
|---|---|---|---|
| The toolkit | `uikit_version_string()`, `pulsar-uikit` package | `0.5.0` | every release |
| The C++ ABI | `libuikit.so.0` (soname) | `0` | C++ ABI breaks (not covered by this page) |
| The **C ABI** | `UIKIT_C_ABI_VERSION`, `libuikit_c.so.<major>` | `1.0` | see below |

## Why a separate `libuikit_c.so`

The C API lives in its own shared object, not inside `libuikit.so`, for three reasons.

1. **The soname must follow the interface people compile against.** `libuikit.so.0` is a C++ library: its ABI is bound
   to the compiler, the standard library and the layout of every class in the headers. The C layer promises something
   much stronger (function signatures and enum values never change within a major). Giving it its own soname,
   `libuikit_c.so.1`, lets the two evolve separately, and no existing application that links `libuikit.so.0` is touched.
2. **It hides the C++.** `libuikit_c` links `libuikit` privately, with hidden visibility and a version script
   (`src/capi/uikit_c.map`) that exports only `uikit_*`. A test (`uikit_c_symbols`) fails if a C++ symbol leaks or if
   a declared function is missing. The Python and Rust bindings therefore cannot depend on any C++ layout, even by accident.
3. **Installing it costs nothing.** It is built and installed together with the toolkit (option `UIKIT_BUILD_C_API`,
   on by default, and only with `UIKIT_SHARED`) and ships in the same package.

The price: `libuikit_c.so.1` is built against one exact release of `libuikit` and must be upgraded **together** with
it; both come from the same package, so that is automatic. Do not mix a `libuikit_c` with a `libuikit` of another release.

## The C ABI version

`UIKIT_C_ABI_VERSION = (major << 16) | minor`, defined in `uikit_c.h`, also returned by `uikit_c_abi_version()` at run
time. `uikit_c_abi_compatible(expected)` is true when the major is the same and the library's minor is not lower than
`expected`'s. `UIKIT_C_CHECK_ABI()` does it with the version of the header you compiled against. The Python package and the Rust
crate check this when they load, and fail with a clear error (`AbiMismatchError`, `ErrorKind::AbiMismatch`).

**Within one major (`libuikit_c.so.1`) only these changes are allowed, and they bump the minor:**

* new functions;
* new enumerators at the end of an enum (existing numbers never change; new icons are appended);
* new fields at the end of a struct that carries `struct_size` (`UikitWindowOptions`): the library reads only the fields
  the caller's `struct_size` covers;
* new bits in a flags enum.

**Never within a major:** removing or renaming a function, changing a signature, changing a number, changing the
meaning of an argument or of a return value, changing ownership rules, moving a field.

A breaking change makes a new major: the header says `UIKIT_C_ABI_VERSION_MAJOR 2`, the file is `libuikit_c.so.2`, the CMake package
version follows (`find_package(uikit-c 2.0)`), and `libuikit_c.so.1` may be shipped next to it for a while by a compat package.

The CMake package `uikit-c` has version **1.0**, the C ABI version, with `SameMajorVersion` compatibility. The
pkg-config file `uikit-c.pc` reports the toolkit's version (`pkg-config --modversion uikit-c` is `0.5.0`) and the C ABI
as a variable: `pkg-config --variable=abi_version uikit-c` is `1.0`.

## What the guard rails are

* `uikit_c_symbols` (ctest): exported symbols are exactly the header's functions.
* `uikit_bindings_in_sync`: the Python and Rust declarations are regenerated from the header and compared.
* `static_assert`s in `src/capi` tie every C enum to its C++ counterpart: reordering a C++ enum breaks the build
  instead of the ABI.
* Reviewing a change to `uikit_c.h`: *is it append-only?* If not, it is a new major.
