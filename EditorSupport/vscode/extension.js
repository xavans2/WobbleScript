const vscode = require('vscode');

const KEYWORDS = ['namespace', 'class', 'func', 'new', 'if', 'else', 'while', 'for',
  'break', 'continue', 'return', 'const', 'public', 'private'];
const TYPES = ['void', 'int', 'float', 'double', 'bool', 'string', 'char'];
const BUILTINS = {
  print: { signature: 'print(value, ...)', detail: 'Prints one or more values.', parameters: ['value', '...values'] },
  input: { signature: 'input(prompt: string): string', detail: 'Reads a line of text from the user.', parameters: ['prompt'] },
  toInt: { signature: 'toInt(value: string): int', detail: 'Converts text to an integer.', parameters: ['value'] },
  toFloat: { signature: 'toFloat(value: string): float', detail: 'Converts text to a float.', parameters: ['value'] },
  toString: { signature: 'toString(value: any): string', detail: 'Converts a value to text.', parameters: ['value'] }
};

function maskedSource(document) {
  return document.getText()
    .replace(/\/\*[\s\S]*?\*\//g, (text) => text.replace(/[^\n]/g, ' '))
    .replace(/\/\/[^\n]*/g, (text) => text.replace(/[^\n]/g, ' '))
    .replace(/"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'/g,
      (text) => text.replace(/[^\n]/g, ' '));
}

function scanDocument(document) {
  const source = maskedSource(document);
  const classes = new Map();
  const functions = new Map();
  const variables = new Map();

  const classPattern = /\bclass\s+([A-Za-z_]\w*)\s*\{/g;
  for (const match of source.matchAll(classPattern)) {
    const open = source.indexOf('{', match.index);
    let depth = 1;
    let close = open + 1;
    while (close < source.length && depth > 0) {
      if (source[close] === '{') depth++;
      else if (source[close] === '}') depth--;
      close++;
    }
    const body = hideMethodBodies(source.slice(open + 1, close - 1));
    const members = [];
    const memberPattern = /\b(?:(public|private)\s+)?(void|int|float|double|bool|string|char|[A-Za-z_]\w*(?:\[\])?)\s+([A-Za-z_]\w*)\s*(\([^;{}]*\))?/g;
    for (const member of body.matchAll(memberPattern)) {
      const params = member[4] ? parseParameters(member[4].slice(1, -1)) : null;
      members.push({
        name: member[3], type: member[2], access: member[1] || 'private',
        parameters: params, kind: params ? 'method' : 'field'
      });
    }
    classes.set(match[1], { name: match[1], members });
  }

  const functionPattern = /\b(void|int|float|double|bool|string|char|[A-Za-z_]\w*(?:\[\])?)\s+([A-Za-z_]\w*)\s*\(([^()]*)\)\s*\{/g;
  for (const match of source.matchAll(functionPattern)) {
    functions.set(match[2], {
      name: match[2], returnType: match[1], parameters: parseParameters(match[3])
    });
  }

  const variablePattern = /\b(const\s+)?(void|int|float|double|bool|string|char|[A-Za-z_]\w*(?:\[\])?)\s+([A-Za-z_]\w*)\b/g;
  for (const match of source.matchAll(variablePattern)) {
    if (match[2] === 'void') continue;
    const lineTail = source.slice(match.index + match[0].length).match(/^\s*(.)/);
    if (lineTail && lineTail[1] === '(') continue;
    variables.set(match[3], { name: match[3], type: match[2], constant: Boolean(match[1]) });
  }

  return { source, classes, functions, variables };
}

function hideMethodBodies(body) {
  const text = body.split('');
  const methodHeader = /\b(?:void|int|float|double|bool|string|char|[A-Za-z_]\w*(?:\[\])?)\s+[A-Za-z_]\w*\s*\([^()]*\)\s*\{/g;
  for (const match of body.matchAll(methodHeader)) {
    const open = match.index + match[0].lastIndexOf('{');
    let depth = 1;
    for (let i = open + 1; i < body.length && depth > 0; i++) {
      if (body[i] === '{') depth++;
      else if (body[i] === '}') depth--;
      if (depth > 0 || body[i] === '}') if (body[i] !== '\n') text[i] = ' ';
    }
  }
  return text.join('');
}

function parseParameters(text) {
  if (!text.trim()) return [];
  return text.split(',').map((part) => {
    const match = part.trim().match(/^(?:const\s+)?([A-Za-z_]\w*(?:\[\])?)\s+([A-Za-z_]\w*)$/);
    return match ? { type: match[1], name: match[2] } : { type: '', name: part.trim() };
  });
}

function completionSnippet(name, parameters) {
  if (!parameters) return name;
  const args = parameters.map((parameter, index) => `\$\{${index + 1}:${parameter.name}\}`).join(', ');
  return `${name}(${args})$0`;
}

function memberContext(document, position, symbols) {
  const before = document.getText(new vscode.Range(new vscode.Position(0, 0), position));
  const match = before.match(/([A-Za-z_]\w*)\.([A-Za-z_]\w*)?$/);
  if (!match) return null;
  const receiver = match[1];
  let type = symbols.variables.get(receiver)?.type;
  if (!type && symbols.classes.has(receiver)) type = receiver;
  if (type && type.endsWith('[]') && 'Length'.startsWith(match[2] || '')) {
    return [{ name: 'Length', type: 'int', kind: 'property', access: 'public' }];
  }
  const klass = symbols.classes.get(type);
  return klass ? klass.members : [];
}

function signatureFor(name, symbols) {
  if (BUILTINS[name]) return { ...BUILTINS[name], returnType: '' };
  return symbols.functions.get(name) || null;
}

function activate(context) {
  const selector = { language: 'wobblescript', scheme: 'file' };
  const completions = vscode.languages.registerCompletionItemProvider(selector, {
    provideCompletionItems(document, position) {
      const symbols = scanDocument(document);
      const memberItems = memberContext(document, position, symbols);
      const items = [];

      if (memberItems) {
        for (const member of memberItems) {
          const item = new vscode.CompletionItem(member.name,
            member.kind === 'method' ? vscode.CompletionItemKind.Method : vscode.CompletionItemKind.Field);
          item.detail = member.kind === 'method'
            ? `${member.access} ${member.type} ${member.name}(${member.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})`
            : `${member.access} ${member.type} ${member.name}`;
          if (member.parameters) item.insertText = new vscode.SnippetString(completionSnippet(member.name, member.parameters));
          items.push(item);
        }
        return items;
      }

      for (const name of KEYWORDS) {
        const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.Keyword);
        item.detail = 'WobbleScript keyword';
        items.push(item);
      }
      for (const name of TYPES) {
        const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.TypeParameter);
        item.detail = 'Built-in type';
        items.push(item);
      }
      for (const [name, builtin] of Object.entries(BUILTINS)) {
        const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.Function);
        item.detail = builtin.signature;
        item.documentation = new vscode.MarkdownString(builtin.detail);
        item.insertText = new vscode.SnippetString(completionSnippet(name, builtin.parameters));
        items.push(item);
      }
      for (const fn of symbols.functions.values()) {
        const item = new vscode.CompletionItem(fn.name, vscode.CompletionItemKind.Function);
        item.detail = `${fn.returnType} ${fn.name}(${fn.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})`;
        item.insertText = new vscode.SnippetString(completionSnippet(fn.name, fn.parameters));
        items.push(item);
      }
      for (const klass of symbols.classes.values()) {
        const item = new vscode.CompletionItem(klass.name, vscode.CompletionItemKind.Class);
        item.detail = 'WobbleScript class';
        item.insertText = new vscode.SnippetString(`new ${klass.name}()$0`);
        items.push(item);
      }
      for (const variable of symbols.variables.values()) {
        const item = new vscode.CompletionItem(variable.name,
          variable.constant ? vscode.CompletionItemKind.Constant : vscode.CompletionItemKind.Variable);
        item.detail = `${variable.constant ? 'const ' : ''}${variable.type}`;
        items.push(item);
      }
      return items;
    }
  }, '.');

  const signatures = vscode.languages.registerSignatureHelpProvider(selector, {
    provideSignatureHelp(document, position) {
      const line = document.lineAt(position.line).text.slice(0, position.character);
      const call = line.match(/([A-Za-z_]\w*)\s*\(([^()]*)$/);
      if (!call) return null;
      const target = signatureFor(call[1], scanDocument(document));
      if (!target) return null;
      const signature = new vscode.SignatureInformation(
        target.signature || `${target.returnType} ${target.name}(${target.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})`,
        target.detail || ''
      );
      signature.parameters = target.parameters.map((parameter) =>
        new vscode.ParameterInformation(`${parameter.type ? `${parameter.type} ` : ''}${parameter.name}`));
      const help = new vscode.SignatureHelp();
      help.signatures = [signature];
      help.activeSignature = 0;
      help.activeParameter = Math.min((call[2].match(/,/g) || []).length, Math.max(0, signature.parameters.length - 1));
      return help;
    }
  }, '(', ',');

  const hovers = vscode.languages.registerHoverProvider(selector, {
    provideHover(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      if (!range) return null;
      const name = document.getText(range);
      if (BUILTINS[name]) return new vscode.Hover(`**${BUILTINS[name].signature}**\n\n${BUILTINS[name].detail}`, range);
      const symbols = scanDocument(document);
      const fn = symbols.functions.get(name);
      if (fn) return new vscode.Hover(`**${fn.returnType} ${name}(${fn.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})**`, range);
      const variable = symbols.variables.get(name);
      if (variable) return new vscode.Hover(`**${variable.constant ? 'const ' : ''}${variable.type} ${name}**`, range);
      if (symbols.classes.has(name)) return new vscode.Hover(`**class ${name}**`, range);
      return null;
    }
  });

  context.subscriptions.push(completions, signatures, hovers);
}

function deactivate() {}

module.exports = { activate, deactivate };
