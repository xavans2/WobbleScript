const vscode = require('vscode');

const KEYWORDS = ['namespace', 'using', 'import', 'as', 'class', 'func', 'new', 'delete',
  'if', 'else', 'while', 'for', 'break', 'continue', 'return', 'const', 'public', 'private', 'true', 'false'];
const TYPES = ['void', 'var', 'any', 'int', 'int8', 'int16', 'int32', 'int64', 'bin',
  'float', 'double', 'bool', 'string', 'char', 'Vector2', 'Vector3', 'Vector4', 'Color',
  'WmWindow', 'InputKeyState', 'InputStick', 'InputStickRead'];
const parameter = (name, type = 'any') => ({ name, type });
const builtin = (signature, detail, parameters = []) => ({ signature, detail, parameters });
const BUILTINS = {
  print: builtin('print(value: any, ...values: any): void', 'Prints values as strings.', [parameter('value'), parameter('values')]),
  warn: builtin('warn(value: any, ...values: any): void', 'Prints yellow warning text.', [parameter('value'), parameter('values')]),
  err: builtin('err(value: any, ...values: any): void', 'Prints red error text.', [parameter('value'), parameter('values')]),
  input: builtin('input(prompt: string): string', 'Reads a line of text from the user.', [parameter('prompt', 'string')]),
  toInt: builtin('toInt(value: string): int', 'Converts text to an integer.', [parameter('value', 'string')]),
  toFloat: builtin('toFloat(value: string): float', 'Converts text to a float.', [parameter('value', 'string')]),
  toString: builtin('toString(value: any): string', 'Converts a value to text.', [parameter('value')]),
  int8: builtin('int8(value: any): int8', 'Converts a value to a checked signed 8-bit integer.', [parameter('value')]),
  int16: builtin('int16(value: any): int16', 'Converts a value to a checked signed 16-bit integer.', [parameter('value')]),
  int32: builtin('int32(value: any): int32', 'Converts a value to a checked signed 32-bit integer.', [parameter('value')]),
  int64: builtin('int64(value: any): int64', 'Converts a value to a checked signed 64-bit integer.', [parameter('value')]),
  bin: builtin('bin(value: any): bin', 'Creates a binary value.', [parameter('value')]),
  Vector2: builtin('Vector2(x: double, y: double): Vector2', 'Creates a 2D vector.', [parameter('x', 'double'), parameter('y', 'double')]),
  Vector3: builtin('Vector3(x: double, y: double, z: double): Vector3', 'Creates a 3D vector.', [parameter('x', 'double'), parameter('y', 'double'), parameter('z', 'double')]),
  Vector4: builtin('Vector4(x: double, y: double, z: double, w: double): Vector4', 'Creates a 4D vector.', [parameter('x', 'double'), parameter('y', 'double'), parameter('z', 'double'), parameter('w', 'double')]),
  Color: builtin('Color(r: double, g: double, b: double, a: double): Color', 'Creates a color value.', [parameter('r', 'double'), parameter('g', 'double'), parameter('b', 'double'), parameter('a', 'double')])
};

