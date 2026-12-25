import { useMutation, useQuery, useQueryClient } from '@tanstack/react-query'
import { api, isNotFound, unwrap } from '../../api/client'
import type { components } from '../../api/schema'

export type SeasonSummary = components['schemas']['SeasonSummary']
export type StandingRow = components['schemas']['StandingRow']
export type Match = components['schemas']['Match']
export type TopScorer = components['schemas']['TopScorer']

// One place for cache keys: everything about season 3 starts with ['seasons', 3],
// so it can be refreshed together later (e.g. after an import)
export const seasonKeys = {
  all: ['seasons'] as const,
  one: (id: number) => ['seasons', id] as const,
  standings: (id: number) => ['seasons', id, 'standings'] as const,
  matches: (id: number, matchday: number) => ['seasons', id, 'matches', matchday] as const,
  scorers: (id: number) => ['seasons', id, 'scorers'] as const,
}

export function useSeasons() {
  return useQuery({ queryKey: seasonKeys.all, queryFn: () => unwrap(api.GET('/seasons')) })
}

export function useSeason(seasonId: number) {
  return useQuery({
    queryKey: seasonKeys.one(seasonId),
    queryFn: () => unwrap(api.GET('/seasons/{seasonId}', { params: { path: { seasonId } } })),
  })
}

export function useStandings(seasonId: number) {
  return useQuery({
    queryKey: seasonKeys.standings(seasonId),
    queryFn: () => unwrap(api.GET('/seasons/{seasonId}/standings', { params: { path: { seasonId } } })),
  })
}

// One matchday at a time: at most 9 matches in the Bundesliga, well under the API's
// page limit of 100
export function useMatchday(seasonId: number, matchday: number) {
  return useQuery({
    queryKey: seasonKeys.matches(seasonId, matchday),
    queryFn: () =>
      unwrap(
        api.GET('/seasons/{seasonId}/matches', {
          params: { path: { seasonId }, query: { matchday, limit: 100 } },
        }),
      ),
  })
}

export function useTopScorers(seasonId: number) {
  return useQuery({
    queryKey: seasonKeys.scorers(seasonId),
    queryFn: () =>
      unwrap(
        api.GET('/seasons/{seasonId}/top-scorers', { params: { path: { seasonId }, query: { limit: 20 } } }),
      ),
  })
}

export type SimulationRun = components['schemas']['SimulationRun']

/** The latest forecast, or null if there is none yet (the API answers 404) */
export function useLatestSimulation(seasonId: number) {
  return useQuery({
    queryKey: [...seasonKeys.one(seasonId), 'simulation'] as const,
    queryFn: async () => {
      try {
        return await unwrap(
          api.GET('/seasons/{seasonId}/simulations/latest', { params: { path: { seasonId } } }),
        )
      } catch (error) {
        if (isNotFound(error)) return null
        throw error
      }
    },
  })
}

export function useRunSimulation(seasonId: number) {
  const queryClient = useQueryClient()
  return useMutation({
    mutationFn: (iterations: number) =>
      unwrap(
        api.POST('/seasons/{seasonId}/simulations', {
          params: { path: { seasonId } },
          body: { iterations },
        }),
      ),
    // The answer IS the new latest forecast: put it into the cache, no second request
    onSuccess: (run) => queryClient.setQueryData([...seasonKeys.one(seasonId), 'simulation'], run),
  })
}
