// Old-app oracle for the legacy importer's stage 1 (core/legacy_import/legacy_config.h).
// Prints JSON.stringify(coerce(migrate(JSON.parse(text)))) of the OLD app's own prayer-times/config.js (argv[2] = tests/fixtures/legacy-src, the frozen copy of src/main there as main/) for one input file,
// with settingsPinHash replaced by the boolean settingsPinHashPresent (no hash ever lands in a fixture). A file the old load() would
// have backed up and reset prints {"oracleError": "..."} instead.
// The npm package 'adhan' is stubbed: config.js reaches it only through methods.js's calculation factories, which coerce() never calls.
// Usage: node tests/fixtures/legacy/oracle.js <repo root> <input.json>      (regenerate all: gen-old-views.sh)
'use strict';
const Module = require('module');
const realLoad = Module._load;
Module._load = function (request, parent, isMain) {
  if (request === 'adhan') {
    const stub = new Proxy(function () {}, { get: () => stub, apply: () => stub, construct: () => stub });
    return stub;
  }
  return realLoad.apply(this, arguments);
};
const path = require('path');
const fs = require('fs');
const config = require(path.join(process.argv[2], 'main/prayer-times/config.js'));
const raw = fs.readFileSync(process.argv[3], 'utf8');
let out;
try {
  if (raw.length > 1024 * 1024) throw new Error('config file too large');  // load()'s size check
  const v = config.coerce(config.migrate(JSON.parse(raw)));
  v.settingsPinHashPresent = v.settingsPinHash !== null;
  delete v.settingsPinHash;
  out = v;
} catch (e) {
  out = { oracleError: String(e.message).replace(/\d+/g, 'N') };
}
process.stdout.write(JSON.stringify(out, null, 2) + '\n');
