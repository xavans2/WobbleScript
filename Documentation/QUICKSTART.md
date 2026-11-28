# WobbleScript quick start

## Install and check the SDK

Download the matching package from the [SDK artifacts table in the main README](../README.md#download-the-sdk) and unpack it. This version is available as a GitHub Actions artifact rather than a permanent GitHub Release; artifacts expire after 90 days. Packages built from this source tree are unsigned and have not been notarized.

- **Windows:** Unzip to a user-writable folder such as `%LOCALAPPDATA%\\WobbleScript-SDK`, then add its `bin` folder to your user PATH. The `.cmd` wrappers work in Command Prompt and PowerShell. No installer or automatic PATH changes are included.
- **macOS:** Unzip to a user-writable folder. Add `export PATH="/path/to/WobbleScript-SDK/bin:$PATH"` to `~/.zshrc` (or the shell startup file you use), then reopen the terminal. Builds are not signed or notarized; the archive does not bypass Gatekeeper.
- **Linux:** Extract with `tar -xzf WobbleScript-SDK-*.tar.gz` and add the resulting `bin` folder to PATH in your shell profile. To inspect shared-library dependencies, use `ldd bin/WobbleScript`; on macOS use `otool -L bin/WobbleScript`. SDL2 is optional, required only for Wm desktop windows.

Run `wobble --version` and `wobble doctor`. The compiler and WVM currently ship in one `WobbleScript` executable; the `wobblec`, `wvm`, and `wobble-debug` wrappers route to that same CLI. The standard library is built into it.

## Create and run a project

```sh
wobble new HelloWorld
cd HelloWorld
wobble build .
wobble run Build/HelloWorld.wbc
```

To create a windowed template, use `wobble new MyWindow --template windowed`. It checks whether the SDK was built with SDL2 before opening a window. The empty template contains a project file and a minimal valid entry script.

## VS Code

Open `EditorSupport/vscode` in VS Code, run `npm install`, then `npm run compile`. Package locally with `npm run package` (requires the development dependency install) and install the resulting `.vsix` using **Extensions: Install from VSIX**. The extension id is `wobblabs.wobblescript`. Set `wobblescript.sdkPath` to the SDK root or run **WobbleScript: Select SDK**. Run/check/build commands use the real CLI; compiler JSON diagnostics appear in Problems.

The existing debugger is an interactive CLI debugger. This extension launches it in a terminal; DAP breakpoints and native VS Code call-stack integration are not implemented. `wobble format` and standalone `.exe`/`.app` bundling are also not implemented. `compile` and `build` output WBC bytecode that requires a compatible WVM.

## Packages

See the [package manager guide](PACKAGES.md) for local registry setup, package
creation, dependency constraints, install/update/restore commands, package
archives, and the current hosted-registry status.

## Build from source

On a machine with CMake 3.20+, a C++20 compiler, and Ninja:

```sh
cmake --preset macos-arm-release # or linux-release
cmake --build --preset macos-arm-release
ctest --preset macos-arm-release
cpack --config out/build/macos-arm-release/CPackConfig.cmake
```

Use `windows-release`, `macos-intel-release`, or `linux-release` on the matching host. Cross-architecture presets need the named native or cross compiler and are not universal cross-compilers. The macOS universal preset requires an SDK/dependency set that supports both architectures. No cross-platform binaries are produced by this source checkout until CI/release jobs run.

## Current distribution limits

The package contains one combined compiler/runtime CLI, bytecode, templates, examples, and documentation. There are no separate VM/runtime libraries for embedding. WBC uses versioned, fixed-width little-endian serialization; the reader supports WBC versions 1 and 2 and rejects unsupported versions. The SDK currently has no license grant because no project license has been selected; third-party SDL2 redistribution is not bundled. Do not redistribute the source or binary until licensing and dependency redistribution terms are decided.
