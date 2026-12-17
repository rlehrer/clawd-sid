#!/usr/bin/env node
// Trip Buddy phrasebook: phrase table + audio image helper.
//
//   node phrases.mjs header <phrases.ts> <out.h>      -> src/trip_phrases.h
//   node phrases.mjs list   <phrases.ts>              -> TSV for the audio script:
//                                                        index  lang  voice  text-to-speak
//   node phrases.mjs chars  <phrases.ts> pron|cjk     -> the characters a subset font needs
//   node phrases.mjs extras <phrases.ts>              -> TSV of the extra clips: xNN  tag  voice  text
//   node phrases.mjs pack   <phrases.ts> <clip dir> <out.bin>
//                                                     -> raw image for the "phrases" partition
//
// Source of truth: jumpround's src/utils/phrases.ts (same ids, English, and the
// ja / yue / zh entries with their `pronunciation`). Only the data literals are
// read (regexes), so the TypeScript never runs.
//
// Image layout (little-endian), checked by trip_phrase_img.h on the board:
//   0  char[4] "TBPH"
//   4  u16 version (1)
//   6  u8  languages (3: ja, yue, zh)    7  u8 format (1 = IMA ADPCM, WAV blocks, mono)
//   8  u16 phrases                       10 u16 block bytes (256)
//   12 u32 sample rate (16000)
//   16 u32 content hash (FNV-1a of ids, langs, voices and spoken text; also in trip_phrases.h)
//   20 u32 image bytes
//   24 u32 extras table offset   28 u16 extras   30 u16 extra entry bytes (16)
//   32 entries, phrase-major (index = phrase * languages + lang), 12 bytes each:
//      u32 offset (from the image start), u32 bytes (whole blocks), u32 samples
//   then the clips, each starting on a 256-byte boundary;
//   then the extras table: per extra char[4] tag, u32 offset, u32 bytes, u32 samples
//   (padded to 256), then the extra clips.
// Extras are clips that aren't phrases (the Clawd alarm's "Good morning!"). They
// are left out of the hash on purpose: adding one must not make the board call
// its phrase audio stale, and an image without them just has zeros at 24..31.

import fs from 'node:fs';
import path from 'node:path';

export const LANGS = [
  // code, chip label, voice for `say`
  { code: 'ja', name: 'Japanese', voice: 'Kyoko' },
  { code: 'yue', name: 'Cantonese', voice: 'Sinji' },
  { code: 'zh', name: 'Mandarin', voice: 'Tingting' },
];
// Clips that are not phrases, found on the board by tag (trip_phrase_img.h).
export const EXTRAS = [
  // tag (4 chars), voice for `say` (English: Samantha, en_US), text
  { tag: 'WAKE', voice: 'Samantha', text: 'Good morning! Time to get up!' },
];
const X_ENTRY = 16;
const SAMPLE_RATE = 16000;
const BLOCK = 256;
const BLOCK_SAMPLES = 505;
const HDR = 32;
const ENTRY = 12;

