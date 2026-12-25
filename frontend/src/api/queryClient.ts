import { QueryClient } from '@tanstack/react-query'
import { ApiError } from './client'

/**
 * The app's cache settings, in ONE place: main.tsx and the tests both use them.
 * (A finished import once still showed "running" in the browser while every test
 * passed, because the tests had their own client without staleTime.)
 */
export function createQueryClient({ retry = true } = {}) {
  return new QueryClient({
    defaultOptions: {
      queries: {
        // A 4xx will fail the same way again; only retry network problems and 5xx
        retry: retry
          ? (failureCount, error) =>
              failureCount < 2 && !(error instanceof ApiError && error.status >= 400 && error.status < 500)
          : false,
        // Data younger than 30 s is shown from the cache without a new request
        staleTime: 30_000,
      },
    },
  })
}
