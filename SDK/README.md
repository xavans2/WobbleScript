# WobbleScript SDK layout

The SDK is produced by the CMake install/CPack configuration. The current
runtime is embedded in the `WobbleScript` executable: it provides `run`,
`compile`, `build`, `debug`, and package-management commands. The built-in standard library is
registered in that executable, so no external standard-library data files are
needed at runtime. This project does not yet ship a standalone WVM library or
native embedding headers.

The package manager uses project-local `packages/` directories, `wobble.lock`,
and a global package cache. Hosted registry transport is not included in this
SDK; use `WOBBLESCRIPT_REGISTRY` to point at a local development registry. See
`share/wobblescript/docs/PACKAGES.md` for details.
