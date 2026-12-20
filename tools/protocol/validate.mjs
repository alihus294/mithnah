#!/usr/bin/env node
// Validates the Mithnah remote-control protocol artefacts.
//
//   cd tools/protocol && npm ci && node validate.mjs
//
// Checks (each one fails closed, exit code 1):
//   1. remote-protocol.schema.json compiles under JSON Schema 2020-12 (ajv strict mode).
//   2. Every examples/valid/*.json message validates against its direction's schema.
//   3. Every examples/invalid/*.json message is rejected, and the rejection contains
//      every expected {keyword, instancePath} pair listed in the example's "expect".
//   4. Every client and server message type has at least one valid example.
//   5. README mapping table: present, non-empty, no empty cell, every message name
//      it cites exists in the schema, every client type is mapped at least once,
//      and rows without a message carry an explicit disposition plus a cited basis
//      (verdict, decision N, an S#/T# rule of the README, or 1D).
//   6. README wall-only table: none of its reserved names is a client message type,
//      and a message using that name is rejected by the client schema.
//   7. README error-code table equals the schema's ErrorCode enum.
//   8. Strict JSON (README 2): duplicate member names (compared after unescaping) and
//      lone surrogates are rejected. Every example file and the schema file are scanned;
//      an example may carry its frame as the exact text "raw" (a JSON wrapper cannot hold
//      a duplicate key), which is scanned with the same strict parser before ajv runs.
//      Errors use keyword "duplicateKey" / "loneSurrogate" with the JSON Pointer of the
//      object or string concerned.
//   9. WallText (Phase 3 ruling 13): $defs/WallText.pattern and the C++ table in core/common/wall_text.cpp are both generated
//      from remote/protocol/wall-text-ranges.json (gen-walltext.mjs --check); every code point U+0000..U+10FFFF, alone and
//      after a letter, gets the verdict the table gives; and, when this Node has the table's Unicode version, the table equals
//      a fresh build from Node's Unicode database.
//
//  10. Shared vectors (ruling 404): remote/protocol/vectors.json, the example data that the C++ validator and server, the phone page's core.js
//      and the mock wall are also held to. Here: each vector's frame gets the verdict the file records for the schema alone (`schemaAccepts`).
//
// Options: --root <dir> (repo root, default ../..), used by the self-test mutations.

import { readFileSync, readdirSync, existsSync } from 'node:fs';
import { join, dirname, resolve, basename } from 'node:path';
import { fileURLToPath } from 'node:url';
import Ajv2020 from 'ajv/dist/2020.js';
import { readTable, checkAgainst, buildTable, paths as wallTextPaths } from './gen-walltext.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const rootIdx = argv.indexOf('--root');
const ROOT = rootIdx >= 0 ? resolve(argv[rootIdx + 1]) : resolve(here, '..', '..');
const PROTO = join(ROOT, 'remote', 'protocol');
const SCHEMA_PATH = join(PROTO, 'remote-protocol.schema.json');
const README_PATH = join(PROTO, 'README.md');

const failures = [];
const fail = (msg) => failures.push(msg);
const out = (msg) => process.stdout.write(msg + '\n');

function finish() {
  if (failures.length) {
    out('');
    for (const f of failures) out('FAIL ' + f);
    out(`RESULT: FAIL (${failures.length} problem(s))`);
    process.exit(1);
  }
  out('RESULT: PASS');
  process.exit(0);
}

function readJson(path) {
  const text = readFileSync(path, 'utf8');
  const strict = strictScan(text);
  if (strict.syntax) throw new Error(strict.syntax);
  // Lone surrogates are allowed at file level (invalid examples carry them on purpose,
  // inside "message", where they are checked); duplicate keys never are.
  const dups = strict.errors.filter((e) => e.keyword === 'duplicateKey');
  if (dups.length) throw new Error(`duplicate keys: ${JSON.stringify(dups)}`);
  return JSON.parse(text);
}

