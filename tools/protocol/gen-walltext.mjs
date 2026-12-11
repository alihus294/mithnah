#!/usr/bin/env node
// Generates the WallText rule (Phase 3 ruling 13) from ONE committed table, for every place that applies it:
//
//   remote/protocol/wall-text-ranges.json   the table (source of truth): code-point ranges, Unicode version, rule text
//   remote/protocol/remote-protocol.schema.json  $defs/WallText.pattern (explicit ranges, no \p{..})
//   core/common/wall_text.cpp               the block between "BEGIN GENERATED" and "END GENERATED" (the C++ validator)
//
//   node gen-walltext.mjs --table   rebuild the table from this Node's Unicode database, then write schema and C++ from it
//   node gen-walltext.mjs           write schema and C++ from the committed table (no Unicode lookup)
//   node gen-walltext.mjs --check   change nothing; exit 1 if the schema or the C++ block differs from the committed table
//
// The rule, per code point (general category from the table's Unicode version):
//   allowed  L* (letters), M* (marks), N* (numbers), P* (punctuation), S* (symbols), Zs (the plain spaces: U+0020, U+00A0,
//            U+2000-200A, U+3000 ...), U+200C ZWNJ, U+200D ZWJ. Everything else is refused anywhere in the text: controls (Cc),
//            format characters (Cf: bidi controls, U+200B, U+00AD, U+2060-2064, U+206A-206F, U+FFF9-FFFB, tags, U+0600-0605,
//            U+06DD ...), surrogates (Cs), private use (Co), unassigned code points and noncharacters (Cn), and the line and
//            paragraph separators (Zl, Zp). "Plain spaces" is read as the general category Zs, the space separators, as
//            opposed to the format-character "spaces" such as U+200B (reported to the director; one line below to narrow it).
//   visible  L* and N* only. A WallText must contain at least one; marks, symbols, punctuation and joiners alone are refused.
//   blank    U+115F, U+1160, U+3164, U+FFA0 (Hangul fillers) and U+2800 (blank Braille) are letters/symbols that render as
//            nothing: refused anywhere.
import { readFileSync, writeFileSync } from 'node:fs';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));

export const BLANK = [0x115f, 0x1160, 0x3164, 0xffa0, 0x2800];
const EXTRA_ALLOWED = [0x200c, 0x200d];

export function paths(root = resolve(here, '..', '..')) {
  return {
    table: join(root, 'remote', 'protocol', 'wall-text-ranges.json'),
    schema: join(root, 'remote', 'protocol', 'remote-protocol.schema.json'),
    cpp: join(root, 'core', 'common', 'wall_text.cpp'),
  };
}

function ranges(pred) {
  const out = [];
  let start = -1;
  for (let cp = 0; cp <= 0x110000; cp++) {
    const ok = cp <= 0x10ffff && pred(cp);
    if (ok && start < 0) start = cp;
    if (!ok && start >= 0) {
      out.push([start, cp - 1]);
      start = -1;
    }
  }
  return out;
}

/** The table from this Node's Unicode database. */
export function buildTable() {
  const allowedRe = /^[\p{L}\p{M}\p{N}\p{P}\p{S}\p{Zs}]$/u;
  const visibleRe = /^[\p{L}\p{N}]$/u;
  const blank = new Set(BLANK);
  const surrogate = (cp) => cp >= 0xd800 && cp <= 0xdfff;
  const allowed = ranges((cp) => !blank.has(cp) && !surrogate(cp) && (EXTRA_ALLOWED.includes(cp) || allowedRe.test(String.fromCodePoint(cp))));
  const visible = ranges((cp) => !blank.has(cp) && !surrogate(cp) && visibleRe.test(String.fromCodePoint(cp)));
  return {
    schema: 'mithnah-wall-text-ranges/1',
    generator: 'tools/protocol/gen-walltext.mjs --table',
    unicodeVersion: process.versions.unicode,
    rule: 'allowed = gc L|M|N|P|S|Zs, plus U+200C, U+200D, minus blank; visible = gc L|N minus blank; blank = U+115F U+1160 U+3164 U+FFA0 U+2800. A WallText consists of allowed code points only and contains at least one visible code point.',
    blank: BLANK,
    allowed,
    visible,
  };
}

// On disk the ranges are hex strings "0041-005A" (one code point: "00B5"), one per line, so the table can be read and diffed.
const toHex = (n) => n.toString(16).toUpperCase().padStart(4, '0');
const rangeText = ([a, b]) => (a === b ? toHex(a) : `${toHex(a)}-${toHex(b)}`);
const rangeOf = (t) => {
  const m = /^([0-9A-F]{4,6})(?:-([0-9A-F]{4,6}))?$/.exec(t);
  if (!m) throw new Error(`wall-text-ranges.json: bad range ${t}`);
  return [parseInt(m[1], 16), parseInt(m[2] || m[1], 16)];
};

export function tableText(table) {
  const list = (rs) => '[\n' + rs.map((r) => `  "${rangeText(r)}"`).join(',\n') + '\n ]';
  const head = { ...table, blank: table.blank.map(toHex), allowed: 0, visible: 0 };
  return JSON.stringify(head, null, 1)
    .replace('"allowed": 0', `"allowed": ${list(table.allowed)}`)
    .replace('"visible": 0', `"visible": ${list(table.visible)}`) + '\n';
}

