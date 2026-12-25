import type { components } from '../api/schema'

type Schemas = components['schemas']

export const importedSeason: Schemas['SeasonSummary'] = {
  id: 3,
  name: '2024/25',
  league: { id: 1, name: '1. Fußball-Bundesliga' },
  status: 'FINISHED',
  startDate: '2024-08-23',
  endDate: '2025-05-17',
  relegationSpots: 2,
  source: 'openligadb',
  teams: 4,
  matches: { total: 12, finished: 12 },
}

export const handMadeSeason: Schemas['SeasonSummary'] = {
  id: 7,
  name: '2026/27',
  league: { id: 2, name: 'Kreisliga Weimar' },
  status: 'PLANNED',
  startDate: '2026-08-01',
  endDate: '2027-06-30',
  relegationSpots: 1,
  source: null,
  teams: 6,
  matches: { total: 0, finished: 0 },
}

const team = (id: number, name: string) => ({ id, name })
export const bayern = team(40, 'FC Bayern München')
export const leverkusen = team(6, 'Bayer 04 Leverkusen')
export const kiel = team(104, 'Holstein Kiel')
export const bochum = team(129, 'VfL Bochum')

const row = (
  position: number,
  t: { id: number; name: string },
  won: number,
  drawn: number,
  lost: number,
  gf: number,
  ga: number,
) => ({
  position,
  team: t,
  played: won + drawn + lost,
  won,
  drawn,
  lost,
  goalsFor: gf,
  goalsAgainst: ga,
  goalDifference: gf - ga,
  points: 3 * won + drawn,
})

export const standings: Schemas['StandingRow'][] = [
  row(1, bayern, 5, 1, 0, 18, 4),
  row(2, leverkusen, 4, 1, 1, 12, 6),
  row(3, kiel, 1, 0, 5, 5, 15),
  row(4, bochum, 0, 0, 6, 3, 13),
]

export function match(
  id: number,
  matchday: number,
  home: { id: number; name: string },
  away: { id: number; name: string },
  kickoffAt: string,
  score?: [number, number],
): Schemas['Match'] {
  return {
    id,
    seasonId: 3,
    matchday,
    homeTeam: home,
    awayTeam: away,
    kickoffAt,
    status: score ? 'FINISHED' : 'SCHEDULED',
    homeGoals: score ? score[0] : null,
    awayGoals: score ? score[1] : null,
  }
}

export function page(items: Schemas['Match'][]): Schemas['MatchPage'] {
  return { items, page: { limit: 100, offset: 0, total: items.length } }
}

export const scorers: Schemas['TopScorer'][] = [
  { rank: 1, player: { id: 1, firstName: '', lastName: 'H. Kane' }, team: bayern, goals: 7 },
  { rank: 2, player: { id: 2, firstName: 'Florian', lastName: 'Wirtz' }, team: leverkusen, goals: 4 },
]
