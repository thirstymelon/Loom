const assert = require('node:assert/strict');
const { makeSafetyReport, scanSource } = require('../safety-analysis');

const file = '/tmp/flight-control.loom';
const source = [
  'Block Compute Implements',
  '  Result = Current + Delta',
  '  If Denom == 0',
  '    Result = 1 / Denom',
  '  End If',
  '  Deref(Ptr) = Result',
  '  Allocate(Buffer)',
  '  Spawn(Worker)',
  '  Loop while Running',
  '    Unsafe',
  '      Trust("reviewed-by-team")',
  '    End Unsafe',
  '  End Loop',
  'End Compute'
].join('\n');
const findings = scanSource(file, source);
assert.ok(findings.some(item => item.category === 'arithmetic' && item.range.start.line === 1));
assert.ok(findings.some(item => item.category === 'division-shifts' && item.range.start.line === 3));
assert.ok(findings.some(item => item.category === 'memory' && item.range.start.line === 5));
assert.ok(findings.some(item => item.category === 'ownership' && item.range.start.line === 6));
assert.ok(findings.some(item => item.category === 'concurrency' && item.range.start.line === 7));
assert.ok(findings.some(item => item.category === 'execution' && item.range.start.line === 8));
assert.ok(findings.some(item => item.category === 'trust' && item.status === 'review-required' && item.range.start.line === 9));
assert.ok(findings.every(item => item.status === 'possible' || item.status === 'review-required'));
const report = makeSafetyReport([{ file, text: source }]);
assert.equal(report.complete, true);
assert.equal(report.assurance, 'heuristic-review-cues');
assert.equal(report.categories.find(item => item.id === 'arithmetic').count, 1);
assert.equal(report.evidenceMappings.length, 4);
assert.ok(report.evidenceMappings.every(item => /not a compliance determination/.test(item.status)));
assert.match(report.limitations.join(' '), /category was formally proven safe/);
assert.equal(makeSafetyReport([], [{ file, message: 'unreadable' }]).complete, false);
console.log('Loom safety analysis tests passed');
