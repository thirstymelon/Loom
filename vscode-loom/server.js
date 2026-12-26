'use strict';

// Standalone JSON-RPC/LSP process. Compiler-produced semantic JSON is the source
// of truth for symbols and expression types; language.js supplies only lexical
// information needed for incomplete-buffer completion and token coloring.
const cp = require('node:child_process');
const fs = require('node:fs');
const fsp = fs.promises;
const os = require('node:os');
const path = require('node:path');
const { pathToFileURL, fileURLToPath } = require('node:url');
const loom = require('./language');
const { parseCompilerDiagnostics } = require('./diagnostics');
const { shadowInlineLasm } = require('./lasm-shadow');
const { makeSafetyReport, scanDiagnostics } = require('./safety-analysis');

const TOKEN_TYPES = ['namespace','type','class','function','parameter','variable','property','keyword','number','string','comment'];
const documents = new Map();
const requestChildren = new Map();
const cancelled = new Set();
const compilerDiagnostics = new Map();
const compilerDiagnosticTargets = new Map();
const openVersions = new Map();
const outputBuffer = Buffer.alloc(0);
let inputBuffer = outputBuffer;
let workspaces = [];
let compilerPath = '';
let lasmCompilerPath = '';
let includePaths = [];
let lintRun = 'onType';
let lintDelay = 500;
let semantic = { schemaVersion: 1, sources: [], symbols: [], expressions: [] };
let semanticByPath = new Map();
let semanticSymbols = new Map();
let semanticReferences = new Map();
let workspaceModules = new Set();
let generation = 0;
let indexTimer;
let analysisTimers = new Map();
let shuttingDown = false;

function send(message) {
  const body = Buffer.from(JSON.stringify(message), 'utf8');
  process.stdout.write(`Content-Length: ${body.length}\r\n\r\n`);
  process.stdout.write(body);
}
function response(id, result) { send({ jsonrpc: '2.0', id, result }); }
function errorResponse(id, code, message) { send({ jsonrpc: '2.0', id, error: { code, message } }); }
function notify(method, params) { send({ jsonrpc: '2.0', method, params }); }

function parseInput() {
  while (true) {
    const headerEnd = inputBuffer.indexOf('\r\n\r\n');
    if (headerEnd < 0) return;
    const header = inputBuffer.subarray(0, headerEnd).toString('ascii');
    const match = /(?:^|\r\n)Content-Length:\s*(\d+)/i.exec(header);
    if (!match) { inputBuffer = inputBuffer.subarray(headerEnd + 4); continue; }
    const size = Number(match[1]);
    if (!Number.isSafeInteger(size) || size < 0 || size > 64 * 1024 * 1024) { inputBuffer = Buffer.alloc(0); return; }
    const bodyStart = headerEnd + 4;
    if (inputBuffer.length < bodyStart + size) return;
    const body = inputBuffer.subarray(bodyStart, bodyStart + size).toString('utf8');
    inputBuffer = inputBuffer.subarray(bodyStart + size);
    try { dispatch(JSON.parse(body)); }
    catch (error) { notify('window/logMessage', { type: 1, message: `Invalid LSP message: ${error.message}` }); }
  }
}
process.stdin.on('data', chunk => { inputBuffer = Buffer.concat([inputBuffer, chunk]); parseInput(); });
process.stdin.on('end', () => { shuttingDown = true; process.exit(0); });

function pathForUri(uri) {
  try { return uri.startsWith('file:') ? path.resolve(fileURLToPath(uri)) : ''; } catch (_) { return ''; }
}
function uriForPath(filePath) { return pathToFileURL(path.resolve(filePath)).toString(); }
function rangeContains(range, pos) {
  const afterStart = pos.line > range.start.line || (pos.line === range.start.line && pos.character >= range.start.character);
  const beforeEnd = pos.line < range.end.line || (pos.line === range.end.line && pos.character <= range.end.character);
  return afterStart && beforeEnd;
}
function documentText(uri) { return documents.get(uri)?.text; }

// Only one compiler run should own a document or workspace index at a time.
// Starting a newer run kills the older child instead of letting it finish in
// the background (which is what made typing outpace the debounce).
const activeChildren = new Map();
function killActiveChild(key) {
  const child = activeChildren.get(key);
  if (!child) return;
  activeChildren.delete(key);
  try { child.kill(); } catch (_) {}
}

function run(command, args, options = {}, requestId, ownerKey) {
  return new Promise((resolve, reject) => {
    if (requestId !== undefined && cancelled.has(requestId)) { reject(Object.assign(new Error('Request cancelled'), { code: -32800 })); return; }
    if (ownerKey) killActiveChild(ownerKey);
    let child;
    try { child = cp.spawn(command, args, { ...options, windowsHide: true, stdio: ['ignore','pipe','pipe'] }); }
    catch (error) { reject(error); return; }
    if (requestId !== undefined) requestChildren.set(requestId, child);
    if (ownerKey) activeChildren.set(ownerKey, child);
    const release = () => {
      if (requestId !== undefined) requestChildren.delete(requestId);
      if (ownerKey && activeChildren.get(ownerKey) === child) activeChildren.delete(ownerKey);
    };
    let stdout = '', stderr = '';
    child.stdout.setEncoding('utf8').on('data', chunk => { stdout += chunk; });
    child.stderr.setEncoding('utf8').on('data', chunk => { stderr += chunk; });
    child.on('error', error => { release(); reject(error); });
    child.on('close', code => {
      release();
      if (cancelled.has(requestId)) reject(Object.assign(new Error('Request cancelled'), { code: -32800 }));
      else resolve({ code, stdout, stderr });
    });
  });
}

function findProjectRoot(file, fallbackRoot) {
  let dir = path.dirname(file);
  for (let i = 0; i < 8 && dir; i++) {
    if (fs.existsSync(path.join(dir, 'config.toml')) || fs.existsSync(path.join(dir, 'loom.toml'))) {
      return dir;
    }
    const parent = path.dirname(dir);
    if (parent === dir) break;
    dir = parent;
  }
  return fallbackRoot;
}

function detectToolchainKind(root) {
  if (root) {
    try {
      let text = '';
      for (const fname of ['loom.toml', 'config.toml']) {
        const p = path.join(root, fname);
        if (fs.existsSync(p)) { text = fs.readFileSync(p, 'utf8'); break; }
      }
      let section = '';
      let target = '';
      let cpu = '';
      let selected = '';
      for (const raw of text.split(/\r?\n/)) {
        const line = raw.replace(/#.*/, '').trim();
        const heading = /^\[([^\]]+)\]$/.exec(line);
        if (heading) { section = heading[1].toLowerCase(); continue; }
        const entry = /^([A-Za-z0-9_-]+)\s*=\s*"([^"]*)"/.exec(line);
        if (!entry) continue;
        const key = entry[1].toLowerCase();
        if (section === 'build' && key === 'target') target = entry[2].toLowerCase();
        if (section === 'build' && key === 'cpu') cpu = entry[2].toLowerCase();
        if (section === 'toolchain' && (key === 'name' || key === 'toolchain')) selected = entry[2].toLowerCase();
      }
      if (selected === 'stm32f411' || selected === 'stm_hal' || target.includes('thumbv7em') || cpu.includes('cortex-m4')) return 'stm32f411';
      if (selected === 'rp2040' || target.includes('thumbv6m') || cpu.includes('cortex-m0plus')) return 'rp2040';
      if (selected === 'uno' || target.includes('avr') || cpu.includes('atmega328')) return 'uno';
      if (selected === 'esp32' || target.includes('esp') || target.includes('xtensa') || cpu.includes('esp32')) return 'esp32';
      if (selected === 'loom-lasm') return 'loom-lasm';
      if (selected === 'native') return 'native';
    } catch (_) {}
  }
  return 'native';
}

function findToolchainBspFiles(kind) {
  if (!process.env.HOME) return [];
  const targetMap = { uno: 'avr', esp32: 'esp32', rp2040: 'rp2040', stm32f411: 'stm32f411' };
  const bspTarget = targetMap[kind];
  if (!bspTarget) return [];
  const targetDir = path.join(process.env.HOME, '.loom', 'toolchains', kind, 'sdk', 'targets', bspTarget);
  const bspDir = path.join(targetDir, 'bsp');
  const files = [];
  try {
    if (fs.existsSync(bspDir)) {
      for (const f of fs.readdirSync(bspDir)) {
        if (f.endsWith('.loom')) files.push(path.join(bspDir, f));
      }
    }
    if (fs.existsSync(targetDir)) {
      for (const f of fs.readdirSync(targetDir)) {
        if (f.endsWith('.loom')) files.push(path.join(targetDir, f));
      }
    }
  } catch (_) {}
  return files;
}

function findCompiler(root) {
  // A bare command name is a valid explicit choice; a path that no longer
  // exists must fall through to discovery rather than blocking it.
  if (compilerPath && (compilerPath.includes('/') || compilerPath.includes('\\')) && !fs.existsSync(compilerPath)) compilerPath = '';
  if (compilerPath) return compilerPath;
  if (process.env.LOOMC) return process.env.LOOMC;
  const preferredKind = detectToolchainKind(root);
  const kinds = [preferredKind, 'native'];

  const candidates = [];
  if (root) candidates.push(path.join(root, 'bin', 'loomc'), path.join(root, 'loomc'), path.join(root, '.build', 'loomc'));

  if (process.env.HOME) {
    if (preferredKind === 'rp2040') {
      candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc-rp2040'));
      candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', 'rp2040', 'bin', 'loomc-rp2040'));
    }
    for (const kind of kinds) {
      candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', kind, 'bin', 'loomc'));
      candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', kind, 'bin', 'loomc-native'));
    }
    candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc'));
    candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc-native'));
  }

  for (const prefix of ['/usr/local/share/loom/toolchains', '/usr/share/loom/toolchains', '/opt/loom/toolchains']) {
    for (const kind of kinds) candidates.push(path.join(prefix, kind, 'bin', 'loomc'));
  }
  candidates.push('/usr/local/bin/loomc', '/usr/bin/loomc');
  for (const candidate of candidates) { try { if (fs.existsSync(candidate)) return candidate; } catch (_) {} }
  return 'loomc';
}

function findLasmCompiler(root) {
  if (lasmCompilerPath && (lasmCompilerPath.includes('/') || lasmCompilerPath.includes('\\')) && !fs.existsSync(lasmCompilerPath)) lasmCompilerPath = '';
  if (lasmCompilerPath) return lasmCompilerPath;
  if (process.env.LOOM_LASM_COMPILER) return process.env.LOOM_LASM_COMPILER;
  const candidates = [];
  let current = root;
  for (let depth = 0; current && depth < 6; depth++) {
    for (const name of ['loom-lasm', 'loomc-lasm']) {
      candidates.push(path.join(current, 'bin', name), path.join(current, name));
      candidates.push(path.join(current, 'loom-lasm', 'bin', name));
    }
    const parent = path.dirname(current);
    if (parent === current) break;
    current = parent;
  }
  if (process.env.HOME) {
    for (const name of ['loom-lasm', 'loomc-lasm']) {
      candidates.push(path.join(process.env.HOME, '.local', 'bin', name));
      candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', 'loom-lasm', 'bin', name));
    }
  }
  candidates.push('/usr/local/bin/loom-lasm', '/opt/homebrew/bin/loom-lasm', '/usr/bin/loom-lasm');
  for (const candidate of candidates) {
    try { if (fs.statSync(candidate).isFile()) return candidate; } catch (_) {}
  }
  return 'loom-lasm';
}

