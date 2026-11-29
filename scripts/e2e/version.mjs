// End-to-end test of `koan --version` (#618): it prints Koan's version from
// VERSION and the commit the build came from, then Chromium's version, the
// one the running browser reports. On Linux, --product-version still prints
// Chromium's version alone, for scripts.
//
//   scripts/e2e/run.sh version
//
// Runs the binary of KOAN_CHROME_ARGS (run.sh, scripts/mac/suite.sh) a second
// time with only the switch: Chromium answers it before anything starts, so
// the running test instance is not disturbed.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { IS_MAC, browserCall, check, finish } from './lib/koan.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const expected = fs.readFileSync(path.join(root, 'VERSION'), 'utf8').trim();
const [chrome] = process.env.KOAN_CHROME_ARGS.split('\n').filter(Boolean);
const run = flag => execFileSync(chrome, [flag], { encoding: 'utf8', timeout: 30000 });

const { product } = (await browserCall('Browser.getVersion')).result;
const chromium = product.split('/')[1];

const out = run('--version');
console.log(`--version: ${JSON.stringify(out)}`);
const m = out.match(/^Koan (\S+) \(([0-9a-f]{7}|unknown)\) · Chromium (\S+)\n$/);
check('--version prints one line: Koan <version> (<commit>) · Chromium <version>',
      !!m, out);
check("...with Koan's version from VERSION", m?.[1] === expected,
      `${m?.[1]} vs ${expected}`);
check('...and the commit the build came from', /^[0-9a-f]{7}$/.test(m?.[2] ?? ''),
      m?.[2]);
check("...and the running browser's Chromium version", m?.[3] === chromium,
      `${m?.[3]} vs ${chromium}`);

if (!IS_MAC) {
  const productVersion = run('--product-version');
  check("--product-version still prints Chromium's version alone",
        productVersion === `${chromium}\n`, JSON.stringify(productVersion));
}
finish();
