import { screen, waitFor, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'
import { afterEach, beforeEach, describe, expect, it } from 'vitest'
import { loggedInAs } from '../../test/auth'
import { renderRoute } from '../../test/render'
import { server } from '../../test/server'
import { pollDelay, polling, validateImportForm } from './importRules'
import type { ImportRunDetails } from './queries'

function run(overrides: Partial<ImportRunDetails> = {}): ImportRunDetails {
  return {
    id: 17,
    source: 'openligadb',
    league: 'bl1',
    season: 2024,
    dryRun: false,
    status: 'RUNNING',
    startedBy: 1,
    startedAt: '2026-12-25T08:00:00Z',
    finishedAt: null,
    counts: { created: 0, updated: 0, unchanged: 0, skipped: 0 },
    error: null,
    issues: [],
    ...overrides,
  }
}

const succeeded = run({
  status: 'SUCCEEDED',
  finishedAt: '2026-12-25T08:00:04Z',
  counts: { created: 1565, updated: 0, unchanged: 0, skipped: 2 },
  issues: [
    {
      externalId: '72343',
      reason: 'goals not imported: goal 122542: scorer and minute not entered in OpenLigaDB',
    },
    { externalId: null, reason: 'team without a valid teamId' },
  ],
})

const saved = { ...polling }
beforeEach(() => {
  polling.initialMs = 10 // poll fast in tests; the real values are 1 s .. 5 s
  polling.maxMs = 30
  loggedInAs(['ADMIN'])
  server.use(http.get('*/api/v1/imports', () => HttpResponse.json([])))
})
afterEach(() => Object.assign(polling, saved))

async function fill(league: string, season: string, dryRun = false) {
  const leagueInput = await screen.findByLabelText('League')
  await userEvent.clear(leagueInput)
  await userEvent.type(leagueInput, league)
  const seasonInput = screen.getByLabelText('Season')
  await userEvent.clear(seasonInput)
  await userEvent.type(seasonInput, season)
  if (dryRun) await userEvent.click(screen.getByLabelText(/Dry run/))
  await userEvent.click(screen.getByRole('button', { name: 'Start import' }))
}

describe('starting an import', () => {
  it('sends the request, then follows the run from RUNNING to SUCCEEDED', async () => {
    let body: unknown
    let polls = 0
    server.use(
      http.post('*/api/v1/imports', async ({ request }) => {
        body = await request.json()
        return HttpResponse.json(run(), { status: 202, headers: { Location: '/api/v1/imports/17' } })
      }),
      http.get('*/api/v1/imports/17', () => {
        polls += 1
        return HttpResponse.json(polls < 3 ? run() : succeeded)
      }),
    )
    const { router } = renderRoute('/admin/imports')
    await fill('bl1', '2024', true)

    expect(body).toEqual({ league: 'bl1', season: 2024, dryRun: true })
    await waitFor(() => expect(router.state.location.pathname).toBe('/admin/imports/17'))
    expect(await screen.findByText(/this page updates itself/)).toBeInTheDocument()

    expect(await screen.findByText('Import finished.')).toBeInTheDocument()
    const counts = screen.getByText('created').closest('div')!
    expect(within(counts).getByText('1565')).toBeInTheDocument()
    expect(screen.getByRole('heading', { name: 'Skipped records (2)' })).toBeInTheDocument()
    expect(screen.getByText(/scorer and minute not entered/)).toBeInTheDocument()
    expect(polls).toBe(3)

    await new Promise((resolve) => setTimeout(resolve, 100)) // several poll intervals
    expect(polls).toBe(3) // finished: no more requests
  })

  it('stops polling when the admin leaves the page', async () => {
    let polls = 0
    server.use(
      http.get('*/api/v1/imports/17', () => {
        polls += 1
        return HttpResponse.json(run()) // runs "forever"
      }),
    )
    const { router } = renderRoute('/admin/imports/17')
    await waitFor(() => expect(polls).toBeGreaterThanOrEqual(2)) // it is polling
    await router.navigate('/admin')
    await screen.findByRole('heading', { name: 'Admin' })
    const afterLeaving = polls
    await new Promise((resolve) => setTimeout(resolve, 150))
    expect(polls).toBe(afterLeaving)
  })

  it('validates in the browser and sends nothing for invalid input', async () => {
    let requests = 0
    server.use(
      http.post('*/api/v1/imports', () => {
        requests += 1
        return HttpResponse.json(run(), { status: 202 })
      }),
    )
    renderRoute('/admin/imports')
    await fill('BL1', '1900')
    expect(screen.getByText(/1–20 lowercase letters or digits/)).toBeInTheDocument()
    expect(screen.getByText(/1963–2100/)).toBeInTheDocument()
    expect(screen.getByLabelText('League')).toHaveAttribute('aria-invalid', 'true')
    expect(requests).toBe(0)
  })

  it('explains an import that is already running (409)', async () => {
    server.use(
      http.post('*/api/v1/imports', () =>
        HttpResponse.json(
          {
            type: 'https://matchday.dev/errors/import-already-running',
            title: 'Import already running',
            status: 409,
          },
          { status: 409 },
        ),
      ),
    )
    renderRoute('/admin/imports')
    await fill('bl1', '2024')
    expect(await screen.findByRole('alert')).toHaveTextContent('An import of bl1 2024 is already running')
  })

  it('says how long to wait when the queue is full (429)', async () => {
    server.use(
      http.post('*/api/v1/imports', () =>
        HttpResponse.json(
          { type: 'https://matchday.dev/errors/import-queue-full', title: 'Too many imports', status: 429 },
          { status: 429, headers: { 'Retry-After': '60' } },
        ),
      ),
    )
    renderRoute('/admin/imports')
    await fill('bl1', '2024')
    expect(await screen.findByRole('alert')).toHaveTextContent('Try again in 60 seconds')
  })
})

describe('import results and history', () => {
  it('shows why a run failed and that nothing was saved', async () => {
    server.use(
      http.get('*/api/v1/imports/17', () =>
        HttpResponse.json(
          run({
            status: 'FAILED',
            finishedAt: '2026-12-25T08:00:09Z',
            error: 'timeout for /getmatchdata/bl1/2024 after 3 attempts',
          }),
        ),
      ),
    )
    renderRoute('/admin/imports/17')
    const alert = await screen.findByRole('alert')
    expect(alert).toHaveTextContent('Nothing was saved')
    expect(alert).toHaveTextContent('timeout for /getmatchdata/bl1/2024 after 3 attempts')
  })

  // Found in the browser: back in the history, a finished run still said "running"
  // (the list came from the cache)
  it('refreshes the history as soon as the watched run finishes', async () => {
    let finished = false
    server.use(
      http.get('*/api/v1/imports', () => HttpResponse.json([finished ? succeeded : run()])),
      http.get('*/api/v1/imports/17', () => {
        finished = true
        return HttpResponse.json(succeeded)
      }),
    )
    const { router } = renderRoute('/admin/imports')
    const before = await screen.findByRole('table', { name: /Recent imports/ })
    expect(await within(before).findByText('running')).toBeInTheDocument()

    await router.navigate('/admin/imports/17')
    expect(await screen.findByText('Import finished.')).toBeInTheDocument()
    await router.navigate('/admin/imports')
    // look inside the history table: the run page also had a "succeeded" badge.
    // getBy (no waiting): correct at once, not only after the list was reloaded
    const after = await screen.findByRole('table', { name: /Recent imports/ })
    expect(within(after).getByText('succeeded')).toBeInTheDocument()
    expect(within(after).queryByText('running')).not.toBeInTheDocument()
  })

  it('lists recent runs with status and links', async () => {
    server.use(
      http.get('*/api/v1/imports', () =>
        HttpResponse.json([
          run({
            id: 5,
            status: 'SUCCEEDED',
            counts: { created: 0, updated: 0, unchanged: 1565, skipped: 15 },
          }),
          run({ id: 4, status: 'FAILED', dryRun: true }),
        ]),
      ),
    )
    renderRoute('/admin/imports')
    const table = await screen.findByRole('table', { name: /Recent imports/ })
    const rows = within(table).getAllByRole('row').slice(1)
    expect(rows[0]).toHaveTextContent('succeeded')
    expect(rows[0]).toHaveTextContent('1565 unchanged · 15 skipped')
    expect(within(rows[0]!).getByRole('link', { name: '5' })).toHaveAttribute('href', '/admin/imports/5')
    expect(rows[1]).toHaveTextContent('dry run')
    expect(rows[1]).toHaveTextContent('failed')
  })

  it('shows "not found" for an unknown run', async () => {
    server.use(
      http.get('*/api/v1/imports/999', () =>
        HttpResponse.json(
          { type: 'x/import-not-found', title: 'Import not found', status: 404 },
          { status: 404 },
        ),
      ),
    )
    renderRoute('/admin/imports/999')
    expect(await screen.findByText(/This import does not exist/)).toBeInTheDocument()
  })

  it('is only for admins', async () => {
    loggedInAs(['COACH'], 'Rita Coach')
    renderRoute('/admin/imports')
    expect(await screen.findByRole('heading', { name: 'Not allowed' })).toBeInTheDocument()
  })
})

describe('rules', () => {
  it('mirror the API', () => {
    expect(validateImportForm({ league: 'bl1', season: '2024', dryRun: false })).toEqual({})
    expect(validateImportForm({ league: 'bl1/../x', season: '2024', dryRun: false }).league).toBeDefined()
    expect(validateImportForm({ league: 'bl1', season: '24', dryRun: false }).season).toBeDefined()
    expect(validateImportForm({ league: 'bl1', season: '2101', dryRun: false }).season).toBeDefined()
  })

  it('poll quickly at first, then less often', () => {
    Object.assign(polling, { initialMs: 1000, maxMs: 5000 })
    expect([1, 2, 3, 4, 5, 10].map(pollDelay)).toEqual([1000, 1500, 2250, 3375, 5000, 5000])
  })
})
