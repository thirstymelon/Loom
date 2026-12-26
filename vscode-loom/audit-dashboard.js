'use strict';

function escapeHtml(value) {
  return String(value ?? '')
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function renderAuditDashboardHtml(report) {
  const errs = report.severityCounts?.error ?? 0;
  const warns = report.severityCounts?.warning ?? 0;
  const infos = report.severityCounts?.info ?? 0;
  const proj = report.project || { name: 'Workspace', version: '2.0.0', target: 'native', toolchain: 'native' };
  const artifact = report.artifact || null;
  const total = errs + warns + infos;

  const rows = (report.findings || []).slice(0, 250).map(f => {
    const startLine = (f.range?.start?.line ?? 0) + 1;
    const startCol = (f.range?.start?.character ?? 0) + 1;
    const endLine = (f.range?.end?.line ?? f.range?.start?.line ?? 0) + 1;
    const endCol = (f.range?.end?.character ?? (f.range?.start?.character ?? 0) + 1) + 1;
    const sev = f.severity || 'info';
    const stds = (f.standards || []).join(', ');
    const base = String(f.file || '').split('/').pop();
    const fixAttr = f.fix && typeof f.fix.replacement === 'string'
      ? ` data-fix="${escapeHtml(f.fix.replacement)}"`
      : '';
    const fixBtn = f.fix && typeof f.fix.replacement === 'string'
      ? `<button class="fix-btn" title="${escapeHtml(f.fix.title || 'Apply Fix')}">Fix</button>`
      : '';
    return `<div class="finding" data-sev="${escapeHtml(sev)}" data-std="${escapeHtml(stds)}" data-file="${escapeHtml(f.file)}" data-base="${escapeHtml(base)}" data-line="${startLine}" data-col="${startCol}" data-end-line="${endLine}" data-end-col="${endCol}" data-search="${escapeHtml((f.title || f.message || '') + ' ' + base + ' ' + (f.ruleId || f.category || '')).toLowerCase()}"${fixAttr}>
      <span class="sev-bar sev-${escapeHtml(sev)}"></span>
      <div class="finding-body">
        <div class="finding-top">
          <div class="finding-title">${escapeHtml(f.title || f.message)}</div>
          ${fixBtn}
        </div>
        <div class="finding-loc">${escapeHtml(base)}:${startLine}:${startCol} · ${escapeHtml(f.ruleId || f.category)}</div>
      </div>
    </div>`;
  }).join('\n');

  const stdOptions = (report.evidenceMappings || []).map(m =>
    `<option value="${escapeHtml(m.standard)}">${escapeHtml(m.standard)}</option>`
  ).join('');

  return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline';">
<title>Loom</title>
<style>
  * { box-sizing: border-box; }
  body {
    font-family: var(--vscode-font-family, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif);
    color: var(--vscode-foreground);
    background: var(--vscode-sideBar-background);
    margin: 0;
    padding: 12px 12px 20px;
    font-size: 12px;
    line-height: 1.4;
  }
  .card {
    background: var(--vscode-editor-background);
    border: 1px solid var(--vscode-panel-border);
    border-radius: 8px;
    padding: 10px;
    margin-bottom: 10px;
  }
  .proj-head { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .proj-name { font-size: 13px; font-weight: 600; letter-spacing: -0.01em; }
  .chip {
    font-size: 10px;
    font-weight: 600;
    padding: 2px 7px;
    border-radius: 999px;
    background: color-mix(in srgb, var(--vscode-button-background) 18%, transparent);
    color: var(--vscode-textLink-foreground, var(--vscode-foreground));
    cursor: pointer;
    border: none;
  }
  .chip:hover { background: color-mix(in srgb, var(--vscode-button-background) 30%, transparent); }
  .proj-sub {
    margin-top: 3px;
    font-size: 10.5px;
    opacity: 0.6;
    font-family: var(--vscode-editor-font-family, ui-monospace, monospace);
  }
  .artifact-pill {
    margin-top: 6px;
    display: flex;
    justify-content: space-between;
    font-size: 10.5px;
    padding: 4px 7px;
    border-radius: 5px;
    background: color-mix(in srgb, #22c55e 12%, transparent);
    border: 1px solid color-mix(in srgb, #22c55e 30%, transparent);
    font-family: var(--vscode-editor-font-family, ui-monospace, monospace);
  }
  .primary-row { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; margin-top: 10px; }
  button {
    font-family: inherit;
    font-size: 11.5px;
    font-weight: 500;
    border-radius: 6px;
    cursor: pointer;
    transition: background 0.12s ease;
  }
  button.primary {
    background: var(--vscode-button-background);
    color: var(--vscode-button-foreground);
    border: none;
    padding: 6px 10px;
  }
  button.primary:hover { background: var(--vscode-button-hoverBackground); }
  button.ghost {
    background: transparent;
    color: var(--vscode-foreground);
    border: 1px solid color-mix(in srgb, var(--vscode-panel-border) 80%, transparent);
    padding: 5px 6px;
    font-size: 11px;
  }
  button.ghost:hover { background: var(--vscode-list-hoverBackground); }
  .tool-grid { display: grid; grid-template-columns: repeat(3, 1fr); gap: 5px; margin-top: 6px; }
  details { margin-bottom: 10px; }
  summary {
    font-size: 10.5px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.05em;
    opacity: 0.6;
    cursor: pointer;
    padding: 4px 2px;
    user-select: none;
  }
  .ws-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 5px; margin-top: 6px; }
  .audit-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    margin-bottom: 8px;
  }
  .status-ok { color: #22c55e; font-weight: 600; font-size: 11.5px; }
  .counts { display: flex; gap: 8px; font-size: 11px; font-weight: 600; }
  .c-err { color: #f87171; }
  .c-warn { color: #fbbf24; }
  .c-info { color: #60a5fa; }
  .mini-actions { display: flex; gap: 4px; }
  .mini-actions button { padding: 2px 6px; font-size: 10.5px; }
  input.search {
    width: 100%;
    background: var(--vscode-input-background);
    color: var(--vscode-input-foreground, var(--vscode-foreground));
    border: 1px solid var(--vscode-input-border, var(--vscode-panel-border));
    border-radius: 5px;
    padding: 4px 7px;
    font-size: 11px;
    margin-bottom: 6px;
  }
  .filters { display: flex; gap: 5px; margin-bottom: 8px; }
  select {
    flex: 1;
    background: var(--vscode-dropdown-background, var(--vscode-input-background));
    color: var(--vscode-dropdown-foreground, var(--vscode-foreground));
    border: 1px solid var(--vscode-dropdown-border, var(--vscode-panel-border));
    border-radius: 5px;
    padding: 3px 5px;
    font-size: 10.5px;
  }
  .group-hdr {
    font-size: 10px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.05em;
    opacity: 0.55;
    padding: 6px 4px 2px;
  }
  .finding {
    display: flex;
    gap: 8px;
    padding: 7px 6px;
    border-radius: 6px;
    cursor: pointer;
    margin-bottom: 3px;
  }
  .finding:hover { background: var(--vscode-list-hoverBackground); }
  .sev-bar { width: 3px; border-radius: 2px; flex-shrink: 0; }
  .sev-error { background: #ef4444; }
  .sev-warning { background: #f59e0b; }
  .sev-info { background: #60a5fa; }
  .finding-body { min-width: 0; flex: 1; }
  .finding-top { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .finding-title { font-size: 11.5px; font-weight: 500; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .fix-btn {
    padding: 1px 6px;
    font-size: 10px;
    font-weight: 600;
    border-radius: 4px;
    border: none;
    background: var(--vscode-button-background);
    color: var(--vscode-button-foreground);
    flex-shrink: 0;
  }
  .fix-btn:hover { background: var(--vscode-button-hoverBackground); }
  .finding-loc { font-size: 10px; opacity: 0.58; font-family: var(--vscode-editor-font-family, ui-monospace, monospace); margin-top: 1px; }
  .empty { text-align: center; opacity: 0.65; padding: 14px 4px; font-size: 11.5px; }
</style>
</head>
<body>
  <div class="card">
    <div class="proj-head">
      <span class="proj-name">${escapeHtml(proj.name)}</span>
      <button class="chip" data-cmd="loom.switchToolchain" title="Switch Toolchain">${escapeHtml(proj.toolchain)}</button>
    </div>
    <div class="proj-sub">${escapeHtml(proj.target)} · v${escapeHtml(proj.version)} · ${report.sourceCount} files</div>
    ${artifact ? `<div class="artifact-pill"><span>${escapeHtml(artifact.name)}</span><span>${escapeHtml(artifact.sizeLabel)}</span></div>` : ''}
    <div class="primary-row">
      <button class="primary" data-cmd="loom.build">Build</button>
      <button class="primary" data-cmd="loom.run">Run</button>
    </div>
    <div class="tool-grid">
      <button class="ghost" data-cmd="loom.flash">Flash</button>
      <button class="ghost" data-cmd="loom.debug">Debug</button>
      <button class="ghost" data-cmd="loom.monitor">Monitor</button>
      <button class="ghost" data-cmd="loom.checkFile">Check</button>
      <button class="ghost" data-cmd="loom.test">Test</button>
      <button class="ghost" data-cmd="loom.formatDocument">Format</button>
    </div>
  </div>

  <details>
    <summary>Workspace &amp; Tools</summary>
    <div class="ws-grid">
      <button class="ghost" data-cmd="loom.clean">Clean</button>
      <button class="ghost" data-cmd="loom.newProject">New Project</button>
      <button class="ghost" data-cmd="loom.fetch">Fetch Deps</button>
      <button class="ghost" data-cmd="loom.restartLanguageServer">Restart LSP</button>
      <button class="ghost" data-cmd="loom.showOutput">Output Log</button>
      <button class="ghost" data-cmd="loom.safetyReport">Full Report</button>
    </div>
  </details>

  <div class="card">
    <div class="audit-head">
      ${total === 0
        ? '<span class="status-ok">✓ All Clear</span>'
        : `<div class="counts">
            <span class="c-err">${errs}E</span>
            <span class="c-warn">${warns}W</span>
            <span class="c-info">${infos}I</span>
          </div>`}
      <div class="mini-actions">
        <button class="ghost" id="refreshBtn" title="Refresh">↻</button>
        <button class="ghost" id="exportJsonBtn" title="Export JSON">JSON</button>
        <button class="ghost" id="exportMdBtn" title="Export Markdown">MD</button>
      </div>
    </div>
    ${total > 0 ? `
    <input class="search" id="searchBox" type="text" placeholder="Search findings, files, or rules..." />
    <div class="filters">
      <select id="sevFilter">
        <option value="">Severity</option>
        <option value="error">Errors</option>
        <option value="warning">Warnings</option>
        <option value="info">Info</option>
      </select>
      <select id="stdFilter">
        <option value="">Standard</option>
        ${stdOptions}
      </select>
      <select id="groupFilter">
        <option value="severity">By Sev</option>
        <option value="file">By File</option>
      </select>
    </div>` : ''}
    <div id="list">
      ${rows || '<div class="empty">No safety or syntax issues detected.</div>'}
    </div>
  </div>

  <script>
    const vscode = acquireVsCodeApi();
    const listEl = document.getElementById('list');
    const allRows = Array.from(document.querySelectorAll('.finding'));

    function applyFilters() {
      const sev = (document.getElementById('sevFilter')?.value || '');
      const std = (document.getElementById('stdFilter')?.value || '');
      const q = (document.getElementById('searchBox')?.value || '').trim().toLowerCase();
      const grp = (document.getElementById('groupFilter')?.value || 'severity');

      const visible = allRows.filter(row => {
        const okSev = !sev || row.dataset.sev === sev;
        const okStd = !std || row.dataset.std.includes(std);
        const okQ = !q || row.dataset.search.includes(q);
        return okSev && okStd && okQ;
      });

      listEl.innerHTML = '';
      if (!visible.length) {
        listEl.innerHTML = '<div class="empty">No matching findings.</div>';
        return;
      }

      if (grp === 'file') {
        const buckets = new Map();
        for (const r of visible) {
          const k = r.dataset.base || 'file';
          if (!buckets.has(k)) buckets.set(k, []);
          buckets.get(k).push(r);
        }
        for (const [k, items] of buckets) {
          const h = document.createElement('div');
          h.className = 'group-hdr';
          h.textContent = k + ' (' + items.length + ')';
          listEl.appendChild(h);
          for (const it of items) listEl.appendChild(it);
        }
      } else {
        for (const it of visible) listEl.appendChild(it);
      }
    }

    for (const btn of document.querySelectorAll('[data-cmd]')) {
      btn.addEventListener('click', () => vscode.postMessage({ type: 'runCommand', command: btn.dataset.cmd }));
    }
    for (const id of ['sevFilter', 'stdFilter', 'groupFilter']) {
      const el = document.getElementById(id);
      if (el) el.addEventListener('change', applyFilters);
    }
    const searchEl = document.getElementById('searchBox');
    if (searchEl) searchEl.addEventListener('input', applyFilters);

    document.getElementById('refreshBtn').addEventListener('click', () => vscode.postMessage({ type: 'refresh' }));
    document.getElementById('exportJsonBtn').addEventListener('click', () => vscode.postMessage({ type: 'exportJson' }));
    document.getElementById('exportMdBtn').addEventListener('click', () => vscode.postMessage({ type: 'exportMd' }));

    for (const row of allRows) {
      row.addEventListener('click', () => {
        vscode.postMessage({
          type: 'openLocation',
          file: row.dataset.file,
          line: Number(row.dataset.line),
          col: Number(row.dataset.col),
          endLine: Number(row.dataset.endLine),
          endCol: Number(row.dataset.endCol)
        });
      });
      const fb = row.querySelector('.fix-btn');
      if (fb) {
        fb.addEventListener('click', ev => {
          ev.stopPropagation();
          vscode.postMessage({
            type: 'applyFix',
            file: row.dataset.file,
            line: Number(row.dataset.line),
            col: Number(row.dataset.col),
            endLine: Number(row.dataset.endLine),
            endCol: Number(row.dataset.endCol),
            replacement: row.dataset.fix
          });
        });
      }
    }
  </script>
</body>
</html>`;
}

module.exports = { renderAuditDashboardHtml };
