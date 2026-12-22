import react from '@vitejs/plugin-react'
import { defineConfig } from 'vitest/config'

export default defineConfig({
  plugins: [react()],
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
  },
})
