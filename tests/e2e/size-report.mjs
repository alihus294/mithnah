// Size report of the phone page: raw and gzip bytes per file, total against the 150 KB budget.
//   node size-report.mjs [--json]   exit 1 when over budget
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gzipSync } from 'node:zlib';

const dir = join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'remote', 'web');
const BUDGET = 150 * 1024;
const SERVED = /\.(html|css|js|svg|png|ico|woff2|json|webmanifest)$/;
const rows = readdirSync(dir).filter((f) => SERVED.test(f) && statSync(join(dir, f)).isFile()).sort().map((f) => {
  const b = readFileSync(join(dir, f));
  return { file: f, bytes: b.length, gzip: gzipSync(b).length };
});
const total = rows.reduce((a, r) => a + r.bytes, 0);
const totalGz = rows.reduce((a, r) => a + r.gzip, 0);
if (process.argv.includes('--json')) console.log(JSON.stringify({ rows, total, totalGz, budget: BUDGET }));
else {
  for (const r of rows) console.log(`${r.file.padEnd(14)} ${String(r.bytes).padStart(7)} B   gzip ${String(r.gzip).padStart(6)} B`);
  console.log(`${'total'.padEnd(14)} ${String(total).padStart(7)} B   gzip ${String(totalGz).padStart(6)} B   budget ${BUDGET} B (${(100 * total / BUDGET).toFixed(1)} %)`);
}
if (total > BUDGET) { console.error(`over budget by ${total - BUDGET} bytes`); process.exit(1); }
