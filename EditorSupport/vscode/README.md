# WobbleScript for VS Code

Extension identifier: `wobblelabs.wobblescript`.

The extension registers `.wbs` files, syntax coloring, language configuration, snippets, the repository's IntelliSense providers, compiler diagnostics in Problems, SDK detection, and commands to run/check/compile/build/debug/clean/create projects. Compiler checks use the real `wobble check --json` output.

## Install the extension

For local development, run `npm ci`, `npm run typecheck`, `npm run compile`, and `npm run package` from this folder. Install `wobblescript-0.1.0.vsix` through **Extensions: Install from VSIX...**. This package is unsigned and has not been published to the Marketplace. The package manifest is marked `UNLICENSED`; no project license has been selected.

Set `wobblescript.sdkPath` to the extracted SDK root or run **WobbleScript: Select SDK**. Automatic detection checks that setting, `WOBBLESCRIPT_HOME`, common user install folders, and PATH. The SDK is one combined `WobbleScript` executable; `compilerPath` and `runtimePath` can point to explicit CLI executables, but the runtime does not ship as a separate process. The extension never downloads or runs an installer.

## Commands

- **Run File** checks the open source file, then invokes the actual CLI/WVM in an integrated terminal.
- **Check File** publishes compiler errors and warnings into Problems.
- **Compile File** writes bytecode into `Build/`.
- **Build Project** invokes the `.wbsproj` builder with the configured debug or release settings.
- **Debug File** opens the existing interactive CLI debugger in a terminal.
- **Create Project** asks for a parent directory, project name, and console/windowed/empty template.
- **Select SDK**, **Locate SDK**, **Install SDK**, **Clean Project**, and **Open Documentation** provide SDK and project helpers.

The debugger is not a VS Code Debug Adapter Protocol server: VS Code breakpoint, call-stack, and variable panels are not connected. Native `.exe`/`.app` bundling and `wobble format` are also not available; compiler outputs are WBC bytecode for a compatible WVM.

To try language support from this repository, open the repo in VS Code, press F5, and select **Run WobbleScript IntelliSense**. In the Extension Development Host, open `Examples/hello.wbs` and try snippets such as `main`, `print`, and `if`.
