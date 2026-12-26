const assert = require('node:assert/strict');
const { spawn } = require('node:child_process');
const path = require('node:path');
const fs = require('node:fs');
const os = require('node:os');

const server = path.resolve(__dirname, '..', 'server.js');
const child = spawn(process.execPath, [server], { stdio: ['pipe', 'pipe', 'pipe'] });
let buffer = Buffer.alloc(0);
const pending = new Map();
let nextId = 1;
const notifications = [];
const notificationWaiters = [];
function send(method, params) {
  const id = nextId++;
  const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', id, method, params }));
  child.stdin.write(Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]));
  return new Promise((resolve, reject) => { pending.set(id, { resolve, reject }); setTimeout(() => { if (pending.has(id)) { pending.delete(id); reject(new Error(`Timed out waiting for ${method}`)); } }, 3000).unref(); });
}
function notify(method, params) {
  const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', method, params }));
  child.stdin.write(Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]));
}
child.stdout.on('data', chunk => {
  buffer = Buffer.concat([buffer, chunk]);
  while (true) {
    const sep = buffer.indexOf('\r\n\r\n'); if (sep < 0) return;
    const match = /Content-Length:\s*(\d+)/i.exec(buffer.subarray(0, sep).toString()); if (!match) throw new Error('Invalid LSP frame');
    const end = sep + 4 + Number(match[1]); if (buffer.length < end) return;
    const msg = JSON.parse(buffer.subarray(sep + 4, end).toString()); buffer = buffer.subarray(end);
    const task = pending.get(msg.id); if (task) { pending.delete(msg.id); msg.error ? task.reject(new Error(msg.error.message)) : task.resolve(msg.result); }
    else if (msg.method) {
      let consumed = false;
      for (let i = notificationWaiters.length - 1; i >= 0; i--) if (notificationWaiters[i].test(msg)) { const waiter = notificationWaiters.splice(i, 1)[0]; waiter.resolve(msg.params); consumed = true; }
      if (!consumed) notifications.push(msg);
    }
  }
});
function waitNotification(test, timeoutMs = 10000) {
  const foundIndex = notifications.findIndex(message => test(message)); if (foundIndex >= 0) return Promise.resolve(notifications.splice(foundIndex, 1)[0].params);
  return new Promise((resolve, reject) => { notificationWaiters.push({ test, resolve }); setTimeout(() => reject(new Error(`Timed out waiting for LSP notification; received ${JSON.stringify(notifications.map(message => ({ method: message.method, params: message.params })))}`)), timeoutMs).unref(); });
}
function waitForIndexRefresh() {
  for (let i = notifications.length - 1; i >= 0; i--) {
    if (notifications[i].method === 'loom/indexStatus') notifications.splice(i, 1);
  }
  let started = false;
  return waitNotification(message => {
    if (message.method !== 'loom/indexStatus') return false;
    if (message.params.status === 'indexing') {
      started = true;
      return false;
    }
    return started && message.params.status === 'ready';
  });
}
(async () => {
  const workspace = fs.mkdtempSync(path.join(os.tmpdir(), 'loom-lsp-workspace-'));
  fs.writeFileSync(path.join(workspace, 'Math.loom'), 'Module Math\nBlock Add Takes\n A : Signed_32\n B : Signed_32\nProduces Signed_32\nImplements\n Give A + B\nEnd Add\n');
  fs.writeFileSync(path.join(workspace, 'second.loom'), 'Module Main\nImport Math\nBlock OnlySecond Declares\n X : Signed_32\n P : Signed_32 Pointer\nImplements\n X = Math.Add(1, 2)\nEnd OnlySecond\n');
  const secondWorkspace = fs.mkdtempSync(path.join(os.tmpdir(), 'loom-lsp-workspace-b-'));
  fs.writeFileSync(path.join(secondWorkspace, 'Extra.loom'), 'Module Extra\nBlock MultiOnly Declares\n Y : Signed_32\nImplements\n Y = 1\nEnd MultiOnly\n');
  fs.writeFileSync(path.join(secondWorkspace, 'Uart.loom'), 'Module Uart\nLASM Block Uart_Print Export\nTakes\n Msg : String\nImplements\nEnd Uart_Print\nBlock Print Takes\n Msg : String\nImplements\n Uart_Print(Msg)\nEnd Print\n');
  fs.writeFileSync(path.join(secondWorkspace, 'Harness.loom'), 'Module Harness\nImport Uart\nBlock Main Implements\n Uart.Print("hello")\nEnd Main\n');
  fs.writeFileSync(path.join(secondWorkspace, 'Hardware.lasm'), 'LASM Module Hardware\nBlock Ping Architecture ARM64 Export\nImplements\nEnd Ping\n');
  fs.writeFileSync(path.join(secondWorkspace, 'ImportedLasm.loom'), 'Module ImportedLasm\nImport Hardware\nuse Hardware\nBlock Main Implements\n Ping()\nEnd Main\n');
  const loomChecker = path.join(workspace, 'loom-test-checker');
  fs.writeFileSync(loomChecker, `#!/usr/bin/env node
const fs = require('node:fs');
const args = process.argv.slice(2);
if (args[0] === '--emit-loom') {
  const [output, input] = args.slice(1);
  const source = fs.readFileSync(input, 'utf8');
  const moduleName = /^\\s*(?:LASM\\s+)?Module\\s+([A-Za-z_][A-Za-z0-9_]*)/m.exec(source)?.[1];
  const blockName = /^\\s*Block\\s+([A-Za-z_][A-Za-z0-9_]*)[^\\n]*\\bExport\\b/m.exec(source)?.[1];
  if (!moduleName || !blockName) process.exit(1);
  fs.writeFileSync(output, 'Module ' + moduleName + '\\nExtern Block ' + blockName + '\\nEnd ' + blockName + '\\n');
  process.exit(0);
}
const inputs = args.filter(argument => argument.endsWith('.loom'));
const file = inputs[0];
const source = fs.readFileSync(file, 'utf8');
const importedPrintIsAvailable = inputs.slice(1).some(input => /\\bBlock Print\\b/.test(fs.readFileSync(input, 'utf8')));
const importedPingIsAvailable = inputs.slice(1).some(input => /\\bExtern Block Ping\\b/.test(fs.readFileSync(input, 'utf8')));
if (source.includes('Uart.Print(') && !importedPrintIsAvailable) {
  const line = source.split(/\\r?\\n/).findIndex(value => value.includes('Uart.Print(')) + 1;
  process.stderr.write("error[E2001]: Unresolved block call 'Uart.Print'\\n  --> " + file + ":" + line + ":2\\n");
  process.exitCode = 1;
} else if (source.includes('Ping()') && !importedPingIsAvailable) {
  const line = source.split(/\\r?\\n/).findIndex(value => value.includes('Ping()')) + 1;
  process.stderr.write("error[E2001]: Unresolved block call 'Ping'\\n  --> " + file + ":" + line + ":2\\n");
  process.exitCode = 1;
} else if (source.includes('LASM Block')) {
  process.stderr.write('error[E1001]: Expected Block\\n  --> ' + file + ':3:1\\n');
  process.exitCode = 1;
} else if (source.includes('Block ???')) {
  process.stderr.write('error[E1001]: Expected Block\\n  --> ' + file + ':2:1\\n');
  process.exitCode = 1;
} else if (source.includes('Extern Block _start')) {
  process.stderr.write('warning[TEST]: LASM signature shadow received\\n  --> ' + file + ':3:1\\n');
}
`);
  fs.chmodSync(loomChecker, 0o755);
  const lasmChecker = path.join(workspace, 'loom-lasm-test-checker');
  fs.writeFileSync(lasmChecker, `#!/usr/bin/env node
const fs = require('node:fs');
const args = process.argv.slice(2);
if (args[0] === '--emit-loom') {
  const [output, input] = args.slice(1);
  const source = fs.readFileSync(input, 'utf8');
  const moduleName = /^\\s*(?:LASM\\s+)?Module\\s+([A-Za-z_][A-Za-z0-9_]*)/m.exec(source)?.[1];
  const blockName = /^\\s*Block\\s+([A-Za-z_][A-Za-z0-9_]*)[^\\n]*\\bExport\\b/m.exec(source)?.[1];
  if (!moduleName || !blockName) process.exit(1);
  fs.writeFileSync(output, 'Module ' + moduleName + '\\nExtern Block ' + blockName + '\\nEnd ' + blockName + '\\n');
  process.exit(0);
}
const file = args.find(argument => argument.endsWith('.lasm'));
const source = fs.readFileSync(file, 'utf8');
if (source.includes('BAD')) process.stderr.write(JSON.stringify({ diagnostics: [{ file, line: 2, column: 8, severity: 'error', code: 'LASM000', message: 'invalid LASM fixture' }] }));
`);
  fs.chmodSync(lasmChecker, 0o755);
  const loomRoot = path.resolve(__dirname, '../..');
  const compiler = [process.env.LOOMC_PATH, path.join(loomRoot, '.build/loomc'), path.join(loomRoot, 'bin/loomc')].find(file => file && fs.existsSync(file)) || loomChecker;
  const uri = require('node:url').pathToFileURL(workspace).toString();
  const secondUri = require('node:url').pathToFileURL(secondWorkspace).toString();
  const initialized = await send('initialize', { processId: process.pid, rootUri: uri, workspaceFolders: [{ uri, name: 'test' }, { uri: secondUri, name: 'extra' }], initializationOptions: { compilerPath: compiler || '', lasmCompilerPath: lasmChecker }, capabilities: {} });
  for (const capability of ['hoverProvider','completionProvider','definitionProvider','referencesProvider','renameProvider','documentSymbolProvider','workspaceSymbolProvider','semanticTokensProvider','codeActionProvider','documentHighlightProvider']) assert.ok(initialized.capabilities[capability], `missing ${capability}`);
  const indexed = waitNotification(item => item.method === 'loom/indexStatus' && item.params.status === 'ready');
  notify('initialized', {});
  const safetyReport = await send('loom/safetyReport', {});
  assert.equal(safetyReport.assurance, 'heuristic-review-cues');
  assert.equal(safetyReport.sourceCount, 6, 'safety report must include Loom files from every workspace folder');
  assert.ok(safetyReport.findings.some(finding => finding.category === 'arithmetic' && finding.file === path.join(workspace, 'Math.loom') && finding.range.start.line === 6), 'safety report must preserve exact multi-file source positions');
  assert.equal(safetyReport.categories.length, 8, 'safety report must present all high-assurance review categories');
  const lasmFile = path.join(workspace, 'boot.lasm');
  const lasmUri = require('node:url').pathToFileURL(lasmFile).toString();
  const lasmError = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === lasmUri && item.params.diagnostics.some(diagnostic => diagnostic.code === 'LASM000'));
  notify('textDocument/didOpen', { textDocument: { uri: lasmUri, languageId: 'lasm', version: 1, text: 'Architecture ARM64\nLoad X0, [BAD]\n' } });
  const lasmDiagnostics = await lasmError;
  assert.equal(lasmDiagnostics.diagnostics[0].range.start.line, 1, 'LASM checker line numbers are converted to LSP coordinates');
  assert.equal(lasmDiagnostics.diagnostics[0].range.start.character, 7, 'LASM checker columns are converted to LSP coordinates');
  const lasmCompletions = await send('textDocument/completion', { textDocument: { uri: lasmUri }, position: { line: 1, character: 6 } });
  assert.ok(lasmCompletions.items.some(item => item.label === 'X0'), 'ARM64 register completions are available in standalone LASM');
  assert.ok(lasmCompletions.items.some(item => item.label === 'MOVZ'), 'architecture-specific instruction completions are available');
  assert.ok(!lasmCompletions.items.some(item => item.label === 'RAX'), 'register completions exclude incompatible architectures');
  assert.match((await send('textDocument/hover', { textDocument: { uri: lasmUri }, position: { line: 1, character: 6 } })).contents.value, /arm64 register `X0`/i);
  const clearedLasmDiagnostics = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === lasmUri && item.params.diagnostics.length === 0);
  notify('textDocument/didChange', { textDocument: { uri: lasmUri, version: 2 }, contentChanges: [{ text: 'Architecture ARM64\nLoad X0, [X1]\n' }] });
  await clearedLasmDiagnostics;
  const harnessFile = path.join(secondWorkspace, 'Harness.loom');
  const harnessUri = require('node:url').pathToFileURL(harnessFile).toString();
  const importedCallChecked = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === harnessUri);
  notify('textDocument/didOpen', { textDocument: { uri: harnessUri, languageId: 'loom', version: 1, text: fs.readFileSync(harnessFile, 'utf8') } });
  assert.deepEqual((await importedCallChecked).diagnostics, [], 'imported Loom wrappers that depend on LASM declarations must resolve during diagnostics');
  const inlineLasmFile = path.join(workspace, 'boot.loom');
  const inlineLasmUri = require('node:url').pathToFileURL(inlineLasmFile).toString();
  const inlineLasmChecked = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === inlineLasmUri && item.params.diagnostics.length > 0);
  notify('textDocument/didOpen', { textDocument: { uri: inlineLasmUri, languageId: 'loom', version: 1, text: 'Module Boot\n\nLASM Block _start\nArchitecture ARM64\nSection ".text.boot"\nAlign 4096\nRegisters\n    SP as Stack : Pinned Pointer\nImplements\n    Stack = 0x40200000\n    Raw "b Main"\nEnd _start\n' } });
  assert.match((await inlineLasmChecked).diagnostics[0].message, /LASM signature shadow received/);
  const unindexedOpenFile = path.join(workspace, 'second.loom');
  const indexedUri = require('node:url').pathToFileURL(unindexedOpenFile).toString();
  if (compiler) await indexed;
  const moduleCompletions = await send('textDocument/completion', { textDocument: { uri: harnessUri }, position: { line: 1, character: 7 } });
  assert.ok(moduleCompletions.items.some(item => item.label === 'Hardware' && item.kind === 9), 'LASM-declared workspace modules should be suggested in Import statements');
  const importedLasmFile = path.join(secondWorkspace, 'ImportedLasm.loom');
  const importedLasmUri = require('node:url').pathToFileURL(importedLasmFile).toString();
  const importedLasmChecked = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === importedLasmUri);
  notify('textDocument/didOpen', { textDocument: { uri: importedLasmUri, languageId: 'loom', version: 1, text: fs.readFileSync(importedLasmFile, 'utf8') } });
  assert.deepEqual((await importedLasmChecked).diagnostics, [], 'Loom diagnostics must include generated bindings for imported standalone LASM modules');
  const workspaceSymbols = compiler ? await send('workspace/symbol', { query: 'OnlySecond' }) : [];
  if (compiler) assert.ok(workspaceSymbols.some(symbol => symbol.name === 'OnlySecond' && symbol.location.uri === indexedUri), 'workspace symbols must include unopened files');
  if (compiler) {
    const multiSymbols = await send('workspace/symbol', { query: 'MultiOnly' });
    const multiUri = require('node:url').pathToFileURL(path.join(secondWorkspace, 'Extra.loom')).toString();
    assert.ok(multiSymbols.some(symbol => symbol.name === 'MultiOnly' && symbol.location.uri === multiUri), 'every workspace folder must be indexed');
  }
  const dirtyText = 'Module Main\nImport Math\nBlock UnsavedOnly Declares\n X : Signed_32\n P : Signed_32 Pointer\nImplements\n X = Math.Add(1, 2)\n P = Address(X)\n Loop while X < 3\n  X += 1\n End Loop\nEnd UnsavedOnly\n';
  if (compiler) {
    notify('textDocument/didOpen', { textDocument: { uri: indexedUri, languageId: 'loom', version: 1, text: dirtyText } });
    const importItems = await send('textDocument/completion', { textDocument: { uri: indexedUri }, position: { line: 1, character: 7 } });
    assert.ok(importItems.items.some(item => item.label === 'ESP32' && item.kind === 9), 'SDK modules should be suggested in Import statements');
    const deadline = Date.now() + 10000;
    let dirtySymbols = [];
    while (Date.now() < deadline) {
      dirtySymbols = await send('workspace/symbol', { query: 'UnsavedOnly' });
      if (dirtySymbols.some(symbol => symbol.name === 'UnsavedOnly')) break;
      await new Promise(resolve => setTimeout(resolve, 50));
    }
    assert.ok(dirtySymbols.some(symbol => symbol.name === 'UnsavedOnly' && symbol.location.uri === indexedUri), `unsaved buffer content must override disk during indexing; found ${JSON.stringify(dirtySymbols)}; states ${JSON.stringify(notifications.filter(n => n.method === 'loom/indexStatus').map(n => n.params))}`);
    let staleSymbols = await send('workspace/symbol', { query: 'OnlySecond' });
    const staleDeadline = Date.now() + 10000;
    while (staleSymbols.length && Date.now() < staleDeadline) {
      await new Promise(resolve => setTimeout(resolve, 50));
      staleSymbols = await send('workspace/symbol', { query: 'OnlySecond' });
    }
    assert.equal(staleSymbols.length, 0, 'stale saved declaration must disappear from the semantic index');
    const textDocument = { uri: indexedUri };
    assert.ok((await send('textDocument/completion', { textDocument, position: { line: 6, character: 9 } })).items.some(item => item.label === 'Add'));
    const hoverResult = await send('textDocument/hover', { textDocument, position: { line: 6, character: 11 } });
    assert.ok(hoverResult, `hover should resolve the imported call: ${JSON.stringify((await send('workspace/symbol', { query: 'Add' })))}`);
    assert.match(hoverResult.contents.value, /Add/);
    assert.match((await send('textDocument/signatureHelp', { textDocument, position: { line: 6, character: 14 } })).signatures[0].label, /Add\(/);
    assert.ok((await send('textDocument/documentSymbol', { textDocument })).some(symbol => symbol.name === 'UnsavedOnly'));
    const semanticTokens = (await send('textDocument/semanticTokens/full', { textDocument })).data;
    assert.ok(semanticTokens.length > 0);
    const decodedTokens = [];
    let semanticLine = 0, semanticCharacter = 0;
    for (let i = 0; i < semanticTokens.length; i += 5) {
      semanticLine += semanticTokens[i];
      semanticCharacter = semanticTokens[i] ? semanticTokens[i + 1] : semanticCharacter + semanticTokens[i + 1];
      decodedTokens.push({ line: semanticLine, start: semanticCharacter, length: semanticTokens[i + 2], type: semanticTokens[i + 3] });
    }
    assert.ok(decodedTokens.some(token => token.type === 7), 'keywords receive explicit semantic coloring');
    assert.ok(decodedTokens.some(token => token.type === 1), 'primitive types receive explicit semantic coloring');
    assert.ok(!decodedTokens.some(token => token.line === 1 && token.start <= 7 && 7 < token.start + token.length), 'unresolved module names remain under TextMate lexical highlighting');
    assert.equal((await send('textDocument/documentHighlight', { textDocument, position: { line: 6, character: 11 } })).length, 2);
    assert.equal((await send('textDocument/codeAction', { textDocument, range: { start: { line: 6, character: 11 }, end: { line: 6, character: 14 } }, context: { diagnostics: [{ message: 'Example finding', range: { start: { line: 6, character: 11 }, end: { line: 6, character: 14 } } }] } })).length, 0, 'unrecognized diagnostics must not receive speculative code actions');
    const definition = await send('textDocument/definition', { textDocument: { uri: indexedUri }, position: { line: 6, character: 11 } });
    assert.equal(definition.uri, require('node:url').pathToFileURL(path.join(workspace, 'Math.loom')).toString(), 'definition must navigate into an unopened file');
    const references = await send('textDocument/references', { textDocument: { uri: indexedUri }, position: { line: 6, character: 11 }, context: { includeDeclaration: true } });
    assert.equal(references.length, 2, 'references must include the declaration and cross-file call');
    const edit = await send('textDocument/rename', { textDocument: { uri: indexedUri }, position: { line: 6, character: 11 }, newName: 'Renamed' });
    assert.ok(edit.changes[require('node:url').pathToFileURL(path.join(workspace, 'Math.loom')).toString()]?.some(change => change.newText === 'Renamed'));
    assert.ok(edit.changes[indexedUri]?.some(change => change.newText === 'Renamed'));
    const createdFile = path.join(workspace, 'created.loom');
    const createdUri = require('node:url').pathToFileURL(createdFile).toString();
    fs.writeFileSync(createdFile, 'Module Created\nBlock CreatedAfterIndex Implements\nEnd CreatedAfterIndex\n');
    const createdIndex = waitForIndexRefresh();
    notify('workspace/didChangeWatchedFiles', { changes: [{ uri: createdUri, type: 1 }] });
    await createdIndex;
    assert.ok((await send('workspace/symbol', { query: 'CreatedAfterIndex' })).some(symbol => symbol.name === 'CreatedAfterIndex' && symbol.location.uri === createdUri), 'file creation must invalidate and refresh the workspace index');
    const brokenFile = path.join(workspace, 'broken.loom');
    const brokenUri = require('node:url').pathToFileURL(brokenFile).toString();
    fs.writeFileSync(brokenFile, 'Module Broken\nBlock ???\n');
    const partialIndex = waitForIndexRefresh();
    notify('workspace/didChangeWatchedFiles', { changes: [{ uri: brokenUri, type: 1 }] });
    await partialIndex;
    assert.ok((await send('workspace/symbol', { query: 'CreatedAfterIndex' })).some(symbol => symbol.name === 'CreatedAfterIndex'), 'a malformed file must not discard semantic symbols from unrelated sources');
    const brokenDiagnostics = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === brokenUri && item.params.diagnostics.length > 0);
    const brokenIndex = waitForIndexRefresh();
    notify('textDocument/didOpen', { textDocument: { uri: brokenUri, languageId: 'loom', version: 1, text: 'Module Broken\nBlock ???\n' } });
    assert.ok((await brokenDiagnostics).diagnostics[0].code, 'compiler diagnostics need stable codes');
    await brokenIndex;
    const clearedDiagnostics = waitNotification(item => item.method === 'textDocument/publishDiagnostics' && item.params.uri === brokenUri && item.params.diagnostics.length === 0);
    const repairedIndex = waitForIndexRefresh();
    notify('textDocument/didChange', { textDocument: { uri: brokenUri, version: 2 }, contentChanges: [{ text: 'Module Broken\nBlock Repaired Implements\nEnd Repaired\n' }] });
    await clearedDiagnostics;
    await repairedIndex;
    assert.ok((await send('workspace/symbol', { query: 'Repaired' })).some(symbol => symbol.name === 'Repaired'), 'a repaired document must reenter the workspace index');
    fs.rmSync(createdFile);
    const deletedIndex = waitForIndexRefresh();
    notify('workspace/didChangeWatchedFiles', { changes: [{ uri: createdUri, type: 3 }] });
    await deletedIndex;
    assert.equal((await send('workspace/symbol', { query: 'CreatedAfterIndex' })).length, 0, 'file deletion must remove stale symbols from the workspace index');
  }
  const unsafeFile = path.join(workspace, 'unsafe.loom');
  const unsafeUri = require('node:url').pathToFileURL(unsafeFile).toString();
  const unsafeText = 'Module Unsafe\nBlock Main Implements\n    X = Vol_Write_32(0x09000000, 1)\nEnd Main\n';
  notify('textDocument/didOpen', { textDocument: { uri: unsafeUri, languageId: 'loom', version: 1, text: unsafeText } });
  const unsafeActions = await send('textDocument/codeAction', {
    textDocument: { uri: unsafeUri },
    range: { start: { line: 2, character: 8 }, end: { line: 2, character: 20 } },
    context: { diagnostics: [{ message: "line 3: volatile MMIO write 'Vol_Write_32' requires an Unsafe block", range: { start: { line: 2, character: 8 }, end: { line: 2, character: 20 } } }] }
  });
  assert.equal(unsafeActions.length, 1);
  assert.equal(unsafeActions[0].title, 'Wrap operation in Unsafe block');
  assert.match(unsafeActions[0].edit.changes[unsafeUri][0].newText, /^    Unsafe\n        X = Vol_Write_32.*\n    End Unsafe\n$/);

  const missingFile = path.join(workspace, 'missing-end.loom');
  const missingUri = require('node:url').pathToFileURL(missingFile).toString();
  notify('textDocument/didOpen', { textDocument: { uri: missingUri, languageId: 'loom', version: 1, text: 'Module Missing\nBlock Main Implements\n    Loop\n        X = 1' } });
  const endActions = await send('textDocument/codeAction', {
    textDocument: { uri: missingUri },
    range: { start: { line: 3, character: 8 }, end: { line: 3, character: 9 } },
    context: { diagnostics: [{ message: "expected 'End Loop'", range: { start: { line: 3, character: 9 }, end: { line: 3, character: 9 } } }] }
  });
  assert.equal(endActions.length, 1);
  assert.equal(endActions[0].title, 'Insert End Loop');
  assert.equal(endActions[0].edit.changes[missingUri][0].newText, '\nEnd Loop');

  await send('shutdown', {});
  const body = Buffer.from(JSON.stringify({ jsonrpc: '2.0', method: 'exit', params: {} }));
  child.stdin.end(Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]));
  await new Promise((resolve, reject) => { child.on('exit', code => code === 0 ? resolve() : reject(new Error(`server exit ${code}`))); setTimeout(() => { child.kill(); reject(new Error('server did not stop')); }, 3000).unref(); });
  fs.rmSync(workspace, { recursive: true, force: true });
  console.log('Loom LSP lifecycle tests passed');
})().catch(error => { child.kill(); console.error(error); process.exitCode = 1; });