const EXCLUDED_DIRS = new Set(['.git','.build','build','dist','target','node_modules','vendor','deps','.loom','audit','out','coverage']);
async function collectSourceFiles(root) {
  const files = [];
  const stack = [root];
  while (stack.length) {
    const dir = stack.pop();
    let entries;
    try { entries = await fsp.readdir(dir, { withFileTypes: true }); } catch (_) { continue; }
    for (const entry of entries) {
      if (entry.name.startsWith('.') && EXCLUDED_DIRS.has(entry.name)) continue;
      const full = path.join(dir, entry.name);
      if (entry.isDirectory()) { if (!EXCLUDED_DIRS.has(entry.name)) stack.push(full); }
      else if (entry.isFile() && (entry.name.endsWith('.loom') || entry.name.endsWith('.lasm'))) files.push(path.resolve(full));
    }
  }
  return files.sort();
}

async function workspaceSafetyReport() {
  const roots = workspaces.length ? workspaces : [];
  const paths = new Set();
  for (const root of roots) for (const file of await collectSourceFiles(root)) {
    if (file.toLowerCase().endsWith('.loom')) paths.add(path.resolve(file));
  }
  for (const uri of documents.keys()) {
    const file = pathForUri(uri);
    if (file && file.toLowerCase().endsWith('.loom')) paths.add(path.resolve(file));
  }
  const sources = [], errors = [];
  for (const file of [...paths].sort()) {
    const uri = uriForPath(file);
    const open = documents.get(uri);
    try {
      const text = open?.text !== undefined ? open.text : await fsp.readFile(file, 'utf8');
      sources.push({ file, text });
    } catch (error) {
      errors.push({ file, message: `Could not read source: ${error.message}` });
    }
  }
  return makeSafetyReport(sources, errors);
}

function allWorkspaceFiles() {
  const indexedPaths = new Set((semantic.sources || []).map(source => path.resolve(source.path)));
  for (const uri of documents.keys()) {
    const file = pathForUri(uri);
    if (file && (file.endsWith('.loom') || file.endsWith('.lasm'))) indexedPaths.add(file);
  }
  return [...indexedPaths].sort();
}

async function createCompilerInputs(root, files, overlayDirty) {
  const rawTemp = await fsp.mkdtemp(path.join(os.tmpdir(), 'loom-lsp-'));
  let temp = rawTemp;
  try { temp = fs.realpathSync(rawTemp); } catch (_) {}
  const inputs = [];
  const sourceOverrides = new Map();
  for (const file of files) {
    const uri = uriForPath(file), opened = documents.get(uri);
    let text;
    if (overlayDirty && opened && opened.text !== undefined) {
      text = opened.text;
    } else if (overlayDirty && file.toLowerCase().endsWith('.loom')) {
      try { text = await fsp.readFile(file, 'utf8'); } catch (_) {}
    }
    if (text !== undefined) {
      // Resolve the owner folder per file so a multi-root workspace does not
      // flatten files from additional roots onto the first root's paths.
      const owner = workspaces.find(folder => file === folder || file.startsWith(folder + path.sep)) || root;
      const ownerIndex = workspaces.indexOf(owner);
      const relative = path.relative(owner, file);
      const safeRelative = relative && !relative.startsWith(`..${path.sep}`) && !path.isAbsolute(relative) ? relative : path.basename(file);
      const target = path.join(temp, 'overlay', ownerIndex >= 0 ? String(ownerIndex) : 'external', safeRelative);
      await fsp.mkdir(path.dirname(target), { recursive: true });
      const compilerText = file.toLowerCase().endsWith('.loom') ? shadowInlineLasm(text) : text;
      await fsp.writeFile(target, compilerText, 'utf8');
      inputs.push(target);
      const resolvedTarget = path.resolve(target);
      sourceOverrides.set(resolvedTarget, file);
      try { sourceOverrides.set(fs.realpathSync(target), file); } catch (_) {}
    } else inputs.push(file);
  }
  return { temp: rawTemp, inputs, sourceOverrides };
}

