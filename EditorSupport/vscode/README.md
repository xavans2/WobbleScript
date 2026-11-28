# WobbleScript support for VS Code and Cursor

This extension adds `.wbs` language recognition, syntax highlighting, IntelliSense,
comment commands, bracket matching, and automatic closing pairs. IntelliSense
offers WobbleScript keywords, built-in types and functions, symbols found in the
current file, class members after `.`, function signatures while typing calls,
and hover details for known symbols and built-ins. It uses the syntax currently
supported by the WobbleScript v0.1 lexer and semantic analyzer.

The repository also configures a WobbleScript file icon for the `vscode-icons`
file icon theme. The workspace settings point to the icon in
`.vscode/vsicons-custom-icons`. After opening this workspace, run **Apply Icons
Customization** once from the VS Code Command Palette to refresh the file icons.

## Try it from this repository

1. Open the repository in VS Code or Cursor.
2. Open the Run and Debug panel.
3. Select **Run WobbleScript IntelliSense** and press **F5**.
4. In the Extension Development Host window, open `Examples/hello.wbs`; type
   `print(`, a function name, or `.` after an object to see suggestions.

## Install for normal use

Package this folder as a VS Code extension with `vsce`, then install the
generated `.vsix` using the editor's **Install from VSIX...** command. The same
VSIX can be installed in Cursor from its Extensions panel.