const hex = (n) => (n < 0x10000 ? '\\u' + n.toString(16).toUpperCase().padStart(4, '0') : '\\u{' + n.toString(16).toUpperCase() + '}');
const cls = (rs) => '[' + rs.map(([a, b]) => (a === b ? hex(a) : hex(a) + '-' + hex(b))).join('') + ']';

/** The JSON Schema pattern (ECMA-262 with the "u" flag, as ajv compiles it): allowed* visible allowed*. */
export function patternFrom(table) {
  const a = cls(table.allowed);
  return `^${a}*${cls(table.visible)}${a}*$`;
}

export function descriptionFrom(table) {
  return (
    'Text that a person reads on the wall or the phone (README 2.1; Phase 3 ruling 13). Allowed anywhere: letters, marks, numbers, ' +
    'punctuation, symbols and plain spaces (general categories L, M, N, P, S, Zs), U+200C ZWNJ and U+200D ZWJ. Refused anywhere: every ' +
    'other code point - controls, format characters (bidi controls, U+200B, U+00AD, U+2060-U+2064, U+206A-U+206F, U+FFF9-U+FFFB, ' +
    'U+0600-U+0605, U+06DD, tags ...), surrogates, private use, unassigned code points and noncharacters, line and paragraph ' +
    'separators, and the blank-rendering U+115F, U+1160, U+3164, U+FFA0, U+2800. ' +
    'At least one letter or number (L, N) is required. Explicit code-point ranges only, generated by tools/protocol/gen-walltext.mjs ' +
    `from remote/protocol/wall-text-ranges.json (Unicode ${table.unicodeVersion}); core/common/wall_text.cpp is generated from the ` +
    'same table, so the C++ validator applies the identical rule.'
  );
}

const BEGIN = '// BEGIN GENERATED by tools/protocol/gen-walltext.mjs';
const END = '// END GENERATED';

export function cppBlockFrom(table) {
  const arr = (name, rs) => {
    const items = rs.map(([a, b]) => `{0x${a.toString(16).toUpperCase()}, 0x${b.toString(16).toUpperCase()}}`);
    const lines = [];
    for (let i = 0; i < items.length; i += 8) lines.push('    ' + items.slice(i, i + 8).join(', ') + ',');
    return `constexpr Range ${name}[] = {\n${lines.join('\n')}\n};`;
  };
  return [
    `${BEGIN} from remote/protocol/wall-text-ranges.json (Unicode ${table.unicodeVersion}). Do not edit by hand.`,
    `constexpr const char* kTableUnicodeVersion = "${table.unicodeVersion}";`,
    arr('kAllowed', table.allowed),
    arr('kVisible', table.visible),
    END,
  ].join('\n');
}

export function spliceCpp(text, block) {
  const a = text.indexOf(BEGIN);
  const b = text.indexOf(END);
  if (a < 0 || b < a) throw new Error('core/common/wall_text.cpp: generated-block markers missing');
  return text.slice(0, a) + block + text.slice(b + END.length);
}

export function readTable(p = paths().table) {
  const t = JSON.parse(readFileSync(p, 'utf8'));
  return { ...t, blank: t.blank.map((x) => parseInt(x, 16)), allowed: t.allowed.map(rangeOf), visible: t.visible.map(rangeOf) };
}

/** Problems (strings) where the schema or the C++ block do not match the table. */
export function checkAgainst(table, schemaObj, cppText) {
  const problems = [];
  const wt = schemaObj.$defs && schemaObj.$defs.WallText;
  if (!wt || wt.pattern !== patternFrom(table)) problems.push('remote-protocol.schema.json $defs/WallText.pattern is not generated from wall-text-ranges.json');
  if (!wt || wt.description !== descriptionFrom(table)) problems.push('remote-protocol.schema.json $defs/WallText.description is stale');
  const a = cppText.indexOf(BEGIN);
  const b = cppText.indexOf(END);
  if (a < 0 || b < a || cppText.slice(a, b + END.length) !== cppBlockFrom(table)) problems.push('core/common/wall_text.cpp generated block is not generated from wall-text-ranges.json');
  return problems;
}

function main() {
  const args = process.argv.slice(2);
  const p = paths();
  if (args.includes('--table')) {
    writeFileSync(p.table, tableText(buildTable()));
    process.stdout.write(`wrote ${p.table} (Unicode ${process.versions.unicode})\n`);
  }
  const table = readTable(p.table);
  const schemaText = readFileSync(p.schema, 'utf8');
  const schemaObj = JSON.parse(schemaText);
  const cppText = readFileSync(p.cpp, 'utf8');
  if (args.includes('--check')) {
    const problems = checkAgainst(table, schemaObj, cppText);
    for (const x of problems) process.stdout.write('FAIL ' + x + '\n');
    process.stdout.write(problems.length ? 'RESULT: FAIL\n' : `RESULT: PASS (allowed ${table.allowed.length} ranges, visible ${table.visible.length}, Unicode ${table.unicodeVersion})\n`);
    process.exit(problems.length ? 1 : 0);
  }
  schemaObj.$defs.WallText.pattern = patternFrom(table);
  schemaObj.$defs.WallText.description = descriptionFrom(table);
  writeFileSync(p.schema, JSON.stringify(schemaObj, null, 2) + '\n');
  writeFileSync(p.cpp, spliceCpp(cppText, cppBlockFrom(table)));
  process.stdout.write(`wrote $defs/WallText in ${p.schema} and the block in ${p.cpp}\n`);
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
