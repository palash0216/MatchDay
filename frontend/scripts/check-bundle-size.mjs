// Fails when the production build grows past its budget (gzip size = what users download).
// Run after `vite build`. Raise a budget only on purpose, in a reviewed commit.
import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { gzipSync } from 'node:zlib'

const budgetsKb = { js: 140, css: 10 } // Dec 2026: js 117 kB, css 2.3 kB (measured by this script)
const dir = new URL('../dist/assets/', import.meta.url).pathname

let files
try {
  files = readdirSync(dir)
} catch {
  console.error('dist/assets not found: run `npm run build` first')
  process.exit(1)
}

let failed = false
for (const [ext, budget] of Object.entries(budgetsKb)) {
  const sizeKb =
    files
      .filter((name) => name.endsWith(`.${ext}`))
      .reduce((sum, name) => sum + gzipSync(readFileSync(join(dir, name))).length, 0) / 1024
  const ok = sizeKb <= budget
  failed ||= !ok
  console.log(
    `${ok ? 'ok  ' : 'OVER'} ${ext.padEnd(4)} ${sizeKb.toFixed(1).padStart(6)} kB gzip (budget ${budget} kB)`,
  )
}
process.exit(failed ? 1 : 0)
