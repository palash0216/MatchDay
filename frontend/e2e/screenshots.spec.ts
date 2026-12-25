import { expect, playedSeason, test } from './fixtures'

/**
 * Not a test: makes the README screenshots (docs/images/*.png) from whatever data the
 * backend has. Run with `npm run screenshots` (sets SCREENSHOTS=1); a normal e2e run
 * skips this file. Best with a full imported season.
 */
const out = (name: string) => `../docs/images/${name}.png`

test.describe('README screenshots', () => {
  test.skip(!process.env.SCREENSHOTS, 'only with `npm run screenshots`')
  test.use({ viewport: { width: 1100, height: 720 } })

  test('public pages', async ({ page, request }) => {
    const season = await playedSeason(request)
    await page.goto('/')
    await expect(page.locator('.season-card').first()).toBeVisible()
    await page.screenshot({ path: out('seasons') })

    await page.goto(`/seasons/${season.id}`)
    await expect(page.getByRole('table', { name: /Standings/ })).toBeVisible()
    await page.screenshot({ path: out('standings') })

    await page.goto(`/seasons/${season.id}/matches?matchday=1`)
    await expect(page.getByRole('region').first()).toBeVisible()
    await page.screenshot({ path: out('matches') })
  })

  test('admin pages', async ({ adminPage: page, request }) => {
    const season = await playedSeason(request)
    await page.goto(`/seasons/${season.id}/forecast`)
    const table = page.getByRole('table', { name: /Forecast/ })
    if (!(await table.isVisible())) {
      await page.getByLabel('Simulated seasons').selectOption('100000')
      await page.getByRole('button', { name: 'Run forecast' }).click()
    }
    await expect(table).toBeVisible({ timeout: 60_000 })
    await page.screenshot({ path: out('forecast') })

    await page.goto('/admin/imports')
    await expect(page.getByRole('table', { name: /Recent imports/ })).toBeVisible()
    await page.screenshot({ path: out('imports') })
  })
})
