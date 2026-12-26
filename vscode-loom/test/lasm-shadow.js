'use strict';

const assert = require('node:assert/strict');
const { shadowInlineLasm } = require('../lasm-shadow');

const source = [
  'Module Boot',
  '',
  'LASM Block _start',
  'Architecture ARM64',
  'Section ".text.boot"',
  'Align 4096',
  'Registers',
  '    SP as Stack : Pinned Pointer',
  'Implements',
  '    Stack = 0x40200000',
  '    Raw "b Main"',
  'End _start',
  ''
].join('\n');
const shadow = shadowInlineLasm(source);
assert.match(shadow, /^Extern Block _start$/m);
assert.match(shadow, /^End _start$/m);
assert.doesNotMatch(shadow, /^LASM Block/m);
assert.doesNotMatch(shadow, /^Architecture ARM64$/m);
assert.doesNotMatch(shadow, /^Raw /m);
assert.equal(shadow.split(/\r?\n/).length, source.split(/\r?\n/).length, 'shadow declarations preserve source line numbering');

const signature = shadowInlineLasm([
  'Module Serial',
  'LASM Block Put_Character Export',
  'Architecture ARM64',
  'Takes',
  '    Value : Unsigned_8',
  'Produces',
  '    Boolean',
  'Registers',
  '    X0 as Value : Unsigned_8',
  'Implements',
  '    Raw "ret"',
  'End Put_Character',
  ''
].join('\n'));
assert.match(signature, /^Extern Block Put_Character$/m);
assert.match(signature, /^Takes$/m);
assert.match(signature, /^    Value : Unsigned_8$/m);
assert.match(signature, /^Produces$/m);
assert.match(signature, /^    Boolean$/m);
assert.doesNotMatch(signature, /^Registers$/m);
assert.doesNotMatch(signature, /^Raw/m);

console.log('Loom inline LASM shadow tests passed');
