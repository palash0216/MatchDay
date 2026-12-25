import createClient from 'openapi-fetch'
import type { components, paths } from './schema'
import { session, validToken } from './session'

export type Problem = components['schemas']['Problem']

/**
 * Every failed API call becomes an ApiError: the HTTP status plus the server's
 * Problem details (RFC 9457), if it sent any. status 0 = no answer at all.
 */
export class ApiError extends Error {
  readonly status: number
  readonly problem: Problem | undefined
  /** Seconds from a Retry-After header (429, 503), if the server sent one */
  readonly retryAfter: number | undefined

  constructor(status: number, problem?: Problem, retryAfter?: number) {
    super(problem?.detail ?? problem?.title ?? (status === 0 ? 'Server not reachable' : `HTTP ${status}`))
    this.name = 'ApiError'
    this.status = status
    this.problem = problem
    this.retryAfter = retryAfter
  }

  /** "https://matchday.dev/errors/import-already-running" -> "import-already-running" */
  get type(): string | undefined {
    return this.problem?.type.split('/').pop()
  }
}

export function isProblem(value: unknown): value is Problem {
  if (typeof value !== 'object' || value === null) return false
  const candidate = value as Record<string, unknown>
  return (
    typeof candidate.type === 'string' &&
    typeof candidate.title === 'string' &&
    typeof candidate.status === 'number'
  )
}

/**
 * The typed client: paths, parameters and response bodies come from
 * docs/api/openapi.yaml (npm run api:types). A wrong path or field is a compile error.
 *
 * - baseUrl is absolute: Node's fetch (used in tests) rejects relative URLs
 * - fetch is looked up at CALL time, not once at startup: test tools like MSW replace
 *   globalThis.fetch after this module was loaded, and must still see every request
 */
export const api = createClient<paths>({
  baseUrl: `${window.location.origin}/api/v1`,
  fetch: (request) => globalThis.fetch(request),
})

// Every request carries the token, if there is a valid one. A 401 on a request that
// HAD a token means the server no longer accepts it (expired, roles changed, secret
// rotated): forget it once, and the UI shows the login with a notice. A 401 without a
// token (e.g. a wrong password at login) is just an answer, not a lost session.
api.use({
  onRequest({ request }) {
    const token = validToken(session.snapshot())
    if (token) request.headers.set('Authorization', `Bearer ${token}`)
    return request
  },
  onResponse({ request, response }) {
    if (response.status === 401 && request.headers.has('Authorization')) {
      session.clear('expired')
    }
    return response
  },
})

export function parseRetryAfter(value: string | null): number | undefined {
  if (value === null || !/^\d{1,6}$/.test(value.trim())) return undefined
  return Number(value.trim())
}

/** openapi-fetch returns { data, error, response }; this turns it into "value or throw" */
export async function unwrap<T>(
  call: Promise<{ data?: T; error?: unknown; response: Response }>,
): Promise<T> {
  let result: Awaited<typeof call>
  try {
    result = await call
  } catch {
    throw new ApiError(0) // no HTTP answer: server down, network gone, request blocked
  }
  const { data, error, response } = result
  if (response.ok && data !== undefined) return data
  throw new ApiError(
    response.status,
    isProblem(error) ? error : undefined,
    parseRetryAfter(response.headers.get('Retry-After')),
  )
}

export function isNotFound(error: unknown): boolean {
  return error instanceof ApiError && error.status === 404
}
