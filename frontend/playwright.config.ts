import { defineConfig, devices } from '@playwright/test'

/**
 * End-to-end tests: the PRODUCTION build (with its CSP) in a real browser, against
 * the real backend. Start the backend first (see e2e/README.md); Playwright starts
 * the frontend itself (`vite preview`, which forwards /api to 127.0.0.1:8080).
 */
const baseURL = 'http://127.0.0.1:4173'

export default defineConfig({
  testDir: 'e2e',
  // one worker: all tests share one backend and one database (forecasts and
  // imports change data), so running them in parallel would make them flaky
  workers: 1,
  forbidOnly: !!process.env.CI,
  retries: process.env.CI ? 1 : 0,
  reporter: [['list'], ['html', { open: 'never', outputFolder: 'playwright-report' }]],
  globalSetup: './e2e/global-setup.ts',
  use: {
    baseURL,
    locale: 'en-US',
    timezoneId: 'Europe/Berlin',
    trace: 'retain-on-failure',
    screenshot: 'only-on-failure',
  },
  projects: [
    {
      name: 'chromium',
      use: {
        ...devices['Desktop Chrome'],
        // normally Playwright's own Chromium (`npx playwright install chromium`);
        // set PLAYWRIGHT_CHROMIUM_PATH to use another Chrome instead
        launchOptions: { executablePath: process.env.PLAYWRIGHT_CHROMIUM_PATH || undefined },
      },
    },
  ],
  webServer: {
    command: 'npm run build && npx vite preview --port 4173 --strictPort',
    url: baseURL,
    reuseExistingServer: !process.env.CI,
    timeout: 120_000,
  },
})
