# Local SDK packaging and releases

Set the semantic version on the first line of `cmake/version.txt`, configure and test on each target runner, then run `cpack` from the configured build directory. Calculate checksums with `shasum -a 256 <archive>` on macOS or `sha256sum <archive>` on Linux; use `Get-FileHash -Algorithm SHA256 <archive>` on Windows. Keep generated archives and `.sha256` files together.

The GitHub Actions workflow builds and uploads CI artifacts for review. It does not publish to the VS Code Marketplace. Marketplace publication, code signing, notarization, and automated GitHub Releases require credentials and release configuration and are not performed by this repository workflow.

# 26.0.7

- Added the C++ WobbleScript source formatter, CLI formatting and check modes,
  project formatting configuration, safe import sorting, and editor formatting.
- Improved VS Code semantic highlighting, documentation hovers, signature help,
  and change-triggered diagnostics without replacing the existing provider layer.
- Updated the compiler, SDK metadata, and VS Code extension to 26.0.7.

## 26.0.6

Added the AST-based documentation generator. It reads `///` documentation
comments, produces Markdown and offline searchable HTML, checks metadata and
references, can include the standard-library API catalog, and offers optional
parse/semantic validation for examples without executing them. The CLI supports
project and package documentation; the VS Code extension can generate, preview,
and check docs. See [the generator guide](GENERATOR.md).
