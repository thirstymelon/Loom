'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const loom = require('../language');

for (const keyword of ['Unsafe', 'Lock', 'Interrupt', 'Generic', 'Inherits', 'Ref', 'Mut', 'Drop', 'Operator', 'Wrapping', 'and', 'or', 'not', 'AND', 'OR', 'NOT', 'XOR']) {
  assert.ok(loom.KEYWORDS.has(keyword), `missing Loom keyword: ${keyword}`);
}
for (const alias of ['unsafe', 'lock', 'generic', 'inherits', 'wrapping', 'if', 'as', 'And', 'Or', 'Not']) {
  assert.ok(!loom.KEYWORDS.has(alias), `non-canonical Loom keyword must not be highlighted: ${alias}`);
}
for (const type of ['Atomic', 'Channel', 'Future', 'Smart_Pointer', 'Block_Pointer', 'NoType']) {
  assert.ok(loom.BUILTIN_TYPES.has(type), `missing Loom type: ${type}`);
}
for (const name of ['Print', 'Read_File', 'Vol_Read_32']) {
  assert.ok(loom.BUILTIN_FUNCTIONS.has(name), `missing built-in function completion: ${name}`);
}
for (const moduleName of ['ESP32', 'GPIO', 'Wifi', 'Ble', 'Ota', 'Net_Esp32', 'Rmt']) {
  assert.ok(loom.BUILTIN_MODULES.has(moduleName), `missing SDK module completion: ${moduleName}`);
}
for (const keyword of ['LASM', 'Module', 'Load_Acquire', 'Store_Release', 'Atomic_Add', 'Vector_Table', 'Raw', 'Tail_Call', 'RISCV64']) {
  assert.ok(loom.LASM_KEYWORDS.has(keyword), `missing LASM keyword: ${keyword}`);
}
for (const type of ['Float_32x4', 'Unsigned_8x16', 'Signed_32x4']) {
  assert.ok(loom.LASM_TYPES.has(type), `missing LASM type: ${type}`);
}
for (const register of ['X30', 'WZR', 'R15', 'A0', 'XMM15', 'ZMM15']) {
  assert.ok(loom.LASM_REGISTERS.has(register), `missing LASM register completion: ${register}`);
}

const extensionPath = path.resolve(__dirname, '..');
const loomGrammar = JSON.parse(fs.readFileSync(path.join(extensionPath, 'syntaxes/loom.tmLanguage.json'), 'utf8'));
const lasmGrammar = JSON.parse(fs.readFileSync(path.join(extensionPath, 'syntaxes/lasm.tmLanguage.json'), 'utf8'));
const loomGrammarText = JSON.stringify(loomGrammar);
const lasmGrammarText = JSON.stringify(lasmGrammar);
for (const token of ['Unsafe', 'Inherits', 'Generic', 'Atomic', 'Channel', 'Future', 'Smt_Pointer', 'ESP32', 'Net_Esp32']) {
  assert.ok(loomGrammarText.includes(token), `Loom grammar does not cover ${token}`);
}
for (const token of ['LASM', 'Module', 'Load_Acquire', 'Store_Release', 'Vector_Table', 'YMM', 'ZMM', 'RISCV64', 'MMIO']) {
  assert.ok(lasmGrammarText.includes(token), `LASM grammar does not cover ${token}`);
}

const loomConfig = JSON.parse(fs.readFileSync(path.join(extensionPath, 'language-configuration.json'), 'utf8'));
const lasmConfig = JSON.parse(fs.readFileSync(path.join(extensionPath, 'language-configuration-lasm.json'), 'utf8'));
const loomIndent = new RegExp(loomConfig.indentationRules.increaseIndentPattern);
for (const opening of ['Unsafe', 'Lock', 'Generic Module Core[T]', 'Generic Record Box', 'Tagged Record Child Inherits Parent', 'Pio_Program Demo', 'LASM Block Routine']) {
  assert.ok(loomIndent.test(opening), `Loom indentation does not open ${opening}`);
}
assert.ok(!loomIndent.test('Module ESP32'), 'module declarations must remain at file scope');
const lasmIndent = new RegExp(lasmConfig.indentationRules.increaseIndentPattern);
for (const opening of ['Vector_Table IRQs', 'Bitfield UART', 'Repeat 4', 'Constant Table Align 4']) {
  assert.ok(lasmIndent.test(opening), `LASM indentation does not open ${opening}`);
}

const snippets = JSON.parse(fs.readFileSync(path.join(extensionPath, 'snippets/loom.json'), 'utf8'));
assert.ok(snippets['ESP32 MMIO Access'].body.join('\n').includes('ESP32.Reg_Write'));
assert.ok(snippets['Unsafe Block'].body.includes('End Unsafe'));

console.log('Loom grammar coverage tests passed');