const NAMESPACE_MEMBERS = {
  Math: ['Sin', 'Cos', 'Tan', 'Sqrt', 'sqrt', 'Abs', 'Floor', 'Ceil', 'Round', 'Log', 'Exp', 'Pow', 'Min', 'Max', 'Random', 'RandomRange'],
  Mm: ['collect', 'getAllocatedBytes', 'getObjectCount', 'getCollectionCount'],
  Wm: ['Open', 'SetMode', 'Clear', 'FillRect', 'Present', 'Delay', 'isAvailable', 'isOpen', 'OnQuit'],
  UI: ['OnScroll'],
  InputManager: ['key', 'WaitForInput', 'Update', 'isPressed', 'wasPressedThisFrame', 'isReleased'],
  Input: ['Stick', 'ReadX', 'ReadY'],
  KeyCode: ['A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z',
    'Num0','Num1','Num2','Num3','Num4','Num5','Num6','Num7','Num8','Num9','Enter','Escape','Backspace','Tab','Space',
    'F1','F2','F3','F4','F5','F6','F7','F8','F9','F10','F11','F12','Left','Right','Up','Down',
    'MouseLeft','MouseMiddle','MouseRight','MouseX1','MouseX2','GamepadA','GamepadB','GamepadX','GamepadY',
    'GamepadBack','GamepadStart','GamepadLeftShoulder','GamepadRightShoulder','GamepadDpadUp','GamepadDpadDown',
    'GamepadDpadLeft','GamepadDpadRight']
};
const BUILTIN_NAMESPACES = ['Core', 'Math', 'Mm', 'Wm', 'UI', 'InputManager', 'Input', 'KeyCode', 'String'];
const MATH_SIGNATURES = {
  Sin: ['double', ['angle']], Cos: ['double', ['angle']], Tan: ['double', ['angle']],
  Sqrt: ['double', ['value']], sqrt: ['double', ['value']], Abs: ['double', ['value']],
  Floor: ['double', ['value']], Ceil: ['double', ['value']], Round: ['double', ['value']],
  Log: ['double', ['value']], Exp: ['double', ['value']], Random: ['double', []],
  Pow: ['double', ['base', 'exponent']], Min: ['double', ['a', 'b']], Max: ['double', ['a', 'b']],
  RandomRange: ['double', ['min', 'max']]
};
const WORKSPACE_SYMBOL_CACHE = new Map();