// ---------- strict JSON scan (duplicate keys, lone surrogates) ----------
// A small RFC 8259 recursive-descent parser. It returns the errors a server MUST raise as
// bad_json (README 2) in addition to plain syntax errors. It does not build the value;
// JSON.parse does that afterwards, on text that passed this scan.
const ptrEsc = (k) => String(k).replace(/~/g, '~0').replace(/\//g, '~1');
const LONE = /[\uD800-\uDBFF](?![\uDC00-\uDFFF])|(?<![\uD800-\uDBFF])[\uDC00-\uDFFF]/;
function strictScan(text) {
  let i = 0;
  const errors = [];
  const ws = () => { while (i < text.length && ' \t\n\r'.includes(text[i])) i++; };
  const bad = (m) => { throw new Error(`${m} at offset ${i}`); };
  function str(path) {
    const start = i;
    if (text[i] !== '"') bad('string expected');
    i++;
    while (i < text.length && text[i] !== '"') {
      if (text[i] === '\\') i += text[i + 1] === 'u' ? 6 : 2; else { if (text.charCodeAt(i) < 0x20) bad('raw control character in string'); i++; }
    }
    if (text[i] !== '"') bad('unterminated string');
    i++;
    const v = JSON.parse(text.slice(start, i));
    if (path !== null && LONE.test(v)) errors.push({ keyword: 'loneSurrogate', instancePath: path });
    return v;
  }
  function val(path) {
    ws();
    const c = text[i];
    if (c === '{') {
      i++; ws();
      const seen = new Set();
      let dup = false;
      if (text[i] === '}') { i++; return; }
      for (;;) {
        ws();
        const k = str(null);
        if (LONE.test(k)) errors.push({ keyword: 'loneSurrogate', instancePath: path });
        if (seen.has(k)) dup = true;
        seen.add(k);
        ws(); if (text[i] !== ':') bad("':' expected"); i++;
        val(`${path}/${ptrEsc(k)}`);
        ws();
        if (text[i] === ',') { i++; continue; }
        if (text[i] === '}') { i++; break; }
        bad("',' or '}' expected");
      }
      if (dup) errors.push({ keyword: 'duplicateKey', instancePath: path });
      return;
    }
    if (c === '[') {
      i++; ws();
      if (text[i] === ']') { i++; return; }
      for (let n = 0; ; n++) {
        val(`${path}/${n}`); ws();
        if (text[i] === ',') { i++; continue; }
        if (text[i] === ']') { i++; break; }
        bad("',' or ']' expected");
      }
      return;
    }
    if (c === '"') { str(path); return; }
    const m = /^(?:-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?|true|false|null)/.exec(text.slice(i));
    if (!m) bad('value expected');
    i += m[0].length;
  }
  try {
    val('');
    ws();
    if (i !== text.length) bad('trailing characters');
    JSON.parse(text);
  } catch (e) { return { errors, syntax: e.message }; }
  return { errors };
}

// Lone surrogates in an already-parsed value (examples given as "message").
function loneSurrogates(v, path = '', out = []) {
  if (typeof v === 'string') { if (LONE.test(v)) out.push({ keyword: 'loneSurrogate', instancePath: path }); }
  else if (Array.isArray(v)) v.forEach((x, n) => loneSurrogates(x, `${path}/${n}`, out));
  else if (v && typeof v === 'object') for (const [k, x] of Object.entries(v)) {
    if (LONE.test(k)) out.push({ keyword: 'loneSurrogate', instancePath: path });
    loneSurrogates(x, `${path}/${ptrEsc(k)}`, out);
  }
  return out;
}

// ---------- 1. schema ----------
if (!existsSync(SCHEMA_PATH)) { fail(`schema missing: ${SCHEMA_PATH}`); finish(); }
let schema;
try { schema = readJson(SCHEMA_PATH); } catch (e) { fail(`schema is not JSON: ${e.message}`); finish(); }
if (schema.$schema !== 'https://json-schema.org/draft/2020-12/schema') fail('schema $schema must be draft 2020-12');
out('strict JSON: schema file has no duplicate keys');

// unicodeRegExp (ajv default, pinned here): patterns compile with the "u" flag, so
// [\uD800-\uDFFF] in WallText matches lone surrogates only, never a valid pair.
const ajv = new Ajv2020({ strict: true, allErrors: true, unicodeRegExp: true });
let validators;
try {
  ajv.addSchema(schema);
  validators = {
    client: ajv.getSchema(`${schema.$id}#/$defs/ClientMessage`),
    server: ajv.getSchema(`${schema.$id}#/$defs/ServerMessage`),
  };
  if (!validators.client || !validators.server) throw new Error('$defs/ClientMessage or $defs/ServerMessage missing');
} catch (e) { fail(`schema does not compile: ${e.message}`); finish(); }
out(`schema compiled: ${schema.$id}`);

const typeEnum = (dir) => {
  const def = schema.$defs[dir === 'client' ? 'ClientType' : 'ServerType'];
  return new Set(def && Array.isArray(def.enum) ? def.enum : []);
};
const clientTypes = typeEnum('client');
const serverTypes = typeEnum('server');
if (!clientTypes.size || !serverTypes.size) fail('$defs/ClientType or $defs/ServerType enum is empty');
const allTypes = new Set([...clientTypes, ...serverTypes]);

// ---------- 2-4. examples ----------
const EXAMPLE_KEYS = new Set(['description', 'direction', 'message', 'raw', 'expect']);
function loadExamples(kind) {
  const dir = join(PROTO, 'examples', kind);
  if (!existsSync(dir)) { fail(`examples dir missing: ${dir}`); return []; }
  const files = readdirSync(dir).filter((f) => f.endsWith('.json')).sort();
  const res = [];
  for (const f of files) {
    const p = join(dir, f);
    let ex;
    try { ex = readJson(p); } catch (e) { fail(`${kind}/${f}: not JSON: ${e.message}`); continue; }
    const extra = Object.keys(ex).filter((k) => !EXAMPLE_KEYS.has(k));
    if (extra.length) { fail(`${kind}/${f}: unknown wrapper keys ${extra.join(',')}`); continue; }
    if (typeof ex.description !== 'string' || !ex.description.trim()) { fail(`${kind}/${f}: description required`); continue; }
    if (ex.direction !== 'client' && ex.direction !== 'server') { fail(`${kind}/${f}: direction must be client|server`); continue; }
    if (('message' in ex) === ('raw' in ex)) { fail(`${kind}/${f}: exactly one of message or raw required`); continue; }
    ex.strictErrors = [];
    if ('raw' in ex) {
      if (typeof ex.raw !== 'string') { fail(`${kind}/${f}: raw must be a string (the exact frame text)`); continue; }
      const sc = strictScan(ex.raw);
      if (sc.syntax) { fail(`${kind}/${f}: raw is not JSON: ${sc.syntax}`); continue; }
      ex.strictErrors = sc.errors;
      ex.message = JSON.parse(ex.raw);
    } else {
      ex.strictErrors = loneSurrogates(ex.message);
    }
    if (kind === 'invalid') {
      if (!Array.isArray(ex.expect) || !ex.expect.length) { fail(`${kind}/${f}: expect[] required for invalid examples`); continue; }
      for (const e of ex.expect) {
        if (typeof e.keyword !== 'string' || typeof e.instancePath !== 'string') { fail(`${kind}/${f}: each expect needs keyword and instancePath strings`); }
      }
    } else if ('expect' in ex) { fail(`${kind}/${f}: valid examples take no expect`); continue; }
    res.push({ file: `${kind}/${f}`, ...ex });
  }
  return res;
}

const valid = loadExamples('valid');
const invalid = loadExamples('invalid');
if (!valid.length) fail('zero valid examples');
if (!invalid.length) fail('zero invalid examples');

const covered = { client: new Set(), server: new Set() };
let validPass = 0;
for (const ex of valid) {
  const v = validators[ex.direction];
  if (ex.strictErrors.length) { fail(`${ex.file}: expected VALID, but strict JSON rejects it: ${JSON.stringify(ex.strictErrors)}`); continue; }
  if (v(ex.message)) {
    validPass++;
    covered[ex.direction].add(ex.message.type);
    out(`ok   ${ex.file}`);
  } else {
    fail(`${ex.file}: expected VALID, got ${JSON.stringify(v.errors.map((e) => ({ k: e.keyword, p: e.instancePath, m: e.message })))}`);
  }
}

let invalidPass = 0;
for (const ex of invalid) {
  const v = validators[ex.direction];
  const schemaOk = v(ex.message);
  const errs = [...ex.strictErrors, ...(schemaOk ? [] : v.errors)];
  if (!errs.length) { fail(`${ex.file}: expected INVALID, but it validated`); continue; }
  const missing = ex.expect.filter((want) => !errs.some((e) => e.keyword === want.keyword && e.instancePath === want.instancePath));
  if (missing.length) {
    fail(`${ex.file}: rejected, but not with the expected error(s) ${JSON.stringify(missing)}; got ${JSON.stringify(errs.map((e) => ({ k: e.keyword, p: e.instancePath })))}`);
    continue;
  }
  invalidPass++;
  out(`ok   ${ex.file} (rejected: ${ex.expect.map((e) => `${e.keyword}@${e.instancePath || '/'}`).join(', ')})`);
}

for (const t of clientTypes) if (!covered.client.has(t)) fail(`client type ${t} has no valid example`);
for (const t of serverTypes) if (!covered.server.has(t)) fail(`server type ${t} has no valid example`);

// ---------- 5-7. README tables ----------
if (!existsSync(README_PATH)) { fail(`README missing: ${README_PATH}`); finish(); }
const readme = readFileSync(README_PATH, 'utf8');

function table(name) {
  const re = new RegExp(`<!-- ${name}:begin -->([\\s\\S]*?)<!-- ${name}:end -->`);
  const m = re.exec(readme);
  if (!m) { fail(`README: table markers <!-- ${name}:begin/end --> missing`); return null; }
  const lines = m[1].split('\n').map((l) => l.trim()).filter((l) => l.startsWith('|'));
  if (lines.length < 3) { fail(`README: table ${name} has no rows`); return null; }
  const split = (l) => {
    // split on unescaped pipes; strip the outer ones
    const cells = l.replace(/^\|/, '').replace(/\|$/, '').split(/(?<!\\)\|/).map((c) => c.trim());
    return cells;
  };
  const header = split(lines[0]);
  if (!/^\|?\s*:?-{3,}/.test(lines[1])) fail(`README: table ${name} has no separator row`);
  const rows = lines.slice(2).map(split);
  for (const [i, r] of rows.entries()) {
    if (r.length !== header.length) fail(`README ${name} row ${i + 1}: ${r.length} cells, header has ${header.length}`);
  }
  return { header, rows };
}
const isEmptyCell = (c) => c === undefined || c === '' || /^[-—–\s]*$/.test(c);
const codeTokens = (c) => [...c.matchAll(/`([^`]+)`/g)].map((m) => m[1]);

const DISPOSITIONS = new Set(['CLIENT-ONLY', 'NO-MESSAGE']);
const mapping = table('mapping');
if (mapping) {
  const H = mapping.header.map((h) => h.toLowerCase());
  const col = (n) => H.indexOf(n);
  const [cSrc, cFn, cMsg, cNotes] = [col('source'), col('function'), col('message(s)'), col('notes')];
  if ([cSrc, cFn, cMsg, cNotes].some((x) => x < 0)) fail(`README mapping header must have Source, Function, Message(s), Notes; got ${mapping.header.join(' | ')}`);
  const mappedClient = new Set();
  const noMessageRows = [];
  for (const [i, r] of mapping.rows.entries()) {
    const label = `README mapping row ${i + 1} (${r[cFn]})`;
    r.forEach((c, j) => { if (isEmptyCell(c)) fail(`${label}: empty cell in column "${mapping.header[j]}"`); });
    const toks = codeTokens(r[cMsg] || '');
    if (!toks.length) { fail(`${label}: Message(s) cell names no message in backticks`); continue; }
    const disp = toks.filter((t) => DISPOSITIONS.has(t));
    const msgs = toks.filter((t) => !DISPOSITIONS.has(t));
    for (const t of msgs) {
      if (!allTypes.has(t)) fail(`${label}: \`${t}\` is not a message type in the schema`);
      if (clientTypes.has(t)) mappedClient.add(t);
    }
    if (disp.length) {
      if (msgs.length) fail(`${label}: a disposition (${disp.join(',')}) cannot be mixed with message types`);
      if (!/\b(verdict|decision \d+|ruling \d+|[ST]\d+|1D)\b/i.test(r[cNotes] || "")) fail(`${label}: ${disp[0]} row must cite its basis (verdict, decision N, ruling N, S#/T# rule, or 1D) in Notes`);
      noMessageRows.push(`${disp[0]}: ${r[cSrc]} :: ${r[cFn]}`);
    }
  }
  for (const t of clientTypes) if (!mappedClient.has(t)) fail(`client type ${t} is not cited by any mapping row`);
  out(`mapping table: ${mapping.rows.length} rows, ${mapping.rows.length - noMessageRows.length} mapped to messages, ${noMessageRows.length} with an explicit no-message disposition:`);
  for (const r of noMessageRows) out(`     ${r}`);
}

