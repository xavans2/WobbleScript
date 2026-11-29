import * as vscode from 'vscode';
import * as path from 'node:path';
import * as fs from 'node:fs';
import { execFile } from 'node:child_process';

type JsonDiagnostic = { severity: 'error' | 'warning' | 'information'; file: string; line: number; column: number; message: string; code: string };
const diagnostics = vscode.languages.createDiagnosticCollection('wobblescript');
let activeContext: vscode.ExtensionContext;

function setting<T>(key: string, fallback: T): T {
  return vscode.workspace.getConfiguration('wobblescript').get<T>(key, fallback);
}
function executableName(): string { return process.platform === 'win32' ? 'WobbleScript.exe' : 'WobbleScript'; }
function sdkCandidates(): string[] {
  const roots: string[] = [];
  const configured = setting<string>('sdkPath', '');
  if (configured) roots.push(configured);
  if (process.env.WOBBLESCRIPT_HOME) roots.push(process.env.WOBBLESCRIPT_HOME);
  const home = process.env.HOME || process.env.USERPROFILE || '';
  if (home) roots.push(path.join(home, 'WobbleScript-SDK'), path.join(home, '.local', 'share', 'wobblescript'));
  if (process.env.ProgramFiles) roots.push(path.join(process.env.ProgramFiles, 'WobbleScript-SDK'));
  roots.push('/usr/local/lib/wobblescript', '/opt/wobblescript', '/Applications/WobbleScript-SDK');
  const extensionRoot = path.resolve(activeContext.extensionPath, '..', '..');
  roots.push(extensionRoot);
  return [...new Set(roots)];
}
function resolveExecutable(kind: 'compiler' | 'runtime' = 'compiler'): string | undefined {
  const configured = setting<string>(kind === 'compiler' ? 'compilerPath' : 'runtimePath', '');
  const sdk = setting<string>('sdkPath', '');
  const autoDetect = setting('autoDetectSdk', true);
  const names = process.platform === 'win32' ? ['WobbleScript.exe', 'wobble.exe'] : ['WobbleScript', 'wobble'];
  const candidates = configured ? [configured] : [];
  const roots = autoDetect ? (sdk ? [sdk, ...sdkCandidates()] : sdkCandidates()) : (sdk ? [sdk] : []);
  for (const root of roots) {
    for (const name of names) candidates.push(path.join(root, 'bin', name), path.join(root, name));
  }
  if (autoDetect) {
    const fromPath = process.platform === 'win32' ? (process.env.PATH || '').split(';') : (process.env.PATH || '').split(':');
    for (const directory of fromPath) for (const name of names) candidates.push(path.join(directory, name));
  }
  return candidates.find(candidate => fs.existsSync(candidate) && fs.statSync(candidate).isFile());
}
async function requireSdk(): Promise<string | undefined> {
  const exe = resolveExecutable();
  if (exe) return exe;
  const choice = await vscode.window.showErrorMessage('WobbleScript SDK was not found. Select an installed SDK or open the download page.', 'Locate SDK', 'Install SDK');
  if (choice === 'Locate SDK') await vscode.commands.executeCommand('wobblescript.locateSdk');
  if (choice === 'Install SDK') await vscode.commands.executeCommand('wobblescript.installSdk');
  return undefined;
}
function execute(exe: string, args: string[], cwd?: string): Promise<{ stdout: string; stderr: string; code: number }> {
  return new Promise(resolve => execFile(exe, args, { cwd, windowsHide: true, maxBuffer: 8 * 1024 * 1024 }, (error, stdout, stderr) => {
    const code = error && 'code' in error && typeof error.code === 'number' ? error.code : (error ? 1 : 0);
    resolve({ stdout: String(stdout), stderr: String(stderr), code });
  }));
}
function targetFile(): vscode.TextDocument | undefined {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== 'wobblescript') { void vscode.window.showWarningMessage('Open a .wbs file first.'); return undefined; }
  return editor.document;
}
function parseDiagnostics(output: string, fallback: vscode.Uri): vscode.Diagnostic[] {
  const result: vscode.Diagnostic[] = [];
  for (const line of output.split(/\r?\n/)) {
    if (!line.startsWith('{')) continue;
    try {
      const d = JSON.parse(line) as JsonDiagnostic;
      if (!d.message || !d.file) continue;
      const uri = path.isAbsolute(d.file) ? vscode.Uri.file(d.file) : vscode.Uri.file(path.resolve(vscode.workspace.getWorkspaceFolder(fallback)?.uri.fsPath || process.cwd(), d.file));
      const range = new vscode.Range(Math.max(0, d.line - 1), Math.max(0, d.column - 1), Math.max(0, d.line - 1), Math.max(0, d.column));
      const severity = d.severity === 'warning' ? vscode.DiagnosticSeverity.Warning : d.severity === 'information' ? vscode.DiagnosticSeverity.Information : vscode.DiagnosticSeverity.Error;
      const item = new vscode.Diagnostic(range, d.message, severity);
      item.code = d.code;
      item.source = 'WobbleScript';
      (item as vscode.Diagnostic & { targetUri?: vscode.Uri }).targetUri = uri;
      if (uri.toString() === fallback.toString()) result.push(item);
      else diagnostics.set(uri, [...(diagnostics.get(uri) || []), item]);
    } catch { /* Ignore non-JSON compiler output. */ }
  }
  return result;
}
async function checkDocument(document: vscode.TextDocument): Promise<boolean> {
  if (!setting('enableDiagnostics', true) || document.languageId !== 'wobblescript' || document.isUntitled) return true;
  const exe = await requireSdk();
  if (!exe) return false;
  const result = await execute(exe, ['check', document.uri.fsPath, '--json'], vscode.workspace.getWorkspaceFolder(document.uri)?.uri.fsPath);
  const parsed = parseDiagnostics(result.stderr + '\n' + result.stdout, document.uri);
  diagnostics.set(document.uri, parsed);
  return result.code === 0;
}
function terminal(name: string, cwd: string): vscode.Terminal {
  const term = vscode.window.createTerminal({ name, cwd }); term.show(); return term;
}
function projectFolder(): string | undefined {
  const workspace = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
  if (!workspace) return undefined;
  return fs.existsSync(path.join(workspace, 'project.wbsproj')) ? workspace : undefined;
}
async function runPackageCommand(args: string[]): Promise<void> {
  const root = projectFolder();
  if (!root) { vscode.window.showWarningMessage('Open a folder containing project.wbsproj first.'); return; }
  const exe = await requireSdk(); if (!exe) return;
  const result = await execute(exe, args, root);
  const output = vscode.window.createOutputChannel('WobbleScript Packages');
  output.clear(); output.appendLine(`$ wobble ${args.join(' ')}`);
  if (result.stdout) output.append(result.stdout);
  if (result.stderr) output.append(result.stderr);
  output.show(true);
  if (result.code === 0) vscode.window.showInformationMessage('WobbleScript package command completed.');
  else vscode.window.showErrorMessage('WobbleScript package command failed. See the WobbleScript Packages output.');
}
function addCommand(context: vscode.ExtensionContext, id: string, callback: (...args: never[]) => unknown): void {
  context.subscriptions.push(vscode.commands.registerCommand(id, callback));
}

