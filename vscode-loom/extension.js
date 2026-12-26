const vscode = require('vscode');
const cp = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { promisify } = require('util');
const execFile = promisify(cp.execFile);
const { LoomLanguageClient } = require('./lsp-client');
const { parseCompilerDiagnostics } = require('./diagnostics');
const loom = require('./language');
const device = require('./device');
const project = require('./project');
const { makeSafetyReport, toMarkdownReport } = require('./safety-analysis');
const { renderAuditDashboardHtml } = require('./audit-dashboard');
let activeCleanup = () => {};

function registerLspProviders(context, client, vscode, semanticLegend) {
  const td = document => ({ uri: document.uri.toString() });
  const position = p => ({ line: p.line, character: p.character });
  const lspPosition = p => ({ line: p.line, character: p.character });
  const lspRange = r => new vscode.Range(lspPosition(r.start), lspPosition(r.end));
  const location = value => new vscode.Location(vscode.Uri.parse(value.uri || value.targetUri), lspRange(value.range || value.targetSelectionRange || value.targetRange));
  const request = (method, params, token) => client.request(method, params, token);
  const LANG_SELECTOR = ['loom', 'lasm'];
  context.subscriptions.push(
    vscode.languages.registerCompletionItemProvider(LANG_SELECTOR, {
      async provideCompletionItems(document, pos, token) {
        const text = document.getText();
        const items = [];
        const seen = new Set();
        let hasLspItems = false;

        const addItem = (label, kind, detail, docText, sortPriority = 2) => {
          if (!label || seen.has(label)) return;
          seen.add(label);
          const item = new vscode.CompletionItem(label, kind);
          if (detail) item.detail = detail;
          if (docText) item.documentation = typeof vscode.MarkdownString === 'function' ? new vscode.MarkdownString(docText) : docText;
          item.sortText = `${sortPriority}_${label}`;
          items.push(item);
        };

        // 1. LSP items have first priority
        try {
          const result = await request('textDocument/completion', { textDocument: td(document), position: position(pos) }, token);
          if (result && Array.isArray(result.items)) {
            hasLspItems = result.items.length > 0;
            for (const item of result.items) {
              if (item.documentation && typeof item.documentation === 'object' && item.documentation.value) {
                item.documentation = typeof vscode.MarkdownString === 'function' ? new vscode.MarkdownString(item.documentation.value) : item.documentation.value;
              }
              if (item.textEdit?.range) item.textEdit.range = lspRange(item.textEdit.range);
              addItem(item.label, item.kind || vscode.CompletionItemKind.Variable, item.detail, typeof item.documentation === 'string' ? item.documentation : undefined, 0);
            }
          }
        } catch (_) {}

        if (document.languageId === 'lasm') {
          if (!hasLspItems) for (const register of loom.LASM_REGISTERS) {
            addItem(register, vscode.CompletionItemKind.Variable, `Loom-LASM register ${register}`, undefined, 2);
          }
          for (const type of loom.LASM_TYPES) {
            addItem(type, vscode.CompletionItemKind.Class, `Loom-LASM type ${type}`, undefined, 3);
          }
          for (const keyword of loom.LASM_KEYWORDS) {
            addItem(keyword, vscode.CompletionItemKind.Keyword, `Loom-LASM keyword ${keyword}`, undefined, 4);
          }
          return items;
        }

        // 2. Instant local file analysis
        let localAnalysis = null;
        let activeBlock = '';
        try {
          localAnalysis = loom.analyze(text, document.uri.toString());
          const offset = document.offsetAt(pos);
          activeBlock = loom.currentBlock(localAnalysis, offset);
        } catch (_) {}

        if (localAnalysis) {
          for (const s of localAnalysis.symbols) {
            const isLocal = s.scope === activeBlock;
            const priority = isLocal ? 0 : 1;
            const kind = s.kind === 'function' ? vscode.CompletionItemKind.Function :
                         s.kind === 'record' ? vscode.CompletionItemKind.Struct :
                         s.kind === 'enum' ? vscode.CompletionItemKind.Enum :
                         s.kind === 'field' ? vscode.CompletionItemKind.Field :
                         s.kind === 'parameter' ? vscode.CompletionItemKind.Variable :
                         vscode.CompletionItemKind.Variable;
            const detail = s.type ? `${s.name} : ${s.type}` : `${s.name} (${s.kind})`;
            const doc = `**${s.name}**\n\n\`${s.type || s.kind}\` in ${s.scope}`;
            addItem(s.name, kind, detail, doc, priority);
          }
        }

        // 3. Built-in types
        for (const t of loom.BUILTIN_TYPES) {
          addItem(t, vscode.CompletionItemKind.Class, `Built-in type ${t}`, `Standard Loom primitive or collection type \`${t}\``, 3);
        }

        for (const fn of loom.BUILTIN_FUNCTIONS) {
          addItem(fn, vscode.CompletionItemKind.Function || 3, `Built-in function ${fn}`, `Loom built-in function \`${fn}\``, 2);
        }

        if (document.languageId === 'loom' && /^\s*Import\b/i.test(document.lineAt(pos.line).text.slice(0, pos.character))) {
          for (const moduleName of loom.BUILTIN_MODULES) {
            addItem(moduleName, vscode.CompletionItemKind.Module || 9, 'Loom SDK module', `Import the \`${moduleName}\` SDK module`, 1);
          }
        }

        // 4. Keywords
        for (const k of loom.KEYWORDS) {
          addItem(k, vscode.CompletionItemKind.Keyword, `Keyword ${k}`, `Loom language keyword \`${k}\``, 4);
        }

        return items;
      }
    }),
    vscode.languages.registerDocumentSymbolProvider(LANG_SELECTOR, {
      async provideDocumentSymbols(document, token) {
        const symbols = await request('textDocument/documentSymbol', { textDocument: td(document) }, token);
        const convert = symbol => { const item = new vscode.DocumentSymbol(symbol.name, symbol.detail || '', symbol.kind, lspRange(symbol.range), lspRange(symbol.selectionRange || symbol.range)); item.children = (symbol.children || []).map(convert); return item; };
        return (symbols || []).map(convert);
      }
    }),
    vscode.languages.registerHoverProvider(LANG_SELECTOR, {
      async provideHover(document, pos, token) { const result = await request('textDocument/hover', { textDocument: td(document), position: position(pos) }, token); if (!result) return; const contents = result.contents?.value || result.contents; return new vscode.Hover(contents, result.range && lspRange(result.range)); }
    }),
    vscode.languages.registerDefinitionProvider(LANG_SELECTOR, {
      async provideDefinition(document, pos, token) { const result = await request('textDocument/definition', { textDocument: td(document), position: position(pos) }, token); return Array.isArray(result) ? result.map(location) : result && location(result); }
    }),
    vscode.languages.registerReferenceProvider(LANG_SELECTOR, {
      async provideReferences(document, pos, options, token) { const result = await request('textDocument/references', { textDocument: td(document), position: position(pos), context: { includeDeclaration: options.includeDeclaration } }, token); return (result || []).map(location); }
    }),
    vscode.languages.registerRenameProvider(LANG_SELECTOR, {
      async prepareRename(document, pos, token) { const result = await request('textDocument/prepareRename', { textDocument: td(document), position: position(pos) }, token); return result?.range ? { ...result, range: lspRange(result.range) } : result && lspRange(result); },
      async provideRenameEdits(document, pos, newName, token) {
        const result = await request('textDocument/rename', { textDocument: td(document), position: position(pos), newName }, token);
        if (!result) return;
        const edit = new vscode.WorkspaceEdit();
        for (const [uri, edits] of Object.entries(result.changes || {})) for (const item of edits) edit.replace(vscode.Uri.parse(uri), lspRange(item.range), item.newText);
        for (const item of result.documentChanges || []) for (const change of item.edits || []) edit.replace(vscode.Uri.parse(item.textDocument.uri), lspRange(change.range), change.newText);
        return edit;
      }
    }),
    vscode.languages.registerWorkspaceSymbolProvider(LANG_SELECTOR, {
      async provideWorkspaceSymbols(query, token) { const result = await request('workspace/symbol', { query }, token); return (result || []).map(s => new vscode.SymbolInformation(s.name, s.kind, s.containerName || '', location(s.location))); }
    }),
    vscode.languages.registerDocumentSemanticTokensProvider(LANG_SELECTOR, {
      async provideDocumentSemanticTokens(document, token) {
        const result = await request('textDocument/semanticTokens/full', { textDocument: td(document) }, token);
        const builder = new vscode.SemanticTokensBuilder(semanticLegend); let line = 0, character = 0;
        for (let i = 0; i < (result?.data || []).length; i += 5) {
          line += result.data[i]; character = result.data[i] ? result.data[i + 1] : character + result.data[i + 1];
          const modifiers = semanticLegend.tokenModifiers.filter((_, bit) => (result.data[i + 4] & (1 << bit)) !== 0);
          builder.push(line, character, result.data[i + 2], result.data[i + 3], modifiers);
        }
        return builder.build();
      }
    }, semanticLegend),
    vscode.languages.registerSignatureHelpProvider(LANG_SELECTOR, {
      async provideSignatureHelp(document, pos, token) { const result = await request('textDocument/signatureHelp', { textDocument: td(document), position: position(pos) }, token); if (!result) return; const markdown = value => value && typeof value === 'object' ? (value.value || '') : value; const help = new vscode.SignatureHelp(); help.signatures = (result.signatures || []).map(s => { const info = new vscode.SignatureInformation(s.label, markdown(s.documentation)); info.parameters = (s.parameters || []).map(p => new vscode.ParameterInformation(p.label, markdown(p.documentation))); return info; }); help.activeSignature = result.activeSignature || 0; help.activeParameter = result.activeParameter || 0; return help; }
    }, '(', ','),
    vscode.languages.registerDocumentHighlightProvider(LANG_SELECTOR, {
      async provideDocumentHighlights(document, pos, token) { const items = await request('textDocument/documentHighlight', { textDocument: td(document), position: position(pos) }, token); return (items || []).map(item => new vscode.DocumentHighlight(lspRange(item.range), item.kind)); }
    }),
    vscode.languages.registerCodeActionsProvider(LANG_SELECTOR, {
      async provideCodeActions(document, range, context, token) {
        const diagnostics = (context.diagnostics || []).map(item => ({
          range: { start: position(item.range.start), end: position(item.range.end) },
          message: item.message,
          severity: item.severity,
          code: item.code,
          source: item.source
        }));
        const actions = await request('textDocument/codeAction', {
          textDocument: td(document),
          range: { start: position(range.start), end: position(range.end) },
          context: { diagnostics }
        }, token);
        return (actions || []).map(action => {
          const item = new vscode.CodeAction(action.title, vscode.CodeActionKind.QuickFix);
          item.diagnostics = context.diagnostics || [];
          item.isPreferred = Boolean(action.isPreferred);
          if (action.edit?.changes) {
            const edit = new vscode.WorkspaceEdit();
            for (const [uri, edits] of Object.entries(action.edit.changes)) {
              for (const change of edits) edit.replace(vscode.Uri.parse(uri), lspRange(change.range), change.newText);
            }
            item.edit = edit;
          }
          return item;
        });
      }
    })
  );
}

