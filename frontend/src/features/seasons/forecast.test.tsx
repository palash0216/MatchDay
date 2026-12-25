import { screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'
import { beforeEach, describe, expect, it } from 'vitest'
import { loggedInAs } from '../../test/auth'
import { bayern, bochum, importedSeason, kiel, leverkusen } from '../../test/fixtures'
import { renderRoute } from '../../test/render'
import { server } from '../../test/server'
import { formatProbability } from './format'

const runningSeason = { ...importedSeason, status: 'RUNNING' as const }

function simulation(seed = 42) {
  const result = (team: { id: number; name: string }, pTitle: number, pRelegation: number, pos: number) => ({
    team,
    pTitle,
    pRelegation,
    expectedPoints: 60 - pos * 10,
    averagePosition: pos,
    positionProbabilities: [pTitle, 0, 0, pRelegation],
  })
  return {
    id: 9,
    seasonId: 3,
    iterations: 100_000,
    seed,
    createdAt: '2026-12-25T08:10:00Z',
    durationMs: 812,
    results: [
      result(bayern, 0.8123, 0, 1.2),
      result(leverkusen, 0.1876, 0.00004, 1.9),
      result(kiel, 0.0001, 0.61, 3.4),
      result(bochum, 0, 0.98, 3.5),
    ],
  }
}

const noForecast = () =>
  HttpResponse.json({ type: 'x/simulation-not-found', title: 'No simulation', status: 404 }, { status: 404 })

beforeEach(() => {
  server.use(http.get('*/api/v1/seasons/3', () => HttpResponse.json(runningSeason)))
})

describe('forecast tab', () => {
  // The browser once showed 5998818858655920000 (rounded). Since API 0.7.1 seeds stay
  // <= 2^53 - 1, and those arrive in JavaScript exactly, digit for digit.
  it('shows the largest allowed seed exactly', async () => {
    server.use(
      http.get('*/api/v1/seasons/3/simulations/latest', () =>
        HttpResponse.json(simulation(Number.MAX_SAFE_INTEGER)),
      ),
    )
    renderRoute('/seasons/3/forecast')
    expect(await screen.findByText(/seed 9007199254740991 /)).toBeInTheDocument()
  })

  it('shows the latest forecast to everyone, as a table with bars', async () => {
    server.use(http.get('*/api/v1/seasons/3/simulations/latest', () => HttpResponse.json(simulation())))
    renderRoute('/seasons/3/forecast')

    const table = await screen.findByRole('table', { name: /Forecast for 2024\/25/ })
    const rows = within(table).getAllByRole('row').slice(1)
    expect(rows).toHaveLength(4)
    expect(rows[0]).toHaveTextContent('FC Bayern München')
    // the visible text, not formatProbability(...) again: comparing the function with
    // itself would pass even if it were wrong
    expect(rows[0]).toHaveTextContent(/81\.2\s?%/)
    expect(rows[1]).toHaveTextContent(/< 0\.1\s?%/) // a tiny chance, not "0 %"
    expect(rows[3]).toHaveTextContent(/98\s?%/)
    expect(screen.getByText(/100,000 simulated seasons · seed 42/)).toBeInTheDocument()
    expect(screen.queryByRole('button', { name: 'Run forecast' })).not.toBeInTheDocument() // not an admin
  })

  it('says when there is no forecast yet', async () => {
    server.use(http.get('*/api/v1/seasons/3/simulations/latest', noForecast))
    renderRoute('/seasons/3/forecast')
    expect(
      await screen.findByText(/No forecast for this season yet\. An admin can run one\./),
    ).toBeInTheDocument()
  })

  it('lets an admin run one and shows it without reloading', async () => {
    loggedInAs(['ADMIN'])
    let body: unknown
    server.use(
      http.get('*/api/v1/seasons/3/simulations/latest', noForecast),
      http.post('*/api/v1/seasons/3/simulations', async ({ request }) => {
        body = await request.json()
        return HttpResponse.json(simulation(7), { status: 201 })
      }),
    )
    renderRoute('/seasons/3/forecast')
    expect(await screen.findByText(/Run one above/)).toBeInTheDocument()

    await userEvent.selectOptions(screen.getByLabelText('Simulated seasons'), '1000000')
    await userEvent.click(screen.getByRole('button', { name: 'Run forecast' }))

    expect(await screen.findByText(/seed 7/)).toBeInTheDocument()
    expect(body).toEqual({ iterations: 1_000_000 })
  })

  it("shows the server's reason when a season cannot be simulated (422)", async () => {
    loggedInAs(['ADMIN'])
    server.use(
      http.get('*/api/v1/seasons/3/simulations/latest', noForecast),
      http.post('*/api/v1/seasons/3/simulations', () =>
        HttpResponse.json(
          {
            type: 'x/unprocessable',
            title: 'Unprocessable',
            status: 422,
            detail: 'The season has no fixtures yet.',
          },
          { status: 422 },
        ),
      ),
    )
    renderRoute('/seasons/3/forecast')
    await userEvent.click(await screen.findByRole('button', { name: 'Run forecast' }))
    expect(await screen.findByRole('alert')).toHaveTextContent('The season has no fixtures yet.')
  })
})

describe('formatProbability', () => {
  it('never rounds a chance away', () => {
    expect(formatProbability(0.4213, { locale: 'en-GB' })).toBe('42.1%')
    expect(formatProbability(0, { locale: 'en-GB' })).toBe('0%')
    expect(formatProbability(1, { locale: 'en-GB' })).toBe('100%')
    expect(formatProbability(0.00004, { locale: 'en-GB' })).toBe('< 0.1%')
    expect(formatProbability(0.99996, { locale: 'en-GB' })).toBe('> 99.9%')
  })
})
