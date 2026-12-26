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
  const rows = (report.findings || []).slice(0, 300).map(f => {
    const line = (f.range?.start?.line ?? 0) + 1;
    const col = (f.range?.start?.character ?? 0) + 1;
    const sev = f.severity || 'info';
    const stds = (f.standards || []).join(', ');
    return `<tr class="finding-row" data-sev="${escapeHtml(sev)}" data-cat="${escapeHtml(f.category)}" data-std="${escapeHtml(stds)}" data-file="${escapeHtml(f.file)}" data-line="${line}" data-col="${col}">
      <td><span class="badge badge-${escapeHtml(sev)}">${escapeHtml(sev.toUpperCase())}</span></td>
      <td><code>${escapeHtml(f.ruleId || f.category)}</code></td>
      <td class="loc">${escapeHtml(f.file.split('/').pop())}:${line}:${col}</td>
      <td>${escapeHtml(f.title || f.message)}</td>
      <td class="stds">${escapeHtml(stds)}</td>
    </tr>`;
  }).join('\n');

  const stdOptions = (report.evidenceMappings || []).map(m =>
    `<option value="${escapeHtml(m.standard)}">${escapeHtml(m.standard)} (${escapeHtml(m.domain)})</option>`
  ).join('');

  return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline';">
<title>Loom Safety Audit Dashboard</title>
<style>
  body { font-family: -apple-system, BlinkMacSystemFont, sans-serif; color: var(--vscode-foreground); background: var(--vscode-editor-background); padding: 16px; }
  h1 { font-size: 18px; margin: 0 0 12px; }
  .cards { display: grid; grid-template-columns: repeat(4, 1fr); gap: 10px; margin-bottom: 14px; }
  .card { background: var(--vscode-sideBar-background); border: 1px solid var(--vscode-panel-border); border-radius: 6px; padding: 10px 12px; }
  .card .num { font-size: 22px; font-weight: 700; }
  .toolbar { display: flex; gap: 8px; align-items: center; margin-bottom: 12px; flex-wrap: wrap; }
  select, button { background: var(--vscode-button-secondaryBackground); color: var(--vscode-button-secondaryForeground); border: 1px solid var(--vscode-panel-border); border-radius: 4px; padding: 4px 8px; cursor: pointer; }
  button.primary { background: var(--vscode-button-background); color: var(--vscode-button-foreground); }
  table { width: 100%; border-collapse: collapse; font-size: 12px; }
  th, td { text-align: left; padding: 6px 8px; border-bottom: 1px solid var(--vscode-panel-border); }
  tr.finding-row { cursor: pointer; }
  tr.finding-row:hover { background: var(--vscode-list-hoverBackground); }
  .badge { padding: 2px 6px; border-radius: 3px; font-size: 10px; font-weight: 700; }
  .badge-error { background: #b91c1c; color: #fff; }
  .badge-warning { background: #b45309; color: #fff; }
  .badge-info { background: #1d4ed8; color: #fff; }
  .loc { font-family: monospace; white-space: nowrap; }
  .stds { font-size: 11px; opacity: 0.85; }
</style>
</head>
<body>
  <h1>Loom Safety &amp; Pre-Compile Audit Dashboard</h1>
  <div class="cards">
    <div class="card"><div>Errors (Loom 2.0)</div><div class="num">${errs}</div></div>
    <div class="card"><div>Warnings / Trust</div><div class="num">${warns}</div></div>
    <div class="card"><div>Safety Review Cues</div><div class="num">${infos}</div></div>
    <div class="card"><div>Files Scanned</div><div class="num">${report.sourceCount}</div></div>
  </div>
  <div class="toolbar">
    <select id="sevFilter">
      <option value="">All Severities</option>
      <option value="error">Errors</option>
      <option value="warning">Warnings</option>
      <option value="info">Info</option>
    </select>
    <select id="stdFilter">
      <option value="">All Standards</option>
      ${stdOptions}
    </select>
    <button class="primary" id="refreshBtn">Refresh Audit</button>
    <button id="exportJsonBtn">Export JSON</button>
    <button id="exportMdBtn">Export Markdown</button>
  </div>
  <table>
    <thead><tr><th>Severity</th><th>Rule / Category</th><th>Location</th><th>Finding</th><th>Standards</th></tr></thead>
    <tbody id="tbody">${rows || '<tr><td colspan="5">No findings detected.</td></tr>'}</tbody>
  </table>
  <script>
    const vscode = acquireVsCodeApi();
    function applyFilters() {
      const sev = document.getElementById('sevFilter').value;
      const std = document.getElementById('stdFilter').value;
      for (const row of document.querySelectorAll('.finding-row')) {
        const okSev = !sev || row.dataset.sev === sev;
        const okStd = !std || row.dataset.std.includes(std);
        row.style.display = (okSev && okStd) ? '' : 'none';
      }
    }
    document.getElementById('sevFilter').addEventListener('change', applyFilters);
    document.getElementById('stdFilter').addEventListener('change', applyFilters);
    document.getElementById('refreshBtn').addEventListener('click', () => vscode.postMessage({ type: 'refresh' }));
    document.getElementById('exportJsonBtn').addEventListener('click', () => vscode.postMessage({ type: 'exportJson' }));
    document.getElementById('exportMdBtn').addEventListener('click', () => vscode.postMessage({ type: 'exportMd' }));
    for (const row of document.querySelectorAll('.finding-row')) {
      row.addEventListener('click', () => {
        vscode.postMessage({
          type: 'openLocation',
          file: row.dataset.file,
          line: Number(row.dataset.line),
          col: Number(row.dataset.col)
        });
      });
    }
  </script>
</body>
</html>`;
}

module.exports = { renderAuditDashboardHtml };
