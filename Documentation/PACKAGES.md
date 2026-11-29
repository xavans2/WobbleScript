# WobbleScript packages

The package manager is part of the existing `WobbleScript` CLI. Packages are
installed into the current project at `packages/<name>/<version>`. The project
manifest stores dependency constraints in `project.wbsproj`, and exact package
versions and SHA-256 checksums are recorded in `wobble.lock`.

## Local registry status

The default registry URL is `https://packages.wobblabs.dev`. The package
manager currently supports local registries for development. Point
`WOBBLESCRIPT_REGISTRY` at a directory containing
`packages/<name>/<version>/<name>.wbspkg` and package files. A local registry
can be populated with the explicit, confirmation-protected `wobble publish`
command.

The planned hosted registry URL is `https://packages.wobblabs.dev`; no registry
server or HTTPS client is available in this SDK yet. Setting the environment
variable to an HTTPS URL returns a clear unsupported-transport error. The CLI
does not invent search results or report a remote publish as successful.

The HTTP protocol is designed around these endpoints:

| Method | Endpoint | Response |
| --- | --- | --- |
| `GET` | `/v1/search?q=<query>` | `{ "packages": [{ "name": "...", "description": "..." }] }` |
| `GET` | `/v1/packages/<name>` | package metadata and available versions |
| `GET` | `/v1/packages/<name>/<version>` | manifest, dependencies, archive URL, SHA-256, docs, repository, license, author |
| `GET` | `/v1/packages/<name>/<version>/archive` | `.wpk` archive bytes |
| `PUT` | `/v1/packages/<name>/<version>` | authenticated publish of metadata and archive |

All hosted endpoints must use HTTPS. The server must reject duplicate package
versions, validate package archives and checksums, and accept bearer tokens
without echoing them in responses or logs. This protocol is documentation for a
future service; the current client is local-only.

## Package manifest

Create a starter package with `wobble new package Physics`. Its manifest is
`Physics.wbspkg` JSON:

```json
{
  "name": "Physics",
  "version": "1.2.0",
  "description": "Physics helpers",
  "author": "Wobblabs",
  "license": "MIT",
  "documentation": "https://example.invalid/physics/docs",
  "repository": "https://example.invalid/physics",
  "entry": "src/Physics.wbs",
  "dependencies": { "MathUtils": "^1.0.0" },
  "optionalDependencies": {},
  "platforms": ["any"],
  "files": ["src/**", "README.md", "LICENSE"],
  "keywords": ["physics", "game"]
}
```

`name` and `version` are required. Names use letters, digits, `.`, `_`, or `-`.
Package versions use semantic versioning: `major.minor.patch`, optionally with
prerelease and build metadata. Version constraints support exact versions,
comparators such as `>=1.0.0 <2.0.0`, caret (`^1.2.0`), tilde (`~1.2.0`),
wildcards (`1.2.x`, `1.x`, `*`), and `||` alternatives. The resolver picks the
highest compatible version and reports a conflict when one package would need
two incompatible versions. Dependency cycles are rejected.

## Install, update, and restore

```sh
wobble search physics
wobble info Physics
wobble add Physics@^1.2.0
wobble list
wobble check
wobble update                 # resolve newer compatible versions
wobble update Physics         # update this direct dependency
wobble remove Physics
wobble restore                # restore exact versions from wobble.lock
wobble cache clean
```

`install` is an alias for adding a dependency to the current project. Both
`install Physics` and `add Physics@^1.2.0` update the project manifest and
install packages. `restore` requires a valid lock file and never selects a new
version. It checks each locked package's version constraint and checksum before
installing. Packages are copied into a staging directory before the project
package directory is updated. Modified installed package directories are not
silently overwritten.

The local cache is under `~/.cache/wobblescript/packages` (or the Windows local
application data directory). Set `WOBBLESCRIPT_CACHE` to override it. Cache
entries are verified against their package checksum; corrupted entries are
discarded. No install scripts run, and package binaries are never executed.

Project package dependencies use an object while older module dependency arrays
remain supported:

```json
{
  "name": "MyGame",
  "version": "26.0.4",
  "entry": "Main.wbs",
  "sourceDirectories": ["."],
  "output": "Build/MyGame.wbc",
  "dependencies": {
    "Physics": "^1.2.0",
    "Audio": "2.0.1",
    "MathUtils": ">=1.0.0 <2.0.0"
  }
}
```

## Package imports and lock format

An installed package's `entry` file is loaded by the existing import resolver.
For example, with `"Physics": "^1.2.0"` in the project:

```wbs
import Physics;
```

The resolver uses the exact version in `wobble.lock`, and package modules join
the same compiler module graph as project source. Dependencies declared by a
package are resolved recursively through the configured local registry.

The lock file is JSON with a `lockVersion` and a package map. Each entry records
the exact version, local registry-relative source, SHA-256 checksum, and direct
dependency names. Commit `wobble.lock` so teammates restore the same graph.

## Pack and local publish

```sh
wobble pack --list
wobble pack
wobble install ../Physics-1.2.0.wpk
wobble publish
```

`wobble pack --list` previews selected files. `wobble pack` writes a
deterministic `.wpk` archive next to the package project.
It contains sorted relative paths, per-file SHA-256 digests, and no timestamps.
The archive uses a documented WPKG0001 binary container, not ZIP. The installer
checks path traversal, duplicates, entry checksums, a 64 MiB per-file limit,
and a 512 MiB total limit before extraction. `files` patterns select package
content; common build folders, credentials, keys, and bytecode are excluded.
Installing an archive adds its package to the local registry and warns that it
is untrusted. No package scripts are run.

`wobble publish` validates the local package and asks for confirmation before
copying it into the configured local registry. Hosted authentication, secure
credential storage, remote version conflict checks, and remote publishing are
not implemented until a WobbleLabs registry service exists.

## Current limitations

- Registry search, metadata, downloads, and publishing operate on the local
  directory registry only. HTTPS transport and concurrent download
  cancellation are future work.
- The resolver deliberately selects only one version of a package name per
  project and reports incompatible constraints instead of shadowing versions.
- Local package archives are uncompressed custom `.wpk` files.
- There is no automatic package installation script execution, as a security
  measure.
