import { expect, playedSeason, test } from './fixtures'

test.describe('admin', () => {
  test('a dry-run import finishes and the history shows it at once', async ({ adminPage: page }) => {
    await page.goto('/admin/imports')
    await page.getByLabel(/Dry run/).check()
    await page.getByRole('button', { name: 'Start import' }).click()
    await expect(page).toHaveURL(/\/admin\/imports\/\d+$/)
    const runId = page.url().split('/').pop()

    // offline (CI, sandbox) it fails, online it succeeds: either way it must FINISH
    const finished = page.getByText('Dry run finished — nothing was saved.').or(page.getByRole('alert'))
    await expect(finished).toBeVisible({ timeout: 60_000 })

    await page.getByRole('link', { name: 'Imports' }).click()
    const row = page
      .getByRole('table', { name: /Recent imports/ })
      .getByRole('row')
      .filter({
        has: page.getByRole('link', { name: runId, exact: true }),
      })
    // not "running" — checked immediately, without waiting for a reload (bug from #90)
    expect(await row.textContent()).not.toMatch(/running/)
    await expect(row).toContainText(/succeeded|failed/)
  })

  test('a forecast: bars in their own columns, seed exactly as the API sent it', async ({
    adminPage: page,
    request,
  }) => {
    const season = await playedSeason(request)
    await page.goto(`/seasons/${season.id}/forecast`)
    await page.getByLabel('Simulated seasons').selectOption('10000')
    await page.getByRole('button', { name: 'Run forecast' }).click()
    await expect(page.getByRole('button', { name: 'Run forecast' })).toBeEnabled({ timeout: 60_000 })
    const table = page.getByRole('table', { name: /Forecast/ })
    await expect(table.getByRole('row')).toHaveCount(season.teams + 1)

    // layout (jsdom computes none): every bar inside its own column — bug from #90
    for (const [column, bar] of [
      ['Title', '.bar--title'],
      ['Relegation', '.bar--relegation'],
    ] as const) {
      const header = await table.getByRole('columnheader', { name: column }).boundingBox()
      for (const box of await Promise.all((await table.locator(bar).all()).map((b) => b.boundingBox()))) {
        expect(box!.x).toBeGreaterThanOrEqual(header!.x - 1)
        expect(box!.x + box!.width).toBeLessThanOrEqual(header!.x + header!.width + 1)
      }
    }

    // the RAW JSON text: JSON.parse would round a too-large seed, exactly like the bug
    const raw = await (await request.get(`/api/v1/seasons/${season.id}/simulations/latest`)).text()
    const apiSeed = /"seed"\s*:\s*(\d+)/.exec(raw)![1]!
    expect(BigInt(apiSeed)).toBeLessThanOrEqual(BigInt(Number.MAX_SAFE_INTEGER))
    await expect(page.getByText(`seed ${apiSeed} `)).toBeVisible()
  })
})
