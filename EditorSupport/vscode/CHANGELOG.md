# Changelog

# 26.0.7
- Added the SDK-backed syntax-aware formatter to Format Document and Format Selection.
- Added workspace formatting, project formatter configuration, and standard Format on Save support.
- Added semantic token coloring, `///` hover documentation, debounced live diagnostics, and nested-call signature parameter tracking.

## 26.0.6

- Added the AST-based documentation generator with `///` comments, Markdown, and offline searchable HTML output.
- Added `wobble docs generate` and `wobble docs check`, package and built-in API documentation, and optional non-executing example validation.
- Added VS Code commands to generate, preview, and check documentation, plus a declaration documentation-comment quick fix.

## 26.0.5

- Added the opt-in WVM runtime profiler and profiling commands.
- Added JSON profiling reports and scheduler worker timing statistics.
- Keep the regular quickened execution path separate from the profiled path.
- Scale Wm drawing coordinates to the full window output when the window is resized or enters fullscreen/borderless mode.
- Make borderless mode cover the active display and restore the prior windowed size and position when returning to windowed mode.

## 26.0.3

- Updated the extension package to match WobbleScript 26.0.3.
- Added SemVer package resolution, local registry support, safe package archives, project-local installs, checksummed lock files, cache management, and package CLI commands.
- Integrated locked package entry points with the existing import resolver.
- Added package manifest schema, VS Code package actions, dependency completion, and missing-import quick fixes.
- Documented the local registry and the hosted registry protocol; HTTPS registry transport is not yet available.

## 26.0.1

- Added WobbleScript language support, snippets, and the existing IntelliSense providers.
- Added the WobbleScript file icon theme, `.wbsproj` schema support, workspace autocomplete, signature help, symbol navigation, rename, folding, and richer syntax scopes.
- Added CLI diagnostics, SDK discovery, and Run, Compile, Build, Check, Debug, Clean, and project creation commands.
- Documented current CLI-debugger and native application packaging limitations.
