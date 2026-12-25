import { http, HttpResponse } from 'msw'
import { describe, expect, it } from 'vitest'
import { server } from '../test/server'
import { api, ApiError, isProblem, parseRetryAfter, unwrap } from './client'
import { session } from './session'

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

describe('token handling', () => {
  it('sends the token when there is one, and none otherwise', async () => {
    const seen: (string | null)[] = []
    server.use(
      http.get('*/api/v1/health', ({ request }) => {
        seen.push(request.headers.get('Authorization'))
        return HttpResponse.json({ status: 'ok', version: '0.7.0' })
      }),
    )
    await unwrap(api.GET('/health'))
    session.save('abc', 60)
    await unwrap(api.GET('/health'))
    expect(seen).toEqual([null, 'Bearer abc'])
  })

  it('ends the session on a 401 to a request WITH a token', async () => {
    server.use(
      http.get('*/api/v1/me', () =>
        HttpResponse.json({ type: 'x', title: 'Unauthorized', status: 401 }, { status: 401 }),
      ),
    )
    session.save('abc', 60)
    await expect(unwrap(api.GET('/me'))).rejects.toMatchObject({ status: 401 })
    expect(session.snapshot()).toMatchObject({ token: null, expiredNotice: true })
  })

  it('leaves the session alone on a 401 to a request without a token', async () => {
    server.use(
      http.post('*/api/v1/auth/login', () =>
        HttpResponse.json({ type: 'x', title: 'Invalid', status: 401 }, { status: 401 }),
      ),
    )
    await expect(
      unwrap(api.POST('/auth/login', { body: { email: 'a@b.c', password: 'x' } })),
    ).rejects.toMatchObject({ status: 401 })
    expect(session.snapshot().expiredNotice).toBe(false)
  })
})

describe('parseRetryAfter', () => {
  it('reads seconds and ignores everything else', () => {
    expect(parseRetryAfter('42')).toBe(42)
    expect(parseRetryAfter(' 7 ')).toBe(7)
    for (const bad of [null, '', 'soon', '-1', '1.5', 'Wed, 21 Oct 2026 07:28:00 GMT']) {
      expect(parseRetryAfter(bad)).toBeUndefined()
    }
  })
})
