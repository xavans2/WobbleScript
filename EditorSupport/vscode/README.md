# WobbleScript for VS Code

Extension identifier: `wobblabs.wobblescript`.

The extension registers `.wbs` files with syntax coloring, bracket/indent handling, snippets, IntelliSense, and compiler diagnostics in Problems. It also contributes a WobbleScript file icon theme, `.wbsproj` JSON validation/completion, workspace symbol completion, signature help, hover, go-to-definition, references, rename, document outline, folding, and a brace-based indentation formatter. SDK detection and commands run/check/compile/build/debug/clean/create projects. Compiler checks use the real `wobble check --json` output.

## Install the extension

For local development, run `npm ci`, `npm run typecheck`, `npm run compile`, and `npm run package` from this folder. Install `wobblescript-26.0.2.vsix` through **Extensions: Install from VSIX...**. This package is unsigned and has not been published to the Marketplace. The package manifest is marked `UNLICENSED`; no project license has been selected.

Set `wobblescript.sdkPath` to the extracted SDK root or run **WobbleScript: Select SDK**. Automatic detection checks that setting, `WOBBLESCRIPT_HOME`, common user install folders, and PATH. The SDK is one combined `WobbleScript` executable; `compilerPath` and `runtimePath` can point to explicit CLI executables, but the runtime does not ship as a separate process. The extension never downloads or runs an installer.

To show the `.wbs` file icon, choose **WobbleScript: Select File Icon Theme** and select **WobbleScript Icons**. VS Code allows an extension to contribute an icon theme, but does not let an extension silently switch the user's global icon theme.

## Commands

- **Run File** checks the open source file, then invokes the actual CLI/WVM in an integrated terminal.
- **Check File** publishes compiler errors and warnings into Problems.
- **Compile File** writes bytecode into `Build/`.
- **Build Project** invokes the `.wbsproj` builder with the configured debug or release settings.
- **Debug File** opens the existing interactive CLI debugger in a terminal.
- **Create Project** asks for a parent directory, project name, and console/windowed/empty template.
- **Select SDK**, **Locate SDK**, **Install SDK**, **Clean Project**, and **Open Documentation** provide SDK and project helpers.

The debugger is not a VS Code Debug Adapter Protocol server: VS Code breakpoint, call-stack, and variable panels are not connected. The CLI `wobble format` command and native `.exe`/`.app` bundling are not available; compiler outputs are WBC bytecode for a compatible WVM. The editor's Format Document action only reindents braces and does not reflow statements.

## Package commands

The command palette includes package search, add/remove, update, list, check,
and restore actions. These call the configured SDK CLI in the active project.
Completion in the `.wbsproj` `dependencies` object uses packages already
installed in the project. See [the package manager guide](../../Documentation/PACKAGES.md)
for registry setup and current local-only registry support.

To try language support from this repository, open the repo in VS Code, press F5, and select **Run WobbleScript IntelliSense**. In the Extension Development Host, open `Examples/hello.wbs` and try snippets such as `main`, `print`, and `if`.