function activate(context) {
  const output = vscode.window.createOutputChannel('Loom');
  const lspDiagnostics = vscode.languages.createDiagnosticCollection('loom-language-server');
  const buildDiagnostics = vscode.languages.createDiagnosticCollection('loom-build');
  const rootPath = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath || '';
  const languageClient = new LoomLanguageClient(process.execPath, path.join(__dirname, 'server.js'));
  let lastLanguageServerState = 'stopped';
  let languageServerRestartTimer;
  let extensionDisposed = false;

  const status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right, 100);
  status.text = '$(check) Loom';
  status.tooltip = 'Loom Language Server: Ready';
  status.command = 'loom.showOutput';

  languageClient.on('state', state => {
    output.appendLine(`Language server: ${state}`);
    if (state === 'running') {
      status.text = '$(check) Loom';
      status.tooltip = 'Loom Language Server: Ready';
    } else if (state === 'starting') {
      status.text = '$(sync~spin) Loom';
      status.tooltip = 'Loom Language Server: Starting...';
    } else {
      status.text = '$(circle-slash) Loom';
      status.tooltip = `Loom Language Server: ${state}`;
    }
    if (lastLanguageServerState === 'running' && state === 'stopped' && !extensionDisposed) {
      output.appendLine('Language server exited unexpectedly; restarting it.');
      clearTimeout(languageServerRestartTimer);
      languageServerRestartTimer = setTimeout(() => { if (!extensionDisposed) startLanguageServer(); }, 1000);
    }
    lastLanguageServerState = state;
  });
  languageClient.on('log', line => output.append(line));
  languageClient.on('error', error => vscode.window.showErrorMessage(`Loom language server failed: ${error.message}`));
  languageClient.on('notification', (method, params) => {
    if (method === 'textDocument/publishDiagnostics') {
      const uri = vscode.Uri.parse(params.uri);
      const diagnostics = (params.diagnostics || []).map(d => {
        const item = new vscode.Diagnostic(new vscode.Range(d.range.start.line, d.range.start.character, d.range.end.line, d.range.end.character), d.message,
          d.severity === 1 ? vscode.DiagnosticSeverity.Error : d.severity === 2 ? vscode.DiagnosticSeverity.Warning : d.severity === 3 ? vscode.DiagnosticSeverity.Information : vscode.DiagnosticSeverity.Hint);
        item.code = d.code; item.source = d.source || 'Loom'; return item;
      });
      lspDiagnostics.set(uri, diagnostics);
    } else if (method === 'loom/indexStatus') {
      if (params.status === 'indexing') {
        status.text = '$(sync~spin) Loom';
        status.tooltip = `Loom: Indexing ${params.fileCount || 0} workspace files...`;
      } else {
        status.text = '$(check) Loom';
        status.tooltip = `Loom: Language Server Ready (${params.fileCount || 0} files indexed)`;
      }
    }
  });

  let workspaceProcess;
  context.subscriptions.push(lspDiagnostics, buildDiagnostics, output, status, { dispose: () => { extensionDisposed = true; clearTimeout(languageServerRestartTimer); languageClient.stop(); } });

  function currentServerOptions() {
    const config = vscode.workspace.getConfiguration('loom');
    const configured = config.get('compilerPath', '').trim();
    const activeDocument = vscode.window.activeTextEditor?.document;
    return {
      compilerPath: configured || compilerPath(activeDocument),
      lasmCompilerPath: config.get('lasmCompilerPath', '').trim() || lasmCompilerPath(activeDocument),
      includePaths: findSdkPaths(activeDocument),
      lintRun: config.get('lint.run', 'onType'),
      lintDelay: config.get('lint.delay', 500),
      workspaceFolders: (vscode.workspace.workspaceFolders || []).map(folder => ({ uri: folder.uri.toString(), name: folder.name }))
    };
  }
  function isLoomDocument(doc) { return doc.languageId === 'loom' || doc.languageId === 'lasm'; }
  function synchronizeOpenDocuments() {
    for (const doc of vscode.workspace.textDocuments) if (isLoomDocument(doc)) languageClient.notify('textDocument/didOpen', { textDocument: { uri: doc.uri.toString(), languageId: doc.languageId, version: doc.version, text: doc.getText() } });
  }
  function startLanguageServer() {
    return languageClient.start(rootPath, currentServerOptions()).then(synchronizeOpenDocuments).catch(error => output.appendLine(`Language server initialization failed: ${error.message}`));
  }
  startLanguageServer();
  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument(doc => { if (isLoomDocument(doc)) languageClient.notify('textDocument/didOpen', { textDocument: { uri: doc.uri.toString(), languageId: doc.languageId, version: doc.version, text: doc.getText() } }); }),
    vscode.workspace.onDidChangeTextDocument(e => { if (isLoomDocument(e.document)) languageClient.notify('textDocument/didChange', { textDocument: { uri: e.document.uri.toString(), version: e.document.version }, contentChanges: [{ text: e.document.getText() }] }); }),
    vscode.workspace.onDidSaveTextDocument(doc => { if (isLoomDocument(doc)) languageClient.notify('textDocument/didSave', { textDocument: { uri: doc.uri.toString() }, text: doc.getText() }); }),
    vscode.workspace.onDidCloseTextDocument(doc => { if (isLoomDocument(doc)) languageClient.notify('textDocument/didClose', { textDocument: { uri: doc.uri.toString() } }); }),
    vscode.workspace.onDidChangeConfiguration(event => { if (event.affectsConfiguration('loom')) startLanguageServer(); })
  );
  if (typeof vscode.workspace.createFileSystemWatcher === 'function') {
    const watchers = ['**/*.loom', '**/*.lasm'].map(pattern => vscode.workspace.createFileSystemWatcher(pattern));
    context.subscriptions.push(...watchers,
      ...watchers.flatMap(watcher => [
        watcher.onDidCreate(uri => { languageClient.notify('workspace/didChangeWatchedFiles', { changes: [{ uri: uri.toString(), type: 1 }] }); }),
        watcher.onDidChange(uri => { languageClient.notify('workspace/didChangeWatchedFiles', { changes: [{ uri: uri.toString(), type: 2 }] }); }),
        watcher.onDidDelete(uri => { languageClient.notify('workspace/didChangeWatchedFiles', { changes: [{ uri: uri.toString(), type: 3 }] }); })
      ]),
      vscode.workspace.onDidChangeWorkspaceFolders(event => languageClient.notify('workspace/didChangeWorkspaceFolders', { event: {
        added: event.added.map(folder => ({ uri: folder.uri.toString(), name: folder.name })),
        removed: event.removed.map(folder => ({ uri: folder.uri.toString(), name: folder.name }))
      } }))
    );
  }
  status.show();

  const semanticLegend = new vscode.SemanticTokensLegend(
    ['namespace', 'type', 'class', 'function', 'parameter', 'variable', 'property', 'keyword', 'number', 'string', 'comment'],
    ['declaration']
  );
  registerLspProviders(context, languageClient, vscode, semanticLegend);

  function defaultToolchainKind() {
    const candidates = [];
    if (process.env.HOME) candidates.push(path.join(process.env.HOME, '.loom', 'default_toolchain'));
    candidates.push('/usr/local/share/loom/default_toolchain', '/usr/share/loom/default_toolchain', '/opt/loom/default_toolchain');
    for (const file of candidates) {
      try {
        const value = fs.readFileSync(file, 'utf8').trim().toLowerCase();
        if (value === 'native' || value === 'rp2040' || value === 'stm32f411' || value === 'esp32' || value === 'loom-lasm') return value;
      } catch (_) {}
    }
    return 'native';
  }

  function projectToolchainKind(document) {
    const root = findWorkspaceRoot(document);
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
        if (selected === 'esp32' || target.includes('xtensa-esp32') || target.includes('riscv32-esp') || cpu.startsWith('esp32')) return 'esp32';
        if (selected === 'rp2040' || target.includes('thumbv6m') || cpu.includes('cortex-m0plus')) return 'rp2040';
        if (selected === 'loom-lasm') return 'loom-lasm';
        if (selected === 'native') return 'native';
      } catch (_) {}
    }
    return 'native';
  }

  function compilerPath(document) {
    const configured = vscode.workspace.getConfiguration('loom').get('compilerPath', '').trim();
    if (configured) return configured;
    const kind = projectToolchainKind(document);
    const kinds = [kind, 'native'];
    const candidates = [];
    // Prefer compiler binaries shipped with the opened project or its parent
    // Loom checkout. This keeps the editor on the same compiler build used by
    // `loom build` and avoids silently selecting a stale global toolchain.
    for (const folder of vscode.workspace.workspaceFolders || []) {
      let current = folder.uri.fsPath;
      for (let depth = 0; depth < 6; depth++) {
        candidates.push(path.join(current, 'bin', 'loomc'));
        candidates.push(path.join(current, 'loomc'));
        candidates.push(path.join(current, '.build', 'loomc'));
        const parent = path.dirname(current);
        if (parent === current) break;
        current = parent;
      }
    }
    if (process.env.HOME) {
      if (kind === 'stm32f411') {
        candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc-stm32f411'));
        candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', 'stm32f411', 'bin', 'loomc-stm32f411'));
      }
      if (kind === 'rp2040') {
        candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc-rp2040'));
        candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', 'rp2040', 'bin', 'loomc-rp2040'));
      }
      for (const k of kinds) {
        candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', k, 'bin', 'loomc'));
        candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', k, 'bin', 'loomc-native'));
      }
      candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc'));
      candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loomc-native'));
    }
    for (const prefix of ['/usr/local/share/loom/toolchains', '/usr/share/loom/toolchains', '/opt/loom/toolchains']) {
      for (const k of kinds) {
        candidates.push(path.join(prefix, k, 'bin', 'loomc'));
      }
    }
    candidates.push('/usr/local/bin/loomc', '/opt/homebrew/bin/loomc', '/usr/bin/loomc');
    if (context.extensionPath) candidates.push(path.resolve(context.extensionPath, '..', 'bin', 'loomc'));
    for (const candidate of candidates) {
      try { if (fs.statSync(candidate).isFile()) return candidate; } catch (_) {}
    }
    // An empty value lets the language server run its own discovery instead
    // of pinning it to an unresolvable literal command name.
    return '';
  }

  function lasmCompilerPath(document) {
    const configured = vscode.workspace.getConfiguration('loom').get('lasmCompilerPath', '').trim();
    if (configured) return configured;
    if (process.env.LOOM_LASM_COMPILER) return process.env.LOOM_LASM_COMPILER;
    const root = findWorkspaceRoot(document);
    const candidates = [];
    if (root) {
      let current = root;
      for (let depth = 0; depth < 6; depth++) {
        for (const name of ['loom-lasm', 'loomc-lasm']) {
          candidates.push(path.join(current, 'bin', name), path.join(current, name), path.join(current, 'loom-lasm', 'bin', name));
        }
        const parent = path.dirname(current);
        if (parent === current) break;
        current = parent;
      }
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
    return '';
  }

  function findSdkPaths(document) {
    const candidates = [];
    if (process.env.LOOM_SDK_PATH) candidates.push(process.env.LOOM_SDK_PATH);
    if (process.env.LOOM_SDK) candidates.push(process.env.LOOM_SDK);
    if (process.env.HOME) candidates.push(path.join(process.env.HOME, '.loom', 'sdk'));
    candidates.push('/usr/local/share/loom/sdk');
    candidates.push('/opt/loom/sdk');
    const preferred = projectToolchainKind(document);
    const kinds = [preferred, preferred === 'native' ? 'rp2040' : 'native'];
    for (const kind of kinds) {
      if (process.env.HOME) candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', kind, 'sdk'));
      for (const prefix of ['/usr/local/share/loom/toolchains', '/usr/share/loom/toolchains', '/opt/loom/toolchains']) {
        candidates.push(path.join(prefix, kind, 'sdk'));
      }
    }
    for (const folder of vscode.workspace.workspaceFolders || []) {
      candidates.push(path.join(folder.uri.fsPath, 'sdk'));
    }
    if (context.extensionPath) {
      candidates.push(path.resolve(context.extensionPath, '..', 'sdk'));
    }
    if (process.env.HOME) {
      const libDir = path.join(process.env.HOME, '.loom', 'libraries');
      try {
        if (fs.existsSync(libDir)) {
          for (const pkg of fs.readdirSync(libDir)) {
            const pkgPath = path.join(libDir, pkg);
            try {
              if (fs.statSync(pkgPath).isDirectory()) {
                candidates.push(pkgPath);
                candidates.push(path.join(pkgPath, 'src'));
              }
            } catch (_) {}
          }
        }
      } catch (_) {}
    }
    const resolved = [];
    const seen = new Set();
    for (const c of candidates) {
      try {
        if (fs.statSync(c).isDirectory()) {
          const subdirs = [
            path.join(c, 'targets', 'rp2040', 'bsp'),
            path.join(c, 'targets', 'rp2040'),
            path.join(c, 'std'),
            c
          ];
          for (const sub of subdirs) {
            try {
              if (fs.statSync(sub).isDirectory() && !seen.has(sub)) {
                seen.add(sub);
                resolved.push(sub);
              }
            } catch (_) {}
          }
        }
      } catch (_) {}
    }
    return resolved;
  }



  async function check(document) {
    if ((document.languageId !== 'loom' && document.languageId !== 'lasm') || document.isUntitled) return;
    languageClient.notify('loom/checkDocument', { uri: document.uri.toString() });
  }

  async function pickSerialPort() {
    let ports = [];
    try { ports = device.discoverSerialPorts(process.platform); }
    catch (error) {
      output.appendLine(`Could not enumerate serial devices: ${error.message}`);
      vscode.window.showWarningMessage(`Could not enumerate serial devices. You can enter a device path or let Loom auto-detect.`);
    }
    const choices = [
      { label: 'Auto-detect', description: 'Let Loom choose the first supported serial device', value: '' },
      ...ports.map(port => ({ label: port, value: port })),
      { label: '$(edit) Enter device path…', value: 'manual' }
    ];
    const choice = await vscode.window.showQuickPick(choices, { placeHolder: 'Select a serial port' });
    if (!choice) return null;
    if (choice.value !== 'manual') return choice.value;
    const value = await vscode.window.showInputBox({
      prompt: 'Enter an absolute serial device path (for example /dev/cu.usbmodem101)',
      validateInput: input => device.validatePortPath(input) ? null : 'Enter an absolute device path without control characters or ".." segments.'
    });
    if (value === undefined) return null;
    return device.validatePortPath(value) || null;
  }

  async function pickBaudRate() {
    const rates = ['Default (115200)', '9600', '19200', '38400', '57600', '115200', '230400', '460800', '921600', 'Custom…'];
    const choice = await vscode.window.showQuickPick(rates, { placeHolder: 'Select serial monitor baud rate' });
    if (!choice) return null;
    if (choice === 'Default (115200)') return undefined;
    if (choice !== 'Custom…') return Number(choice);
    const value = await vscode.window.showInputBox({
      prompt: 'Enter a baud rate',
      validateInput: input => /^[1-9]\d{0,6}$/.test(input) ? null : 'Enter a positive baud rate (up to 7 digits).'
    });
    if (value === undefined) return null;
    return /^[1-9]\d{0,6}$/.test(value) ? Number(value) : null;
  }

  async function createProjectWizard() {
    const target = await vscode.window.showQuickPick([
      { label: 'Native', description: 'Desktop Loom application', value: 'native' },
      { label: 'RP2040', description: 'Raspberry Pi Pico firmware', value: 'rp2040' },
      { label: 'ESP32', description: 'ESP32 firmware', value: 'esp32' },
      { label: 'Bare-metal / QEMU', description: 'AArch64 kernel scaffold for QEMU virt', value: 'qemu' }
    ], { placeHolder: 'Choose a Loom project target' });
    if (!target) return;

    const name = await vscode.window.showInputBox({
      prompt: 'Enter a project name',
      validateInput: value => project.isValidProjectName(value) ? null : 'Use only letters, digits, hyphens, or underscores.'
    });
    if (name === undefined) return;

    const defaultFolder = rootPath || os.homedir();
    const folders = await vscode.window.showOpenDialog({
      canSelectFiles: false,
      canSelectFolders: true,
      canSelectMany: false,
      openLabel: 'Select project parent folder',
      defaultUri: vscode.Uri.file(defaultFolder)
    });
    if (!folders?.[0]) return;

    const parent = folders[0].fsPath;
    const destination = path.join(parent, name);
    if (fs.existsSync(destination)) {
      vscode.window.showErrorMessage(`Project destination already exists: ${destination}`);
      return;
    }

    try {
      if (target.value === 'qemu') {
        await project.copyQemuTemplate(path.join(__dirname, 'templates', 'qemu'), destination, name);
        const executable = rootPath ? loomToolPath(rootPath) : 'loom';
        const requiredTools = [[executable, 'Loom CLI'], ['clang', 'Clang'], ['qemu-system-aarch64', 'QEMU']];
        const missing = [];
        for (const [command, label] of requiredTools) {
          try { await execFile(command, ['--version'], { cwd: parent, windowsHide: true }); }
          catch (_) { missing.push(label); }
        }
        if (missing.length) {
          vscode.window.showWarningMessage(`Created ${name}, but these required tools were not found: ${missing.join(', ')}. See the generated README.`);
        } else {
          vscode.window.showInformationMessage(`Created QEMU project ${name}. Use make build and make run.`);
        }
      } else {
        const executable = rootPath ? loomToolPath(rootPath) : 'loom';
        const result = await execFile(executable, project.newProjectArgs(target.value, name), { cwd: parent, windowsHide: true });
        if (result.stdout) output.appendLine(result.stdout.trimEnd());
        if (result.stderr) output.appendLine(result.stderr.trimEnd());
      }
      await vscode.commands.executeCommand('vscode.openFolder', vscode.Uri.file(destination), true);
    } catch (error) {
      const detail = error.stderr?.trim() || error.message;
      output.appendLine(`Project creation failed: ${detail}`);
      vscode.window.showErrorMessage(`Could not create Loom project: ${detail}`);
    }
  }

  function findWorkspaceRoot(document) {
    const folders = vscode.workspace.workspaceFolders || [];
    const file = document?.uri?.scheme === 'file' ? path.dirname(document.uri.fsPath) : undefined;
    const roots = folders.map(folder => folder.uri.fsPath);
    if (file) {
      let current = file;
      for (;;) {
        if (['config.toml', 'loom.toml'].some(name => fs.existsSync(path.join(current, name)))) return current;
        const parent = path.dirname(current);
        if (parent === current || !roots.some(root => current === root || current.startsWith(root + path.sep))) break;
        current = parent;
      }
    }
    for (const root of roots) {
      if (['config.toml', 'loom.toml'].some(name => fs.existsSync(path.join(root, name)))) return root;
    }
    return undefined;
  }

  function loomToolPath(root) {
    const configured = vscode.workspace.getConfiguration('loom').get('toolPath', '').trim();
    if (configured) return configured;
    const selectedCompiler = compilerPath(vscode.window.activeTextEditor?.document);
    const candidates = [];
    if (process.env.HOME) {
      candidates.push(path.join(process.env.HOME, '.local', 'bin', 'loom'));
      candidates.push(path.join(process.env.HOME, '.loom', 'toolchains', 'native', 'bin', 'loom'));
      candidates.push(path.join(process.env.HOME, '.loom', 'bin', 'loom'));
    }
    if (root) {
      candidates.push(path.join(root, '.build', 'loom'));
      candidates.push(path.join(root, 'build', 'loom'));
      candidates.push(path.join(root, 'bin', 'loom'));
      candidates.push(path.join(root, 'loom'));
    }
    candidates.push('/usr/local/bin/loom', '/opt/homebrew/bin/loom', '/usr/bin/loom');
    if (selectedCompiler) candidates.push(path.join(path.dirname(selectedCompiler), 'loom'));
    let current = root;
    for (let depth = 0; depth < 6; depth++) {
      candidates.push(path.join(current, 'bin', 'loom'));
      candidates.push(path.join(current, 'loom'));
      candidates.push(path.join(current, '.build', 'loom'));
      const parent = path.dirname(current);
      if (parent === current) break;
      current = parent;
    }
    if (context.extensionPath) candidates.push(path.resolve(context.extensionPath, '..', 'bin', 'loom'));
    for (const candidate of candidates) {
      try { if (fs.statSync(candidate).isFile()) return candidate; } catch (_) {}
    }
    return 'loom';
  }

  async function formatWithLoomFmt(document) {
    if (document.isUntitled || document.uri?.scheme !== 'file') return undefined;
    const root = findWorkspaceRoot(document) || path.dirname(document.uri.fsPath);
    const executable = loomToolPath(root);
    const temp = await fs.promises.mkdtemp(path.join(os.tmpdir(), 'loom-fmt-'));
    const target = path.join(temp, path.basename(document.uri.fsPath) || 'document.loom');
    try {
      await fs.promises.writeFile(target, document.getText(), 'utf8');
      await execFile(executable, ['fmt', target], { cwd: root, windowsHide: true });
      const text = await fs.promises.readFile(target, 'utf8');
      if (text === document.getText()) return [];
      const lastLine = document.lineCount > 0 ? document.lineAt(document.lineCount - 1) : null;
      const fullRange = lastLine ? new vscode.Range(0, 0, document.lineCount - 1, lastLine.text.length) : new vscode.Range(0, 0, 0, 0);
      return [vscode.TextEdit.replace(fullRange, text)];
    } catch (error) {
      output.appendLine(`loom fmt unavailable (${error.message}); using built-in indentation.`);
      return undefined;
    } finally {
      await fs.promises.rm(temp, { recursive: true, force: true }).catch(() => {});
    }
  }

  function updateBuildDiagnostics(text, root) {
    buildDiagnostics.clear();
    const grouped = new Map();
    for (const item of parseCompilerDiagnostics(text, Number.MAX_SAFE_INTEGER)) {
      if (!item.file) continue;
      const file = path.isAbsolute(item.file) ? item.file : path.resolve(root, item.file);
      const uri = vscode.Uri.file(file);
      const severity = item.severity === 1 ? vscode.DiagnosticSeverity.Error : item.severity === 2 ? vscode.DiagnosticSeverity.Warning : item.severity === 3 ? vscode.DiagnosticSeverity.Information : vscode.DiagnosticSeverity.Hint;
      const diagnostic = new vscode.Diagnostic(new vscode.Range(item.line, item.column, item.line, item.column + Math.max(1, item.length || 1)), item.message, severity);
      diagnostic.code = item.code; diagnostic.source = 'Loom Build';
      const entries = grouped.get(uri.toString()) || { uri, items: [] };
      entries.items.push(diagnostic); grouped.set(uri.toString(), entries);
    }
    for (const entry of grouped.values()) buildDiagnostics.set(entry.uri, entry.items);
  }

  function safetyReportHtml(webview) {
    const nonce = [...Array(24)].map(() => Math.random().toString(36).slice(2)).join('').slice(0, 32);
    return `<!DOCTYPE html><html lang="en"><head><meta charset="UTF-8"><meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src ${webview.cspSource}; script-src 'nonce-${nonce}'"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Loom Safety Report</title>
<style>
body{font-family:var(--vscode-font-family);color:var(--vscode-foreground);background:var(--vscode-editor-background);padding:0 18px 24px}header{position:sticky;top:0;background:var(--vscode-editor-background);padding:14px 0 10px;border-bottom:1px solid var(--vscode-panel-border);z-index:2}h1{font-size:20px;margin:0 0 8px}.muted{color:var(--vscode-descriptionForeground)}.notice{padding:10px 12px;margin:12px 0;background:var(--vscode-textBlockQuote-background);border-left:3px solid var(--vscode-editorWarning-foreground)}button{font:inherit;color:var(--vscode-foreground);background:var(--vscode-button-secondaryBackground);border:0;padding:7px 10px;cursor:pointer;border-radius:3px}button:hover{background:var(--vscode-button-secondaryHoverBackground)}.layout{display:grid;grid-template-columns:minmax(200px,260px) 1fr;gap:18px;margin-top:14px}.category{display:flex;justify-content:space-between;width:100%;text-align:left;margin:3px 0}.category[aria-current=true]{background:var(--vscode-button-background);color:var(--vscode-button-foreground)}.finding{display:block;text-align:left;width:100%;margin:6px 0;border:1px solid var(--vscode-panel-border);background:transparent}.finding small{display:block;color:var(--vscode-descriptionForeground);margin-top:4px}.tag{font-size:11px;text-transform:uppercase;color:var(--vscode-editorWarning-foreground)}#detail{margin-top:16px;padding:14px;border:1px solid var(--vscode-panel-border);min-height:90px}.toolbar{display:flex;gap:8px;align-items:center}.error{color:var(--vscode-errorForeground)}@media(max-width:650px){.layout{grid-template-columns:1fr}}
</style></head><body><header><h1>Loom Safety Report</h1><div class="toolbar"><span id="summary" class="muted">Analyzing workspace…</span><button id="refresh">Refresh</button></div></header><div class="notice">Review cues only: findings are possible hazards or trust boundaries. Empty categories are not formally proven safe. This report does not replace verification, testing, or system safety assessment.</div><div id="errors"></div><div class="layout"><nav id="categories" aria-label="Safety categories"></nav><main><h2 id="heading">Choose a category</h2><div id="findings"></div><section id="detail" class="muted">Select a finding to inspect its source location and review guidance.</section><details><summary>Standards evidence mappings</summary><p>These mappings may support evidence collection. They do not establish compliance or certification.</p><div id="mappings"></div></details></main></div>
<script nonce="${nonce}">
const vscode=acquireVsCodeApi();let report=null,selectedCategory='';
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
function render(){if(!report)return;document.getElementById('summary').textContent=report.complete?report.sourceCount+' Loom source files scanned · heuristic review cues':report.sourceCount+' files scanned · analysis incomplete';document.getElementById('errors').innerHTML=(report.scanErrors||[]).map(e=>'<p class="error">'+esc(e.file)+': '+esc(e.message)+'</p>').join('');const cats=document.getElementById('categories');cats.innerHTML='';for(const c of report.categories){const b=document.createElement('button');b.className='category';b.setAttribute('aria-current',String(selectedCategory===c.id));b.innerHTML='<span>'+esc(c.label)+'</span><span>'+c.count+'</span>';b.onclick=()=>{selectedCategory=c.id;render()};cats.appendChild(b)}const category=report.categories.find(c=>c.id===selectedCategory);document.getElementById('heading').textContent=category?category.label:'Choose a category';const list=(report.findings||[]).filter(f=>f.category===selectedCategory);const box=document.getElementById('findings');box.innerHTML=list.length?'':'<p class="muted">No review cues were found in this category. This is not a proof of safety.</p>';for(const f of list){const b=document.createElement('button');b.className='finding';b.innerHTML='<span>'+esc(f.title)+'</span><small>'+esc(f.file)+':'+(f.range.start.line+1)+':'+(f.range.start.character+1)+' · '+esc(f.status)+'</small>';b.onclick=()=>showFinding(f);box.appendChild(b)}if(!list.length)document.getElementById('detail').textContent='Select another category to inspect its review cues.';document.getElementById('mappings').innerHTML=(report.evidenceMappings||[]).map(m=>'<p><strong>'+esc(m.domain)+'</strong> · '+esc(m.standard)+'<br><span class="muted">'+esc(m.status)+'</span></p>').join('')}
function showFinding(f){const d=document.getElementById('detail');d.className='';d.innerHTML='<div class="tag">'+esc(f.status)+'</div><h3>'+esc(f.title)+'</h3><p>'+esc(f.message)+'</p><pre>'+esc(f.excerpt)+'</pre><button id="openFinding">Open source location</button>';document.getElementById('openFinding').onclick=()=>vscode.postMessage({type:'open',file:f.file,range:f.range})}
document.getElementById('refresh').onclick=()=>{document.getElementById('summary').textContent='Analyzing workspace…';vscode.postMessage({type:'refresh'})};window.addEventListener('message',event=>{if(event.data?.type==='report'){report=event.data.report;if(!selectedCategory||!report.categories.some(c=>c.id===selectedCategory))selectedCategory=report.categories[0]?.id||'';render()}else if(event.data?.type==='error')document.getElementById('summary').textContent=event.data.message});vscode.postMessage({type:'refresh'});
</script></body></html>`;
  }

  async function showSafetyReport(panel) {
    try {
      const report = await languageClient.request('loom/safetyReport', {});
      panel.webview.postMessage({ type: 'report', report });
    } catch (error) {
      panel.webview.postMessage({ type: 'error', message: `Safety analysis failed: ${error.message}` });
      output.appendLine(`Safety report failed: ${error.message}`);
    }
  }

  async function runWorkspaceCommand(command) {
    const root = findWorkspaceRoot(vscode.window.activeTextEditor?.document);
    if (!root) {
      vscode.window.showErrorMessage('Loom: open a workspace containing config.toml to build, clean, or run.');
      return;
    }
    const executable = loomToolPath(root);
    const configName = fs.existsSync(path.join(root, 'config.toml')) ? 'config.toml' : 'loom.toml';
    const config = path.join(root, configName);
    buildDiagnostics.clear();
    workspaceProcess?.kill();
    const spawnArgs = [command, '--config', config];
    if (command === 'run') {
      const runArgs = vscode.workspace.getConfiguration('loom').get('runArgs', []);
      if (Array.isArray(runArgs) && runArgs.length > 0) {
        spawnArgs.push(...runArgs.map(String));
      }
    }
    output.clear(); output.show(true);
    output.appendLine(`> ${executable} ${spawnArgs.join(' ')}`);
    status.text = `$(sync~spin) Loom ${command}`;
    return new Promise(resolve => {
      const proc = cp.spawn(executable, spawnArgs, { cwd: root, windowsHide: true });
      workspaceProcess = proc;
      let stderr = '', stdout = '';
      let finished = false;
      const finish = () => {
        if (finished) return false;
        finished = true;
        if (workspaceProcess !== proc) return false;
        workspaceProcess = undefined;
        return true;
      };
      proc.stdout.setEncoding('utf8').on('data', chunk => { stdout += chunk; output.append(chunk); });
      proc.stderr.setEncoding('utf8').on('data', chunk => { stderr += chunk; output.append(chunk); });
      proc.on('error', err => {
        if (!finish()) return;
        status.text = '$(error) Loom';
        output.appendLine(`Could not run '${executable}': ${err.message}. Set loom.toolPath.`);
        vscode.window.showErrorMessage(`Loom ${command} failed to start. See the Loom output channel.`);
        resolve();
      });
      proc.on('close', code => {
        if (!finish()) return;
        if (code !== null) updateBuildDiagnostics(`${stderr}\n${stdout}`, root);
        status.text = code === 0 ? '$(check) Loom' : '$(error) Loom';
        output.appendLine(code === 0 ? `Loom ${command} completed.` : `Loom ${command} exited with code ${code}.`);
        if (code === 0) vscode.window.showInformationMessage(`Loom ${command} completed.`);
        else vscode.window.showErrorMessage(`Loom ${command} failed. See the Loom output channel.`);
        resolve();
      });
    });
  }

  activeCleanup = () => {
    workspaceProcess?.kill();
    workspaceProcess = undefined;
  };

  const proofEmitter = typeof vscode.EventEmitter === 'function' ? new vscode.EventEmitter() : null;
  const proofCodeLensProvider = {
    onDidChangeCodeLenses: proofEmitter?.event,
    provideCodeLenses(document) {
      if (document.languageId !== 'loom') return [];
      const root = findWorkspaceRoot(document);
      if (!root) return [];
      const certPath = path.join(root, '.loom_cert.json');
      if (!fs.existsSync(certPath)) return [];
      let cert;
      try { cert = JSON.parse(fs.readFileSync(certPath, 'utf8')); } catch { return []; }
      const blocks = Array.isArray(cert?.blocks) ? cert.blocks : [];
      if (!blocks.length) return [];
      const blockMap = new Map();
      for (const b of blocks) {
        if (b?.name) blockMap.set(b.name, b);
      }
      const lenses = [];
      const lines = document.getText().split(/\r?\n/);
      for (let i = 0; i < lines.length; i++) {
        const m = /^\s*(?:(?:Ghost|Async|Volatile|Comptime|No_Alloc|No_Panic|Interrupt|Generic)\s+)*Block\s+([A-Za-z_][A-Za-z0-9_]*)\b/.exec(lines[i]);
        if (!m) continue;
        const info = blockMap.get(m[1]);
        if (!info) continue;
        const proved = info.status === 'proved' || info.proved === true || (info.unproved === 0 && (info.obligations > 0 || info.provedCount > 0));
        const title = proved ? `$(verified) Proved (${info.obligations ?? info.provedCount ?? 1} obligations)` : `$(warning) Unproved (${info.unproved ?? '?'} remaining)`;
        lenses.push(new vscode.CodeLens(new vscode.Range(i, 0, i, lines[i].length), {
          title,
          command: 'loom.showProofDetails',
          arguments: [m[1], info]
        }));
      }
      return lenses;
    }
  };
  const certWatcher = typeof vscode.workspace?.createFileSystemWatcher === 'function'
    ? vscode.workspace.createFileSystemWatcher('**/.loom_cert.json') : null;
  if (certWatcher && proofEmitter) {
    certWatcher.onDidChange(() => proofEmitter.fire());
    certWatcher.onDidCreate(() => proofEmitter.fire());
    certWatcher.onDidDelete(() => proofEmitter.fire());
  }

  context.subscriptions.push(
    ...(certWatcher ? [certWatcher] : []),
    ...(proofEmitter ? [proofEmitter] : []),
    ...(typeof vscode.languages?.registerCodeLensProvider === 'function'
      ? [vscode.languages.registerCodeLensProvider({ language: 'loom' }, proofCodeLensProvider)] : []),
    vscode.commands.registerCommand('loom.showProofDetails', (blockName, info) => {
      output.clear(); output.show(true);
      output.appendLine(`=== Loom Proof Certificate: ${blockName} ===`);
      output.appendLine(JSON.stringify(info, null, 2));
    }),
    vscode.workspace.onDidCloseTextDocument(doc => { lspDiagnostics.delete(doc.uri); }),
    vscode.commands.registerCommand('loom.showOutput', () => output.show(true)),
    vscode.commands.registerCommand('loom.safetyReport', async () => {
      if (!(vscode.workspace.workspaceFolders || []).length) {
        vscode.window.showErrorMessage('Loom: open a workspace to create a safety report.');
        return;
      }
      const panel = vscode.window.createWebviewPanel('loomSafetyReport', 'Loom Safety Report', vscode.ViewColumn?.Beside || 2, { enableScripts: true, retainContextWhenHidden: true });
      panel.webview.html = safetyReportHtml(panel.webview);
      panel.webview.onDidReceiveMessage(message => {
        if (message.type === 'refresh') return showSafetyReport(panel);
        else if (message.type === 'open' && message.file && message.range) {
          const uri = vscode.Uri.file(message.file);
          const start = message.range.start, end = message.range.end;
          return vscode.workspace.openTextDocument(uri).then(document => vscode.window.showTextDocument(document, { preview: false })).then(editor => {
            const range = new vscode.Range(start.line, start.character, end.line, end.character);
            editor.selection = new vscode.Selection(range.start, range.end);
            editor.revealRange(range, vscode.TextEditorRevealType.InCenterIfOutsideViewport);
          });
        }
      }, undefined, context.subscriptions);
    }),
    vscode.commands.registerCommand('loom.checkFile', () => { const ed = vscode.window.activeTextEditor; if (ed?.document.languageId === 'loom' || ed?.document.languageId === 'lasm') return check(ed.document); }),
    vscode.commands.registerCommand('loom.setCompilerPath', async () => {
      const pick = await vscode.window.showOpenDialog({ canSelectFiles: true, canSelectFolders: false, canSelectMany: false, openLabel: 'Select loomc' });
      if (pick?.[0]) await vscode.workspace.getConfiguration('loom').update('compilerPath', pick[0].fsPath, vscode.ConfigurationTarget.Workspace);
    }),
    vscode.commands.registerCommand('loom.setLasmCompilerPath', async () => {
      const pick = await vscode.window.showOpenDialog({ canSelectFiles: true, canSelectFolders: false, canSelectMany: false, openLabel: 'Select loom-lasm' });
      if (pick?.[0]) await vscode.workspace.getConfiguration('loom').update('lasmCompilerPath', pick[0].fsPath, vscode.ConfigurationTarget.Workspace);
    }),
    vscode.commands.registerCommand('loom.formatDocument', () => vscode.commands.executeCommand('editor.action.formatDocument')),
    vscode.commands.registerCommand('loom.build', () => runWorkspaceCommand('build')),
    vscode.commands.registerCommand('loom.clean', () => runWorkspaceCommand('clean')),
    vscode.commands.registerCommand('loom.run', () => runWorkspaceCommand('run')),
    vscode.commands.registerCommand('loom.debug', async () => {
      const root = findWorkspaceRoot(vscode.window.activeTextEditor?.document);
      if (!root) {
        vscode.window.showErrorMessage('Loom: open a workspace containing config.toml to debug.');
        return;
      }
      await runWorkspaceCommand('build');
      const configPath = fs.existsSync(path.join(root, 'config.toml')) ? path.join(root, 'config.toml') : path.join(root, 'loom.toml');
      let pkgName = path.basename(root);
      try {
        const cfg = fs.readFileSync(configPath, 'utf8');
        const m = /^\s*name\s*=\s*"([^"]+)"/m.exec(cfg);
        if (m) pkgName = m[1];
      } catch {}
      const binPath = path.join(root, 'target', process.platform === 'win32' ? `${pkgName}.exe` : pkgName);
      const elfPath = path.join(root, 'target', `${pkgName}.elf`);
      if (!fs.existsSync(binPath)) {
        if (fs.existsSync(elfPath)) {
          vscode.window.showInformationMessage(`Embedded firmware ready at ${elfPath}. Host LLDB cannot run bare-metal ARM binaries directly — use Flash or attach ST-Link / OpenOCD / picotool.`);
          return;
        }
        vscode.window.showErrorMessage(`Loom Debug: binary not found at ${binPath}.`);
        return;
      }
      const runArgs = vscode.workspace.getConfiguration('loom').get('runArgs', []);
      const folder = vscode.workspace.getWorkspaceFolder(vscode.Uri.file(root));
      const started = await vscode.debug.startDebugging(folder, {
        name: `Loom Debug (${pkgName})`,
        type: 'lldb',
        request: 'launch',
        program: binPath,
        args: Array.isArray(runArgs) ? runArgs.map(String) : [],
        cwd: root
      });
      if (!started) {
        vscode.window.showInformationMessage(`Could not start CodeLLDB. You can debug ${binPath} with lldb in the terminal.`);
      }
    }),
    vscode.commands.registerCommand('loom.test', () => runWorkspaceCommand('test')),
    vscode.commands.registerCommand('loom.fetch', () => runWorkspaceCommand('fetch')),
    vscode.commands.registerCommand('loom.newProject', createProjectWizard),
    vscode.commands.registerCommand('loom.flash', async () => {
      const root = findWorkspaceRoot(vscode.window.activeTextEditor?.document);
      const executable = root ? loomToolPath(root) : 'loom';
      if (process.platform === 'win32') {
        try {
          const result = await execFile(executable, ['flash'], { cwd: root, windowsHide: true });
          if (result.stdout) output.appendLine(result.stdout.trimEnd());
          if (result.stderr) output.appendLine(result.stderr.trimEnd());
          output.show(true);
        } catch (error) {
          const detail = error.stderr?.trim() || error.message;
          output.appendLine(`Loom flash failed: ${detail}`);
          vscode.window.showErrorMessage(`Loom flash failed: ${detail}`);
        }
        return;
      }
      const port = await pickSerialPort();
      if (port === null) return;
      const term = vscode.window.createTerminal({ name: `Loom Flash - ${port || 'Auto-detect'}`, cwd: root });
      term.show();
      term.sendText(device.buildSerialCommand(executable, 'flash', { monitor: true, port }));
    }),
    vscode.commands.registerCommand('loom.monitor', async () => {
      if (process.platform === 'win32') {
        vscode.window.showErrorMessage('The Loom serial monitor is currently supported on macOS and Linux only.');
        return;
      }
      const root = findWorkspaceRoot(vscode.window.activeTextEditor?.document);
      const executable = root ? loomToolPath(root) : 'loom';
      const port = await pickSerialPort();
      if (port === null) return;
      const baud = await pickBaudRate();
      if (baud === null) return;
      const term = vscode.window.createTerminal({ name: `Loom Monitor - ${port || 'Auto-detect'} @ ${baud || 115200}`, cwd: root });
      term.show();
      term.sendText(device.buildSerialCommand(executable, 'monitor', { port, baud }));
    }),
    vscode.commands.registerCommand('loom.switchToolchain', async () => {
      const root = findWorkspaceRoot(vscode.window.activeTextEditor?.document);
      const executable = root ? loomToolPath(root) : 'loom';
      const pick = await vscode.window.showQuickPick(['native', 'loom-lasm', 'rp2040', 'stm32f411', 'esp32'], {
        placeHolder: 'Select toolchain to activate with loom use'
      });
      if (pick) {
        const term = vscode.window.createTerminal({ name: 'Loom Toolchain', cwd: root });
        term.show();
        term.sendText(`${executable} use ${pick}`);
      }
    }),
    vscode.commands.registerCommand('loom.restartLanguageServer', async () => { await startLanguageServer(); }),
    vscode.commands.registerCommand('loom.refreshWorkspaceIndex', () => { languageClient.notify('loom/refreshIndex', {}); }),
    vscode.languages.registerDocumentFormattingEditProvider('loom', {
      async provideDocumentFormattingEdits(document, options) {
        // `loom fmt` is the canonical formatter (keyword casing, colon
        // alignment, declarations). The indenter below is only a fallback for
        // machines where the workspace tool is unavailable.
        const formatted = await formatWithLoomFmt(document);
        if (formatted !== undefined) return formatted;
        const size = vscode.workspace.getConfiguration('loom').get('format.indentSize', 4);
        const unit = options.insertSpaces ? ' '.repeat(size) : '\t';
        let inBlock = false;
        let inType = false;
        let blockHasInlineImplements = false;
        let blockHasInlineTakes = false;
        let currentSection = '';
        let controlStack = [];
        let ensureDepth = 0;
        let genericModuleDepth = 0;
        const edits = [];

        for (let i = 0; i < document.lineCount; i++) {
          const line = document.lineAt(i);
          const raw = line.text.trim();
          if (!raw) {
            if (line.text.length > 0) edits.push(vscode.TextEdit.replace(line.range, ''));
            continue;
          }

          const isEndIf = /^end\s+if\b/i.test(raw);
          const isEndLoop = /^end\s+loop\b/i.test(raw);
          const isEndMatch = /^end\s+match\b/i.test(raw);
          const isEndEnsure = /^end\s+ensure\b/i.test(raw);
          const isEndUnsafe = /^end\s+unsafe\b/i.test(raw);
          const isEndLock = /^end\s+lock\b/i.test(raw);
          const isEndGenericModule = /^end\s+module\b/i.test(raw);
          const isElseIf = /^else\s+if\b/i.test(raw);
          const isElse = /^(else\b|else\s*:)/i.test(raw);
          const isWhen = /^when\b/i.test(raw);
          const isDefault = /^default\s*:/i.test(raw);
          const isEndGeneral = /^end(?:\s+[a-z_][a-z0-9_]*){0,2}(\s*(#|\/\/).*)?$/i.test(raw) && !isEndIf && !isEndLoop && !isEndMatch && !isEndEnsure && !isEndUnsafe && !isEndLock;

          const closesEnsure = ensureDepth > 0 && /^\}/.test(raw);
          let lineDepth = 0;

          if (closesEnsure) {
            const base = genericModuleDepth + (blockHasInlineImplements ? 1 : 2);
            lineDepth = base + controlStack.length + ensureDepth - 1;
          } else if (isEndUnsafe || isEndLock) {
            const scopeType = isEndUnsafe ? 'unsafe' : 'lock';
            const scopeIndex = controlStack.map(scope => scope.type).lastIndexOf(scopeType);
            if (scopeIndex >= 0) controlStack.splice(scopeIndex, 1);
            const base = genericModuleDepth + (blockHasInlineImplements ? 1 : 2);
            lineDepth = base + controlStack.length;
          } else if (isEndIf || isEndLoop || isEndMatch || isEndEnsure) {
            if (controlStack.length > 0 && controlStack[controlStack.length - 1].type === 'when') controlStack.pop();
            if (controlStack.length > 0) controlStack.pop();
            const base = genericModuleDepth + (blockHasInlineImplements ? 1 : 2);
            lineDepth = base + controlStack.length;
          } else if (isElseIf || isElse) {
            if (controlStack.length > 0 && controlStack[controlStack.length - 1].type === 'when') controlStack.pop();
            const base = genericModuleDepth + (blockHasInlineImplements ? 1 : 2);
            lineDepth = base + (controlStack.length > 0 ? controlStack.length - 1 : 0);
          } else if (isWhen || isDefault) {
            if (controlStack.length > 0 && controlStack[controlStack.length - 1].type === 'when') controlStack.pop();
            const base = genericModuleDepth + (blockHasInlineImplements ? 1 : 2);
            lineDepth = base + controlStack.length;
          } else if (isEndGeneral) {
            if (isEndGenericModule) genericModuleDepth = Math.max(0, genericModuleDepth - 1);
            lineDepth = genericModuleDepth;
            inBlock = false;
            inType = false;
            currentSection = '';
            controlStack = [];
          } else if (/^generic\s+module\b/i.test(raw)) {
            lineDepth = genericModuleDepth;
            genericModuleDepth++;
            inBlock = false;
            inType = false;
            currentSection = '';
            controlStack = [];
          } else if (/^(?:(?:extern|generic|lasm|low_level|interrupt)\s+)?block\b/i.test(raw)) {
            lineDepth = genericModuleDepth;
            inBlock = true;
            inType = false;
            controlStack = [];
            blockHasInlineImplements = /\bimplements\b/i.test(raw);
            blockHasInlineTakes = /\btakes\b/i.test(raw);
            currentSection = blockHasInlineTakes ? 'takes' : (blockHasInlineImplements ? 'implements' : '');
          } else if (/^(?:(?:tagged|packed|big_endian|little_endian|generic)\s+)*(record|enum|bitfield|pio_program)\b/i.test(raw)) {
            lineDepth = genericModuleDepth;
            inType = true;
            inBlock = false;
            currentSection = '';
          } else if (/^(declares|implements|takes|produces)\b/i.test(raw)) {
            lineDepth = genericModuleDepth + 1;
            if (/^declares\b/i.test(raw)) currentSection = 'declares';
            else if (/^implements\b/i.test(raw)) currentSection = 'implements';
            else if (/^takes\b/i.test(raw)) currentSection = 'takes';
            else if (/^produces\b/i.test(raw)) currentSection = 'produces';
          } else if (inType) {
            lineDepth = genericModuleDepth + 1;
          } else if (inBlock) {
            if (currentSection === 'takes' && blockHasInlineTakes) {
              lineDepth = genericModuleDepth + 1;
            } else {
              const base = genericModuleDepth + (blockHasInlineImplements ? 1 : 2);
              lineDepth = base + controlStack.length + ensureDepth;
            }
          } else {
            lineDepth = genericModuleDepth;
          }

          const desired = unit.repeat(Math.max(0, lineDepth)) + raw;
          if (line.text !== desired) edits.push(vscode.TextEdit.replace(line.range, desired));

          if (closesEnsure) ensureDepth = Math.max(0, ensureDepth - 1);
          else if (/^ensure\b.*\{\s*$/i.test(raw)) ensureDepth++;
          if (/^unsafe\s*$/i.test(raw)) controlStack.push({ type: 'unsafe' });
          else if (/^lock\s*$/i.test(raw)) controlStack.push({ type: 'lock' });
          else if (/^if\b/i.test(raw)) controlStack.push({ type: 'if' });
          else if (/^loop\b/i.test(raw)) controlStack.push({ type: 'loop' });
          else if (/^match\b/i.test(raw)) controlStack.push({ type: 'match' });
          else if (isWhen || isDefault || /^else\s*:\s*$/i.test(raw)) controlStack.push({ type: 'when' });
        }
        return edits;
      }
    }),
  );

  // Interactive Safety & Pre-Compile Audit Dashboard + Sidebar TreeView + Status Bar
  const auditEmitter = typeof vscode.EventEmitter === 'function' ? new vscode.EventEmitter() : null;
  let lastAuditReport = { sourceCount: 0, severityCounts: { error: 0, warning: 0, info: 0 }, categories: [], evidenceMappings: [], findings: [] };
  const auditStatusItem = typeof vscode.window.createStatusBarItem === 'function'
    ? vscode.window.createStatusBarItem(vscode.StatusBarAlignment?.Left ?? 1, 90)
    : null;
  if (auditStatusItem) {
    auditStatusItem.command = 'loom.openSafetyDashboard';
    auditStatusItem.text = '$(shield) Loom Audit';
    auditStatusItem.tooltip = 'Open Loom Safety & Pre-Compile Audit Dashboard';
    auditStatusItem.show();
    context.subscriptions.push(auditStatusItem);
  }
  const SKIP_DIRS = new Set(['target', 'build', '.git', 'node_modules', '.loom-cache', 'out', 'dist']);
  const walkLoomFiles = (dir, out, limit = 200) => {
    if (out.length >= limit) return;
    let entries = [];
    try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return; }
    for (const ent of entries) {
      if (out.length >= limit) return;
      if (ent.isDirectory()) {
        if (!SKIP_DIRS.has(ent.name)) walkLoomFiles(path.join(dir, ent.name), out, limit);
      } else if (ent.isFile() && /\.(loom|lasm)$/i.test(ent.name)) {
        out.push(path.join(dir, ent.name));
      }
    }
  };
  const readProjectMeta = () => {
    const folders = vscode.workspace.workspaceFolders || [];
    for (const folder of folders) {
      const cfgPath = path.join(folder.uri.fsPath, 'config.toml');
      if (!fs.existsSync(cfgPath)) continue;
      try {
        const raw = fs.readFileSync(cfgPath, 'utf8');
        const pick = key => (new RegExp(`^\\s*${key}\\s*=\\s*"([^"]+)"`, 'm').exec(raw) || [])[1] || '';
        return {
          name: pick('name') || path.basename(folder.uri.fsPath),
          version: pick('version') || '2.0.0',
          target: pick('target') || 'native',
          toolchain: (raw.match(/\[toolchain\][\s\S]*?name\s*=\s*"([^"]+)"/) || [])[1] || 'native'
        };
      } catch { /* ignore */ }
    }
    return { name: folders[0]?.name || 'Workspace', version: '2.0.0', target: 'native', toolchain: 'native' };
  };
  const readBuildArtifactMeta = () => {
    for (const folder of vscode.workspace.workspaceFolders || []) {
      const targetDir = path.join(folder.uri.fsPath, 'target');
      if (!fs.existsSync(targetDir)) continue;
      let entries = [];
      try { entries = fs.readdirSync(targetDir); } catch { continue; }
      const elf = entries.find(e => e.endsWith('.elf') || e.endsWith('.bin') || e.endsWith('.uf2'));
      if (!elf) continue;
      try {
        const st = fs.statSync(path.join(targetDir, elf));
        const kb = (st.size / 1024).toFixed(1);
        return { name: elf, sizeLabel: `${kb} KB` };
      } catch { /* ignore */ }
    }
    return null;
  };
  const openExactRange = async (file, line1, col1, endLine1, endCol1) => {
    if (!file) return;
    const uri = vscode.Uri.file(file);
    const doc = await vscode.workspace.openTextDocument(uri);
    const ed = await vscode.window.showTextDocument(doc, vscode.ViewColumn?.One ?? 1);
    const sLine = Math.max(0, (line1 || 1) - 1);
    const sCol = Math.max(0, (col1 || 1) - 1);
    const eLine = Math.max(sLine, (endLine1 || line1 || 1) - 1);
    const eCol = Math.max(sLine === eLine ? sCol : 0, (endCol1 || col1 || 1) - 1);
    const range = new vscode.Range(new vscode.Position(sLine, sCol), new vscode.Position(eLine, eCol));
    ed.selection = new vscode.Selection(range.start, range.end);
    ed.revealRange(range, vscode.TextEditorRevealType?.InCenter ?? 2);
  };
  context.subscriptions.push(
    vscode.commands.registerCommand('loom.openFinding', (file, line1, col1, endLine1, endCol1) =>
      openExactRange(file, line1, col1, endLine1, endCol1)
    )
  );
  const collectWorkspaceAudit = () => {
    const sources = [];
    const seen = new Set();
    for (const doc of vscode.workspace.textDocuments || []) {
      if (doc && (doc.languageId === 'loom' || doc.languageId === 'lasm') && doc.uri?.fsPath && !seen.has(doc.uri.fsPath)) {
        seen.add(doc.uri.fsPath);
        sources.push({ file: doc.uri.fsPath, text: doc.getText() });
      }
    }
    for (const folder of vscode.workspace.workspaceFolders || []) {
      const files = [];
      walkLoomFiles(folder.uri.fsPath, files);
      for (const file of files) {
        if (seen.has(file)) continue;
        seen.add(file);
        try { sources.push({ file, text: fs.readFileSync(file, 'utf8') }); } catch { /* skip unreadable */ }
      }
    }
    lastAuditReport = makeSafetyReport(sources);
    lastAuditReport.project = readProjectMeta();
    lastAuditReport.artifact = readBuildArtifactMeta();
    if (auditStatusItem) {
      const e = lastAuditReport.severityCounts?.error ?? 0;
      const w = lastAuditReport.severityCounts?.warning ?? 0;
      auditStatusItem.text = `$(shield) Loom Audit: ${e}E / ${w}W`;
    }
    if (auditEmitter) auditEmitter.fire();
    return lastAuditReport;
  };
  // Populate immediately on activation so the sidebar is never empty
  collectWorkspaceAudit();
  if (typeof vscode.window.registerTreeDataProvider === 'function') {
    context.subscriptions.push(vscode.window.registerTreeDataProvider('loom.safetyAuditView', {
      onDidChangeTreeData: auditEmitter ? auditEmitter.event : undefined,
      getTreeItem: item => item,
      getChildren: element => {
        if (!element) {
          const rep = lastAuditReport;
          return ['error', 'warning', 'info'].map(sev => ({
            label: `${sev.toUpperCase()} (${rep.severityCounts?.[sev] ?? 0})`,
            collapsibleState: 2,
            __sev: sev
          }));
        }
        return (lastAuditReport.findings || [])
          .filter(f => (f.severity || 'info') === element.__sev)
          .slice(0, 100)
          .map(f => {
            const sl = (f.range?.start?.line ?? 0) + 1;
            const sc = (f.range?.start?.character ?? 0) + 1;
            const el = (f.range?.end?.line ?? f.range?.start?.line ?? 0) + 1;
            const ec = (f.range?.end?.character ?? (f.range?.start?.character ?? 0) + 1) + 1;
            return {
              label: `${f.ruleId || f.category}: ${f.title || f.message}`,
              description: `${path.basename(f.file)}:${sl}:${sc}`,
              command: {
                command: 'loom.openFinding',
                title: 'Open Finding',
                arguments: [f.file, sl, sc, el, ec]
              }
            };
          });
      }
    }));
  }
  // Wire Sidebar WebviewViewProvider so users see code and Safety Audit side by side
  let auditWebviewView = null;
  let auditDebounceTimer = null;
  const refreshAuditSidebar = () => {
    const rep = collectWorkspaceAudit();
    if (auditWebviewView) auditWebviewView.webview.html = renderAuditDashboardHtml(rep);
  };
  const handleAuditMessage = async (msg, webview) => {
    if (msg?.type === 'runCommand' && msg.command) {
      await vscode.commands.executeCommand(msg.command);
    } else if (msg?.type === 'refresh') {
      webview.html = renderAuditDashboardHtml(collectWorkspaceAudit());
    } else if (msg?.type === 'openLocation' && msg.file) {
      await openExactRange(msg.file, msg.line, msg.col, msg.endLine, msg.endCol);
    } else if (msg?.type === 'applyFix' && msg.file && typeof msg.replacement === 'string') {
      const uri = vscode.Uri.file(msg.file);
      const edit = new vscode.WorkspaceEdit();
      const sLine = Math.max(0, (msg.line || 1) - 1);
      const sCol = Math.max(0, (msg.col || 1) - 1);
      const eLine = Math.max(sLine, (msg.endLine || msg.line || 1) - 1);
      const eCol = Math.max(sLine === eLine ? sCol : 0, (msg.endCol || msg.col || 1) - 1);
      edit.replace(uri, new vscode.Range(new vscode.Position(sLine, sCol), new vscode.Position(eLine, eCol)), msg.replacement);
      await vscode.workspace.applyEdit(edit);
      refreshAuditSidebar();
    } else if (msg?.type === 'exportJson') {
      const out = path.join(os.tmpdir(), 'loom-safety-audit.json');
      fs.writeFileSync(out, JSON.stringify(lastAuditReport, null, 2));
      vscode.window.showInformationMessage(`Exported Loom Safety Audit JSON to ${out}`);
    } else if (msg?.type === 'exportMd') {
      const out = path.join(os.tmpdir(), 'loom-safety-audit.md');
      fs.writeFileSync(out, toMarkdownReport(lastAuditReport));
      vscode.window.showInformationMessage(`Exported Loom Safety Audit Markdown to ${out}`);
    }
  };
  if (typeof vscode.workspace.onDidChangeTextDocument === 'function') {
    context.subscriptions.push(vscode.workspace.onDidChangeTextDocument(ev => {
      if (ev?.document && (ev.document.languageId === 'loom' || ev.document.languageId === 'lasm')) {
        if (auditDebounceTimer) clearTimeout(auditDebounceTimer);
        auditDebounceTimer = setTimeout(() => refreshAuditSidebar(), 450);
      }
    }));
  }
  if (typeof vscode.window.registerWebviewViewProvider === 'function') {
    context.subscriptions.push(vscode.window.registerWebviewViewProvider('loom.safetyAuditDashboardView', {
      resolveWebviewView(webviewView) {
        auditWebviewView = webviewView;
        webviewView.webview.options = { enableScripts: true };
        webviewView.webview.html = renderAuditDashboardHtml(collectWorkspaceAudit());
        webviewView.webview.onDidReceiveMessage(msg => handleAuditMessage(msg, webviewView.webview));
      }
    }));
  }
  if (typeof vscode.workspace.onDidSaveTextDocument === 'function') {
    context.subscriptions.push(vscode.workspace.onDidSaveTextDocument(() => refreshAuditSidebar()));
  }
  if (typeof vscode.window.onDidChangeActiveTextEditor === 'function') {
    context.subscriptions.push(vscode.window.onDidChangeActiveTextEditor(() => refreshAuditSidebar()));
  }
  context.subscriptions.push(
    vscode.commands.registerCommand('loom.openSafetyDashboard', () => {
      refreshAuditSidebar();
      if (typeof vscode.commands.executeCommand === 'function') {
        vscode.commands.executeCommand('workbench.view.extension.loom-audit');
      }
      if (!auditWebviewView) {
        const rep = collectWorkspaceAudit();
        const panel = vscode.window.createWebviewPanel(
          'loomSafetyDashboard',
          'Loom Safety Audit Dashboard',
          vscode.ViewColumn?.Beside ?? 2,
          { enableScripts: true }
        );
        panel.webview.html = renderAuditDashboardHtml(rep);
        panel.webview.onDidReceiveMessage(msg => handleAuditMessage(msg, panel.webview));
      }
    }),
    vscode.commands.registerCommand('loom.exportSafetyMarkdown', () => {
      const rep = collectWorkspaceAudit();
      const out = path.join(os.tmpdir(), 'loom-safety-audit.md');
      fs.writeFileSync(out, toMarkdownReport(rep));
      vscode.window.showInformationMessage(`Exported Loom Safety Audit Markdown to ${out}`);
    })
  );
}

function deactivate() { activeCleanup(); }
module.exports = { activate, deactivate, parseCompilerDiagnostics };
