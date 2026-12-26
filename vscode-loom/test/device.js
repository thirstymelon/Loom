'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { discoverSerialPorts, validatePortPath, buildSerialCommand } = require('../device');

const devDirectory = fs.mkdtempSync(path.join(os.tmpdir(), 'loom-ports-'));
try {
  for (const name of ['cu.usbmodem101', 'cu.usbserial-A1', 'tty.usbmodem102', 'tty.Bluetooth-Incoming-Port', 'ttyACM0', 'ttyUSB1']) {
    fs.writeFileSync(path.join(devDirectory, name), '');
  }
  assert.deepEqual(discoverSerialPorts('darwin', devDirectory), [
    path.join(devDirectory, 'cu.usbmodem101'),
    path.join(devDirectory, 'cu.usbserial-A1'),
    path.join(devDirectory, 'tty.usbmodem102')
  ]);
  assert.deepEqual(discoverSerialPorts('linux', devDirectory), [
    path.join(devDirectory, 'ttyACM0'),
    path.join(devDirectory, 'ttyUSB1')
  ]);
  assert.deepEqual(discoverSerialPorts('win32', devDirectory), []);
  assert.throws(() => discoverSerialPorts('darwin', path.join(devDirectory, 'missing')));
  assert.equal(validatePortPath('/dev/cu.usbmodem101'), '/dev/cu.usbmodem101');
  assert.equal(validatePortPath('relative-port'), '');
  assert.equal(validatePortPath('/dev/../tmp/port'), '');
  assert.equal(validatePortPath('/dev/port\nloom build'), '');
  assert.equal(buildSerialCommand('/opt/Loom Tools/loom', 'monitor', { port: "/dev/serial'safe", baud: 230400 }),
    "'/opt/Loom Tools/loom' 'monitor' '--port' '/dev/serial'\\''safe' '--baud' '230400'");
  assert.equal(buildSerialCommand('loom', 'flash', { monitor: true }),
    "'loom' 'flash' '--monitor'");
} finally {
  fs.rmSync(devDirectory, { recursive: true, force: true });
}
console.log('Loom device workflow tests passed');
