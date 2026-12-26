'use strict';

const CATEGORIES = [
  { id: 'arithmetic', label: 'Integer overflow and underflow' },
  { id: 'division-shifts', label: 'Division and shifts' },
  { id: 'memory', label: 'Memory, bounds, and initialization' },
  { id: 'ownership', label: 'Ownership and resources' },
  { id: 'concurrency', label: 'Concurrency' },
  { id: 'execution', label: 'Execution and resource bounds' },
  { id: 'trust', label: 'Unsafe and trusted boundaries' },
  { id: 'syntax-v2', label: 'Loom 2.0 syntax & migration' }
];

const EVIDENCE_MAPPINGS = [
  { domain: 'Automotive', standard: 'ISO 26262', categories: ['arithmetic', 'division-shifts', 'memory', 'ownership', 'concurrency', 'execution', 'trust', 'syntax-v2'] },
  { domain: 'Aerospace', standard: 'DO-178C / DO-333', categories: ['arithmetic', 'division-shifts', 'memory', 'execution', 'trust', 'syntax-v2'] },
  { domain: 'Medical devices', standard: 'IEC 62304', categories: ['arithmetic', 'memory', 'ownership', 'concurrency', 'trust', 'syntax-v2'] },
  { domain: 'Industrial control', standard: 'IEC 61508', categories: ['arithmetic', 'division-shifts', 'memory', 'ownership', 'concurrency', 'execution', 'trust', 'syntax-v2'] }
];