const wall = table('wallonly');
if (wall) {
  const H = wall.header.map((h) => h.toLowerCase());
  const cName = H.indexOf('reserved name');
  if (cName < 0) fail('README wall-only table needs a "Reserved name" column');
  let n = 0;
  for (const [i, r] of wall.rows.entries()) {
    r.forEach((c, j) => { if (isEmptyCell(c)) fail(`README wall-only row ${i + 1}: empty cell in column "${wall.header[j]}"`); });
    for (const t of codeTokens(r[cName] || '')) {
      n++;
      if (clientTypes.has(t)) fail(`wall-only name \`${t}\` is a client message type`);
      const probe = { v: 1, type: t, id: 'probe-1', payload: {} };
      if (validators.client(probe)) fail(`wall-only name \`${t}\` is accepted by the client schema`);
    }
  }
  if (!n) fail('README wall-only table names no reserved names');
  out(`wall-only table: ${n} reserved names, none accepted from the phone`);
}

const errs = table('errors');
if (errs) {
  const H = errs.header.map((h) => h.toLowerCase());
  const cCode = H.indexOf('code');
  const readmeCodes = new Set(errs.rows.flatMap((r) => codeTokens(r[cCode] || '')));
  errs.rows.forEach((r, i) => r.forEach((c, j) => { if (isEmptyCell(c)) fail(`README errors row ${i + 1}: empty cell in column "${errs.header[j]}"`); }));
  const schemaCodes = new Set((schema.$defs.ErrorCode && schema.$defs.ErrorCode.enum) || []);
  for (const c of schemaCodes) if (!readmeCodes.has(c)) fail(`error code ${c} is in the schema but not in the README table`);
  for (const c of readmeCodes) if (!schemaCodes.has(c)) fail(`error code ${c} is in the README table but not in the schema`);
  out(`error table: ${readmeCodes.size} codes, schema has ${schemaCodes.size}`);
}

