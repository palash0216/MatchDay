// The same rules as the API (POST /imports) — checked in the browser for quick
// feedback. The server checks again: the browser is never the last line.
export const LEAGUE_PATTERN = /^[a-z0-9]{1,20}$/
export const FIRST_SEASON = 1963 // first Bundesliga season
export const LAST_SEASON = 2100

export interface ImportForm {
  league: string
  season: string
  dryRun: boolean
}

export interface ImportFormErrors {
  league?: string
  season?: string
}

export function validateImportForm(form: ImportForm): ImportFormErrors {
  const errors: ImportFormErrors = {}
  if (!LEAGUE_PATTERN.test(form.league)) {
    errors.league = 'Use the OpenLigaDB shortcut: 1–20 lowercase letters or digits, e.g. bl1.'
  }
  const season = Number(form.season)
  if (!/^\d{4}$/.test(form.season) || season < FIRST_SEASON || season > LAST_SEASON) {
    errors.season = `The year the season starts, ${FIRST_SEASON}–${LAST_SEASON} (2024 = season 2024/25).`
  }
  return errors
}

/**
 * How long to wait before asking again about a RUNNING import: quickly at first (most
 * imports take a few seconds), then less often, at most every maxMs. `polls` = how
 * many answers we already have. Tests shorten the times through `polling`.
 */
export const polling = { initialMs: 1000, maxMs: 5000 }

export function pollDelay(polls: number): number {
  return Math.min(polling.initialMs * 1.5 ** Math.max(polls - 1, 0), polling.maxMs)
}