export function activate(context: vscode.ExtensionContext): void {
  activeContext = context;
  context.subscriptions.push(diagnostics);
  // Keep the existing grammar-aware, scope-sensitive completion and hover provider.
  if (setting('enableAutocomplete', true)) {
    try { require('../extension.js').activate(context); } catch { /* Syntax highlighting remains active if the provider cannot load. */ }
  }
  context.subscriptions.push(vscode.workspace.onDidOpenTextDocument(document => { void checkDocument(document); }));
  context.subscriptions.push(vscode.workspace.onDidSaveTextDocument(document => { void checkDocument(document); }));
  context.subscriptions.push(vscode.workspace.onDidCloseTextDocument(document => diagnostics.delete(document.uri)));

  addCommand(context, 'wobblescript.runFile', async () => {
    const doc = targetFile(); if (!doc || !await doc.save()) return;
    if (!await checkDocument(doc)) { vscode.window.showErrorMessage('WobbleScript check failed; see Problems.'); return; }
    const exe = resolveExecutable('runtime') || await requireSdk(); if (!exe) return;
    const term = terminal('WobbleScript Run', vscode.workspace.getWorkspaceFolder(doc.uri)?.uri.fsPath || path.dirname(doc.uri.fsPath));
    term.sendText(`${JSON.stringify(exe)} run ${JSON.stringify(doc.uri.fsPath)}`);
  });
  addCommand(context, 'wobblescript.compileFile', async () => {
    const doc = targetFile(); if (!doc || !await doc.save()) return;
    const exe = await requireSdk(); if (!exe) return;
    const out = path.join(vscode.workspace.getWorkspaceFolder(doc.uri)?.uri.fsPath || path.dirname(doc.uri.fsPath), 'Build', `${path.basename(doc.uri.fsPath, '.wbs')}.wbc`);
    const result = await execute(exe, ['compile', doc.uri.fsPath, '-o', out, `-${setting('optimizationLevel', 'O0')}`], path.dirname(doc.uri.fsPath));
    const channel = vscode.window.createOutputChannel('WobbleScript'); channel.append(result.stdout + result.stderr); channel.show();
    if (result.code !== 0) await checkDocument(doc); else vscode.window.showInformationMessage(`Compiled to ${out}`);
  });
  addCommand(context, 'wobblescript.checkFile', async () => { const doc = targetFile(); if (doc) { const ok = await checkDocument(doc); if (ok) vscode.window.showInformationMessage('WobbleScript check passed.'); } });
  addCommand(context, 'wobblescript.buildProject', async (uri?: vscode.Uri) => {
    const selected = uri?.fsPath || vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
    if (!selected) { vscode.window.showWarningMessage('Open a WobbleScript project folder first.'); return; }
    const exe = await requireSdk(); if (!exe) return;
    const term = terminal('WobbleScript Build', fs.statSync(selected).isDirectory() ? selected : path.dirname(selected));
    term.sendText(`${JSON.stringify(exe)} build ${JSON.stringify(selected)} --${setting('defaultBuildConfiguration', 'debug')} -${setting('optimizationLevel', 'O0')}`);
  });
  addCommand(context, 'wobblescript.debugFile', async () => {
    if (!setting('enableDebugging', true)) { vscode.window.showInformationMessage('CLI debugging is disabled in WobbleScript settings.'); return; }
    const doc = targetFile(); if (!doc || !await doc.save()) return;
    const exe = await requireSdk(); if (!exe) return;
    const term = terminal('WobbleScript Debugger', path.dirname(doc.uri.fsPath));
    term.sendText(`${JSON.stringify(exe)} debug ${JSON.stringify(doc.uri.fsPath)}`);
    vscode.window.showInformationMessage('Started the interactive WobbleScript CLI debugger. VS Code DAP breakpoints are not available yet.');
  });
  addCommand(context, 'wobblescript.cleanProject', async (uri?: vscode.Uri) => {
    const target = uri?.fsPath || vscode.workspace.workspaceFolders?.[0]?.uri.fsPath || process.cwd();
    const exe = await requireSdk(); if (!exe) return;
    const result = await execute(exe, ['clean', target], path.dirname(target));
    const channel = vscode.window.createOutputChannel('WobbleScript'); channel.append(result.stdout + result.stderr); channel.show();
  });
  addCommand(context, 'wobblescript.generateDocumentation', async (uri?: vscode.Uri) => {
    const selected = uri?.fsPath || projectFolder() || targetFile()?.uri.fsPath;
    if (!selected) { vscode.window.showWarningMessage('Open a WobbleScript file or project first.'); return; }
    const exe = await requireSdk(); if (!exe) return;
    const cwd = fs.statSync(selected).isDirectory() ? selected : path.dirname(selected);
    const result = await execute(exe, ['docs', 'generate', selected, '--format', 'all'], cwd);
    const channel = vscode.window.createOutputChannel('WobbleScript Documentation');
    channel.clear(); channel.appendLine(`$ wobble docs generate ${selected} --format all`);
    if (result.stdout) channel.append(result.stdout); if (result.stderr) channel.append(result.stderr); channel.show(true);
    if (result.code !== 0) { vscode.window.showErrorMessage('Documentation generation failed. See WobbleScript Documentation output.'); return; }
    const action = await vscode.window.showInformationMessage('WobbleScript documentation generated.', 'Preview HTML');
    if (action) await vscode.commands.executeCommand('wobblescript.previewDocumentation');
  });
  addCommand(context, 'wobblescript.checkDocumentation', async (uri?: vscode.Uri) => {
    const selected = uri?.fsPath || projectFolder() || vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
    if (!selected) { vscode.window.showWarningMessage('Open a WobbleScript project first.'); return; }
    const exe = await requireSdk(); if (!exe) return;
    const cwd = fs.statSync(selected).isDirectory() ? selected : path.dirname(selected);
    const result = await execute(exe, ['docs', 'check', selected, '--warn-undocumented'], cwd);
    const channel = vscode.window.createOutputChannel('WobbleScript Documentation');
    channel.clear(); channel.appendLine(`$ wobble docs check ${selected} --warn-undocumented`);
    if (result.stdout) channel.append(result.stdout); if (result.stderr) channel.append(result.stderr); channel.show(true);
    if (result.code === 0) vscode.window.showInformationMessage('WobbleScript documentation check completed. See the output for findings.');
    else vscode.window.showErrorMessage('WobbleScript documentation check found invalid references or examples. See the output.');
  });
  addCommand(context, 'wobblescript.previewDocumentation', async () => {
    const root = projectFolder() || vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
    if (!root) { vscode.window.showWarningMessage('Open a project folder to preview its generated docs.'); return; }
    const html = vscode.Uri.file(path.join(root, 'docs', 'index.html'));
    if (!fs.existsSync(html.fsPath)) { vscode.window.showWarningMessage('Generate documentation first with WobbleScript: Generate Project Documentation.'); return; }
    await vscode.commands.executeCommand('vscode.open', html);
  });
  addCommand(context, 'wobblescript.insertDocComment', async () => {
    const editor = vscode.window.activeTextEditor;
    if (!editor || editor.document.languageId !== 'wobblescript') { vscode.window.showWarningMessage('Open a WobbleScript source file first.'); return; }
    const description = await vscode.window.showInputBox({ prompt: 'Short description for this declaration', placeHolder: 'Describe what this declaration does' });
    if (!description?.trim()) return;
    const position = new vscode.Position(editor.selection.active.line, 0);
    await editor.edit(edit => edit.insert(position, `/// ${description.trim()}\n`));
  });
  context.subscriptions.push(vscode.languages.registerCodeActionsProvider({ language: 'wobblescript' }, {
    provideCodeActions(document, range) {
      const line = document.lineAt(range.start.line).text.trim();
      const previous = range.start.line > 0 ? document.lineAt(range.start.line - 1).text.trim() : '';
      if (!/^(?:(?:public|private|const)\s+)*(?:namespace|class|func|void|int\w*|float|double|bool|string|char|[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)\s+[A-Za-z_]\w*\s*(?:\(|\{|=|;)/.test(line) || previous.startsWith('///')) return [];
      const action = new vscode.CodeAction('Add WobbleScript documentation comment', vscode.CodeActionKind.QuickFix);
      action.command = { title: action.title, command: 'wobblescript.insertDocComment' };
      return [action];
    }
  }, { providedCodeActionKinds: [vscode.CodeActionKind.QuickFix] }));
  addCommand(context, 'wobblescript.createProject', async () => {
    const parent = await vscode.window.showOpenDialog({ canSelectFiles: false, canSelectFolders: true, canSelectMany: false, openLabel: 'Choose parent folder' });
    if (!parent?.length) return;
    const name = await vscode.window.showInputBox({ prompt: 'Project folder name', validateInput: value => value.trim() ? undefined : 'Enter a project name.' });
    if (!name) return;
    const template = await vscode.window.showQuickPick(['console', 'windowed', 'empty'], { placeHolder: 'Choose a project template' });
    if (!template) return;
    const exe = await requireSdk(); if (!exe) return;
    const result = await execute(exe, ['new', name, '--template', template], parent[0].fsPath);
    if (result.code) { vscode.window.showErrorMessage(result.stderr || 'Project creation failed.'); return; }
    const folder = vscode.Uri.file(path.join(parent[0].fsPath, name));
    const action = await vscode.window.showInformationMessage(result.stdout.trim(), 'Open Project');
    if (action) await vscode.commands.executeCommand('vscode.openFolder', folder, true);
  });
  addCommand(context, 'wobblescript.packageSearch', async () => {
    const query = await vscode.window.showInputBox({ prompt: 'Search the configured WobbleScript package registry', placeHolder: 'physics' });
    if (query) await runPackageCommand(['search', query]);
  });
  addCommand(context, 'wobblescript.packageInstall', async (suggested?: string) => {
    const spec = await vscode.window.showInputBox({ prompt: 'Package name and optional version constraint', placeHolder: 'Physics@^1.2.0', value: suggested || '' });
    if (spec) await runPackageCommand(['add', spec]);
  });
  addCommand(context, 'wobblescript.packageRemove', async () => {
    const root = projectFolder(); if (!root) { vscode.window.showWarningMessage('Open a WobbleScript project first.'); return; }
    const exe = await requireSdk(); if (!exe) return;
    const listed = await execute(exe, ['list'], root);
    const names = listed.stdout.split(/\r?\n/).map(line => line.match(/^([A-Za-z0-9][A-Za-z0-9._-]*)@/)).filter(Boolean).map(match => match![1]);
    if (!names.length) { vscode.window.showInformationMessage('This project has no installed packages.'); return; }
    const selected = await vscode.window.showQuickPick(names, { placeHolder: 'Choose a package to remove' });
    if (selected) await runPackageCommand(['remove', selected]);
  });
  addCommand(context, 'wobblescript.packageUpdate', async () => {
    const choice = await vscode.window.showQuickPick(['Update all compatible packages', 'Update one package'], { placeHolder: 'Choose package update scope' });
    if (!choice) return;
    if (choice.startsWith('Update all')) { await runPackageCommand(['update']); return; }
    const root = projectFolder(); if (!root) { vscode.window.showWarningMessage('Open a WobbleScript project first.'); return; }
    const exe = await requireSdk(); if (!exe) return;
    const listed = await execute(exe, ['list'], root);
    const names = listed.stdout.split(/\r?\n/).map(line => line.match(/^([A-Za-z0-9][A-Za-z0-9._-]*)@/)).filter(Boolean).map(match => match![1]);
    const selected = await vscode.window.showQuickPick(names, { placeHolder: 'Choose a direct package dependency' });
    if (selected) await runPackageCommand(['update', selected]);
  });
  addCommand(context, 'wobblescript.packageRestore', async () => runPackageCommand(['restore']));
  addCommand(context, 'wobblescript.packageList', async () => runPackageCommand(['list']));
  addCommand(context, 'wobblescript.packageCheck', async () => runPackageCommand(['check']));
  context.subscriptions.push(vscode.languages.registerCompletionItemProvider(
    { language: 'json', scheme: 'file', pattern: '**/*.wbsproj' },
    { provideCompletionItems(document, position) {
      const before = document.getText(new vscode.Range(new vscode.Position(0, 0), position));
      if (!/"dependencies"\s*:\s*\{[^}]*$/.test(before)) return [];
      const root = vscode.workspace.getWorkspaceFolder(document.uri)?.uri.fsPath;
      if (!root) return [];
      const installedRoot = path.join(root, 'packages');
      const registryRoot = process.env.WOBBLESCRIPT_REGISTRY;
      const packageRoots = [path.join(installedRoot), ...(registryRoot && !registryRoot.includes('://') ? [path.join(registryRoot, 'packages')] : [])];
      const items: vscode.CompletionItem[] = [];
      const candidates = new Map<string, string>();
      for (const packages of packageRoots) {
        if (!fs.existsSync(packages)) continue;
        for (const name of fs.readdirSync(packages)) {
          const versions = path.join(packages, name);
          if (!fs.statSync(versions).isDirectory()) continue;
          const installedVersions = fs.readdirSync(versions).filter(version => fs.statSync(path.join(versions, version)).isDirectory()).sort();
          const version = installedVersions[installedVersions.length - 1];
          if (version && (!candidates.has(name) || version.localeCompare(candidates.get(name)!, undefined, { numeric: true }) > 0)) candidates.set(name, version);
        }
      }
      for (const [name, version] of candidates) {
        const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.Module);
        item.detail = `Package ${name}@${version}`;
        item.insertText = new vscode.SnippetString(`"${name}": "^${version}"`);
        items.push(item);
      }
      return items;
    } }, '"', ':', ','
  ));
  context.subscriptions.push(vscode.languages.registerCodeActionsProvider(
    { language: 'wobblescript', scheme: 'file' },
    { provideCodeActions(_document, _range, codeContext) {
      const actions: vscode.CodeAction[] = [];
      for (const diagnostic of codeContext.diagnostics) {
        const missing = diagnostic.message.match(/Module or import target '([A-Za-z0-9][A-Za-z0-9._-]*)' was not found/);
        if (!missing) continue;
        const action = new vscode.CodeAction(`Add package dependency ${missing[1]}`, vscode.CodeActionKind.QuickFix);
        action.diagnostics = [diagnostic];
        action.command = { title: action.title, command: 'wobblescript.packageInstall', arguments: [missing[1]] };
        actions.push(action);
      }
      return actions;
    } },
    { providedCodeActionKinds: [vscode.CodeActionKind.QuickFix] }
  ));
  addCommand(context, 'wobblescript.selectSdk', async () => {
    const picked = await vscode.window.showOpenDialog({ canSelectFiles: false, canSelectFolders: true, canSelectMany: false, openLabel: 'Select SDK root' });
    if (picked?.[0]) await vscode.workspace.getConfiguration('wobblescript').update('sdkPath', picked[0].fsPath, vscode.ConfigurationTarget.Global);
  });
  addCommand(context, 'wobblescript.locateSdk', async () => {
    const exe = resolveExecutable();
    if (exe) vscode.window.showInformationMessage(`WobbleScript CLI found: ${exe}`);
    else vscode.window.showWarningMessage('No WobbleScript SDK was found. Use Select SDK after installing the SDK.');
  });
  addCommand(context, 'wobblescript.installSdk', async () => {
    const action = await vscode.window.showInformationMessage('Install the WobbleScript SDK manually, then select its folder. The extension will not download or run installers.', 'Open Releases', 'Select SDK');
    if (action === 'Open Releases') await vscode.env.openExternal(vscode.Uri.parse('https://github.com/xavans2/WobbleScript/releases'));
    if (action === 'Select SDK') await vscode.commands.executeCommand('wobblescript.selectSdk');
  });
  addCommand(context, 'wobblescript.openDocumentation', async () => {
    const docs = vscode.Uri.file(path.resolve(context.extensionPath, '..', '..', 'Documentation', 'QUICKSTART.md'));
    if (fs.existsSync(docs.fsPath)) await vscode.commands.executeCommand('vscode.open', docs);
    else await vscode.env.openExternal(vscode.Uri.parse('https://github.com/xavans2/WobbleScript'));
  });
  addCommand(context, 'wobblescript.selectIcons', async () => {
    await vscode.commands.executeCommand('workbench.action.selectIconTheme');
    vscode.window.showInformationMessage('Choose “WobbleScript Icons” to show the .wbs file icon.');
  });
  if (setting('autoDetectSdk', true) && !resolveExecutable()) void vscode.window.showInformationMessage('WobbleScript SDK not detected. Select an SDK to enable run, build, and diagnostics.', 'Select SDK').then(choice => { if (choice) void vscode.commands.executeCommand('wobblescript.selectSdk'); });
}
export function deactivate(): void { diagnostics.dispose(); }
