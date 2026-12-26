'use strict';

function shadowInlineLasm(text) {
  const lines = text.split(/\r?\n/);
  const result = [...lines];
  for (let index = 0; index < lines.length; index++) {
    const trimmedLine = lines[index].replace(/#.*/, '').trim();
    if (/^LASM\s*\{/i.test(trimmedLine)) {
      let depth = (trimmedLine.match(/\{/g) || []).length - (trimmedLine.match(/\}/g) || []).length;
      result[index] = '';
      while (depth > 0 && index + 1 < lines.length) {
        index++;
        const sub = lines[index].replace(/#.*/, '');
        depth += (sub.match(/\{/g) || []).length - (sub.match(/\}/g) || []).length;
        result[index] = '';
      }
      continue;
    }
    const header = /^(\s*)LASM\s+Block\s+([A-Za-z_][A-Za-z0-9_]*)(?:\s+.*)?$/i.exec(trimmedLine);
    if (!header) continue;

    const indent = /^\s*/.exec(lines[index])[0];
    const blockName = header[2];
    result[index] = `${indent}Extern Block ${blockName}`;
    let section = '';
    let expectsProducedType = false;
    for (index++; index < lines.length; index++) {
      const source = lines[index];
      const stripped = source.replace(/#.*/, '').trim();
      if (stripped === 'End' || stripped.toLowerCase() === `end ${blockName}`.toLowerCase()) {
        result[index] = source;
        break;
      }

      if (/^(?:Architecture|ABI|Naked|Export|Section|Align|No_Spill|Max_Instructions|Constant_Time|Preserve|Register|Registers|Declares|Implements)\b/i.test(stripped)) {
        section = '';
        expectsProducedType = false;
        result[index] = '';
      } else if (/^Takes$/i.test(stripped)) {
        section = 'takes';
        expectsProducedType = false;
        result[index] = source;
      } else if (/^Produces(?:\s+.+)?$/i.test(stripped)) {
        result[index] = source;
        expectsProducedType = /^Produces$/i.test(stripped);
        section = expectsProducedType ? 'produces' : '';
      } else if (section === 'takes') {
        result[index] = source;
      } else if (section === 'produces' && stripped) {
        result[index] = source;
        section = '';
        expectsProducedType = false;
      } else {
        result[index] = '';
      }
    }
  }
  return result.join(text.includes('\r\n') ? '\r\n' : '\n');
}

module.exports = { shadowInlineLasm };