async function importedSourceClosure(root, entryFile, entryText) {
  const files = new Set([path.resolve(entryFile)]);
  const candidates = new Set((semantic.sources || [])
    .map(source => path.resolve(source.path))
    .filter(file => file.toLowerCase().endsWith('.loom')));
  for (const workspace of workspaces.length ? workspaces : [root]) {
    for (const file of await collectSourceFiles(workspace)) {
      candidates.add(path.resolve(file));
    }
  }

  const moduleFiles = new Map();
  for (const file of candidates) {
    let text = documents.get(uriForPath(file))?.text;
    if (text === undefined) {
      try { text = await fsp.readFile(file, 'utf8'); } catch (_) { continue; }
    }
    const declaration = /^\s*(?:Generic\s+)?(?:LASM\s+)?Module\s+([A-Za-z_][A-Za-z0-9_.]*)/im.exec(text);
    const extension = path.extname(file).toLowerCase();
    const moduleName = (declaration?.[1] || (extension === '.loom' ? path.basename(file, extension) : '')).toLowerCase();
    if (!moduleName) continue;
    const paths = moduleFiles.get(moduleName) || [];
    paths.push(file);
    moduleFiles.set(moduleName, paths);
  }

  const queue = [{ file: path.resolve(entryFile), text: entryText }];
  const visited = new Set();
  while (queue.length) {
    const current = queue.shift();
    if (visited.has(current.file)) continue;
    visited.add(current.file);
    for (const line of current.text.split(/\r?\n/)) {
      const importMatch = /^\s*Import\s+([A-Za-z_][A-Za-z0-9_.]*)\b/i.exec(line.replace(/#.*/, ''));
      if (!importMatch) continue;
      const imported = moduleFiles.get(importMatch[1].toLowerCase());
      if (!imported?.length) continue;
      const sameWorkspace = imported.find(candidate =>
        workspaces.some(folder => (candidate === folder || candidate.startsWith(folder + path.sep)) &&
          (current.file === folder || current.file.startsWith(folder + path.sep))));
      const dependency = sameWorkspace || imported[0];
      if (files.has(dependency)) continue;
      files.add(dependency);
      let text = documents.get(uriForPath(dependency))?.text;
      if (text === undefined) {
        try { text = await fsp.readFile(dependency, 'utf8'); } catch (_) { continue; }
      }
      queue.push({ file: dependency, text });
    }
  }
  return [...files];
}

async function addLasmModuleBindings(root, workspace, requestId, ownerKey) {
  const lasmInputs = workspace.inputs.filter(file => path.extname(file).toLowerCase() === '.lasm');
  if (!lasmInputs.length) return;

  const bindings = [];
  const bindingDir = path.join(workspace.temp, 'lasm-bindings');
  await fsp.mkdir(bindingDir, { recursive: true });
  for (let index = 0; index < lasmInputs.length; index++) {
    const source = lasmInputs[index];
    const originalSource = workspace.sourceOverrides.get(path.resolve(source)) || source;
    const binding = path.join(bindingDir, `${index}-${path.basename(source, path.extname(source))}.loom`);
    const result = await run(
      findLasmCompiler(root),
      ['--emit-loom', binding, source],
      { cwd: root },
      requestId,
      ownerKey
    );
    if (result.code !== 0 || !fs.existsSync(binding)) {
      throw new Error(result.stderr.trim() || result.stdout.trim() || `LASM binding generation failed for '${originalSource}' (exit code ${result.code})`);
    }
    bindings.push(binding);
    workspace.sourceOverrides.set(path.resolve(binding), originalSource);
    try { workspace.sourceOverrides.set(fs.realpathSync(binding), originalSource); } catch (_) {}
  }

  workspace.inputs = workspace.inputs.filter(file => path.extname(file).toLowerCase() !== '.lasm');
  workspace.inputs.push(...bindings);
}

function compilerArgs(mode, outputPath, inputs, extraDirectories = []) {
  const args = [mode, '--output', outputPath, ...inputs];
  const directories = new Set([
    ...includePaths,
    ...workspaces.flatMap(root => [root, path.join(root, 'src')]),
    ...(semantic.sources || []).map(source => path.dirname(source.path)),
    ...extraDirectories
  ]);
  if (process.env.HOME) {
    const libDir = path.join(process.env.HOME, '.loom', 'libraries');
    try {
      if (fs.existsSync(libDir)) {
        for (const pkg of fs.readdirSync(libDir)) {
          const pkgPath = path.join(libDir, pkg);
          try {
            if (fs.statSync(pkgPath).isDirectory()) {
              directories.add(pkgPath);
              const pkgSrc = path.join(pkgPath, 'src');
              if (fs.existsSync(pkgSrc)) directories.add(pkgSrc);
            }
          } catch (_) {}
        }
      }
    } catch (_) {}
  }
  for (const include of directories) args.push('-I', include);
  return args;
}

function resetSemantic(next) {
  semantic = next;
  semanticByPath = new Map();
  semanticSymbols = new Map();
  semanticReferences = new Map();
  const sourceFiles = next.sources || [];
  for (const source of sourceFiles) semanticByPath.set(path.resolve(source.path), source);
  for (const symbol of next.symbols || []) semanticSymbols.set(symbol.id, symbol);
  for (const expression of next.expressions || []) {
    if (!expression.resolvedSymbol) continue;
    const source = sourceFiles[expression.sourceIndex];
    if (!source) continue;
    const uri = uriForPath(source.path);
    const rows = semanticReferences.get(expression.resolvedSymbol) || [];
    rows.push({ uri, range: expression.range, kind: expression.kind, owner: expression.owner });
    semanticReferences.set(expression.resolvedSymbol, rows);
  }
}



async function reindex(requestId) {
  const thisGeneration = ++generation;
  const files = [];
  for (const root of workspaces) files.push(...await collectSourceFiles(root));
  for (const [uri, doc] of documents) {
    const file = pathForUri(uri);
    if (file && (file.endsWith('.loom') || file.endsWith('.lasm')) && !files.includes(file)) files.push(file);
  }
  files.sort();
  notify('loom/indexStatus', { status: 'indexing', fileCount: files.length });
  workspaceModules = new Set();
  const loomFiles = [];
  for (const file of files) {
    const text = documents.get(uriForPath(file))?.text ?? await fsp.readFile(file, 'utf8').catch(() => '');
    const declaration = /^\s*(?:LASM\s+)?Module\s+([A-Za-z_][A-Za-z0-9_.]*)/im.exec(text);
    if (declaration) workspaceModules.add(declaration[1]);
    else if (path.extname(file).toLowerCase() === '.loom') workspaceModules.add(path.basename(file, path.extname(file)));
    if (path.extname(file).toLowerCase() === '.loom') loomFiles.push(file);
  }
  if (!loomFiles.length) {
    resetSemantic({ schemaVersion: 1, sources: [], symbols: [], expressions: [] });
    notify('loom/indexStatus', { status: 'ready', fileCount: files.length });
    return;
  }

  const sources = [];
  const allSymbols = [];
  const allExpressions = [];

  for (let i = 0; i < loomFiles.length; i++) {
    const file = loomFiles[i];
    const uri = uriForPath(file);
    const doc = documents.get(uri);
    let text = doc?.text;
    if (text === undefined) {
      try { text = await fsp.readFile(file, 'utf8'); } catch (_) { continue; }
    }
    const sourceIndex = sources.length;
    sources.push({ path: file, index: sourceIndex });

    const modMatch = /^\s*Module\s+([A-Za-z_][A-Za-z0-9_]*)/m.exec(text);
    const moduleName = modMatch ? modMatch[1] : path.basename(file, '.loom');

    const analysis = loom.analyze(text, uri);
    const toRange = (token) => ({
      start: { line: token.line, character: token.character },
      end: { line: token.line, character: token.character + (token.end - token.start) }
    });

    for (const s of analysis.symbols) {
      const range = toRange(s.token);
      let containerRange = range;
      if (s.kind === 'function') {
        const blk = analysis.blocks.find(b => b.name === s.name);
        if (blk) {
          const startToken = analysis.tokens.find(t => t.start === blk.start) || s.token;
          const endToken = analysis.tokens.filter(t => t.end <= blk.end).pop() || s.token;
          containerRange = {
            start: { line: startToken.line, character: startToken.character },
            end: { line: endToken.line, character: endToken.character + (endToken.end - endToken.start) }
          };
        }
      }
      const sym = {
        id: `${sourceIndex}:${s.name}:${s.kind}:${s.scope}`,
        name: s.name,
        kind: s.kind,
        type: { name: s.type || s.kind, kind: s.kind },
        scope: s.scope === 'workspace' ? 'module' : s.scope,
        module: moduleName,
        range: range,
        containerRange: containerRange,
        sourceIndex: sourceIndex
      };
      if (s.kind === 'function') {
        const blk = analysis.blocks.find(b => b.name === s.name);
        if (blk) {
          sym.type = {
            name: blk.result ? `(${blk.params.map(p => p.type).join(', ')}) -> ${blk.result}` : 'procedure',
            kind: 'blockPointer',
            element: { name: blk.result, kind: blk.result ? 'type' : 'null' }
          };
        }
      }
      allSymbols.push(sym);
    }

    const tokens = analysis.tokens;
    for (let j = 0; j < tokens.length - 1; j++) {
      const t = tokens[j];
      const next = tokens[j + 1];
      if (t.kind === 'identifier' && next?.value === '(') {
        let targetName = t.value;
        allExpressions.push({
          kind: 'call',
          text: targetName,
          range: toRange(t),
          sourceIndex: sourceIndex,
          owner: loom.currentBlock(analysis, t.start),
          resolvedSymbol: null
        });
      }
    }
  }

  for (const expr of allExpressions) {
    const sym = allSymbols.find(s => s.name === expr.text && (s.kind === 'function' || s.kind === 'externFunction'));
    if (sym) {
      expr.resolvedSymbol = sym.id;
    }
  }

  if (thisGeneration !== generation) return;
  resetSemantic({ schemaVersion: 1, positionEncoding: 'utf-16', sources, symbols: allSymbols, expressions: allExpressions });
  notify('loom/indexStatus', { status: 'ready', fileCount: files.length, symbolCount: allSymbols.length, failedFiles: 0 });
}

function scheduleIndex(delay = 650) {
  clearTimeout(indexTimer);
  generation++;
  indexTimer = setTimeout(() => reindex().catch(error => notify('window/logMessage', { type: 1, message: error.message })), delay);
}

function setCompilerDiagnostics(ownerUri, items, workspace) {
  const previousTargets = compilerDiagnosticTargets.get(ownerUri) || new Set();
  for (const targetUri of previousTargets) {
    const owners = compilerDiagnostics.get(targetUri);
    owners?.delete(ownerUri);
    if (owners && !owners.size) compilerDiagnostics.delete(targetUri);
  }
  const grouped = new Map();
  for (const item of items) {
    let targetUri = ownerUri;
    if (item.file) {
      const outputPath = path.resolve(item.file);
      let sourcePath = workspace.sourceOverrides.get(outputPath);
      if (!sourcePath) {
        try { sourcePath = workspace.sourceOverrides.get(fs.realpathSync(outputPath)); } catch (_) {}
      }
      if (!sourcePath) {
        const isKnownInput = workspace.inputs.some(inp => path.resolve(inp) === outputPath);
        if (!isKnownInput) continue;
        sourcePath = outputPath;
      }
      targetUri = uriForPath(sourcePath);
    }
    if (!grouped.has(targetUri)) grouped.set(targetUri, []);
    const { file, ...diagnostic } = item;
    grouped.get(targetUri).push(diagnostic);
  }
  const targets = new Set([ownerUri, ...previousTargets, ...grouped.keys()]);
  for (const [targetUri, diagnostics] of grouped) {
    if (!compilerDiagnostics.has(targetUri)) compilerDiagnostics.set(targetUri, new Map());
    compilerDiagnostics.get(targetUri).set(ownerUri, diagnostics);
  }
  compilerDiagnosticTargets.set(ownerUri, new Set(grouped.keys()));
  for (const targetUri of targets) publishDiagnostics(targetUri);
}

function removeCompilerDiagnostics(ownerUri) {
  const targets = compilerDiagnosticTargets.get(ownerUri) || new Set();
  for (const targetUri of targets) {
    const owners = compilerDiagnostics.get(targetUri);
    owners?.delete(ownerUri);
    if (owners && !owners.size) compilerDiagnostics.delete(targetUri);
    publishDiagnostics(targetUri);
  }
  compilerDiagnosticTargets.delete(ownerUri);
}

const checkGenerations = new Map();
async function checkDocument(uri, requestId) {
  const doc = documents.get(uri), file = pathForUri(uri);
  if (!doc || !file) return;
  if (file.toLowerCase().endsWith('.lasm')) return checkLasmDocument(uri, requestId);
  const generation = (checkGenerations.get(uri) || 0) + 1;
  checkGenerations.set(uri, generation);
  const root = workspaces.find(folder => file === folder || file.startsWith(folder + path.sep)) || path.dirname(file);
  let workspace;
  try {
    const files = await importedSourceClosure(root, file, doc.text);
    workspace = await createCompilerInputs(root, files, true);
  }
  catch (_) { return; }
  try {
    await addLasmModuleBindings(root, workspace, requestId, `check:${uri}`);
    const projectRoot = findProjectRoot(file, root);
    const tcKind = detectToolchainKind(projectRoot);
    const isBaremetal = tcKind === 'uno' || tcKind === 'esp32' || tcKind === 'rp2040' || tcKind === 'stm32f411';
    const bspFiles = findToolchainBspFiles(tcKind);
    const bspFileSet = new Set(bspFiles.map(f => path.resolve(f)));
    const includeFlags = [];
    const dirs = new Set([
      ...workspace.inputs.map(input => path.dirname(input)),
      ...bspFiles.map(f => path.dirname(f)),
      ...includePaths,
      path.dirname(file),
      projectRoot,
      path.join(projectRoot, 'src'),
      ...(semantic.sources || [])
        .filter(source => source.path === projectRoot || source.path.startsWith(projectRoot + path.sep))
        .map(source => path.dirname(source.path))
    ]);
    if (process.env.HOME) {
      const libDir = path.join(process.env.HOME, '.loom', 'libraries');
      try {
        if (fs.existsSync(libDir)) {
          for (const pkg of fs.readdirSync(libDir)) {
            const pkgPath = path.join(libDir, pkg);
            try {
              if (fs.statSync(pkgPath).isDirectory()) {
                dirs.add(pkgPath);
                const pkgSrc = path.join(pkgPath, 'src');
                if (fs.existsSync(pkgSrc)) dirs.add(pkgSrc);
              }
            } catch (_) {}
          }
        }
      } catch (_) {}
    }
    for (const dir of dirs) {
      if (dir && typeof dir === 'string' && dir.trim().length > 0) {
        includeFlags.push('-I', dir);
      }
    }
    const seenNames = new Set();
    const checkInputs = [];
    for (const f of [...workspace.inputs, ...bspFiles]) {
      const base = path.basename(f).toLowerCase();
      if (seenNames.has(base)) continue;
      seenNames.add(base);
      checkInputs.push(f);
    }
    const checkArgs = ['--check', ...(isBaremetal ? ['--baremetal'] : []), ...checkInputs, ...includeFlags];
    const result = await run(findCompiler(projectRoot), checkArgs, { cwd: projectRoot }, requestId, `check:${uri}`);
    if (checkGenerations.get(uri) !== generation) return;
    if (result.code === null) return;
    if (!documents.has(uri) || documents.get(uri).version !== doc.version) return;
    const items = parseCompilerDiagnostics(`${result.stderr}\n${result.stdout}`)
      .filter(item => !item.file || !bspFileSet.has(path.resolve(item.file)))
      .map(item => ({
        severity: item.severity,
        code: item.code || 'LOOM-COMPILER',
        message: item.message,
        file: item.file,
        range: { start: { line: item.line, character: item.column }, end: { line: item.line, character: item.column + item.length } }
      }));
    setCompilerDiagnostics(uri, items, workspace);
  } catch (error) {
    if (error.code !== -32800) notify('window/logMessage', { type: 1, message: `Loom compiler check failed: ${error.message}` });
  } finally { await fsp.rm(workspace.temp, { recursive: true, force: true }).catch(() => {}); }
}

function parseLasmDiagnostics(output, file) {
  const text = output.trim();
  if (!text) return [];
  let payload;
  try { payload = JSON.parse(text); }
  catch (error) { throw new Error(`LASM checker returned invalid JSON diagnostics: ${error.message}`); }
  if (!payload || !Array.isArray(payload.diagnostics)) throw new Error('LASM checker JSON did not contain a diagnostics array.');
  return payload.diagnostics.map(item => {
    const line = Number(item.line), column = Number(item.column);
    if (!Number.isInteger(line) || line < 1 || !Number.isInteger(column) || column < 1 || typeof item.message !== 'string') {
      throw new Error('LASM checker returned a malformed diagnostic.');
    }
    const severity = item.severity === 'warning' ? 2 : item.severity === 'information' ? 3 : item.severity === 'hint' ? 4 : 1;
    const start = { line: line - 1, character: column - 1 };
    return {
      file: item.file || file,
      severity,
      code: item.code || 'LASM000',
      message: item.message,
      range: { start, end: { line: start.line, character: start.character + 1 } }
    };
  });
}

async function checkLasmDocument(uri, requestId) {
  const doc = documents.get(uri), file = pathForUri(uri);
  if (!doc || !file) return;
  const generation = (checkGenerations.get(uri) || 0) + 1;
  checkGenerations.set(uri, generation);
  const root = workspaces.find(folder => file === folder || file.startsWith(folder + path.sep)) || path.dirname(file);
  let workspace;
  try { workspace = await createCompilerInputs(root, [file], true); }
  catch (error) {
    notify('window/logMessage', { type: 1, message: `Unable to prepare LASM diagnostics: ${error.message}` });
    return;
  }
  try {
    const result = await run(findLasmCompiler(root), ['--check', workspace.inputs[0], '--diagnostic-format=json'], { cwd: root }, requestId, `check:${uri}`);
    if (checkGenerations.get(uri) !== generation || !documents.has(uri) || documents.get(uri).version !== doc.version) return;
    const output = result.stderr.trim() || result.stdout.trim();
    const items = parseLasmDiagnostics(output, workspace.inputs[0]);
    if (result.code !== 0 && !items.length) throw new Error(output || `checker exited with code ${result.code}`);
    setCompilerDiagnostics(uri, items, workspace);
  } catch (error) {
    if (error.code !== -32800) notify('window/logMessage', { type: 1, message: `LASM checker failed: ${error.message}` });
  } finally { await fsp.rm(workspace.temp, { recursive: true, force: true }).catch(() => {}); }
}

function removeDocumentState(uri) {
  removeCompilerDiagnostics(uri);
  openVersions.delete(uri);
  checkGenerations.delete(uri);
  killActiveChild(`check:${uri}`);
}

function scheduleDocumentAnalysis(uri, saved = false) {
  clearTimeout(analysisTimers.get(uri));
  const doc = documents.get(uri), version = doc?.version;
  if (lintRun === 'onSave') {
    scheduleIndex(500);
    if (saved && doc) checkDocument(uri).catch(error => notify('window/logMessage', { type: 1, message: error.message }));
    return;
  }
  analysisTimers.set(uri, setTimeout(() => {
    analysisTimers.delete(uri);
    if (!doc || documents.get(uri)?.version !== version) return;
    checkDocument(uri).catch(error => notify('window/logMessage', { type: 1, message: error.message }));
    scheduleIndex();
  }, lintDelay));
}

function publishDiagnostics(uri) {
  const compilerItems = [...(compilerDiagnostics.get(uri)?.values() || [])].flat();
  const doc = documents.get(uri);
  const preCompileItems = (doc && !uri.toLowerCase().endsWith('.lasm'))
    ? scanDiagnostics(uri, doc.text).map(item => ({
        range: item.range,
        severity: item.severity === 'error' ? 1 : item.severity === 'warning' ? 2 : 3,
        code: item.ruleId,
        source: 'loom-audit',
        message: item.message,
        data: item.fix ? { replacement: item.fix.replacement, title: item.fix.title } : undefined
      }))
    : [];
  const merged = [...compilerItems];
  for (const pre of preCompileItems) {
    const dup = merged.some(d => d.range?.start?.line === pre.range.start.line && d.range?.start?.character === pre.range.start.character);
    if (!dup) merged.push(pre);
  }
  notify('textDocument/publishDiagnostics', { uri, version: doc?.version, diagnostics: merged });
  notify('loom/diagnosticCount', { uri, count: merged.length });
}

function uriForSourceIndex(index) {
  const source = semantic.sources?.[index];
  return source ? uriForPath(source.path) : '';
}
function allSymbols() { return semantic.symbols || []; }
function symbolForId(id) { return semanticSymbols.get(id); }
function tokenAt(uri, position) {
  const doc = documents.get(uri);
  if (!doc) return null;
  const tokens = loom.tokenize(doc.text);
  return tokens.find(token => token.line === position.line && token.character <= position.character && position.character <= token.character + token.end - token.start) || null;
}
function offsetAt(text, position) {
  const rows = text.split(/\r?\n/);
  let offset = 0;
  for (let i = 0; i < Math.min(position.line, rows.length); i++) offset += rows[i].length + (text.includes('\r\n') ? 2 : 1);
  return offset + (rows[position.line] || '').slice(0, position.character).length;
}
function symbolAt(uri, position) {
  const token = tokenAt(uri, position);
  if (!token) return null;
  const sourceIndex = semantic.sources?.find(source => path.resolve(source.path) === pathForUri(uri))?.index;
  const sourceRefs = (semantic.expressions || []).filter(expr => expr.sourceIndex === sourceIndex && expr.kind === 'call' && expr.resolvedSymbol && expr.range?.start.line === token.line && expr.range?.end.line === token.line && token.character >= expr.range.start.character && token.character < expr.range.end.character);
  if (sourceRefs.length) return symbolForId(sourceRefs[0].resolvedSymbol);
  return allSymbols().find(symbol => symbol.name === token.value && semantic.sources?.[symbol.sourceIndex]?.index === sourceIndex) || null;
}

function lspSymbol(symbol) {
  const uri = uriForSourceIndex(symbol.sourceIndex);
  return { name: symbol.name, kind: symbol.kind === 'function' || symbol.kind === 'externFunction' ? 12 : symbol.kind === 'record' ? 23 : symbol.kind === 'enum' ? 10 : symbol.kind === 'field' ? 8 : symbol.kind === 'enumMember' ? 20 : 13,
    location: { uri, range: symbol.range }, containerName: symbol.scope !== 'module' ? symbol.scope : symbol.module };
}
function symbolsForDocument(uri) {
  const sourceIndex = semantic.sources?.find(source => path.resolve(source.path) === pathForUri(uri))?.index;
  return allSymbols().filter(symbol => symbol.sourceIndex === sourceIndex);
}

function currentBlockName(uri, position) {
  const sourceIndex = semantic.sources?.find(source => path.resolve(source.path) === pathForUri(uri))?.index;
  const functions = allSymbols().filter(symbol => symbol.sourceIndex === sourceIndex && (symbol.kind === 'function' || symbol.kind === 'externFunction') && symbol.containerRange && rangeContains(symbol.containerRange, position));
  return functions.sort((a, b) => (a.containerRange.end.line - a.containerRange.start.line) - (b.containerRange.end.line - b.containerRange.start.line))[0]?.name || '';
}

function lasmArchitecture(uri) {
  const file = pathForUri(uri), docText = documents.get(uri)?.text || '';
  const root = workspaces.find(folder => file && (file === folder || file.startsWith(folder + path.sep))) || (file ? path.dirname(file) : '');
  let configText = '';
  if (root) {
    for (const name of ['config.toml', 'loom.toml']) {
      try { configText = fs.readFileSync(path.join(root, name), 'utf8'); break; } catch (_) {}
    }
  }
  const text = `${docText}\n${configText}`.replace(/#.*/g, '').toLowerCase();
  if (/\b(?:arm64|aarch64)\b/.test(text)) return 'arm64';
  if (/\b(?:thumbv6m|cortex-m0plus|rp2040|arm32|thumb)\b/.test(text)) return 'arm32';
  if (/\b(?:x86_64|x86-64|amd64)\b/.test(text)) return 'x86_64';
  if (/\b(?:riscv64|riscv)\b/.test(text)) return 'riscv64';
  return 'generic';
}

const LASM_REGISTERS_BY_ARCH = {
  arm64: /^(?:[XW](?:[0-9]|[12][0-9]|30)|[VQDS][0-9]{1,2}|SP|LR|XZR|WZR)$/,
  arm32: /^(?:R(?:[0-9]|1[0-5])|SP|LR|FP)$/,
  x86_64: /^(?:R(?:AX|BX|CX|DX|SI|DI|BP|SP|[89]|1[0-5])|E(?:AX|BX|CX|DX|SI|DI|BP|SP)|(?:AX|BX|CX|DX|SI|DI|BP)|(?:XMM|YMM|ZMM)[0-9]{1,2})$/,
  riscv64: /^(?:ZERO|RA|GP|TP|FP|A[0-7]|T[0-6]|S(?:[0-9]|1[01]))$/
};
const LASM_INSTRUCTIONS_BY_ARCH = {
  arm64: ['ADD','B','BL','BR','CBNZ','CBZ','CMP','DSB','ISB','LDR','LDRB','MOV','MOVK','MOVZ','RET','STR','STRB','WFI'],
  arm32: ['ADD','ADDS','B','BL','BX','CMP','LDR','MOV','MOVS','STR','SUBS','WFI'],
  x86_64: ['ADD','CALL','CMP','JMP','LEA','MFENCE','MOV','POP','PUSH','RET','SUB','SYSCALL'],
  riscv64: ['ADD','ADDI','BEQ','BNE','ECALL','JAL','LI','LW','RET','SW']
};
function lasmRegistersFor(architecture) {
  const filter = LASM_REGISTERS_BY_ARCH[architecture];
  return [...loom.LASM_REGISTERS].filter(register => !filter || filter.test(register)).sort();
}

const bspAnalysisCache = new Map();
function getBspModuleAnalyses(tcKind) {
  if (!tcKind || tcKind === 'native' || tcKind === 'loom-lasm') return [];
  if (bspAnalysisCache.has(tcKind)) return bspAnalysisCache.get(tcKind);
  const files = findToolchainBspFiles(tcKind);
  const entries = [];
  for (const f of files) {
    try {
      const text = fs.readFileSync(f, 'utf8');
      const analysis = loom.analyze(text, uriForPath(f));
      const modMatch = /^\s*(?:Generic\s+)?(?:LASM\s+)?Module\s+([A-Za-z_][A-Za-z0-9_.]*)/im.exec(text);
      const moduleName = modMatch ? modMatch[1] : path.basename(f, '.loom');
      entries.push({ file: f, moduleName, moduleLower: moduleName.toLowerCase(), analysis });
    } catch (_) {}
  }
  bspAnalysisCache.set(tcKind, entries);
  return entries;
}

function formatParamCallSnippet(name, params) {
  if (!params || !params.length) return `${name}()`;
  const args = params.map((p, idx) => `\${${idx + 1}:${p.name}}`).join(', ');
  return `${name}(${args})`;
}

function formatParamDetail(params, result) {
  const sig = `(${(params || []).map(p => `${p.name} : ${p.type}`).join(', ')})`;
  return result ? `${sig} -> ${result}` : sig;
}

const LOOM_COMPLETION_SNIPPETS = [
  { label: 'Module with Formal_Verification', insertText: 'Module ${1:Main} with Formal_Verification\n\n$0', detail: 'Module header with formal verification' },
  { label: 'Block (function)', insertText: 'Block ${1:Name}\nTakes\n    ${2:Param} : ${3:Unsigned_16}\nProduces ${4:Unsigned_16}\nDeclares\n    $5\nImplements\n    Give ${6:0}\nEnd ${1:Name}', detail: 'Loom function block' },
  { label: 'Block (procedure)', insertText: 'Block ${1:Name}\nDeclares\n    $2\nImplements\n    $0\nEnd ${1:Name}', detail: 'Loom procedure block' },
  { label: 'Proves', insertText: 'Proves\n    Given : ${1:Condition}\n    Guarantees : ${2:Condition}\n$0', detail: 'Formal verification contract section' },
  { label: 'try ... fallback', insertText: 'try { ${1:Expr} }\nfallback {\n    $0\n}', detail: 'Error handling with fallback block' },
  { label: 'Ensure { ... }', insertText: 'Ensure { ${1:Cleanup} }', detail: 'Scope-exit cleanup block' },
  { label: 'If ... End If', insertText: 'If ${1:Condition}\n    $0\nEnd If', detail: 'Conditional block' },
  { label: 'If ... Else ... End If', insertText: 'If ${1:Condition}\n    $2\nElse\n    $0\nEnd If', detail: 'Conditional with Else' },
  { label: 'Loop range (1-based)', insertText: 'Loop ${1:Index} in 1 .. ${2:Length}\n    Keep : ${3:Invariant}\n    $0\nEnd Loop', detail: '1-based range loop with optional invariant' },
  { label: 'Loop while', insertText: 'Loop while (${1:Condition})\n    $0\nEnd Loop', detail: 'While loop' },
  { label: 'Loop', insertText: 'Loop\n    $0\nEnd Loop', detail: 'Infinite loop' },
  { label: 'Match ... End Match', insertText: 'Match ${1:Expr}\n    When ${2:0}: $3\n    Default: $0\nEnd Match', detail: 'Pattern match statement' },
  { label: 'When', insertText: 'When ${1:Pattern}: $0', detail: 'Match arm' },
  { label: 'Tagged Record', insertText: 'Tagged Record ${1:Name}\n    ${2:Field} : ${3:Unsigned_8}\nEnd ${1:Name}', detail: 'Tagged record declaration' },
  { label: 'Enum', insertText: 'Enum ${1:Name} : ${2:Unsigned_8}\n    ${3:Variant} = 0\nEnd ${1:Name}', detail: 'Enum declaration' },
  { label: 'PWM.Pin', insertText: '${1:LED} : PWM.Pin = ${2:9}', detail: 'Declare PWM pin' },
  { label: 'GPIO.Pin', insertText: '${1:Pin} : GPIO.Pin = ${2:13}', detail: 'Declare GPIO pin' },
  { label: 'I2C.Port', insertText: '${1:Sensor} : I2C.Port = (${2:18}, ${3:19})', detail: 'Declare I2C port (SDA, SCL)' },
  { label: 'SPI.Port', insertText: '${1:Display} : SPI.Port = (${2:12}, ${3:11}, ${4:13}, ${5:10})', detail: 'Declare SPI port (MISO, MOSI, SCK, CS)' },
  { label: 'UART.Port', insertText: '${1:Serial} : UART.Port = (${2:1}, ${3:0})', detail: 'Declare UART port (TX, RX)' }
];

const BUILTIN_TYPE_METHODS = {
  File_Handle: [
    { name: 'Open', detail: 'File_Handle.Open(Path : String, Mode : String) -> Boolean or File_IO_Error', insertText: 'Open(${1:Path}, "${2:r}")' },
    { name: 'Close', detail: 'File_Handle.Close', insertText: 'Close' },
    { name: 'Position', detail: 'File_Handle.Position -> Unsigned_64', insertText: 'Position' },
    { name: 'Read_All', detail: 'File_Handle.Read_All -> Text', insertText: 'Read_All' },
    { name: 'Read', detail: 'File_Handle.Read(Bytes : Unsigned_64) -> Text', insertText: 'Read(${1:Bytes})' },
    { name: 'Write', detail: 'File_Handle.Write(Data : String)', insertText: 'Write(${1:Data})' },
    { name: 'Write_Line', detail: 'File_Handle.Write_Line(Data : String)', insertText: 'Write_Line(${1:Data})' },
    { name: 'Flush', detail: 'File_Handle.Flush', insertText: 'Flush' },
    { name: 'Seek', detail: 'File_Handle.Seek(Offset : Unsigned_64)', insertText: 'Seek(${1:Offset})' },
    { name: 'Truncate', detail: 'File_Handle.Truncate(Size : Unsigned_64)', insertText: 'Truncate(${1:Size})' }
  ],
  File: [
    { name: 'Open', detail: 'File.Open(Path : String, Mode : String)', insertText: 'Open(${1:Path}, "${2:r}")' },
    { name: 'Close', detail: 'File.Close', insertText: 'Close' },
    { name: 'Position', detail: 'File.Position -> Unsigned_64', insertText: 'Position' },
    { name: 'Read_All', detail: 'File.Read_All -> Text', insertText: 'Read_All' },
    { name: 'Flush', detail: 'File.Flush', insertText: 'Flush' },
    { name: 'Seek', detail: 'File.Seek(Offset : Unsigned_64)', insertText: 'Seek(${1:Offset})' },
    { name: 'Truncate', detail: 'File.Truncate(Size : Unsigned_64)', insertText: 'Truncate(${1:Size})' }
  ],
  Text: [
    { name: 'Length', detail: 'Text.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Capacity', detail: 'Text.Capacity -> Unsigned_64', insertText: 'Capacity' },
    { name: 'Contains', detail: 'Text.Contains(Sub : String) -> Boolean', insertText: 'Contains(${1:Sub})' },
    { name: 'Index', detail: 'Text.Index(Sub : String) -> Unsigned_64', insertText: 'Index(${1:Sub})' },
    { name: 'Find', detail: 'Text.Find(Pattern : String) -> Unsigned_64', insertText: 'Find(${1:Pattern})' },
    { name: 'Substring', detail: 'Text.Substring(Start : Unsigned_64, End : Unsigned_64) -> Text', insertText: 'Substring(${1:1}, ${2:End})' },
    { name: 'Starts_With', detail: 'Text.Starts_With(Prefix : String) -> Boolean', insertText: 'Starts_With(${1:Prefix})' },
    { name: 'Ends_With', detail: 'Text.Ends_With(Suffix : String) -> Boolean', insertText: 'Ends_With(${1:Suffix})' },
    { name: 'Trim', detail: 'Text.Trim -> Text', insertText: 'Trim' },
    { name: 'Split', detail: 'Text.Split(Delimiter : String) -> Text Vector', insertText: 'Split(${1:Delim})' },
    { name: 'Clear', detail: 'Text.Clear', insertText: 'Clear' },
    { name: 'To_String', detail: 'Text.To_String -> String', insertText: 'To_String' }
  ],
  String: [
    { name: 'Length', detail: 'String.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Contains', detail: 'String.Contains(Sub : String) -> Boolean', insertText: 'Contains(${1:Sub})' },
    { name: 'Index', detail: 'String.Index(Sub : String) -> Unsigned_64', insertText: 'Index(${1:Sub})' },
    { name: 'Find', detail: 'String.Find(Pattern : String) -> Unsigned_64', insertText: 'Find(${1:Pattern})' },
    { name: 'Substring', detail: 'String.Substring(Start : Unsigned_64, End : Unsigned_64) -> Text', insertText: 'Substring(${1:1}, ${2:End})' },
    { name: 'Starts_With', detail: 'String.Starts_With(Prefix : String) -> Boolean', insertText: 'Starts_With(${1:Prefix})' },
    { name: 'Ends_With', detail: 'String.Ends_With(Suffix : String) -> Boolean', insertText: 'Ends_With(${1:Suffix})' },
    { name: 'Trim', detail: 'String.Trim -> Text', insertText: 'Trim' },
    { name: 'Split', detail: 'String.Split(Delimiter : String) -> Text Vector', insertText: 'Split(${1:Delim})' }
  ],
  Character: [
    { name: 'Is_Digit', detail: 'Character.Is_Digit -> Boolean', insertText: 'Is_Digit' },
    { name: 'Is_Alpha', detail: 'Character.Is_Alpha -> Boolean', insertText: 'Is_Alpha' },
    { name: 'Is_Alnum', detail: 'Character.Is_Alnum -> Boolean', insertText: 'Is_Alnum' },
    { name: 'Is_Whitespace', detail: 'Character.Is_Whitespace -> Boolean', insertText: 'Is_Whitespace' }
  ],
  Vector: [
    { name: 'Push', detail: 'Vector.Push(Item)', insertText: 'Push(${1:Item})' },
    { name: 'Append', detail: 'Vector.Append(Item)', insertText: 'Append(${1:Item})' },
    { name: 'Pop', detail: 'Vector.Pop -> Element', insertText: 'Pop' },
    { name: 'Length', detail: 'Vector.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Capacity', detail: 'Vector.Capacity -> Unsigned_64', insertText: 'Capacity' },
    { name: 'Contains', detail: 'Vector.Contains(Item) -> Boolean', insertText: 'Contains(${1:Item})' },
    { name: 'Index', detail: 'Vector.Index(Item) -> Unsigned_64', insertText: 'Index(${1:Item})' },
    { name: 'Index_All', detail: 'Vector.Index_All(Item) -> Unsigned_64 Vector', insertText: 'Index_All(${1:Item})' },
    { name: 'Clear', detail: 'Vector.Clear', insertText: 'Clear' }
  ],
  HMap: [
    { name: 'Contains', detail: 'HMap.Contains(Key) -> Boolean', insertText: 'Contains(${1:Key})' },
    { name: 'Remove', detail: 'HMap.Remove(Key)', insertText: 'Remove(${1:Key})' },
    { name: 'Length', detail: 'HMap.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Clear', detail: 'HMap.Clear', insertText: 'Clear' }
  ],
  Array: [
    { name: 'Length', detail: 'Array.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Contains', detail: 'Array.Contains(Item) -> Boolean', insertText: 'Contains(${1:Item})' },
    { name: 'Index', detail: 'Array.Index(Item) -> Unsigned_64', insertText: 'Index(${1:Item})' },
    { name: 'Index_All', detail: 'Array.Index_All(Item) -> Unsigned_64 Vector', insertText: 'Index_All(${1:Item})' }
  ],
  Slice: [
    { name: 'Length', detail: 'Slice.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Contains', detail: 'Slice.Contains(Item) -> Boolean', insertText: 'Contains(${1:Item})' },
    { name: 'Index', detail: 'Slice.Index(Item) -> Unsigned_64', insertText: 'Index(${1:Item})' },
    { name: 'Index_All', detail: 'Slice.Index_All(Item) -> Unsigned_64 Vector', insertText: 'Index_All(${1:Item})' }
  ],
  String_Builder: [
    { name: 'Length', detail: 'String_Builder.Length -> Unsigned_64', insertText: 'Length' },
    { name: 'Append', detail: 'String_Builder.Append(Value : String)', insertText: 'Append(${1:Value})' },
    { name: 'Clear', detail: 'String_Builder.Clear', insertText: 'Clear' },
    { name: 'To_String', detail: 'String_Builder.To_String -> String', insertText: 'To_String' }
  ]
};

function completion(uri, position) {
  const doc = documents.get(uri); if (!doc) return [];
  const isLasm = uri.toLowerCase().endsWith('.lasm');
  if (isLasm) {
    const items = [];
    const architecture = lasmArchitecture(uri);
    for (const r of lasmRegistersFor(architecture)) {
      items.push({ label: r, kind: 6, detail: `Loom-LASM register ${r}`, sortText: `2_${r}` });
    }
    for (const instruction of LASM_INSTRUCTIONS_BY_ARCH[architecture] || []) {
      items.push({ label: instruction, kind: 3, detail: `${architecture} instruction`, sortText: `1_${instruction}` });
    }
    for (const kw of loom.LASM_KEYWORDS) {
      items.push({ label: kw, kind: 14, detail: 'Loom-LASM keyword', sortText: `4_${kw}` });
    }
    for (const t of loom.LASM_TYPES) {
      items.push({ label: t, kind: 7, detail: `Loom-LASM type ${t}`, sortText: `3_${t}` });
    }
    const regAliasRegex = /\b([XW][0-9]+|SP)\s+as\s+([A-Za-z0-9_]+)\s*:\s*(?:Volatile\s+)?([A-Za-z0-9_]+)/g;
    let match;
    while ((match = regAliasRegex.exec(doc.text)) !== null) {
      items.push({
        label: match[2],
        kind: 6,
        detail: `${match[2]} -> ${match[1]} : ${match[3]}`,
        documentation: `Hardware register ${match[1]} bound to ${match[2]}`,
        sortText: `0_${match[2]}`
      });
    }
    return items;
  }

  const file = pathForUri(uri);
  const fallbackRoot = workspaces.find(folder => file && (file === folder || file.startsWith(folder + path.sep))) || (file ? path.dirname(file) : '');
  const projectRoot = file ? findProjectRoot(file, fallbackRoot) : fallbackRoot;
  const tcKind = detectToolchainKind(projectRoot);
  const bspModules = getBspModuleAnalyses(tcKind);

  const linePrefix = (doc.text.split(/\r?\n/)[position.line] || '').slice(0, position.character);
  const isImport = /^\s*Import\b/i.test(linePrefix);
  const offset = offsetAt(doc.text, position);
  let localAnalysis = null;
  let block = '';
  try {
    localAnalysis = loom.analyze(doc.text, uri);
    block = loom.currentBlock(localAnalysis, offset);
  } catch (_) {}

  const localSymMap = new Map();
  if (localAnalysis) {
    for (const s of localAnalysis.symbols) {
      if (!localSymMap.has(s.name) || s.scope === block) localSymMap.set(s.name, s);
    }
  }

  // Context-aware dot-completion: Module.Member or Variable.Method / Variable.Field
  const dotMatch = /([A-Za-z_][A-Za-z0-9_]*)\.[A-Za-z0-9_]*$/.exec(linePrefix);
  if (dotMatch) {
    const qualifier = dotMatch[1];
    const qualLower = qualifier.toLowerCase();
    const dotItems = [];
    const seenDot = new Set();

    // 1) Module dot-completion (BSP + workspace modules)
    const modEntry = bspModules.find(m => m.moduleLower === qualLower);
    if (modEntry) {
      for (const r of modEntry.analysis.records || []) {
        if (seenDot.has(r.name)) continue;
        seenDot.add(r.name);
        dotItems.push({ label: r.name, kind: 7, detail: `${modEntry.moduleName}.${r.name} (Record)`, sortText: `0_${r.name}` });
      }
      for (const e of modEntry.analysis.enums || []) {
        if (seenDot.has(e.name)) continue;
        seenDot.add(e.name);
        dotItems.push({ label: e.name, kind: 13, detail: `${modEntry.moduleName}.${e.name} (Enum)`, sortText: `0_${e.name}` });
      }
      for (const b of modEntry.analysis.blocks || []) {
        if (seenDot.has(b.name)) continue;
        seenDot.add(b.name);
        dotItems.push({
          label: b.name,
          kind: 3,
          detail: `${modEntry.moduleName}.${b.name}${formatParamDetail(b.params, b.result)}`,
          insertText: formatParamCallSnippet(b.name, b.params),
          insertTextFormat: 2,
          sortText: `1_${b.name}`
        });
      }
      for (const m of BUILTIN_TYPE_METHODS[targetRec] || []) {
        if (seenDot.has(m.name)) continue;
        seenDot.add(m.name);
        dotItems.push({
          label: m.name,
          kind: 2,
          detail: m.detail,
          insertText: m.insertText,
          insertTextFormat: 2,
          sortText: `0_${m.name}`
        });
      }
      if (dotItems.length) return dotItems;
    }

    // 2) Variable / parameter dot-completion (methods + record fields)
    const varSym = localSymMap.get(qualifier);
    if (varSym && varSym.type) {
      const cleanType = varSym.type.replace(/^Constant\s+/i, '').trim();
      const parts = cleanType.split('.');
      const targetMod = parts.length > 1 ? parts[0].toLowerCase() : '';
      const targetRec = parts[parts.length - 1];

      const searchAnalyses = targetMod
        ? bspModules.filter(m => m.moduleLower === targetMod).map(m => m.analysis)
        : [localAnalysis, ...bspModules.map(m => m.analysis)].filter(Boolean);

      for (const ana of searchAnalyses) {
        for (const b of ana.blocks || []) {
          const p0 = b.params?.[0];
          if (!p0) continue;
          const p0Clean = (p0.type || '').split('.').pop();
          if (p0.name === 'This' && p0Clean === targetRec) {
            if (seenDot.has(b.name)) continue;
            seenDot.add(b.name);
            const restParams = b.params.slice(1);
            dotItems.push({
              label: b.name,
              kind: 2,
              detail: `${cleanType}.${b.name}${formatParamDetail(restParams, b.result)}`,
              insertText: formatParamCallSnippet(b.name, restParams),
              insertTextFormat: 2,
              sortText: `0_${b.name}`
            });
          }
        }
        for (const s of ana.symbols || []) {
          if (s.kind === 'field' && s.scope === targetRec && !seenDot.has(s.name)) {
            seenDot.add(s.name);
            dotItems.push({ label: s.name, kind: 5, detail: `${s.name} : ${s.type}`, sortText: `1_${s.name}` });
          }
        }
      }
      for (const m of BUILTIN_TYPE_METHODS[targetRec] || []) {
        if (seenDot.has(m.name)) continue;
        seenDot.add(m.name);
        dotItems.push({
          label: m.name,
          kind: 2,
          detail: m.detail,
          insertText: m.insertText,
          insertTextFormat: 2,
          sortText: `0_${m.name}`
        });
      }
      if (dotItems.length) return dotItems;
    }
  }

  const items = [];
  const seen = new Set();
  const pushItem = item => {
    if (!item || !item.label || seen.has(item.label)) return;
    seen.add(item.label);
    items.push(item);
  };

  // 1) Local variables, parameters, and constants in scope (highest priority)
  if (localAnalysis) {
    for (const s of localAnalysis.symbols) {
      if ((s.scope === block || s.scope === 'module' || s.scope === 'workspace') &&
          (s.kind === 'variable' || s.kind === 'parameter' || s.kind === 'constant')) {
        pushItem({
          label: s.name,
          kind: s.kind === 'constant' ? 21 : 6,
          detail: s.type ? `${s.name} : ${s.type}` : s.kind,
          sortText: s.scope === block ? `0_${s.name}` : `0z_${s.name}`
        });
      }
    }
    for (const b of localAnalysis.blocks || []) {
      pushItem({
        label: b.name,
        kind: 3,
        detail: `${b.name}${formatParamDetail(b.params, b.result)}`,
        insertText: formatParamCallSnippet(b.name, b.params),
        insertTextFormat: 2,
        sortText: `1_${b.name}`
      });
    }
  }

  // 2) Workspace symbols (other files)
  const currentFileIndex = semantic.sources?.find(source => path.resolve(source.path) === file)?.index;
  for (const symbol of allSymbols()) {
    if ((symbol.sourceIndex === currentFileIndex && (symbol.scope === block || symbol.scope === 'module')) ||
        symbol.kind === 'function' || symbol.kind === 'record' || symbol.kind === 'enum') {
      pushItem({
        label: symbol.name,
        kind: symbol.kind === 'function' ? 3 : (symbol.kind === 'record' || symbol.kind === 'enum' ? 7 : 6),
        detail: symbol.type?.name ? `${symbol.name} : ${symbol.type.name}` : `Loom ${symbol.kind}`,
        sortText: `1z_${symbol.name}`
      });
    }
  }

  // 3) Built-in functions
  for (const fn of loom.BUILTIN_FUNCTIONS) {
    pushItem({
      label: fn,
      kind: 3,
      detail: 'Built-in Loom function',
      insertText: `${fn}($1)`,
      insertTextFormat: 2,
      sortText: `2_${fn}`
    });
  }

  // 4) BSP & SDK & Workspace Modules (always available, not only after Import)
  for (const m of bspModules) {
    pushItem({ label: m.moduleName, kind: 9, detail: `${tcKind.toUpperCase()} BSP module`, sortText: `3_${m.moduleName}` });
  }
  for (const modName of [...loom.BUILTIN_MODULES, ...workspaceModules]) {
    pushItem({ label: modName, kind: 9, detail: isImport ? 'Importable Loom module' : 'Loom module', sortText: `3z_${modName}` });
  }

  // 5) Types
  for (const t of loom.BUILTIN_TYPES) {
    pushItem({ label: t, kind: 7, detail: 'Built-in Loom type', sortText: `4_${t}` });
  }

  // 6) Pro-grade Loom Snippets
  if (!isImport) {
    for (const snip of LOOM_COMPLETION_SNIPPETS) {
      pushItem({
        label: snip.label,
        kind: 15,
        detail: snip.detail,
        insertText: snip.insertText,
        insertTextFormat: 2,
        sortText: `5_${snip.label}`
      });
    }
  }

  // 7) Keywords
  for (const kw of loom.KEYWORDS) {
    pushItem({ label: kw, kind: 14, detail: 'Loom keyword', sortText: `6_${kw}` });
  }

  return items;
}

function hover(uri, position) {
  const token = tokenAt(uri, position); if (!token) return null;
  if (uri.toLowerCase().endsWith('.lasm')) {
    const architecture = lasmArchitecture(uri);
    if (loom.LASM_REGISTERS.has(token.value)) {
      return { contents: { kind: 'markdown', value: `Loom-LASM ${architecture === 'generic' ? '' : `${architecture} `}register \`${token.value}\`.` }, range: tokenRange(token) };
    }
    if ((LASM_INSTRUCTIONS_BY_ARCH[architecture] || []).includes(token.value.toUpperCase())) {
      return { contents: { kind: 'markdown', value: `${architecture} instruction: \`${token.value}\`` }, range: tokenRange(token) };
    }
    if (loom.LASM_KEYWORDS.has(token.value)) return { contents: { kind: 'markdown', value: `Loom-LASM keyword: \`${token.value}\`` }, range: tokenRange(token) };
    if (loom.LASM_TYPES.has(token.value)) return { contents: { kind: 'markdown', value: `Loom-LASM type: \`${token.value}\`` }, range: tokenRange(token) };
    return null;
  }
  const symbol = symbolAt(uri, position);
  if (symbol) {
    const content = `**${symbol.name}** : \`${symbol.type?.name || symbol.kind}\`\n\n${symbol.kind} in ${symbol.module || 'this module'}.`;
    return { contents: { kind: 'markdown', value: content }, range: tokenRange(token) };
  }
  if (loom.BUILTIN_FUNCTIONS.has(token.value)) return { contents: { kind: 'markdown', value: `Built-in Loom function: \`${token.value}\`` }, range: tokenRange(token) };
  if (loom.KEYWORDS.has(token.value)) return { contents: { kind: 'markdown', value: `Loom keyword: \`${token.value}\`` }, range: tokenRange(token) };
  if (loom.BUILTIN_TYPES.has(token.value)) return { contents: { kind: 'markdown', value: `Built-in Loom type: \`${token.value}\`` }, range: tokenRange(token) };
  if (loom.BUILTIN_MODULES.has(token.value)) return { contents: { kind: 'markdown', value: `Loom SDK module: \`${token.value}\`` }, range: tokenRange(token) };
  return null;
}
function tokenRange(token) { return { start: { line: token.line, character: token.character }, end: { line: token.line, character: token.character + token.end - token.start } }; }

function definition(uri, position) {
  const symbol = symbolAt(uri, position);
  if (!symbol) return null;
  return { uri: uriForSourceIndex(symbol.sourceIndex), range: symbol.range };
}
function references(uri, position, includeDeclaration) {
  const symbol = symbolAt(uri, position); if (!symbol) return [];
  const result = (semanticReferences.get(symbol.id) || []).map(ref => ({ uri: ref.uri, range: ref.range }));
  if (includeDeclaration) result.push({ uri: uriForSourceIndex(symbol.sourceIndex), range: symbol.range });
  return result;
}
function rename(uri, position, newName) {
  if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(newName)) throw Object.assign(new Error('Loom identifiers must start with a letter or underscore.'), { code: -32602 });
  const symbol = symbolAt(uri, position); if (!symbol) return null;
  const changes = {};
  const refs = references(uri, position, true);
  for (const ref of refs) (changes[ref.uri] ||= []).push({ range: ref.range, newText: newName });
  return { changes };
}

function documentSymbols(uri) {
  const symbols = symbolsForDocument(uri).filter(symbol => symbol.scope === 'module');
  return symbols.map(symbol => {
    const children = symbolsForDocument(uri).filter(child => child.scope === symbol.name && child.id !== symbol.id).map(child => ({ name: child.name, detail: child.type?.name || child.kind, kind: child.kind === 'field' ? 8 : child.kind === 'parameter' ? 13 : 13, range: child.range, selectionRange: child.range }));
    return { name: symbol.name, detail: symbol.type?.name || symbol.kind, kind: symbol.kind === 'function' || symbol.kind === 'externFunction' ? 12 : symbol.kind === 'record' ? 23 : symbol.kind === 'enum' ? 10 : 13,
      range: symbol.range, selectionRange: symbol.range, children };
  });
}
function signatureHelp(uri, position) {
  const doc = documents.get(uri); if (!doc) return null;
  const tokens = loom.tokenize(doc.text), offset = offsetAt(doc.text, position), before = tokens.filter(token => token.end <= offset);
  let depth = 0, open = -1;
  for (let i = before.length - 1; i >= 0; i--) { if (before[i].value === ')') depth++; else if (before[i].value === '(') { if (!depth) { open = i; break; } depth--; } }
  if (open < 1) return null;
  const name = before[open - 1].value, fn = allSymbols().find(symbol => symbol.name === name && (symbol.kind === 'function' || symbol.kind === 'externFunction'));
  if (!fn) return null;
  const params = allSymbols().filter(symbol => symbol.sourceIndex === fn.sourceIndex && symbol.scope === fn.name && symbol.kind === 'parameter');
  let activeParameter = 0, nested = 0;
  for (let i = open + 1; i < before.length; i++) { if (before[i].value === '(') nested++; else if (before[i].value === ')') nested--; else if (before[i].value === ',' && nested === 0) activeParameter++; }
  const info = { label: `${fn.name}(${params.map(param => `${param.name} : ${param.type.name}`).join(', ')})${fn.type?.element?.kind !== 'null' ? ` : ${fn.type.element.name}` : ''}`,
    parameters: params.map(param => ({ label: `${param.name} : ${param.type.name}` })) };
  return { signatures: [info], activeSignature: 0, activeParameter: Math.min(activeParameter, Math.max(0, params.length - 1)) };
}

function semanticTokens(uri) {
  const doc = documents.get(uri); if (!doc) return { data: [] };
  const isLasm = uri.toLowerCase().endsWith('.lasm');
  const tokens = loom.tokenize(doc.text), symbols = symbolsForDocument(uri), entries = [];
  const symbolRanges = new Map(symbols.map(symbol => [`${symbol.range.start.line}:${symbol.range.start.character}`, symbol]));
  for (let i = 0; i < tokens.length; i++) {
    const token = tokens[i];
    let type;
    if (token.kind === 'number') type = 'number';
    else if (token.kind === 'string' || token.kind === 'character') type = 'string';
    else if (token.kind === 'identifier') {
      const sym = symbolRanges.get(`${token.line}:${token.character}`);
      if (isLasm && loom.LASM_KEYWORDS.has(token.value)) type = 'keyword';
      else if (isLasm && loom.LASM_TYPES.has(token.value)) type = 'type';
      else if (isLasm && loom.LASM_REGISTERS.has(token.value)) type = 'variable';
      else if (sym) type = sym.kind === 'function' || sym.kind === 'externFunction' ? 'function' : sym.kind === 'parameter' ? 'parameter' : sym.kind === 'field' || sym.kind === 'enumMember' ? 'property' : sym.kind === 'record' || sym.kind === 'enum' ? 'class' : 'variable';
      else if (loom.BUILTIN_FUNCTIONS.has(token.value)) type = 'function';
      else if (loom.KEYWORDS.has(token.value)) type = 'keyword';
      else if (loom.BUILTIN_TYPES.has(token.value)) type = 'type';
      else if (tokens[i + 1]?.value === '(') type = 'function';
      // Leave unresolved identifiers to the TextMate grammar. Marking every
      // unknown word as a semantic variable overrides useful lexical scopes
      // (modules, incomplete expressions, and names typed before indexing).
    }
    if (type) entries.push({ line: token.line, start: token.character, length: token.end - token.start, type, modifier: symbolRanges.has(`${token.line}:${token.character}`) ? 1 : 0 });
  }
  for (const [lineNumber, line] of doc.text.split(/\r?\n/).entries()) {
    let quote = '';
    for (let i = 0; i < line.length; i++) {
      if (quote) { if (line[i] === '\\') i++; else if (line[i] === quote) quote = ''; }
      else if (line[i] === '"' || line[i] === "'") quote = line[i];
      else if (line[i] === '#' || (line[i] === '/' && line[i + 1] === '/')) { entries.push({ line: lineNumber, start: i, length: line.length - i, type: 'comment', modifier: 0 }); break; }
    }
  }
  entries.sort((a, b) => a.line - b.line || a.start - b.start);
  const data = []; let lastLine = 0, lastStart = 0;
  for (const entry of entries) {
    const type = TOKEN_TYPES.indexOf(entry.type); if (type < 0 || !entry.length) continue;
    const deltaLine = entry.line - lastLine, deltaStart = deltaLine ? entry.start : entry.start - lastStart;
    data.push(deltaLine, deltaStart, entry.length, type, entry.modifier);
    lastLine = entry.line; lastStart = entry.start;
  }
  return { data };
}

function highlights(uri, position) { return references(uri, position, true).map(ref => ({ range: ref.range, kind: 1 })); }
function codeActions(params) {
  const uri = params.textDocument?.uri || '';
  const doc = documents.get(uri);
  if (!doc || uri.toLowerCase().endsWith('.lasm')) return [];
  const actions = [];
  for (const diagnostic of params.context?.diagnostics || []) {
    if (diagnostic.source === 'loom-audit' && diagnostic.data && typeof diagnostic.data.replacement === 'string') {
      actions.push({
        title: diagnostic.data.title || 'Apply Loom 2.0 Quick Fix',
        kind: 'quickfix',
        diagnostics: [diagnostic],
        isPreferred: true,
        edit: { changes: { [uri]: [{ range: diagnostic.range, newText: diagnostic.data.replacement }] } }
      });
      continue;
    }
    const message = diagnostic.message || '';
    const lineNumber = diagnostic.range?.start?.line;
    const lines = doc.text.split(/\r?\n/);
    if (Number.isInteger(lineNumber) && lineNumber >= 0 && lineNumber < lines.length &&
        /requires an Unsafe block\b/.test(message) &&
        /(?:raw pointer (?:Address|Deref)\(\)|volatile MMIO (?:read|write) '[^']+'|Inline assembly 'Asm')/.test(message)) {
      const line = lines[lineNumber];
      const match = /^([ \t]*)(.*)$/.exec(line);
      const indent = match[1], statement = match[2];
      if (statement.trim() && !/^(?:If|Else|End|Loop|When|Default|Unsafe|Lock|Match|Block|Module)\b/i.test(statement.trim())) {
        const eol = doc.text.includes('\r\n') ? '\r\n' : '\n';
        const indentUnit = indent.includes('\t') ? '\t' : '    ';
        const hasFollowingLine = lineNumber < lines.length - 1;
        const replacement = `${indent}Unsafe${eol}${indent}${indentUnit}${statement}${eol}${indent}End Unsafe${hasFollowingLine ? eol : ''}`;
        const end = hasFollowingLine ? { line: lineNumber + 1, character: 0 } : { line: lineNumber, character: line.length };
        actions.push({
          title: 'Wrap operation in Unsafe block',
          kind: 'quickfix',
          diagnostics: [diagnostic],
          isPreferred: true,
          edit: { changes: { [uri]: [{ range: { start: { line: lineNumber, character: 0 }, end }, newText: replacement }] } }
        });
      }
    }

    const missingEnd = /expected ['"]End (If|Loop|Unsafe|Lock|Match)['"]/.exec(message);
    if (missingEnd && Number.isInteger(lineNumber)) {
      let lastNonEmpty = lines.length - 1;
      while (lastNonEmpty >= 0 && !lines[lastNonEmpty].trim()) lastNonEmpty--;
      if (lineNumber >= lastNonEmpty) {
        const eol = doc.text.includes('\r\n') ? '\r\n' : '\n';
        const trailingNewline = doc.text.endsWith('\n');
        const position = trailingNewline
          ? { line: lines.length - 1, character: 0 }
          : { line: lines.length - 1, character: lines[lines.length - 1].length };
        actions.push({
          title: `Insert End ${missingEnd[1]}`,
          kind: 'quickfix',
          diagnostics: [diagnostic],
          isPreferred: true,
          edit: { changes: { [uri]: [{ range: { start: position, end: position }, newText: `${trailingNewline ? '' : eol}End ${missingEnd[1]}${trailingNewline ? eol : ''}` }] } }
        });
      }
    }
  }
  return actions;
}

function dispatch(message) {
  if (message.method === '$/cancelRequest') {
    const id = message.params?.id;
    cancelled.add(id);
    requestChildren.get(id)?.kill();
    return;
  }
  if (message.method && message.id === undefined) { handleNotification(message.method, message.params || {}); return; }
  if (message.id === undefined) return;
  Promise.resolve(handleRequest(message.method, message.params || {}, message.id)).then(result => {
    if (!cancelled.has(message.id)) response(message.id, result === undefined ? null : result);
    cancelled.delete(message.id);
  }).catch(error => {
    if (error.code === -32800 || cancelled.has(message.id)) errorResponse(message.id, -32800, 'Request cancelled');
    else errorResponse(message.id, error.code || -32603, error.message || 'Internal error');
    cancelled.delete(message.id);
  });
}

function handleNotification(method, params) {
  if (method === 'initialized') { scheduleIndex(0); return; }
  if (method === 'exit') { shuttingDown = true; process.exit(0); }
  if (method === 'textDocument/didOpen') {
    const item = params.textDocument; documents.set(item.uri, { uri: item.uri, path: pathForUri(item.uri), text: item.text, version: item.version || 1 });
    openVersions.set(item.uri, item.version || 1); scheduleDocumentAnalysis(item.uri); return;
  }
  if (method === 'textDocument/didChange') {
    const doc = documents.get(params.textDocument.uri); if (!doc) return;
    let text = doc.text;
    for (const change of params.contentChanges || []) {
      if (!change.range) text = change.text;
      else text = applyChange(text, change.range, change.text);
    }
    doc.text = text; doc.version = params.textDocument.version; openVersions.set(doc.uri, doc.version); scheduleDocumentAnalysis(doc.uri); return;
  }
  if (method === 'textDocument/didSave') {
    const uri = params.textDocument.uri;
    if (params.text !== undefined && documents.has(uri)) documents.get(uri).text = params.text;
    scheduleDocumentAnalysis(uri, true); return;
  }
  if (method === 'textDocument/didClose') {
    const uri = params.textDocument.uri; documents.delete(uri); removeDocumentState(uri);
    publishDiagnostics(uri); scheduleIndex(); return;
  }
  if (method === 'loom/checkDocument') {
    const uri = params.uri;
    if (documents.has(uri)) checkDocument(uri).catch(error => notify('window/logMessage', { type: 1, message: error.message }));
    return;
  }
  if (method === 'workspace/didChangeWorkspaceFolders') {
    const removed = (params.event?.removed || []).map(folder => pathForUri(folder.uri));
    const added = (params.event?.added || []).map(folder => pathForUri(folder.uri));
    workspaces = workspaces.filter(root => !removed.includes(root)).concat(added).filter(Boolean); scheduleIndex(0); return;
  }
  if (method === 'workspace/didChangeWatchedFiles') { scheduleIndex(200); return; }
  if (method === 'loom/refreshIndex') { scheduleIndex(0); return; }
}

function stripStringsAndComments(line) {
  let out = '';
  let inQuote = null;
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
    if (inQuote) {
      if (ch === '\\') { i++; continue; }
      if (ch === inQuote) inQuote = null;
      continue;
    }
    if (ch === '"' || ch === '\'') { inQuote = ch; continue; }
    if (ch === '#') break;
    out += ch;
  }
  return out;
}

function formatDocument(uri, options) {
  const doc = documents.get(uri);
  if (!doc) return [];
  const eol = doc.text.includes('\r\n') ? '\r\n' : '\n';
  const tabSize = Math.max(1, Number(options?.tabSize) || 4);
  const indentUnit = options?.insertSpaces === false ? '\t' : ' '.repeat(tabSize);
  const lines = doc.text.split(/\r?\n/);
  const formatted = [];
  let indentLevel = 0;

  for (const rawLine of lines) {
    const trimmed = rawLine.trim();
    if (!trimmed) {
      formatted.push('');
      continue;
    }
    const code = stripStringsAndComments(trimmed).trim();
    const leadingCloseMatch = /^(\}+)/.exec(code);
    const leadingCloses = leadingCloseMatch ? leadingCloseMatch[1].length : 0;
    if (leadingCloses > 0) {
      indentLevel = Math.max(0, indentLevel - leadingCloses);
    }

    let lineIndent = indentLevel;
    if (leadingCloses === 0) {
      if (/^End\b/.test(code)) {
        indentLevel = Math.max(0, indentLevel - 1);
        lineIndent = indentLevel;
      } else if (/^(Takes|Produces|Declares|Proves|Implements|Register|Registers)\b/.test(code)) {
        lineIndent = Math.max(0, indentLevel - 1);
      } else if (/^(Else(?:\s+If)?|When|when|Default|default)\b/.test(code)) {
        lineIndent = Math.max(0, indentLevel - 1);
      }
    }

    formatted.push(indentUnit.repeat(lineIndent) + trimmed);

    const restCode = leadingCloses > 0 ? code.slice(leadingCloses) : code;
    let braceDelta = 0;
    for (const ch of restCode) {
      if (ch === '{') braceDelta++;
      else if (ch === '}') braceDelta--;
    }
    if (braceDelta !== 0) {
      indentLevel = Math.max(0, indentLevel + braceDelta);
    } else if (!code.includes('{') && /^(Block|Record|Enum|Test|If|Loop|Match|Unsafe|Lock|Interrupt|Ghost|Ensure|Generic\s+Record|Generic\s+Enum|Big_Endian\s+Packed\s+Record|Little_Endian\s+Packed\s+Record|Packed\s+Record|Tagged\s+Record)\b/.test(code)) {
      indentLevel++;
    }
  }

  const newText = formatted.join(eol);
  if (newText === doc.text) return [];
  const lastLine = lines.length - 1;
  const lastChar = lines[lastLine].length;
  return [{
    range: { start: { line: 0, character: 0 }, end: { line: lastLine, character: lastChar } },
    newText
  }];
}

function applyChange(text, range, inserted) {
  const start = offsetAt(text, range.start), end = offsetAt(text, range.end);
  return text.slice(0, start) + inserted + text.slice(end);
}

async function handleRequest(method, params, requestId) {
  if (method === 'initialize') {
    compilerPath = params.initializationOptions?.compilerPath || '';
    lasmCompilerPath = params.initializationOptions?.lasmCompilerPath || '';
    includePaths = params.initializationOptions?.includePaths || [];
    lintRun = params.initializationOptions?.lintRun === 'onSave' ? 'onSave' : 'onType';
    lintDelay = Math.max(100, Math.min(5000, Number(params.initializationOptions?.lintDelay) || 500));
    workspaces = (params.workspaceFolders || []).map(folder => pathForUri(folder.uri)).filter(Boolean);
    if (!workspaces.length && params.rootUri) { const root = pathForUri(params.rootUri); if (root) workspaces = [root]; }
    return { serverInfo: { name: 'Loom Language Server', version: '1.7.0' }, capabilities: {
      textDocumentSync: 1,
      hoverProvider: true, completionProvider: { resolveProvider: false, triggerCharacters: ['.',':','[','(',' ','"'] }, signatureHelpProvider: { triggerCharacters: ['(',','] },
      definitionProvider: true, referencesProvider: true, renameProvider: { prepareProvider: true }, documentSymbolProvider: true,
      workspaceSymbolProvider: true, semanticTokensProvider: { legend: { tokenTypes: TOKEN_TYPES, tokenModifiers: ['declaration'] }, full: true },
      codeActionProvider: { codeActionKinds: ['quickfix'] }, documentHighlightProvider: true, documentFormattingProvider: true,
      workspace: { workspaceFolders: { supported: true, changeNotifications: true } }
    } };
  }
  if (method === 'shutdown') { shuttingDown = true; return null; }
  if (method === 'loom/safetyReport') return workspaceSafetyReport();
  if (method === 'textDocument/hover') return hover(params.textDocument.uri, params.position);
  if (method === 'textDocument/completion') return { isIncomplete: false, items: completion(params.textDocument.uri, params.position) };
  if (method === 'textDocument/signatureHelp') return signatureHelp(params.textDocument.uri, params.position);
  if (method === 'textDocument/definition') return definition(params.textDocument.uri, params.position);
  if (method === 'textDocument/references') return references(params.textDocument.uri, params.position, params.context?.includeDeclaration);
  if (method === 'textDocument/prepareRename') {
    const symbol = symbolAt(params.textDocument.uri, params.position);
    return symbol ? { range: symbol.range, placeholder: symbol.name } : null;
  }
  if (method === 'textDocument/rename') return rename(params.textDocument.uri, params.position, params.newName);
  if (method === 'textDocument/documentSymbol') return documentSymbols(params.textDocument.uri);
  if (method === 'workspace/symbol') return allSymbols().filter(symbol => symbol.name.toLowerCase().includes((params.query || '').toLowerCase())).map(lspSymbol);
  if (method === 'textDocument/semanticTokens/full') return semanticTokens(params.textDocument.uri);
  if (method === 'textDocument/codeAction') return codeActions(params);
  if (method === 'textDocument/documentHighlight') return highlights(params.textDocument.uri, params.position);
  if (method === 'textDocument/formatting') return formatDocument(params.textDocument.uri, params.options);
  if (method === 'workspace/executeCommand') {
    if (params.command === 'loom.refreshIndex') { scheduleIndex(0); return null; }
    return null;
  }
  if (method === 'loom/refreshIndex') { await reindex(requestId); return null; }
  if (method === 'loom/status') return { server: 'ready', workspaceFiles: semantic.sources.length, symbols: semantic.symbols.length };
  throw Object.assign(new Error(`Method not found: ${method}`), { code: -32601 });
}

// Keep the standard stream unpolluted. Internal errors go to the LSP log channel.
process.on('uncaughtException', error => notify('window/logMessage', { type: 1, message: `Loom server error: ${error.message}` }));
process.on('unhandledRejection', error => notify('window/logMessage', { type: 1, message: `Loom server error: ${error?.message || error}` }));

module.exports = { parseCompilerDiagnostics, parseLasmDiagnostics, semanticTokens, formatDocument, uriForPath, pathForUri };
