import { screen } from '@testing-library/react'
import { http, HttpResponse } from 'msw'
import { describe, expect, it } from 'vitest'
import { server } from '../../test/server'
import { renderWithQuery } from '../../test/render'
import { HealthStatus } from './HealthStatus'

const READY = '*/api/v1/health/ready'

describe('HealthStatus', () => {
  it('shows the API version and an up database', async () => {
    server.use(http.get(READY, () => HttpResponse.json({ status: 'ok', database: 'up', version: '0.6.0' })))
    renderWithQuery(<HealthStatus />)
    expect(screen.getByRole('status')).toHaveTextContent('Checking the server')
    expect(await screen.findByText('API 0.6.0 · database up')).toBeInTheDocument()
  })

  it('treats 503 as "server up, database down"', async () => {
    server.use(
      http.get(READY, () =>
        HttpResponse.json({ status: 'unavailable', database: 'down', version: '0.6.0' }, { status: 503 }),
      ),
    )
    renderWithQuery(<HealthStatus />)
    expect(await screen.findByText(/database down/)).toHaveClass('status--warn')
  })

  it('says so when the API cannot be reached', async () => {
    server.use(http.get(READY, () => HttpResponse.error()))
    renderWithQuery(<HealthStatus />)
    expect(await screen.findByText(/API not reachable/)).toHaveClass('status--down')
  })
})
