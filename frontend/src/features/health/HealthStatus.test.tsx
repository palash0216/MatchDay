import { screen } from '@testing-library/react'
import { http, HttpResponse } from 'msw'
import { describe, expect, it } from 'vitest'
import { server } from '../../test/server'
import { renderWithQuery } from '../../test/render'
import { HealthStatus } from './HealthStatus'

const READY = '*/api/v1/health/ready'

function notReady(body: Record<string, unknown>) {
  server.use(http.get(READY, () => HttpResponse.json({ version: '0.8.0', ...body }, { status: 503 })))
}

describe('HealthStatus', () => {
  it('shows the API version and an up database', async () => {
    server.use(
      http.get(READY, () =>
        HttpResponse.json({
          status: 'ok',
          database: 'up',
          schema: { current: 3, required: 3 },
          version: '0.8.0',
        }),
      ),
    )
    renderWithQuery(<HealthStatus />)
    expect(screen.getByRole('status')).toHaveTextContent('Checking the server')
    expect(await screen.findByText('API 0.8.0 · database up')).toBeInTheDocument()
  })

  it('treats 503 as "server up, not ready" and shows the reason from the server', async () => {
    notReady({ status: 'unavailable', database: 'down', reason: 'database unreachable' })
    renderWithQuery(<HealthStatus />)
    expect(await screen.findByText('API 0.8.0 · database unreachable')).toHaveClass('status--warn')
  })

  // The database is UP here: "database down" would send someone to debug the wrong thing
  it('a schema behind the code is not reported as a database problem', async () => {
    const reason = 'database schema is at V2, this server needs V3: run matchday-migrate'
    notReady({ status: 'unavailable', database: 'up', schema: { current: 2, required: 3 }, reason })
    renderWithQuery(<HealthStatus />)
    expect(await screen.findByText(`API 0.8.0 · ${reason}`)).toBeInTheDocument()
    expect(screen.queryByText(/database down/)).not.toBeInTheDocument()
  })

  it('shows a shutting-down server, with the reason as tooltip in the compact form', async () => {
    notReady({ status: 'shutting-down', reason: 'shutting down' })
    renderWithQuery(<HealthStatus compact />)
    expect(await screen.findByText('API not ready')).toHaveAttribute('title', 'shutting down')
  })

  it('says so when the API cannot be reached', async () => {
    server.use(http.get(READY, () => HttpResponse.error()))
    renderWithQuery(<HealthStatus />)
    expect(await screen.findByText(/API not reachable/)).toHaveClass('status--down')
  })
})