const RULES = [
  { category: 'arithmetic', pattern: /(?:\+=|-=|\*=|(?<![<>=!])\+(?![+=])|(?<![-=])-(?![-=])|(?<![<>=!])\*(?![*=]))/g, title: 'Arithmetic may overflow or underflow', why: 'This arithmetic operation needs range information or a checked operation to establish that the result fits its integer type.' },
  { category: 'division-shifts', pattern: /(?:\/|%|\b(?:LSL|LSR)\b)/gi, title: 'Division or shift needs operand validation', why: 'Check that a divisor is nonzero and that a shift amount is within the operand width.' },
  { category: 'memory', pattern: /\b(?:Deref|Address|Allocate|Resize|Release)\s*\(|\[[^\]]+\]/g, title: 'Memory access or lifetime needs review', why: 'The report cannot establish pointer validity, initialization, lifetime, or index bounds from this syntax alone.' },
  { category: 'ownership', pattern: /\b(?:Allocate|Resize|Release|Move|Borrow|Drop)\b/gi, title: 'Resource ownership needs review', why: 'Check ownership transfer, cleanup on every exit path, and whether borrowed values outlive their owner.' },
  { category: 'concurrency', pattern: /\b(?:Spawn|Join|Cancel|Mutex|Atomic|Lock|Channel)\b/gi, title: 'Concurrent behavior needs review', why: 'The report does not prove synchronization, race freedom, deadlock freedom, or task completion.' },
  { category: 'execution', pattern: /^\s*Loop\b|\b(?:Allocate|Resize)\s*\(/gi, title: 'Execution or resource bounds are not established', why: 'A loop or dynamic resource operation needs explicit bounds or a verified termination/resource argument.' },
  { category: 'trust', pattern: /(?:^\s*Unsafe\b|\bTrust\s*\(|^\s*Asm\b)/gi, title: 'Explicit trust boundary found', why: 'Review and name the trusted assumption; code inside this boundary is not proven by this report.' }
];

// Loom 2.0.0 pre-compilation bug rules with one-click Quick Fix metadata
const LOOM_V2_RULES = [
  { ruleId: 'LOOM2001', severity: 'error', category: 'syntax-v2', pattern: /(?<![&|=])&(?![&=])/g, title: "Bitwise symbol '&' is removed", why: "Use uppercase keyword 'AND' for bitwise AND in Loom 2.0.0.", fixText: 'AND' },
  { ruleId: 'LOOM2002', severity: 'error', category: 'syntax-v2', pattern: /(?<![|=])\|(?![|=])/g, title: "Bitwise symbol '|' is removed", why: "Use uppercase keyword 'OR' for bitwise OR in Loom 2.0.0.", fixText: 'OR' },
  { ruleId: 'LOOM2003', severity: 'error', category: 'syntax-v2', pattern: /(?<!\^)\^(?!=)/g, title: "Bitwise symbol '^' is removed", why: "Use uppercase keyword 'XOR' for bitwise XOR in Loom 2.0.0.", fixText: 'XOR' },
  { ruleId: 'LOOM2004', severity: 'error', category: 'syntax-v2', pattern: /~(?=\s*[\w(])/g, title: "Bitwise symbol '~' is removed", why: "Use uppercase keyword 'NOT' for bitwise NOT in Loom 2.0.0.", fixText: 'NOT ' },
  { ruleId: 'LOOM2005', severity: 'error', category: 'syntax-v2', pattern: /\b(And|Or|Not)\b/g, title: 'Mixed-case logical keyword', why: "Logical keywords must be lowercase ('and', 'or', 'not'); bitwise keywords must be uppercase ('AND', 'OR', 'NOT', 'XOR').", fixFn: m => m.toLowerCase() },
  { ruleId: 'LOOM2006', severity: 'error', category: 'syntax-v2', pattern: /\bAs\b/g, title: "Keyword 'As' has been renamed to 'as'", why: "Use lowercase 'as' for casts and module import aliases.", fixText: 'as' },
  { ruleId: 'LOOM2007', severity: 'error', category: 'syntax-v2', pattern: /^\s*Use(?:\s+Import)?\b/g, title: "'Use' has been removed", why: "Use 'Import <Module>' (qualified) or 'Import <Module> as <Alias>'.", fixFn: m => m.replace(/Use(?:\s+Import)?/, 'Import') },
  { ruleId: 'LOOM2008', severity: 'error', category: 'syntax-v2', pattern: /\bBlock\s+(Pow)\b/g, title: "Reserved keyword 'Pow' used as Block name", why: "Rename 'Block Pow' to 'Block Power' to avoid colliding with the Pow keyword.", fixText: 'Block Power' },
  { ruleId: 'LOOM2009', severity: 'error', category: 'syntax-v2', pattern: /;/g, title: 'Semicolons are not part of Loom syntax', why: 'Put each statement on its own line without semicolons.', fixText: '' }
];

function standardsForCategory(category) {
  return EVIDENCE_MAPPINGS.filter(m => m.categories.includes(category)).map(m => m.standard);
}

function maskStringsAndComments(line) {
  let masked = '';
  let quote = '';
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
    if (!quote && ch === '#') return masked + ' '.repeat(line.length - i);
    if (quote) {
      masked += ' ';
      if (ch === '\\') { if (i + 1 < line.length) { masked += ' '; i++; } }
      else if (ch === quote) quote = '';
      continue;
    }
    if (ch === '"' || ch === "'") { quote = ch; masked += ' '; }
    else masked += ch;
  }
  return masked;
}

function scanSource(file, text) {
  const findings = [];
  const lines = String(text).split(/\r?\n/);
  for (let line = 0; line < lines.length; line++) {
    const raw = lines[line];
    const content = maskStringsAndComments(raw);
    for (const rule of RULES) {
      // Skip bounded loops (Loop While / Loop Until) for execution-bounds cues
      if (rule.category === 'execution' && /^\s*Loop\s+(?:While|Until)\b/i.test(content)) {
        continue;
      }
      rule.pattern.lastIndex = 0;
      let match;
      while ((match = rule.pattern.exec(content))) {
        const start = match.index;
        const end = start + Math.max(1, match[0].length);
        // Skip arithmetic operators intentionally wrapped in Wrapping(...) or Saturating(...)
        if (rule.category === 'arithmetic') {
          const before = content.slice(0, start);
          if (/\b(?:Wrapping|Saturating)\s*\([^)]*$/i.test(before)) {
            continue;
          }
        }
        findings.push({
          id: `${file}:${line}:${start}:${rule.category}:${match[0]}`,
          category: rule.category,
          status: rule.category === 'trust' ? 'review-required' : 'possible',
          severity: rule.category === 'trust' ? 'warning' : 'info',
          standards: standardsForCategory(rule.category),
          title: rule.title,
          message: rule.why,
          file,
          range: { start: { line, character: start }, end: { line, character: end } },
          excerpt: raw.trim()
        });
        if (findings.length >= 20000) return findings;
        if (match[0].length === 0) rule.pattern.lastIndex++;
      }
    }
  }
  return findings;
}

function scanDiagnostics(file, text) {
  const items = [];
  const lines = String(text).split(/\r?\n/);
  let inLasm = false;
  for (let line = 0; line < lines.length; line++) {
    const raw = lines[line];
    if (/^\s*LASM\b.*\{/.test(raw)) {
      if (!raw.includes('}')) inLasm = true;
      continue;
    }
    if (inLasm) {
      if (raw.includes('}')) inLasm = false;
      continue;
    }
    const content = maskStringsAndComments(raw);
    for (const rule of LOOM_V2_RULES) {
      rule.pattern.lastIndex = 0;
      let match;
      while ((match = rule.pattern.exec(content))) {
        const start = match.index;
        const end = start + Math.max(1, match[0].length);
        const replacement = rule.fixFn ? rule.fixFn(match[0]) : rule.fixText;
        items.push({
          id: `${file}:${line}:${start}:${rule.ruleId}`,
          ruleId: rule.ruleId,
          category: rule.category,
          severity: rule.severity,
          status: 'confirmed-syntax',
          standards: standardsForCategory(rule.category),
          title: rule.title,
          message: `${rule.title}: ${rule.why}`,
          file,
          range: { start: { line, character: start }, end: { line, character: end } },
          excerpt: raw.trim(),
          fix: { title: `Replace with '${replacement || '(remove)'}'`, replacement }
        });
        if (match[0].length === 0) rule.pattern.lastIndex++;
      }
    }
  }
  return items;
}

function makeSafetyReport(sources, scanErrors = []) {
  const safetyFindings = sources.flatMap(source => scanSource(source.file, source.text));
  const syntaxFindings = sources.flatMap(source => scanDiagnostics(source.file, source.text));
  const findings = [...syntaxFindings, ...safetyFindings];
  const counts = Object.fromEntries(CATEGORIES.map(category => [category.id, findings.filter(f => f.category === category.id).length]));
  const severityCounts = {
    error: findings.filter(f => f.severity === 'error').length,
    warning: findings.filter(f => f.severity === 'warning').length,
    info: findings.filter(f => f.severity === 'info').length
  };
  return {
    schemaVersion: 1,
    analyzer: 'loom-workspace-safety-review',
    assurance: 'heuristic-review-cues',
    generatedAt: new Date().toISOString(),
    complete: scanErrors.length === 0,
    limitations: [
      'Syntax findings (LOOM2001–LOOM2009) are confirmed Loom 2.0.0 migration or compiler rules.',
      'An empty category does not mean that category was formally proven safe.',
      'This report is not a substitute for formal verification (with Formal_Verification + Z3), testing, or system safety assessment.'
    ],
    severityCounts,
    categories: CATEGORIES.map(category => ({ ...category, count: counts[category.id] })),
    evidenceMappings: EVIDENCE_MAPPINGS.map(mapping => ({ ...mapping, status: 'candidate evidence mapping; not a compliance determination' })),
    sourceCount: sources.length,
    scanErrors,
    findings
  };
}

function toMarkdownReport(report) {
  const lines = [
    '# Loom Safety & Pre-Compile Audit Report',
    '',
    `- **Generated:** ${report.generatedAt}`,
    `- **Sources Scanned:** ${report.sourceCount}`,
    `- **Errors:** ${report.severityCounts?.error ?? 0} | **Warnings:** ${report.severityCounts?.warning ?? 0} | **Info:** ${report.severityCounts?.info ?? 0}`,
    '',
    '## Category Summary',
    '| Category | Count |',
    '| --- | ---: |'
  ];
  for (const c of report.categories || []) {
    lines.push(`| ${c.label} | ${c.count} |`);
  }
  lines.push('', '## Findings (first 200)', '| Severity | Rule / Category | Location | Message |', '| --- | --- | --- | --- |');
  for (const f of (report.findings || []).slice(0, 200)) {
    const loc = `${f.file}:${(f.range?.start?.line ?? 0) + 1}:${(f.range?.start?.character ?? 0) + 1}`;
    const tag = f.ruleId || f.category;
    const msg = String(f.message || f.title).replace(/\|/g, '\\|');
    lines.push(`| ${f.severity || 'info'} | \`${tag}\` | \`${loc}\` | ${msg} |`);
  }
  return lines.join('\n') + '\n';
}

module.exports = { CATEGORIES, EVIDENCE_MAPPINGS, LOOM_V2_RULES, scanSource, scanDiagnostics, makeSafetyReport, toMarkdownReport };