function strLit(q, s) {
  // The source uses plain '...' / "..." literals; undo the escapes it could contain.
  return s.replace(/\\(['"\\])/g, '$1');
}

export function parse(file) {
  const src = fs.readFileSync(file, 'utf8');
  const phrases = [];
  const arr = src.slice(src.indexOf('export const PHRASES'), src.indexOf('];', src.indexOf('export const PHRASES')));
  const re = /\{\s*id:\s*'([a-z0-9_]+)',\s*en:\s*(['"])((?:\\.|(?!\2).)*)\2\s*\}/g;
  let m;
  while ((m = re.exec(arr))) phrases.push({ id: m[1], en: strLit(m[2], m[3]) });
  if (phrases.length === 0) throw new Error('no PHRASES found in ' + file);

  const tr = {};
  for (const L of LANGS) {
    const start = src.search(new RegExp('^\\s*' + L.code + ':\\s*\\{\\s*$', 'm'));
    if (start < 0) throw new Error('no TRANSLATIONS.' + L.code);
    const end = src.indexOf('\n  },', start);
    const block = src.slice(start, end);
    const lre = /^\s*([a-z0-9_]+):\s*\{\s*text:\s*(['"])((?:\\.|(?!\2).)*)\2,\s*pronunciation:\s*(['"])((?:\\.|(?!\4).)*)\4\s*\}/gm;
    const t = {};
    while ((m = lre.exec(block))) t[m[1]] = { text: strLit(m[2], m[3]), pron: strLit(m[4], m[5]) };
    for (const p of phrases) if (!t[p.id]) throw new Error(`${L.code}.${p.id} missing`);
    tr[L.code] = t;
  }
  return { phrases, tr };
}

// What `say` gets: the native text without placeholder marks ("〜はどこですか？"
// would otherwise be read as "wave dash").
export function spoken(text) {
  return text.replace(/[〜~…]/g, '').trim();
}

export function hash(d) {
  let h = 0x811c9dc5;
  const feed = (s) => {
    for (const b of Buffer.from(s + '\0', 'utf8')) { h ^= b; h = Math.imul(h, 0x01000193) >>> 0; }
  };
  feed('TBPH1');
  for (const p of d.phrases) for (const L of LANGS) { feed(p.id); feed(L.code); feed(L.voice); feed(spoken(d.tr[L.code][p.id].text)); }
  return h >>> 0;
}

function cstr(s) {
  // UTF-8 bytes as a C literal: ASCII as is, the rest as \x escapes (split so
  // a following hex digit isn't swallowed).
  let out = '"';
  let prevHex = false;
  for (const b of Buffer.from(s, 'utf8')) {
    const c = String.fromCharCode(b);
    if (b >= 0x20 && b < 0x7f && c !== '"' && c !== '\\') {
      if (prevHex && /[0-9a-fA-F]/.test(c)) out += '""';
      out += c;
      prevHex = false;
    } else if (c === '"' || c === '\\') {
      out += '\\' + c; prevHex = false;
    } else {
      out += '\\x' + b.toString(16).padStart(2, '0'); prevHex = true;
    }
  }
  return out + '"';
}

function header(d, outFile) {
  const h = hash(d);
  let o = '';
  o += '// GENERATED by firmware/tools/make_phrase_audio.sh (tools/phrases.mjs) from\n';
  o += '// jumpround src/utils/phrases.ts. Do not edit by hand.\n';
  o += '//\n';
  o += '// The Trip Buddy phrasebook: English, the romanized pronunciation and the\n';
  o += '// native text for Japanese, Cantonese and Mandarin. The audio for each\n';
  o += '// (phrase, language) lives in the "phrases" flash partition (see\n';
  o += '// trip_phrase_img.h); TRIP_PHRASE_HASH must match the image header, or the\n';
  o += '// board says the audio is out of date instead of playing the wrong clip.\n';
  o += '#pragma once\n\n';
  o += `#define TRIP_PHRASE_COUNT ${d.phrases.length}\n`;
  o += `#define TRIP_PHRASE_LANGS ${LANGS.length}\n`;
  o += `#define TRIP_PHRASE_HASH  0x${h.toString(16).padStart(8, '0')}u\n\n`;
  o += 'enum { ' + LANGS.map((L, i) => `TRIP_LANG_${L.code.toUpperCase()} = ${i}`).join(', ') + ' };\n\n';
  o += 'static const char* const TRIP_PHRASE_LANG_NAME[TRIP_PHRASE_LANGS] = {' +
       LANGS.map((L) => cstr(L.name)).join(', ') + '};\n\n';
  o += 'struct TripPhrase {\n    const char* id;\n    const char* en;\n';
  o += '    const char* pron[TRIP_PHRASE_LANGS];   // romanized, UTF-8 (macrons, pinyin tones)\n';
  o += '    const char* text[TRIP_PHRASE_LANGS];   // native script, UTF-8\n};\n\n';
  o += 'static const TripPhrase TRIP_PHRASES[TRIP_PHRASE_COUNT] = {\n';
  for (const p of d.phrases) {
    o += `    {${cstr(p.id)}, ${cstr(p.en)},\n`;
    o += '     {' + LANGS.map((L) => cstr(d.tr[L.code][p.id].pron)).join(', ') + '},\n';
    o += '     {' + LANGS.map((L) => cstr(d.tr[L.code][p.id].text)).join(', ') + '}},\n';
    o += `     // ${LANGS.map((L) => d.tr[L.code][p.id].text).join(' / ')}\n`;
  }
  o += '};\n';
  fs.writeFileSync(outFile, o);
}

function chars(d, kind) {
  const set = new Set();
  for (const p of d.phrases) for (const L of LANGS) {
    const s = kind === 'pron' ? d.tr[L.code][p.id].pron : d.tr[L.code][p.id].text;
    for (const ch of s) set.add(ch);
  }
  if (kind === 'pron') set.add(' ');
  set.delete('\n');
  return [...set].sort((a, b) => a.codePointAt(0) - b.codePointAt(0));
}

// A WAV from ffmpeg (adpcm_ima_wav, mono, 256-byte blocks): the data chunk and
// the sample count (fact chunk).
function readImaWav(file) {
  const b = fs.readFileSync(file);
  if (b.toString('ascii', 0, 4) !== 'RIFF' || b.toString('ascii', 8, 12) !== 'WAVE') throw new Error(file + ': not WAV');
  let o = 12, data = null, samples = 0, fmtOk = false;
  while (o + 8 <= b.length) {
    const id = b.toString('ascii', o, o + 4), n = b.readUInt32LE(o + 4), body = o + 8;
    if (id === 'fmt ') {
      const tag = b.readUInt16LE(body), ch = b.readUInt16LE(body + 2), rate = b.readUInt32LE(body + 4);
      const align = b.readUInt16LE(body + 12);
      fmtOk = tag === 0x11 && ch === 1 && rate === SAMPLE_RATE && align === BLOCK;
      if (!fmtOk) throw new Error(`${file}: fmt tag=${tag} ch=${ch} rate=${rate} align=${align}`);
    } else if (id === 'fact') {
      samples = b.readUInt32LE(body);
    } else if (id === 'data') {
      data = b.subarray(body, body + n);
    }
    o = body + n + (n & 1);
  }
  if (!fmtOk || !data) throw new Error(file + ': no fmt/data');
  if (data.length % BLOCK) {                // pad a short last block, as the board expects whole blocks
    data = Buffer.concat([data, Buffer.alloc(BLOCK - (data.length % BLOCK))]);
  }
  if (!samples) samples = (data.length / BLOCK) * BLOCK_SAMPLES;
  return { data, samples };
}

function pack(d, clipDir, outFile) {
  const n = d.phrases.length * LANGS.length;
  let off = HDR + n * ENTRY;
  off = Math.ceil(off / BLOCK) * BLOCK;
  const table = Buffer.alloc(n * ENTRY);
  const clips = [];
  let i = 0;
  for (let p = 0; p < d.phrases.length; p++) for (let l = 0; l < LANGS.length; l++, i++) {
    const c = readImaWav(path.join(clipDir, `${String(i).padStart(3, '0')}.wav`));
    table.writeUInt32LE(off, i * ENTRY);
    table.writeUInt32LE(c.data.length, i * ENTRY + 4);
    table.writeUInt32LE(c.samples, i * ENTRY + 8);
    clips.push({ off, data: c.data });
    off += c.data.length;
  }
  // Extras: table, then their clips (x00.wav, x01.wav, ... in EXTRAS order).
  const xOff = off;
  const xTable = Buffer.alloc(EXTRAS.length * X_ENTRY);
  off = Math.ceil((xOff + xTable.length) / BLOCK) * BLOCK;
  EXTRAS.forEach((x, k) => {
    const c = readImaWav(path.join(clipDir, `x${String(k).padStart(2, '0')}.wav`));
    xTable.write(x.tag, k * X_ENTRY, 4, 'ascii');
    xTable.writeUInt32LE(off, k * X_ENTRY + 4);
    xTable.writeUInt32LE(c.data.length, k * X_ENTRY + 8);
    xTable.writeUInt32LE(c.samples, k * X_ENTRY + 12);
    clips.push({ off, data: c.data });
    off += c.data.length;
  });
  const img = Buffer.alloc(off);
  img.write('TBPH', 0, 'ascii');
  img.writeUInt16LE(1, 4);
  img.writeUInt8(LANGS.length, 6);
  img.writeUInt8(1, 7);
  img.writeUInt16LE(d.phrases.length, 8);
  img.writeUInt16LE(BLOCK, 10);
  img.writeUInt32LE(SAMPLE_RATE, 12);
  img.writeUInt32LE(hash(d), 16);
  img.writeUInt32LE(off, 20);
  if (EXTRAS.length) {
    img.writeUInt32LE(xOff, 24);
    img.writeUInt16LE(EXTRAS.length, 28);
    img.writeUInt16LE(X_ENTRY, 30);
    xTable.copy(img, xOff);
  }
  table.copy(img, HDR);
  for (const c of clips) c.data.copy(img, c.off);
  fs.writeFileSync(outFile, img);
  const secs = clips.reduce((a, c) => a + c.data.length, 0) / BLOCK * BLOCK_SAMPLES / SAMPLE_RATE;
  console.error(`phrases.bin: ${n} clips + ${EXTRAS.length} extra, ${secs.toFixed(1)} s of audio, ${img.length} bytes (0x${img.length.toString(16)})`);
}

const [cmd, ts, a, b] = process.argv.slice(2);
if (!cmd || !ts) {
  console.error('usage: phrases.mjs header|list|chars|pack <phrases.ts> ...');
  process.exit(2);
}
const d = parse(ts);
if (cmd === 'header') header(d, a);
else if (cmd === 'list') {
  let i = 0;
  for (const p of d.phrases) for (const L of LANGS) {
    process.stdout.write(`${String(i++).padStart(3, '0')}\t${L.code}\t${L.voice}\t${spoken(d.tr[L.code][p.id].text)}\n`);
  }
} else if (cmd === 'extras') {
  EXTRAS.forEach((x, k) => process.stdout.write(`x${String(k).padStart(2, '0')}\t${x.tag}\t${x.voice}\t${x.text}\n`));
} else if (cmd === 'chars') process.stdout.write(chars(d, a).join(''));
else if (cmd === 'pack') pack(d, a, b);
else { console.error('unknown command ' + cmd); process.exit(2); }