// ---------- 9. WallText table ----------
{
  const wp = wallTextPaths(ROOT);
  let table = null;
  try { table = readTable(wp.table); } catch (e) { fail(`wall-text-ranges.json: ${e.message}`); }
  if (table) {
    for (const x of checkAgainst(table, schema, existsSync(wp.cpp) ? readFileSync(wp.cpp, 'utf8') : '')) fail(`WallText: ${x}`);
    const inTable = (rs, cp) => rs.some(([a, b]) => cp >= a && cp <= b);
    const wt = ajv.getSchema(`${schema.$id}#/$defs/WallText`);
    let swept = 0, bad = 0;
    for (let cp = 0; cp <= 0x10ffff; cp++) {
      const ch = String.fromCodePoint(cp);
      const allowed = inTable(table.allowed, cp), visible = inTable(table.visible, cp);
      if (visible && !allowed) { fail(`WallText table: U+${cp.toString(16)} visible but not allowed`); bad++; }
      if (wt(ch) !== visible || wt('\u0628' + ch) !== allowed) { if (++bad <= 5) fail(`WallText pattern disagrees with the table at U+${cp.toString(16).toUpperCase()}`); }
      swept++;
    }
    out(`wall text: ${table.allowed.length} allowed ranges, ${table.visible.length} visible ranges (Unicode ${table.unicodeVersion}); ${swept} code points swept through the schema pattern, ${bad} disagreements`);
    if (process.versions.unicode === table.unicodeVersion) {
      const fresh = buildTable();
      if (JSON.stringify([fresh.allowed, fresh.visible]) !== JSON.stringify([table.allowed, table.visible])) fail('wall-text-ranges.json differs from a fresh build (node gen-walltext.mjs --table)');
      else out(`wall text: table equals a fresh build from this Node's Unicode ${process.versions.unicode}`);
    } else {
      out(`wall text: this Node has Unicode ${process.versions.unicode}, the table ${table.unicodeVersion}: fresh-build comparison skipped (the committed table is the rule)`);
    }
  }
}

