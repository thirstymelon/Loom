'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const { copyQemuTemplate, isValidProjectName, newProjectArgs } = require('../project');

(async () => {
  assert.equal(isValidProjectName('Hello_42'), true);
  assert.equal(isValidProjectName('../bad'), false);
  assert.deepEqual(newProjectArgs('native', 'app'), ['new', 'app']);
  assert.deepEqual(newProjectArgs('rp2040', 'board'), ['new', '--rp2040', 'board']);
  assert.deepEqual(newProjectArgs('esp32', 'network-node'), ['new', '--esp32', 'network-node']);
  assert.throws(() => newProjectArgs('unknown', 'app'), /Unsupported/);

  const root = await fs.mkdtemp(path.join(os.tmpdir(), 'loom-project-template-'));
  try {
    const destination = path.join(root, 'hello_qemu');
    await copyQemuTemplate(path.resolve(__dirname, '../templates/qemu'), destination, 'hello_qemu');
    const config = await fs.readFile(path.join(destination, 'config.toml'), 'utf8');
    const makefile = await fs.readFile(path.join(destination, 'Makefile'), 'utf8');
    const main = await fs.readFile(path.join(destination, 'src/main.loom'), 'utf8');
    assert.match(config, /name = "hello_qemu"/);
    assert.match(makefile, /PROJECT := hello_qemu/);
    assert.match(makefile, /\$\(LOOM_OBJECTS\): \$\(LOOM_STAMP\)/);
    assert.match(main, /Loom-OS ARM64 Booted/);
    assert.ok(await fs.stat(path.join(destination, 'src/low-level/linker.ld')));
    await assert.rejects(copyQemuTemplate(path.resolve(__dirname, '../templates/qemu'), destination, 'second'), { code: 'EEXIST' });
  } finally {
    await fs.rm(root, { recursive: true, force: true });
  }
  console.log('Loom project wizard tests passed');
})().catch(error => { console.error(error); process.exitCode = 1; });
