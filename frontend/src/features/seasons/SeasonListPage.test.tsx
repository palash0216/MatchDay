import { screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'
import { describe, expect, it } from 'vitest'
import { handMadeSeason, importedSeason } from '../../test/fixtures'
import { renderRoute } from '../../test/render'
import { server } from '../../test/server'

const SEASONS = '*/api/v1/seasons'

describe('season list (/)', () => {
  it('shows a placeholder while loading, then every season as a link', async () => {
    server.use(http.get(SEASONS, () => HttpResponse.json([importedSeason, handMadeSeason])))
    renderRoute('/')

    // the skeleton announces itself to screen readers (the header badge is a status too)
    expect(screen.getByText('Loading seasons').closest('[role="status"]')).toBeInTheDocument()

    const imported = await screen.findByRole('link', { name: /1\. Fußball-Bundesliga 2024\/25/ })
    expect(imported).toHaveAttribute('href', '/seasons/3')
    expect(within(imported).getByText('finished')).toBeInTheDocument()
    expect(within(imported).getByText('imported from OpenLigaDB')).toBeInTheDocument()
    expect(within(imported).getByText(/12 of 12 matches played/)).toBeInTheDocument()

    const handMade = screen.getByRole('link', { name: /Kreisliga Weimar 2026\/27/ })
    expect(within(handMade).queryByText('imported from OpenLigaDB')).not.toBeInTheDocument()
    expect(within(handMade).getByText(/no matches yet/)).toBeInTheDocument()
  })

  it('explains what to do when there are no seasons', async () => {
    server.use(http.get(SEASONS, () => HttpResponse.json([])))
    renderRoute('/')
    expect(await screen.findByText(/No seasons yet/)).toBeInTheDocument()
  })

  it('shows an error with a retry button that loads again', async () => {
    let calls = 0
    server.use(
      http.get(SEASONS, () => {
        calls += 1
        return calls === 1
          ? HttpResponse.json(
              { type: 'https://matchday.dev/errors/unavailable', title: 'Unavailable', status: 503 },
              { status: 503 },
            )
          : HttpResponse.json([importedSeason])
      }),
    )
    renderRoute('/')

    const alert = await screen.findByRole('alert')
    expect(alert).toHaveTextContent('The server had a problem')
    await userEvent.click(within(alert).getByRole('button', { name: 'Try again' }))
    expect(await screen.findByRole('link', { name: /2024\/25/ })).toBeInTheDocument()
    expect(calls).toBe(2)
  })

  it('says so when the server cannot be reached at all', async () => {
    server.use(http.get(SEASONS, () => HttpResponse.error()))
    renderRoute('/')
    expect(await screen.findByRole('alert')).toHaveTextContent('not reachable')
  })
})

describe('unknown pages', () => {
  it('shows "not found" with a way back', async () => {
    renderRoute('/no/such/page')
    expect(await screen.findByRole('heading', { name: 'Not found' })).toBeInTheDocument()
    expect(screen.getByRole('link', { name: 'Back to all seasons' })).toHaveAttribute('href', '/')
  })
})
