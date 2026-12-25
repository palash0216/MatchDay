import AxeBuilder from '@axe-core/playwright'
import type { Page } from '@playwright/test'
import { expect, playedSeason, test } from './fixtures'

// axe finds what a machine can find (contrast, labels, roles, landmarks…), roughly a
// third of all accessibility problems. Keyboard use and screen readers still need a person.
async function expectNoViolations(page: Page) {
  const results = await new AxeBuilder({ page })
    .withTags(['wcag2a', 'wcag2aa', 'wcag21a', 'wcag21aa'])
    .analyze()
  const summary = results.violations.map(
    (v) => `${v.id} (${v.impact}): ${v.help} — ${v.nodes.map((n) => n.target.join(' ')).join(', ')}`,
  )
  expect(summary).toEqual([])
}

test.describe('accessibility (axe, WCAG 2.1 AA)', () => {
  test('public pages', async ({ page, request }) => {
    const season = await playedSeason(request)
    for (const [path, ready] of [
      ['/', page.getByRole('heading', { name: 'Seasons' })],
      [`/seasons/${season.id}`, page.getByRole('table', { name: /Standings/ })],
      [`/seasons/${season.id}/matches?matchday=1`, page.getByRole('region').first()],
      [`/seasons/${season.id}/scorers`, page.getByRole('table', { name: /Top scorers/ })],
      ['/login', page.getByRole('button', { name: 'Log in' })],
      ['/no-such-page', page.getByRole('heading', { name: 'Not found' })],
    ] as const) {
      await test.step(path, async () => {
        await page.goto(path)
        await expect(ready).toBeVisible()
        await expectNoViolations(page)
      })
    }
  })

  test('admin pages', async ({ adminPage: page, request }) => {
    const season = await playedSeason(request)
    for (const [path, ready] of [
      ['/admin', page.getByRole('heading', { level: 1, name: 'Admin' })],
      ['/admin/imports', page.getByRole('table', { name: /Recent imports/ })],
      [`/seasons/${season.id}/forecast`, page.getByRole('button', { name: 'Run forecast' })],
    ] as const) {
      await test.step(path, async () => {
        await page.goto(path)
        await expect(ready).toBeVisible()
        await expectNoViolations(page)
      })
    }
  })
})
