# WobbleScript SDK layout

The SDK is produced by the CMake install/CPack configuration. The current
runtime is embedded in the `WobbleScript` executable: it provides `run`,
`compile`, `build`, and `debug` commands. The built-in standard library is
registered in that executable, so no external standard-library data files are
needed at runtime. This project does not yet ship a standalone WVM library or
native embedding headers.
