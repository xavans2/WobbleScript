# Platform and packaging notes

The codebase uses C++20, CMake, and the standard library for compiler, project paths, bytecode, and VM operations. Platform presets cover Windows x64/ARM64, macOS Intel/Apple Silicon/universal, Linux x64, and an opt-in Linux ARM64 cross toolchain. Those presets express build configurations; they do not provide foreign toolchains. Validate each target on its native runner before calling it supported for release.

WBC serialization is explicitly little-endian with fixed-width fields and a file-format version. It contains IDs/indices and debug source paths, not native pointers or raw C++ structs. The reader rejects unsupported headers and versions rather than executing them.

Wm depends on the optional SDL2 backend for desktop windows. Builds without SDL2 retain the injectable/no-device backend, and `wobble doctor` reports this. No OS window abstraction backend for Win32/Cocoa/X11/Wayland is implemented directly.

SDK packages are CPack ZIP archives on Windows/macOS and TGZ on Linux. Unsigned/unnotarized status is explicit. Project outputs are WBC bytecode, not a native standalone application. Build artifacts need a compatible WobbleScript CLI/WVM to execute.