// ---------- 10. shared vectors ----------
{
  const VECTORS_PATH = join(PROTO, 'vectors.json');
  let vectors = null;
  try { vectors = readJson(VECTORS_PATH); } catch (e) { fail(`vectors.json: ${e.message}`); }
  if (vectors) {
    if (vectors.schema !== 'mithnah-protocol-vectors/1') fail('vectors.json: schema must be "mithnah-protocol-vectors/1"');
    const frame = (type, payload) => ({ v: 1, type, id: 'vec-1', payload });
    const expand = (parts) => parts.map(([s, n]) => s.repeat(n)).join('');
    let n = 0;
    for (const v of (vectors.announcement && vectors.announcement.vectors) || []) {
      const ok = validators.client(frame('announcement.set', { text: expand(v.parts) }));
      if (ok !== v.schemaAccepts) fail(`vectors.json announcement "${v.name}": the schema says ${ok}, the file says ${v.schemaAccepts}`);
      n++;
    }
    for (const v of (vectors.coordinates && vectors.coordinates.vectors) || []) {
      const ok = validators.client(frame('location.setCoords', { lat: v.lat, lng: v.lng, source: 'manual' }));
      if (ok !== v.schemaAccepts) fail(`vectors.json coordinates "${v.name}": the schema says ${ok}, the file says ${v.schemaAccepts}`);
      if (!ok && v.field && !validators.client.errors.some((e) => e.instancePath === `/payload/${v.field}`)) fail(`vectors.json coordinates "${v.name}": no schema error at /payload/${v.field}`);
      n++;
    }
    if (!n) fail('vectors.json: no vectors');
    out(`vectors: ${n} vector(s) of remote/protocol/vectors.json agree with the schema`);
  }
}

out(`examples: valid ${validPass}/${valid.length} passed, invalid ${invalidPass}/${invalid.length} rejected as expected`);
out(`types: client ${covered.client.size}/${clientTypes.size} covered, server ${covered.server.size}/${serverTypes.size} covered`);
finish();
