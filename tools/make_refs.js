// Rigenera i suoni demo del Telaio e i valori di riferimento dei test, facendo girare
// il codice dell'app web originale (non incluso nel repository).
// Uso: node tools/make_refs.js <cartella con weaver/dsp.js e weaver/samples.js>
'use strict';
const fs = require('fs');
const path = require('path');
const src = process.argv[2];
if (!src) { console.error('manca la cartella dell originale'); process.exit(1); }
global.window = global;
eval(fs.readFileSync(path.join(src, 'weaver/samples.js'), 'utf8'));
eval(fs.readFileSync(path.join(src, 'weaver/dsp.js'), 'utf8'));
const rate = 44100;

for (const id of ['tube', 'forest', 'bells', 'keys']) {
  const data = global.makeDemo(id, rate);
  const out = Buffer.alloc(44 + data.length * 2);
  out.write('RIFF', 0); out.writeUInt32LE(36 + data.length * 2, 4); out.write('WAVEfmt ', 8);
  out.writeUInt32LE(16, 16); out.writeUInt16LE(1, 20); out.writeUInt16LE(1, 22);
  out.writeUInt32LE(rate, 24); out.writeUInt32LE(rate * 2, 28); out.writeUInt16LE(2, 32); out.writeUInt16LE(16, 34);
  out.write('data', 36); out.writeUInt32LE(data.length * 2, 40);
  data.forEach((v, i) => out.writeInt16LE(Math.round(Math.max(-1, Math.min(1, v)) * 32767), 44 + 2 * i));
  fs.writeFileSync(path.join(__dirname, '..', 'resources', 'weave', id + '.wav'), out);
}

// stesso ingresso di prova di tests/dsp_test.cpp
const input = new Float32Array(2 * rate);
let s = 12345;
for (let i = 0; i < input.length; ++i) {
  s = (Math.imul(s, 1103515245) + 12345) >>> 0;
  const k = i % 11025;
  input[i] = (((s >>> 16) & 0x7fff) / 32768 - 0.5) * (k < 6000 ? 1 - k / 6000 : 0);
}
const cases = [
  ['texture', 18, .42, 96, .54, .36, 0],
  ['texture', 3000000000, .9, 120, 1, 1, 2],
  ['texture', 7, .14, 96, 0, 0, 1],
  ['rhythm', 18, .42, 96, .54, .36, 0],
  ['rhythm', 123456789, .8, 173, .3, .7, 3],
  ['rhythm', 5, .6, 60, 1, 0, 1],
];
let h = '// Generato da tools/make_refs.js: valori dell\'algoritmo originale. Non modificare a mano.\n#pragma once\n\n';
h += 'struct WeaveRef { bool rhythm; unsigned seed; double amount, bpm, drift, space; int cycle; size_t length; float v[2][64]; };\n\n';
h += 'static const WeaveRef weaveRefs[] = {\n';
for (const [mode, seed, amount, bpm, drift, space, cycle] of cases) {
  const [l, r] = global.weave(input, rate, { mode, amount, seed, bpm, drift, space, cycle });
  const pick = ch => Array.from({ length: 64 }, (_, i) => ch[Math.floor((i + 0.37) * ch.length / 64)].toPrecision(8) + 'f').join(',');
  h += `  { ${mode === 'rhythm'}, ${seed}u, ${amount}, ${bpm}, ${drift}, ${space}, ${cycle}, ${l.length}, {{${pick(l)}}, {${pick(r)}}} },\n`;
}
h += '};\n';
fs.writeFileSync(path.join(__dirname, '..', 'tests', 'weave_ref.h'), h.replace(/\b0f,/g, '0.0f,').replace(/\b0f}/g, '0.0f}'));
console.log('fatto');
