import { screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'
import { beforeEach, describe, expect, it } from 'vitest'
import {
  bayern,
  bochum,
  importedSeason,
  kiel,
  leverkusen,
  match,
  page,
  scorers,
  standings,
} from '../../test/fixtures'
import { renderRoute } from '../../test/render'
import { server } from '../../test/server'

const notFound = () =>
  HttpResponse.json(
    { type: 'https://matchday.dev/errors/season-not-found', title: 'Season not found', status: 404 },
    { status: 404 },
  )

// The matchdays the tests ask for, to check which one the page requested
let requestedMatchdays: string[] = []

beforeEach(() => {
  requestedMatchdays = []
  server.use(
    http.get('*/api/v1/seasons/3', () => HttpResponse.json(importedSeason)),
    http.get('*/api/v1/seasons/3/standings', () => HttpResponse.json(standings)),
    http.get('*/api/v1/seasons/3/top-scorers', () => HttpResponse.json(scorers)),
    http.get('*/api/v1/seasons/3/matches', ({ request }) => {
      const matchday = new URL(request.url).searchParams.get('matchday') ?? ''
      requestedMatchdays.push(matchday)
      if (matchday === '6') {
        return HttpResponse.json(
          page([
            match(11, 6, bayern, kiel, '2025-05-17T13:30:00Z', [4, 0]),
            match(12, 6, bochum, leverkusen, '2025-05-17T13:30:00Z', [1, 2]),
          ]),
        )
      }
      if (matchday === '5') {
        return HttpResponse.json(page([match(9, 5, kiel, bayern, '2025-05-10T16:30:00Z')]))
      }
      return HttpResponse.json(page([]))
    }),
  )
})

describe('season page: standings (default tab)', () => {
  it('shows league, season, status and the table', async () => {
    renderRoute('/seasons/3')
    expect(await screen.findByRole('heading', { level: 1, name: /2024\/25/ })).toBeInTheDocument()
    expect(screen.getByText('1. Fußball-Bundesliga')).toBeInTheDocument()
    expect(screen.getByRole('link', { name: 'Standings' })).toHaveAttribute('aria-current', 'page')

    const table = await screen.findByRole('table', { name: /Standings 1\. Fußball-Bundesliga 2024\/25/ })
    const rows = within(table).getAllByRole('row').slice(1) // without the header
    expect(rows).toHaveLength(4)
    expect(within(rows[0]!).getByRole('rowheader')).toHaveTextContent('FC Bayern München')
    expect(rows[0]).toHaveTextContent('+14') // goal difference with sign
    expect(rows[0]).toHaveTextContent('16') // points
  })

  it('marks the relegation zone visibly AND for screen readers', async () => {
    renderRoute('/seasons/3')
    const table = await screen.findByRole('table')
    const rows = within(table).getAllByRole('row').slice(1)
    expect(rows.map((r) => r.classList.contains('relegation'))).toEqual([false, false, true, true])
    expect(within(table).getAllByText('(relegation zone)')).toHaveLength(2)
    expect(screen.getByText(/Relegation zone \(last 2\)/)).toBeInTheDocument()
  })

  it('shows an empty state for a season without teams', async () => {
    server.use(http.get('*/api/v1/seasons/3/standings', () => HttpResponse.json([])))
    renderRoute('/seasons/3')
    expect(await screen.findByText('No teams in this season yet.')).toBeInTheDocument()
  })

  it('shows an error only in the tab, the header stays', async () => {
    server.use(http.get('*/api/v1/seasons/3/standings', () => HttpResponse.error()))
    renderRoute('/seasons/3')
    expect(await screen.findByRole('alert')).toHaveTextContent('not reachable')
    expect(screen.getByRole('heading', { level: 1, name: /2024\/25/ })).toBeInTheDocument()
  })
})

describe('season page: matches', () => {
  it('opens a finished season at its last matchday, grouped by day', async () => {
    renderRoute('/seasons/3/matches')
    const bayernKiel = await screen.findByText('FC Bayern München')
    const row = bayernKiel.closest('li')!
    expect(row).toHaveTextContent('4 : 0')
    expect(within(row).getByRole('time')).toHaveAttribute('dateTime', '2025-05-17T13:30:00Z')
    expect(requestedMatchdays).toEqual(['6']) // 4 teams -> 6 matchdays -> the last
    expect(screen.getByRole('combobox', { name: 'Matchday' })).toHaveValue('6')
    expect(screen.getByRole('button', { name: 'Next →' })).toBeDisabled()
    expect(screen.getAllByRole('region')).toHaveLength(1) // both matches on one day
  })

  it('moves between matchdays and keeps the matchday in the URL', async () => {
    const { router } = renderRoute('/seasons/3/matches')
    await screen.findByText('FC Bayern München')
    await userEvent.click(screen.getByRole('button', { name: '← Previous' }))

    expect(await screen.findByText('– : –')).toBeInTheDocument() // not played yet
    expect(router.state.location.search).toBe('?matchday=5')
    expect(requestedMatchdays).toEqual(['6', '5'])
  })

  it('reads the matchday from the URL', async () => {
    renderRoute('/seasons/3/matches?matchday=5')
    expect(await screen.findByText('– : –')).toBeInTheDocument()
    expect(requestedMatchdays).toEqual(['5'])
  })

  it('ignores a matchday that does not exist and opens the default one', async () => {
    renderRoute('/seasons/3/matches?matchday=99')
    expect(await screen.findByText('4 : 0')).toBeInTheDocument()
    expect(requestedMatchdays).toEqual(['6']) // never asked the API for 99
  })

  it('shows an empty state for a matchday without matches', async () => {
    renderRoute('/seasons/3/matches?matchday=1')
    expect(await screen.findByText('No matches on matchday 1.')).toBeInTheDocument()
  })
})

describe('season page: top scorers', () => {
  it('lists scorers, also with only one name', async () => {
    renderRoute('/seasons/3/scorers')
    const table = await screen.findByRole('table', { name: /Top scorers/ })
    expect(within(table).getByRole('rowheader', { name: 'H. Kane' })).toBeInTheDocument()
    expect(within(table).getByRole('rowheader', { name: 'Florian Wirtz' })).toBeInTheDocument()
    expect(screen.getByRole('link', { name: 'Top scorers' })).toHaveAttribute('aria-current', 'page')
  })

  it('shows an empty state when nobody scored yet', async () => {
    server.use(http.get('*/api/v1/seasons/3/top-scorers', () => HttpResponse.json([])))
    renderRoute('/seasons/3/scorers')
    expect(await screen.findByText('No goals recorded yet.')).toBeInTheDocument()
  })
})

describe('season page: unknown seasons', () => {
  it('shows "not found" for a season the API does not know', async () => {
    server.use(http.get('*/api/v1/seasons/999', notFound))
    renderRoute('/seasons/999')
    expect(await screen.findByRole('heading', { name: 'Not found' })).toBeInTheDocument()
    expect(screen.getByText(/This season does not exist/)).toBeInTheDocument()
  })

  it('does not even ask the API for an id like "abc"', async () => {
    renderRoute('/seasons/abc')
    expect(await screen.findByRole('heading', { name: 'Not found' })).toBeInTheDocument()
    // no handler for /seasons/abc or /seasons/0: a request would fail the test
  })
})
