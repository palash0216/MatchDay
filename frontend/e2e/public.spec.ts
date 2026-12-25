import { expect, playedSeason, test } from './fixtures'

test.describe('public pages', () => {
  test('season list → season → standings with one row per team', async ({ page, request }) => {
    const season = await playedSeason(request)
    await page.goto('/')
    await expect(page.getByRole('heading', { level: 1, name: 'Seasons' })).toBeVisible()

    await page.locator(`a[href="/seasons/${season.id}"]`).first().click()
    await expect(page).toHaveURL(`/seasons/${season.id}`)
    await expect(page.getByRole('heading', { level: 1, name: season.name })).toBeVisible()
    const standings = page.getByRole('table', { name: /Standings/ })
    await expect(standings.getByRole('row')).toHaveCount(season.teams + 1) // + header row
  })

  test('the matchday lives in the URL: Next, reload and Back all keep it', async ({ page, request }) => {
    const season = await playedSeason(request)
    await page.goto(`/seasons/${season.id}/matches?matchday=1`)
    const select = page.getByLabel('Matchday')
    await expect(select).toHaveValue('1')
    await expect(page.getByRole('region').first()).toBeVisible() // a day with matches

    const next = page.getByRole('button', { name: 'Next →' })
    test.skip(await next.isDisabled(), 'season has only one matchday')
    await next.click()
    await expect(page).toHaveURL(/matchday=2/)
    await page.reload() // SPA fallback: the server answers deep links with index.html
    await expect(select).toHaveValue('2')
    await page.goBack()
    await expect(select).toHaveValue('1')
  })

  test('top scorers', async ({ page, request }) => {
    const season = await playedSeason(request)
    await page.goto(`/seasons/${season.id}/scorers`)
    const table = page.getByRole('table', { name: /Top scorers/ })
    await expect(table.getByRole('row').nth(1)).toBeVisible()
  })

  test('unknown pages and unknown seasons say "not found"', async ({ page }) => {
    await page.goto('/no-such-page')
    await expect(page.getByRole('heading', { level: 1, name: 'Not found' })).toBeVisible()
    await page.goto('/seasons/999999999')
    await expect(page.getByText(/not found/i).first()).toBeVisible()
  })
})
