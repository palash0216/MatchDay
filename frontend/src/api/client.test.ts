import { http, HttpResponse } from 'msw'
import { describe, expect, it } from 'vitest'
import { server } from '../test/server'
import { api, ApiError, isProblem, unwrap } from './client'

describe('unwrap', () => {
  it('returns the body of a successful call', async () => {
    server.use(http.get('*/api/v1/health', () => HttpResponse.json({ status: 'ok', version: '0.6.0' })))
    await expect(unwrap(api.GET('/health'))).resolves.toEqual({ status: 'ok', version: '0.6.0' })
  })

  it('turns Problem JSON into an ApiError with status, detail and short type', async () => {
    server.use(
      http.get('*/api/v1/clubs/:clubId', () =>
        HttpResponse.json(
          {
            type: 'https://matchday.dev/errors/club-not-found',
            title: 'Club not found',
            status: 404,
            detail: 'No club 7.',
          },
          { status: 404, headers: { 'Content-Type': 'application/problem+json' } },
        ),
      ),
    )
    const error = await unwrap(api.GET('/clubs/{clubId}', { params: { path: { clubId: 7 } } })).catch(
      (e: unknown) => e,
    )
    expect(error).toBeInstanceOf(ApiError)
    expect(error).toMatchObject({ status: 404, message: 'No club 7.', type: 'club-not-found' })
  })

  it('keeps the status when the body is not Problem JSON', async () => {
    server.use(
      http.get('*/api/v1/health', () => new HttpResponse('<html>Bad Gateway</html>', { status: 502 })),
    )
    const error = await unwrap(api.GET('/health')).catch((e: unknown) => e)
    expect(error).toMatchObject({ status: 502, message: 'HTTP 502', problem: undefined })
  })

  it('reports status 0 when there is no answer at all', async () => {
    server.use(http.get('*/api/v1/health', () => HttpResponse.error()))
    const error = await unwrap(api.GET('/health')).catch((e: unknown) => e)
    expect(error).toMatchObject({ status: 0, message: 'Server not reachable' })
  })
})

describe('isProblem', () => {
  it('accepts only objects with type, title and numeric status', () => {
    expect(isProblem({ type: 't', title: 'T', status: 400 })).toBe(true)
    expect(isProblem({ type: 't', title: 'T', status: '400' })).toBe(false)
    expect(isProblem('error')).toBe(false)
    expect(isProblem(null)).toBe(false)
  })
})
