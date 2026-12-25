import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { api, ApiError, unwrap } from '../../api/client'
import type { components } from '../../api/schema'
import { seasonKeys } from '../seasons/queries'
import { pollDelay } from './importRules'

export type ImportRun = components['schemas']['ImportRun']
export type ImportRunDetails = components['schemas']['ImportRunDetails']
export type ImportRequest = components['schemas']['ImportRequest']

export const importKeys = {
  all: ['imports'] as const,
  one: (id: number) => ['imports', id] as const,
}

/** The 20 most recent runs; refreshed every 3 s while one of them is still running */
export function useImportHistory() {
  return useQuery({
    queryKey: importKeys.all,
    queryFn: () => unwrap(api.GET('/imports')),
    refetchInterval: (query) => (query.state.data?.some((run) => run.status === 'RUNNING') ? 3000 : false),
  })
}

/**
 * One run, polled until it is no longer RUNNING. Polling stops by itself when the
 * component unmounts (TanStack Query only polls for mounted observers) and while the
 * browser tab is in the background.
 */
export function useImportRun(id: number) {
  const queryClient = useQueryClient()
  return useQuery({
    queryKey: importKeys.one(id),
    queryFn: async () => {
      const run = await unwrap(api.GET('/imports/{importId}', { params: { path: { importId: id } } }))
      if (run.status !== 'RUNNING') {
        // The cached history still lists this run as RUNNING. Put the new state in at
        // once (no "running" flash when the admin goes back), then reload the list.
        // exact: ['imports'] is also the prefix of this run's own key, which is fresh.
        const { issues: _issues, ...summary } = run
        queryClient.setQueryData<ImportRun[]>(importKeys.all, (history) =>
          history?.map((entry) => (entry.id === run.id ? summary : entry)),
        )
        void queryClient.invalidateQueries({ queryKey: importKeys.all, exact: true })
        // A finished real import changed seasons: refresh the public pages' cache
        if (!run.dryRun) void queryClient.invalidateQueries({ queryKey: seasonKeys.all })
      }
      return run
    },
    refetchInterval: (query) =>
      query.state.data?.status === 'RUNNING' ? pollDelay(query.state.dataUpdateCount) : false,
  })
}

export function useStartImport() {
  const queryClient = useQueryClient()
  return useMutation({
    mutationFn: (request: ImportRequest) => unwrap(api.POST('/imports', { body: request })),
    onSuccess: () => void queryClient.invalidateQueries({ queryKey: importKeys.all }),
  })
}

/** What to tell the admin about a refused start */
export function startImportErrorMessage(error: unknown, request?: ImportRequest): string {
  if (!(error instanceof ApiError)) return 'The import could not be started.'
  switch (error.type) {
    case 'import-already-running':
      return request
        ? `An import of ${request.league} ${request.season} is already running. Wait for it to finish — it is in the history below.`
        : 'This import is already running.'
    case 'import-queue-full': {
      const seconds = error.retryAfter ?? 60
      return `Three imports are already running or waiting. Try again in ${seconds} seconds.`
    }
  }
  if (error.status === 400) return error.problem?.detail ?? 'Please check your input.'
  if (error.status === 0) return 'The server is not reachable right now.'
  return 'The server had a problem. Please try again in a moment.'
}
