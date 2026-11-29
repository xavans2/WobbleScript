# Documentation generator

WobbleScript builds project API documentation from the existing lexer, parser,
and AST. It does not execute source programs or documentation examples.

## Comments

Place `///` comments immediately above a namespace, class, method, function,
field, constant, variable, import, or using declaration. Ordinary `//` and
`/* ... */` comments remain compiler comments and are ignored by the generator.

```wbs
/// Adds two values and returns the result.
/// @param left First value.
/// @param right Second value.
/// @returns The sum of both inputs.
/// @example
/// int total = Add(5, 3);
/// @remarks Integer overflow follows the normal WobbleScript rules.
/// @warning Inputs are not clamped.
/// @deprecated Use the application's checked-add helper instead.
/// @throws An application-specific error if the result cannot be represented.
/// @author Wobblabs
/// @version 26.0.6
/// @see Math
public int Add(int left, int right) { return left + right; }
```

Supported tags are `@param`, `@return`/`@returns`, `@example`, `@remarks`,
`@warning`, `@throws`/`@exception`, `@deprecated`, `@author`, `@version`, and
`@see`. Prose before the first tag is the description. Parameter names and
types come from the parsed declaration; parameter descriptions come from
`@param`. Missing prose remains visibly undocumented.

The current grammar has namespaces, classes, functions/methods, fields,
variables, constants, imports, and using declarations. It does not currently
have struct, enum, interface, or property declarations, so those are not
invented by the generator.

## CLI

```sh
wobble docs generate . --format markdown
wobble docs generate project.wbsproj --format html -o site
wobble docs generate package.wbspkg --format all --include-private
wobble docs generate . --sdk
wobble docs check . --warn-undocumented
wobble docs check . --check-examples
```

Formats are `markdown`, `html`, and `all`. `all` writes Markdown pages and an
offline `index.html`. The HTML includes responsive navigation, light/dark
system themes, code blocks, and local client-side search; it makes no network
requests. The generated site can be opened directly from disk. `docs serve` is
not included because the output is static and works offline.

`--check-examples` parses and semantically analyzes each documented snippet in
a temporary in-memory wrapper. It never runs the snippets. `docs check`
reports missing declaration docs when requested, missing parameter/return
descriptions, and unresolved `@see` references. It does not fail the check for
missing-documentation warnings; malformed source, invalid examples, and broken
references do fail.

Project input can be a source file, a directory containing `project.wbsproj`,
or a `.wbsproj` file. Package input can be a package directory or its
`.wbspkg` manifest; source is read from `src/` when present. The package
manifest's name, version, description, dependencies, and README are included.
`--sdk` adds built-ins from the runtime's real `StandardLibrary` catalog and
built-in type list. Catalog entries without descriptions are marked
undocumented rather than given generated prose.

## Configuration

Place `wbsdoc.json` or `.wbsdoc.json` in the project root, or pass `--config`.
CLI flags override config values.

```json
{
  "projectName": "My Game",
  "description": "Gameplay and tools API.",
  "version": "1.0.0",
  "author": "Studio",
  "homepage": "https://example.invalid",
  "outputDirectory": "docs",
  "formats": ["markdown", "html"],
  "includeNamespaces": ["Game", "Tools"],
  "navigation": ["Game", "Tools"],
  "sourceDirectories": ["src"],
  "exclude": ["src/Generated/**"],
  "theme": "auto",
  "template": "docs-template.html",
  "includePrivate": false,
  "includeBuiltins": false,
  "warnUndocumented": true,
  "validateExamples": false
}
```

The generator uses `projectName`, `description`, `version`, `author`,
`homepage`, `outputDirectory`, `formats`, `includeNamespaces`, `theme`,
`template`, `includePrivate`, `includeBuiltins`, `warnUndocumented`, and
`validateExamples`. `sourceDirectories` and `exclude` filter package source
discovery and documented source declarations. Project source discovery follows
the project's `.wbsproj` configuration and import resolver, then applies these
documentation filters. Unsupported template placeholders are kept as literal
text. HTML templates may use `{{title}}`, `{{description}}`, and `{{content}}`.

Markdown output consists of `index.md`, `api-reference.md`, and pages under
`namespaces/`. HTML output is the single offline `index.html` file. Generated
names and type signatures are cross-linked by stable anchors where possible;
unresolved `@see` links are reported by `docs check`.

## VS Code and SDK

The VS Code extension provides **WobbleScript: Generate Project
Documentation**, **Preview Generated Documentation**, and **Check
Documentation**. A quick fix offers **Add WobbleScript documentation comment**
for declarations without a preceding `///`. Generation runs through the
selected SDK. The generator library and this guide are installed with the SDK.
