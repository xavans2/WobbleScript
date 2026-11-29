# WobbleScript SDK layout

The SDK is produced by the CMake install/CPack configuration. The current
runtime is embedded in the `WobbleScript` executable: it provides `run`,
`compile`, `build`, `debug`, and package-management commands. The built-in standard library is
registered in that executable, so no external standard-library data files are
needed at runtime. This project does not yet ship a standalone WVM library or
native embedding headers.

The CLI includes `wobble docs generate` for Markdown and offline searchable
HTML, `wobble docs check` for metadata and reference diagnostics, and
`wobble format` for syntax-aware formatting, project checks, and previews. The
SDK installs formatter and documentation guides and their configuration
examples under `share/wobblescript/docs/`.

The package manager uses project-local `packages/` directories, `wobble.lock`,
and a global package cache. Hosted registry transport is not included in this
SDK; use `WOBBLESCRIPT_REGISTRY` to point at a local development registry. See
`share/wobblescript/docs/PACKAGES.md` for details.
