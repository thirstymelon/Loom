'use strict';

const fs = require('node:fs');
const path = require('node:path');

function discoverSerialPorts(platform = process.platform, devDirectory = '/dev') {
  if (platform !== 'darwin' && platform !== 'linux') return [];
  const names = fs.readdirSync(devDirectory);
  const pattern = platform === 'darwin'
    ? /^(?:cu\.(?:usbmodem|usbserial)|tty\.usbmodem)/
    : /^tty(?:ACM|USB)\d+$/;
  return names.filter(name => pattern.test(name)).sort().map(name => path.join(devDirectory, name));
}

function validatePortPath(value) {
  const port = String(value || '').trim();
  return port.length > 0 && !/[\0\r\n]/.test(port) && path.posix.isAbsolute(port) && !port.split('/').includes('..')
    ? port
    : '';
}

function quotePosix(value) {
  return `'${String(value).replace(/'/g, "'\\''")}'`;
}

function buildSerialCommand(executable, subcommand, options = {}) {
  const args = [executable, subcommand];
  if (options.monitor) args.push('--monitor');
  if (options.port) args.push('--port', options.port);
  if (options.baud) args.push('--baud', String(options.baud));
  return args.map(quotePosix).join(' ');
}

module.exports = { discoverSerialPorts, validatePortPath, quotePosix, buildSerialCommand };
