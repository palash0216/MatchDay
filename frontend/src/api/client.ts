import createClient from 'openapi-fetch'
import type { components, paths } from './schema'

export type Problem = components['schemas']['Problem']

/**
 * Every failed API call becomes an ApiError: the HTTP status plus the server's
 * Problem details (RFC 9457), if it sent any. status 0 = no answer at all.
 */
export class ApiError extends Error {
  readonly status: number
  readonly problem: Problem | undefined

  constructor(status: number, problem?: Problem) {
    super(problem?.detail ?? problem?.title ?? (status === 0 ? 'Server not reachable' : `HTTP ${status}`))
    this.name = 'ApiError'
    this.status = status
    this.problem = problem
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
  throw new ApiError(response.status, isProblem(error) ? error : undefined)
}

export function isNotFound(error: unknown): boolean {
  return error instanceof ApiError && error.status === 404
}
