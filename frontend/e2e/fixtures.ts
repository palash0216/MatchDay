import { test as base, expect, type APIRequestContext, type Page } from '@playwright/test'

export { expect }

export interface Season {
  id: number
  name: string
  teams: number
  status: string
  matches: { total: number; finished: number }
}

export const admin = {
  email: process.env.E2E_ADMIN_EMAIL ?? '',
  password: process.env.E2E_ADMIN_PASSWORD ?? '',
}
export const hasAdmin = admin.email !== '' && admin.password !== ''

/** A season with finished matches, so every tab has content */
export async function playedSeason(request: APIRequestContext): Promise<Season> {
  const seasons = (await (await request.get('/api/v1/seasons')).json()) as Season[]
  const season = seasons.find((s) => s.matches.finished > 0)
  if (!season) throw new Error('no season with finished matches')
  return season
}

interface Fixtures {
  /** a page that is already logged in as admin (token via the API, not the form) */
  adminPage: Page
  /** fails the test on any CSP violation or uncaught JavaScript error */
  browserProblems: string[]
}

export const test = base.extend<Fixtures>({
  // 'provide' is Playwright's usual 'use' callback, renamed so the React Hooks lint
  // rule does not mistake it for React's use()
  browserProblems: [
    async ({ page }, provide) => {
      const problems: string[] = []
      page.on('console', (message) => {
        const text = message.text()
        // a failed request (e.g. the deliberate wrong-password 401) is not a bug
        if (/Content Security Policy|Refused to/.test(text)) problems.push(`CSP: ${text}`)
        else if (message.type() === 'error' && !/Failed to load resource/.test(text)) problems.push(text)
      })
      page.on('pageerror', (error) => problems.push(`uncaught: ${error.message}`))
      await provide(problems)
      expect(problems, 'CSP violations or JavaScript errors in the browser').toEqual([])
    },
    { auto: true },
  ],

  adminPage: async ({ page, request }, provide) => {
    test.skip(!hasAdmin, 'set E2E_ADMIN_EMAIL and E2E_ADMIN_PASSWORD (see e2e/README.md)')
    const response = await request.post('/api/v1/auth/login', { data: admin })
    expect(response.status(), 'admin login via API').toBe(200)
    const { accessToken, expiresIn } = (await response.json()) as { accessToken: string; expiresIn: number }
    // same format as src/api/session.ts; set before any page script runs
    await page.addInitScript(
      ([token, expiresAt]) =>
        sessionStorage.setItem('matchday.session', JSON.stringify({ token, expiresAt })),
      [accessToken, Date.now() + expiresIn * 1000] as const,
    )
    await provide(page)
  },
})
