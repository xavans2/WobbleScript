# WobbleScript formatter

`wobble format` uses the same C++ lexer as the compiler. It preserves strings
and source comments, normalizes token spacing and indentation, supports Allman
and K&R braces, and verifies that the formatted file has the same non-comment
token sequence before returning output. Invalid lexical input is reported and
files are left unchanged. Incomplete but lexically valid editor buffers can be
formatted.

## CLI

```sh
wobble format path/to/file.wbs       # format in place
wobble format .                      # format .wbs files under this directory
wobble format --check .              # exit 1 if any file needs formatting
wobble format --diff file.wbs        # show before/after preview
wobble format --stdout file.wbs      # write formatted contents to stdout
cat file.wbs | wobble format --stdin # format editor or pipe input
```

`--check` returns 0 when all files are formatted, 1 when changes are needed,
and 2 for invalid input, options, or I/O failures. In-place writes use a
temporary sibling file and replace the source only after formatting succeeds.
Directory traversal skips generated `Build`, `build`, `out`, package, and Git
folders.

## Project configuration

Place `.wobbleformat.json` or `wobbleformat.json` in the project root. The
nearest parent configuration is used. An explicit `--config path.json` takes
precedence over discovery. See [`wobbleformat.example.json`](wobbleformat.example.json)
and its [JSON schema](wobbleformat.schema.json).

Options are `indentStyle` (`spaces` or `tabs`), `indentWidth` (1–16),
`braceStyle` (`Allman` or `K&R`), `maxLineLength` (40–1000), `wrapLines`,
`spaceAroundOperators`, `spaceAfterComma`, `spaceInsideParentheses`,
`blankLineBetweenDeclarations`, `sortImports`, and `finalNewline`. Safe line wrapping occurs after commas in
parenthesized argument and parameter lists when enabled. Import/using sorting
only reorders adjacent, uncommented directive runs of the same kind and
indentation.

In VS Code, **Format Document** and **Format Selection** call the SDK
formatter. Format on Save works through the standard `editor.formatOnSave`
setting. **WobbleScript: Format Workspace** formats the active workspace tree.
The extension passes the current editor indentation and searches for the
project formatter file in the workspace path.
