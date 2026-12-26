'use strict';

const fs = require('node:fs/promises');
const path = require('node:path');

const TEMPLATE_TOKEN = '__PROJECT_NAME__';

function isValidProjectName(name) {
  return typeof name === 'string' && /^[A-Za-z0-9_-]+$/.test(name) && name !== '.' && name !== '..';
}

function newProjectArgs(target, name) {
  if (!isValidProjectName(name)) throw new Error('Project names may contain only letters, digits, hyphens, and underscores.');
  if (target === 'native') return ['new', name];
  if (target === 'rp2040') return ['new', '--rp2040', name];
  if (target === 'esp32') return ['new', '--esp32', name];
  if (target === 'uno') return ['new', '--uno', name];
  throw new Error(`Unsupported Loom project target: ${target}`);
}

async function copyQemuTemplate(templateDirectory, destination, name) {
  if (!isValidProjectName(name)) throw new Error('Project names may contain only letters, digits, hyphens, and underscores.');
  await fs.mkdir(destination);
  try {
    await fs.cp(templateDirectory, destination, { recursive: true });
    const replaceToken = async directory => {
      for (const entry of await fs.readdir(directory, { withFileTypes: true })) {
        const file = path.join(directory, entry.name);
        if (entry.isDirectory()) await replaceToken(file);
        else {
          const contents = await fs.readFile(file, 'utf8');
          await fs.writeFile(file, contents.replaceAll(TEMPLATE_TOKEN, name), 'utf8');
        }
      }
    };
    await replaceToken(destination);
  } catch (error) {
    await fs.rm(destination, { recursive: true, force: true });
    throw error;
  }
}

module.exports = { isValidProjectName, newProjectArgs, copyQemuTemplate };
