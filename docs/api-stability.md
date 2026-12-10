# API stability

Three surfaces are public: the C++ interface in `include/qvntuner/*.hpp`, the C interface in `include/qvntuner/qvntuner.h` with the shared library `qvntuner`, and the HTTP interface of the `qvntuner` host, specified in [native-api.md](native-api.md). Everything else is internal and may change in any release, a minor one included: the sources under `src/`, every header outside `include/qvntuner/`, the static libraries and CMake targets of the build, and every symbol the shared library does not list in `src/cabi/exports.txt`.

## Before 1.0.0

The library is at version 0.x. A minor release may change a public surface, and its entry in the changelog says what changed. The interfaces take the rules below from 1.0.0 on.

## From 1.0.0

| Surface | Version it carries | Stays the same within a major |
|---|---|---|
| C++ interface | The library version | Names, signatures and meaning of what the headers declare; an enumeration only gains values at its end |
| C interface | `QVN_ABI_MAJOR` and `QVN_ABI_MINOR`, read with `qvn_abi_version` | Every function and constant, the layout of every structure up to the size it was released with, the number and the code of every status |
| HTTP interface | The `/api/v1/` routes, version 1 | Routes, fields and error codes of version 1 |

The C interface adds functions, constants and fields at the end of a structure in a minor release and raises `QVN_ABI_MINOR`. A caller built against an older header keeps working, since each structure carries its size, the library reads no field past it and fills no more than the caller declared. A removal or a change of meaning needs a new major: `QVN_ABI_MAJOR` rises and so does the soname, `libqvntuner.so.1` becoming `libqvntuner.so.2`, so that a program built against one major never loads the other by mistake. On Windows the file name does not carry the major, so a program calls qvn_abi_version before anything else, as [c-api.md](c-api.md) says.

A status keeps its number and its text for good. A new refusal gets a new number, one above the last, and a new value of `qvntuner::Error`; the two tables are the same list, one value apart. A program treats a status it does not know as a failure and may log `qvn_status_code` for it.

The constants of a `QVN_*` group, such as the codecs or the kinds of component, may gain values in a minor release. A program treats a value it does not know as the unrecognised value of its group.

The rules of ownership, of texts and of threads in [c-api.md](c-api.md) are part of the contract, and so are the codes of the statuses. The text of a log line and of an error message is not: it may change in any release.

The C interface supports 64-bit targets only, and the layout of each structure is fixed by `static_assert` in the header.

## Deprecation

A function, constant or field is deprecated in a minor release: the header marks it, the changelog names it under Deprecated, and it keeps working until the next major release removes it. Nothing a documented use depends on is removed in a minor release.

## What the C interface leaves out

Recordings, the list of devices, the passport of a device and the server are in the C++ interface and not yet in the C one. Their statuses exist in the table, so the table stays one list, and no function of the C interface returns them yet. They join in a minor release.

## The language of the C interface

The header stays within C11, which is the promise to a program of any later C and to C++; it does not use the keywords of C23 (`nullptr`, `bool`, `constexpr`), which a C11 compiler would refuse. The C that the project itself writes against it is C23.

## Known limits

A text ends at its first zero byte, so a name or a title that a broadcaster wrote with a zero byte inside reads shorter in C, and never longer. `qvn_text_size` counts every byte of a document the library writes, which holds no zero byte.

## How it is checked

The export list is versioned in `src/cabi/exports.txt`. One test compares it with the functions the header declares and another with what the built library exports, so a function cannot be added or leaked without a change to the list. The layout assertions run whenever the header is compiled, as C11, as C23 and as C++. A test names every `qvntuner::Error` and its status, and fails when the C++ interface gains a value the C one lacks. The checks do not compare two builds of the library with each other; no ABI diff tool is pinned yet.