function maskedSource(document) {
  return document.getText()
    .replace(/\/\*[\s\S]*?\*\//g, (text) => text.replace(/[^\n]/g, ' '))
    .replace(/\/\/[^\n]*/g, (text) => text.replace(/[^\n]/g, ' '))
    .replace(/"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'/g,
      (text) => text.replace(/[^\n]/g, ' '));
}

function scanDocument(document) {
  const source = maskedSource(document);
  const rawSource = document.getText();
  const classes = new Map();
  const functions = new Map();
  const variables = new Map();
  const namespaces = new Map([...source.matchAll(/\bnamespace\s+([A-Za-z_]\w*)/g)].map((match) => [match[1], {
    classes: new Map(), functions: new Map(), variables: new Map(), location: new vscode.Location(document.uri, document.positionAt(match.index))
  }]));
  const documentationAt = (offset) => {
    const match = rawSource.slice(0, offset).match(/(?:^|\n)(\s*\/\/\/[^\n]*(?:\n\s*\/\/\/[^\n]*)*)\s*$/);
    return match ? match[1].split(/\r?\n/).map((line) => line.replace(/^\s*\/\/\/?\s?/, '')).join('\n').trim() : '';
  };

  const classPattern = /\b(?:(public|private)\s+)?class\s+([A-Za-z_]\w*)\s*\{/g;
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
    classes.set(match[2], { name: match[2], access: match[1] || 'private', members, documentation: documentationAt(match.index), location: new vscode.Location(document.uri, document.positionAt(match.index)) });
  }

  const functionPattern = /\b(?:(public|private)\s+)?(void|int|float|double|bool|string|char|[A-Za-z_]\w*(?:\[\])?)\s+([A-Za-z_]\w*)\s*\(([^()]*)\)\s*\{/g;
  for (const match of source.matchAll(functionPattern)) {
    functions.set(match[3], {
      name: match[3], returnType: match[2], access: match[1] || 'private', parameters: parseParameters(match[4]), documentation: documentationAt(match.index), location: new vscode.Location(document.uri, document.positionAt(match.index))
    });
  }

  const variablePattern = /\b(?:(public|private)\s+)?(const\s+)?(void|int|float|double|bool|string|char|[A-Za-z_]\w*(?:\[\])?)\s+([A-Za-z_]\w*)\b/g;
  for (const match of source.matchAll(variablePattern)) {
    if (match[3] === 'void') continue;
    const lineTail = source.slice(match.index + match[0].length).match(/^\s*(.)/);
    if (lineTail && lineTail[1] === '(') continue;
    variables.set(match[4], { name: match[4], type: match[3], constant: Boolean(match[2]), access: match[1] || 'private', documentation: documentationAt(match.index), location: new vscode.Location(document.uri, document.positionAt(match.index)) });
  }

  for (const symbols of namespaces.values()) {
    for (const [name, value] of classes) symbols.classes.set(name, value);
    for (const [name, value] of functions) symbols.functions.set(name, value);
    for (const [name, value] of variables) symbols.variables.set(name, value);
  }
  return { source, classes, functions, variables, namespaces };
}

function mergeSymbols(target, incoming) {
  for (const [name, value] of incoming.classes) if (value.access === 'public' && !target.classes.has(name)) target.classes.set(name, value);
  for (const [name, value] of incoming.functions) if (value.access === 'public' && !target.functions.has(name)) target.functions.set(name, value);
  for (const [name, value] of incoming.variables) if (value.access === 'public' && !target.variables.has(name)) target.variables.set(name, value);
  for (const [namespace, source] of incoming.namespaces || []) {
    if (!target.namespaces.has(namespace)) target.namespaces.set(namespace, {classes:new Map(),functions:new Map(),variables:new Map(),location:source.location});
    const destination = target.namespaces.get(namespace);
    for (const [name, value] of source.classes) if (value.access === 'public' && !destination.classes.has(name)) destination.classes.set(name, value);
    for (const [name, value] of source.functions) if (value.access === 'public' && !destination.functions.has(name)) destination.functions.set(name, value);
    for (const [name, value] of source.variables) if (value.access === 'public' && !destination.variables.has(name)) destination.variables.set(name, value);
  }
}

async function scanWorkspace(document) {
  const local = scanDocument(document);
  const folder = vscode.workspace.getWorkspaceFolder(document.uri);
  if (!folder) return local;
  const cacheKey = folder.uri.toString();
  const cached = WORKSPACE_SYMBOL_CACHE.get(cacheKey);
  if (cached && Date.now() - cached.created < 1200) {
    mergeSymbols(local, cached.symbols);
    return local;
  }
  const collected = {source: '', classes: new Map(), functions: new Map(), variables: new Map(), namespaces: new Map()};
  const files = await vscode.workspace.findFiles(
    new vscode.RelativePattern(folder, '**/*.wbs'),
    '**/{Build,build,out,node_modules,.git}/**', 250);
  for (const uri of files) {
    if (uri.toString() === document.uri.toString()) continue;
    try {
      const sourceDocument = await vscode.workspace.openTextDocument(uri);
      mergeSymbols(collected, scanDocument(sourceDocument));
    } catch { /* Ignore a file that disappears while the workspace is scanned. */ }
  }
  WORKSPACE_SYMBOL_CACHE.set(cacheKey, {created: Date.now(), symbols: collected});
  mergeSymbols(local, collected);
  return local;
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
  if (/\bInput\.Stick\s*\([^()]*\)\.Read\.[A-Za-z_]*$/.test(before)) {
    return ['X','Y'].map((name) => ({name,type:'float',kind:'property',access:'public',parameters:null}));
  }
  const chain = before.match(/\b(?:key|Stick|Open)\s*\([^()]*\)\.([A-Za-z_]\w*)?$/);
  if (chain) {
    const callName = chain[0].match(/^([A-Za-z_]\w*)/)?.[1];
    const members = callName === 'key' ? ['isPressed','wasPressedThisFrame','isReleased']
      : callName === 'Stick' ? ['Read'] : ['Mode'];
    return members.filter((name) => name.startsWith(chain[1] || '')).map((name) => ({
      name, type: name === 'Mode' ? 'WmWindow' : name === 'Read' ? 'InputStickRead' : 'bool',
      kind: name === 'Read' ? 'property' : 'method', access: 'public', parameters: []
    }));
  }
  const match = before.match(/([A-Za-z_]\w*)\.([A-Za-z_]\w*)?$/);
  if (!match) return null;
  const receiver = match[1];
  if (NAMESPACE_MEMBERS[receiver]) {
    return NAMESPACE_MEMBERS[receiver]
      .filter((name) => name.startsWith(match[2] || ''))
      .map((name) => {
        if (receiver === 'KeyCode') return {name, type: 'int', kind: 'constant', access: 'public'};
        if (receiver === 'Wm' && (name === 'isAvailable' || name === 'isOpen'))
          return {name,type:'bool',kind:'property',access:'public',parameters:null};
        if (receiver === 'Math') {
          const [returnType, args] = MATH_SIGNATURES[name];
          const parameters = args.map((arg) => parameter(arg, 'double'));
          return {name, type: returnType, kind: 'method', access: 'public', parameters};
        }
        const signatures = {
          Wm: {Open:['WmWindow',['width','height']],SetMode:['WmWindow',['window','mode']],Clear:['void',['red','green','blue']],FillRect:['void',['x','y','width','height','red','green','blue']],Present:['void',[]],Delay:['void',['milliseconds']],OnQuit:['void',[]]},
          UI: {OnScroll:['void',['handler']]},
          InputManager: {key:['InputKeyState',['keyCode']],WaitForInput:['int',[]],Update:['void',[]],isPressed:['bool',['keyCode']],wasPressedThisFrame:['bool',['keyCode']],isReleased:['bool',['keyCode']]},
          Input: {Stick:['InputStick',['stickId']],ReadX:['float',['stickId']],ReadY:['float',['stickId']]},
          Mm: {collect:['void',[]],getAllocatedBytes:['int',[]],getObjectCount:['int',[]],getCollectionCount:['int',[]]}
        }[receiver]?.[name];
        if (!signatures) return {name, type: 'namespace', kind: 'method', access: 'public', parameters: []};
        return {name, type: signatures[0], kind: 'method', access: 'public', parameters: signatures[1].map((arg) => parameter(arg, 'int'))};
      });
  }
  let namespaceName = receiver;
  const alias = before.match(new RegExp(`\\bimport\\s+([A-Za-z_]\\w*(?:\\.[A-Za-z_]\\w*)*)\\s+as\\s+${receiver}\\b`));
  if (alias) namespaceName = alias[1].split('.').pop();
  const importedNamespace = symbols.namespaces?.get(namespaceName);
  if (importedNamespace) {
    const members = [];
    for (const fn of importedNamespace.functions.values()) members.push({name:fn.name,type:fn.returnType,kind:'method',access:'public',parameters:fn.parameters});
    for (const klass of importedNamespace.classes.values()) members.push({name:klass.name,type:klass.name,kind:'class',access:'public',parameters:[]});
    for (const variable of importedNamespace.variables.values()) members.push({name:variable.name,type:variable.type,kind:'field',access:'public',parameters:null});
    return members.filter((member) => member.name.startsWith(match[2] || ''));
  }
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

function memberContextForName(namespace, name) {
  if (namespace === 'Math' && MATH_SIGNATURES[name]) {
    const [returnType, args] = MATH_SIGNATURES[name];
    return {type:returnType,parameters:args.map((arg) => parameter(arg,'double'))};
  }
  const signatures = {
    Wm: {Open:['WmWindow',['width','height']],SetMode:['WmWindow',['window','mode']],Clear:['void',['red','green','blue']],FillRect:['void',['x','y','width','height','red','green','blue']],Present:['void',[]],Delay:['void',['milliseconds']],OnQuit:['void',[]]},
    UI: {OnScroll:['void',['handler']]},
    InputManager: {key:['InputKeyState',['keyCode']],WaitForInput:['int',[]],Update:['void',[]],isPressed:['bool',['keyCode']],wasPressedThisFrame:['bool',['keyCode']],isReleased:['bool',['keyCode']]},
    Input: {Stick:['InputStick',['stickId']],ReadX:['float',['stickId']],ReadY:['float',['stickId']]},
    Mm: {collect:['void',[]],getAllocatedBytes:['int',[]],getObjectCount:['int',[]],getCollectionCount:['int',[]]}
  }[namespace]?.[name];
  return signatures ? {type:signatures[0],parameters:signatures[1].map((arg) => parameter(arg,'int'))} : null;
}

function matchingBraceEnd(source, start) {
  const open = source.indexOf('{', start);
  if (open < 0) return start;
  let depth = 0;
  for (let i = open; i < source.length; i++) {
    if (source[i] === '{') depth++;
    else if (source[i] === '}' && --depth === 0) return i + 1;
  }
  return source.length;
}

async function sourceDocuments(document) {
  const folder = vscode.workspace.getWorkspaceFolder(document.uri);
  const result = [document];
  if (!folder) return result;
  const files = await vscode.workspace.findFiles(new vscode.RelativePattern(folder, '**/*.wbs'),
    '**/{Build,build,out,node_modules,.git}/**', 250);
  for (const uri of files) {
    if (uri.toString() === document.uri.toString()) continue;
    try { result.push(await vscode.workspace.openTextDocument(uri)); } catch { /* File removed during lookup. */ }
  }
  return result;
}

async function findSymbolLocations(document, name, references = false) {
  const locations = [];
  const docs = await sourceDocuments(document);
  const escaped = name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const declaration = new RegExp(`\\b(?:namespace|class)\\s+${escaped}\\b|\\b(?:const\\s+)?[A-Za-z_]\\w*(?:\\[\\])?\\s+${escaped}\\s*(?=\\(|[=;,])`, 'g');
  const occurrence = new RegExp(`\\b${escaped}\\b`, 'g');
  for (const sourceDocument of docs) {
    const source = maskedSource(sourceDocument);
    const pattern = references ? occurrence : declaration;
    for (const match of source.matchAll(pattern)) {
      locations.push(new vscode.Location(sourceDocument.uri, sourceDocument.positionAt(match.index)));
      if (!references) break;
    }
  }
  return locations;
}

function activeCallContext(source) {
  const stack = [];
  let quote = '', escaped = false, lineComment = false, blockComment = false;
  for (let i = 0; i < source.length; i++) {
    const c = source[i], next = source[i + 1];
    if (lineComment) { if (c === '\n') lineComment = false; continue; }
    if (blockComment) { if (c === '*' && next === '/') { blockComment = false; i++; } continue; }
    if (quote) {
      if (escaped) escaped = false;
      else if (c === '\\') escaped = true;
      else if (c === quote) quote = '';
      continue;
    }
    if (c === '/' && next === '/') { lineComment = true; i++; continue; }
    if (c === '/' && next === '*') { blockComment = true; i++; continue; }
    if (c === '"' || c === "'") { quote = c; continue; }
    if (c === '(') {
      const prefix = source.slice(0, i);
      const match = prefix.match(/(?:(\b[A-Za-z_]\w*)\s*\.\s*)?([A-Za-z_]\w*)\s*$/);
      const name = match?.[2] || '';
      const receiver = match?.[1] || '';
      stack.push({ name, receiver, activeParameter: 0 });
    } else if (c === ')') stack.pop();
    else if (c === ',' && stack.length) stack[stack.length - 1].activeParameter++;
  }
  for (let i = stack.length - 1; i >= 0; i--) if (stack[i].name) return stack[i];
  return null;
}

function activate(context) {
  const selector = { language: 'wobblescript', scheme: 'file' };
  const completions = vscode.languages.registerCompletionItemProvider(selector, {
    async provideCompletionItems(document, position) {
      const symbols = await scanWorkspace(document);
      const memberItems = memberContext(document, position, symbols);
      const items = [];

      if (memberItems) {
        for (const member of memberItems) {
          const item = new vscode.CompletionItem(member.name,
            member.kind === 'method' ? vscode.CompletionItemKind.Method : member.kind === 'class' ? vscode.CompletionItemKind.Class : vscode.CompletionItemKind.Field);
          item.detail = member.kind === 'method'
            ? `${member.access} ${member.type} ${member.name}(${member.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})`
            : `${member.access} ${member.type} ${member.name}`;
          if (member.parameters) item.insertText = new vscode.SnippetString(completionSnippet(member.name, member.parameters));
          if (member.name === 'Mode') item.insertText = new vscode.SnippetString('Mode<${1|Windowed,Fullscreen,Borderless|}>()$0');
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
      for (const mode of ['Windowed','Fullscreen','Borderless']) {
        const item = new vscode.CompletionItem(mode, vscode.CompletionItemKind.EnumMember);
        item.detail = 'Wm window mode';
        items.push(item);
      }
      for (const namespace of [...BUILTIN_NAMESPACES, ...symbols.namespaces.keys()]) {
        const item = new vscode.CompletionItem(namespace, vscode.CompletionItemKind.Module);
        item.detail = 'WobbleScript namespace';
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
      if (/\b(?:using|import)\s+[A-Za-z_\w.]*$/.test(document.lineAt(position.line).text.slice(0, position.character))) {
        for (const namespace of [...BUILTIN_NAMESPACES, ...symbols.namespaces.keys()]) {
          const item = new vscode.CompletionItem(namespace, vscode.CompletionItemKind.Module);
          item.detail = 'Namespace or module';
          items.push(item);
        }
      }
      return items;
    }
  }, '.');

  const signatures = vscode.languages.registerSignatureHelpProvider(selector, {
    async provideSignatureHelp(document, position) {
      const before = document.getText(new vscode.Range(new vscode.Position(0, 0), position));
      const call = activeCallContext(before);
      if (!call) return null;
      const symbols = await scanWorkspace(document);
      const alias = call.receiver && before.match(new RegExp(`\\bimport\\s+([A-Za-z_]\\w*(?:\\.[A-Za-z_]\\w*)*)\\s+as\\s+${call.receiver}\\b`));
      const namespaceName = alias ? alias[1].split('.').pop() : call.receiver;
      const projectFunction = call.receiver ? symbols.namespaces.get(namespaceName)?.functions.get(call.name) : null;
      const target = (call.receiver && memberContextForName(call.receiver, call.name)) || projectFunction || signatureFor(call.name, symbols);
      if (!target) return null;
      const signature = new vscode.SignatureInformation(
        target.signature || `${target.returnType || target.type || ''} ${target.name || call[2]}(${target.parameters.map((p) => `${p.type || ''} ${p.name}`).join(', ')})`,
        target.detail || target.documentation || ''
      );
      signature.parameters = target.parameters.map((parameter) =>
        new vscode.ParameterInformation(`${parameter.type ? `${parameter.type} ` : ''}${parameter.name}`));
      const help = new vscode.SignatureHelp();
      help.signatures = [signature];
      help.activeSignature = 0;
      help.activeParameter = Math.min(call.activeParameter, Math.max(0, signature.parameters.length - 1));
      return help;
    }
  }, '(', ',');

  const hovers = vscode.languages.registerHoverProvider(selector, {
    async provideHover(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      if (!range) return null;
      const name = document.getText(range);
      if (BUILTINS[name]) return new vscode.Hover(`**${BUILTINS[name].signature}**\n\n${BUILTINS[name].detail}`, range);
      const symbols = await scanWorkspace(document);
      const before = document.getText(new vscode.Range(new vscode.Position(0, 0), position));
      const qualified = before.match(/\b([A-Za-z_]\w*)\.([A-Za-z_]\w*)$/);
      if (qualified && qualified[2] === name) {
        const namespace = qualified[1];
        const member = memberContextForName(namespace, name);
        if (member) return new vscode.Hover(`**${member.type} ${namespace}.${name}(${member.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})**`, range);
        const alias = before.match(new RegExp(`\\bimport\\s+([A-Za-z_]\\w*(?:\\.[A-Za-z_]\\w*)*)\\s+as\\s+${namespace}\\b`));
        const importedName = alias ? alias[1].split('.').pop() : namespace;
        const projectFunction = symbols.namespaces.get(importedName)?.functions.get(name);
        if (projectFunction) return new vscode.Hover(`**${projectFunction.returnType} ${name}(${projectFunction.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})**${projectFunction.documentation ? `\n\n${projectFunction.documentation}` : ''}`, range);
      }
      const fn = symbols.functions.get(name);
      if (fn) return new vscode.Hover(`**${fn.returnType} ${name}(${fn.parameters.map((p) => `${p.type} ${p.name}`).join(', ')})**${fn.documentation ? `\n\n${fn.documentation}` : ''}`, range);
      const variable = symbols.variables.get(name);
      if (variable) return new vscode.Hover(`**${variable.constant ? 'const ' : ''}${variable.type} ${name}**`, range);
      if (symbols.classes.has(name)) { const klass = symbols.classes.get(name); return new vscode.Hover(`**class ${name}**${klass.documentation ? `\n\n${klass.documentation}` : ''}`, range); }
      return null;
    }
  });

  const documentSymbols = vscode.languages.registerDocumentSymbolProvider(selector, {
    provideDocumentSymbols(document) {
      const source = maskedSource(document);
      const symbols = [];
      const add = (name, kind, offset) => {
        const end = matchingBraceEnd(source, offset);
        const startPosition = document.positionAt(offset);
        const endPosition = document.positionAt(end);
        const range = new vscode.Range(startPosition, endPosition);
        symbols.push(new vscode.DocumentSymbol(name, '', kind, range, new vscode.Range(startPosition, document.positionAt(offset + name.length))));
      };
      for (const match of source.matchAll(/\bnamespace\s+([A-Za-z_]\w*)/g)) add(match[1], vscode.SymbolKind.Namespace, match.index);
      for (const match of source.matchAll(/\bclass\s+([A-Za-z_]\w*)/g)) add(match[1], vscode.SymbolKind.Class, match.index);
      const type = '(?:void|var|any|int(?:8|16|32|64)?|bin|float|double|bool|string|char|Vector[234]|Color|[A-Za-z_]\\w*)';
      const functions = new RegExp(`\\b${type}\\s+([A-Za-z_]\\w*)\\s*\\([^;{}]*\\)\\s*\\{`, 'g');
      for (const match of source.matchAll(functions)) {
        const offset = match.index;
        const enclosingClass = [...source.matchAll(/\bclass\s+([A-Za-z_]\w*)\s*\{/g)]
          .filter((candidate) => candidate.index < offset && matchingBraceEnd(source, candidate.index) > offset).pop();
        add(match[1], enclosingClass ? vscode.SymbolKind.Method : vscode.SymbolKind.Function, offset);
      }
      return symbols.sort((a, b) => a.range.start.compareTo(b.range.start));
    }
  });

  const workspaceSymbols = vscode.languages.registerWorkspaceSymbolProvider({
    async provideWorkspaceSymbols(query) {
      const folder = vscode.workspace.workspaceFolders?.[0];
      if (!folder) return [];
      let anchor = vscode.workspace.textDocuments.find((doc) => doc.languageId === 'wobblescript' && vscode.workspace.getWorkspaceFolder(doc.uri)?.uri.toString() === folder.uri.toString());
      if (!anchor) {
        const files = await vscode.workspace.findFiles(new vscode.RelativePattern(folder, '**/*.wbs'), '**/{Build,build,out,node_modules,.git,packages}/**', 1);
        if (!files.length) return [];
        anchor = await vscode.workspace.openTextDocument(files[0]);
      }
      const symbols = await scanWorkspace(anchor);
      const matches = [];
      const add = (values, kind) => {
        for (const [name, value] of values) {
          if (!value.location || (query && !name.toLowerCase().includes(query.toLowerCase()))) continue;
          matches.push(new vscode.SymbolInformation(name, kind, '', value.location));
        }
      };
      add(symbols.namespaces, vscode.SymbolKind.Namespace);
      add(symbols.classes, vscode.SymbolKind.Class);
      add(symbols.functions, vscode.SymbolKind.Function);
      add(symbols.variables, vscode.SymbolKind.Variable);
      return matches;
    }
  });

  const definitions = vscode.languages.registerDefinitionProvider(selector, {
    async provideDefinition(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      if (!range) return null;
      const name = document.getText(range);
      const locations = await findSymbolLocations(document, name, false);
      return locations.length ? locations[0] : null;
    }
  });

  const references = vscode.languages.registerReferenceProvider(selector, {
    async provideReferences(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      return range ? findSymbolLocations(document, document.getText(range), true) : [];
    }
  });

  const highlights = vscode.languages.registerDocumentHighlightProvider(selector, {
    provideDocumentHighlights(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      if (!range) return [];
      const word = document.getText(range);
      const escaped = word.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
      return [...document.getText().matchAll(new RegExp(`\\b${escaped}\\b`, 'g'))].map((match) =>
        new vscode.DocumentHighlight(new vscode.Range(document.positionAt(match.index), document.positionAt(match.index + word.length))));
    }
  });

  const rename = vscode.languages.registerRenameProvider(selector, {
    async prepareRename(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      if (range) {
        const name = document.getText(range);
        if (KEYWORDS.includes(name) || TYPES.includes(name) || BUILTIN_NAMESPACES.includes(name)) return null;
      }
      return range || null;
    },
    async provideRenameEdits(document, position, newName) {
      if (!/^[A-Za-z_]\w*$/.test(newName) || KEYWORDS.includes(newName) || TYPES.includes(newName)) return null;
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_]\w*/);
      if (!range) return null;
      const locations = await findSymbolLocations(document, document.getText(range), true);
      const edit = new vscode.WorkspaceEdit();
      for (const location of locations) {
        const target = await vscode.workspace.openTextDocument(location.uri);
        const wordRange = target.getWordRangeAtPosition(location.range.start, /[A-Za-z_]\w*/);
        if (wordRange) edit.replace(location.uri, wordRange, newName);
      }
      return edit;
    }
  });

  const folding = vscode.languages.registerFoldingRangeProvider(selector, {
    provideFoldingRanges(document) {
      const source = maskedSource(document);
      const stack = [];
      const ranges = [];
      for (let offset = 0; offset < source.length; offset++) {
        if (source[offset] === '{') stack.push(document.positionAt(offset).line);
        else if (source[offset] === '}' && stack.length) {
          const start = stack.pop();
          const end = document.positionAt(offset).line;
          if (end > start) ranges.push(new vscode.FoldingRange(start, end, vscode.FoldingRangeKind.Region));
        }
      }
      return ranges;
    }
  });

  const semanticLegend = new vscode.SemanticTokensLegend(
    ['namespace', 'class', 'type', 'function', 'variable', 'property', 'keyword', 'string', 'number'],
    ['declaration', 'readonly']
  );
  const semanticTokens = vscode.languages.registerDocumentSemanticTokensProvider(selector, {
    provideDocumentSemanticTokens(document) {
      const source = maskedSource(document), original = document.getText();
      const kinds = new Map();
      const add = (offset, length, kind, modifiers = 0) => {
        if (!kinds.has(offset)) kinds.set(offset, { length, kind, modifiers });
      };
      const mark = (regex, kind, group = 0, modifiers = 0) => {
        for (const match of source.matchAll(regex)) {
          const value = group ? match[group] : match[0];
          const offset = match.index + (group ? match[0].indexOf(value) : 0);
          add(offset, value.length, kind, modifiers);
        }
      };
      mark(/\b(?:var|any|int(?:8|16|32|64)?|bin|void|float|double|bool|string|char|Vector[234]|Color)\b/g, 'type');
      mark(/\b(?:namespace|using|import|as|class|func|new|delete|if|else|while|for|break|continue|return|const|public|private|true|false)\b/g, 'keyword');
      mark(/\bnamespace\s+([A-Za-z_]\w*)/g, 'namespace', 1, 1);
      mark(/\bclass\s+([A-Za-z_]\w*)/g, 'class', 1, 1);
      mark(/\b(?:void|var|any|int(?:8|16|32|64)?|bin|float|double|bool|string|char|Vector[234]|Color|[A-Za-z_]\w*)\s+([A-Za-z_]\w*)\s*\(/g, 'function', 1, 1);
      mark(/\b([A-Za-z_]\w*)\s*(?=\()/g, 'function');
      mark(/\b(?:const\s+)?(?:var|any|int(?:8|16|32|64)?|bin|float|double|bool|string|char|Vector[234]|Color|[A-Za-z_]\w*)\s+([A-Za-z_]\w*)\b/g, 'variable', 1, 1);
      mark(/\.\s*([A-Za-z_]\w*)/g, 'property', 1);
      for (const match of original.matchAll(/"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'/g)) add(match.index, match[0].length, 'string');
      mark(/\b[0-9]+(?:\.[0-9]+)?\b/g, 'number');
      const typeIndex = new Map(semanticLegend.tokenTypes.map((name, index) => [name, index]));
      const builder = new vscode.SemanticTokensBuilder(semanticLegend);
      for (const [offset, token] of [...kinds.entries()].sort((a, b) => a[0] - b[0])) {
        const position = document.positionAt(offset);
        builder.push(position.line, position.character, token.length, typeIndex.get(token.kind), token.modifiers);
      }
      return builder.build();
    }
  }, semanticLegend);

  context.subscriptions.push(completions, signatures, hovers, documentSymbols, workspaceSymbols, definitions, references, highlights, rename, folding, semanticTokens);
}

function deactivate() {}

module.exports = { activate, deactivate };
