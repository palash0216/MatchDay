import react from '@vitejs/plugin-react'
import type { Plugin } from 'vite'
import { defineConfig } from 'vitest/config'

// Content Security Policy for the BUILT app: only our own origin may provide scripts,
// styles, data and images. An injected <script> or a script from another site does
// not run, which takes the teeth out of most XSS (and protects the token in
// sessionStorage, ADR 0004). Only for the build: the dev server needs inline scripts
// for hot reload. frame-ancestors (clickjacking) only works as an HTTP header: the
// reverse proxy sets it in Phase 10.
export const CONTENT_SECURITY_POLICY = [
  "default-src 'self'",
  "script-src 'self'",
  "style-src 'self'",
  "img-src 'self' data:",
  "font-src 'self'",
  "connect-src 'self'",
  "object-src 'none'",
  "base-uri 'self'",
  "form-action 'self'",
].join('; ')

function contentSecurityPolicy(): Plugin {
  return {
    name: 'matchday-content-security-policy',
    apply: 'build',
    transformIndexHtml(html) {
      // after <meta charset>: the encoding declaration should come first
      return html.replace(
        '<meta charset="UTF-8" />',
        `<meta charset="UTF-8" />\n    <meta http-equiv="Content-Security-Policy" content="${CONTENT_SECURITY_POLICY}" />`,
      )
    },
  }
}

export default defineConfig({
  plugins: [react(), contentSecurityPolicy()],
  server: {
    // The browser only ever talks to the Vite dev server (port 5173). Requests to /api
    // are forwarded to the backend, so for the browser everything is the SAME origin:
    // no CORS needed. In production a reverse proxy does the same (Phase 10).
    proxy: {
      '/api': 'http://127.0.0.1:8080',
    },
  },
  test: {
    environment: 'jsdom',
    environmentOptions: { jsdom: { url: 'http://localhost:5173' } },
    setupFiles: ['./src/test/setup.ts'],
    css: false,
    // unit/component tests only; e2e/*.spec.ts run in a real browser (Playwright)
    include: ['src/**/*.test.{ts,tsx}'],
    coverage: {
      provider: 'v8',
      include: ['src/**/*.{ts,tsx}'],
      exclude: ['src/**/*.test.{ts,tsx}', 'src/test/**', 'src/api/schema.d.ts', 'src/main.tsx'],
      reporter: ['text-summary', 'html'],
      // a little below today's numbers (Dec 2026: 94 % lines, 83 % branches): a drop
      // fails `npm run test:coverage`; raise them when coverage grows
      thresholds: { lines: 90, statements: 88, functions: 88, branches: 80 },
    },
  },
})
