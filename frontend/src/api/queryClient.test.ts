import { describe, expect, it } from 'vitest'
import { ApiError } from './client'
import { createQueryClient } from './queryClient'

type RetryFn = (failureCount: number, error: Error) => boolean

function retryRule(): RetryFn {
  return createQueryClient().getDefaultOptions().queries?.retry as RetryFn
}

describe('query client', () => {
  it('never retries a 4xx: it would fail the same way again', () => {
    const retry = retryRule()
    expect(retry(0, new ApiError(404))).toBe(false)
    expect(retry(0, new ApiError(429))).toBe(false)
  })

  it('retries network problems and 5xx at most twice', () => {
    const retry = retryRule()
    for (const error of [new ApiError(503), new ApiError(0), new Error('offline')]) {
      expect(retry(0, error)).toBe(true)
      expect(retry(1, error)).toBe(true)
      expect(retry(2, error)).toBe(false)
    }
  })

  it('tests get the same cache rules, only without retries', () => {
    const app = createQueryClient().getDefaultOptions().queries
    const test = createQueryClient({ retry: false }).getDefaultOptions().queries
    expect(test?.retry).toBe(false)
    expect(test?.staleTime).toBe(app?.staleTime)
  })
})
