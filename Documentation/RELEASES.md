# Local SDK packaging and releases

Set the semantic version on the first line of `cmake/version.txt`, configure and test on each target runner, then run `cpack` from the configured build directory. Calculate checksums with `shasum -a 256 <archive>` on macOS or `sha256sum <archive>` on Linux; use `Get-FileHash -Algorithm SHA256 <archive>` on Windows. Keep generated archives and `.sha256` files together.

The GitHub Actions workflow builds and uploads CI artifacts for review. It does not publish to the VS Code Marketplace. Marketplace publication, code signing, notarization, and automated GitHub Releases require credentials and release configuration and are not performed by this repository workflow.
