// Formatting helpers. The API sends UTC; people want their own local time.
// timeZone/locale are parameters only so tests can pin them; the app uses the
// browser's settings (undefined = "whatever the user's system says").

export interface FormatOptions {
  timeZone?: string
  locale?: string
}

/** "2024-08-23T18:30:00Z" -> "Fri, 23.08., 20:30" (Berlin, de-DE) */
export function formatKickoff(iso: string, { timeZone, locale }: FormatOptions = {}): string {
  return new Intl.DateTimeFormat(locale, {
    weekday: 'short',
    day: '2-digit',
    month: '2-digit',
    hour: '2-digit',
    minute: '2-digit',
    timeZone,
  }).format(new Date(iso))
}

/** "2024-08-23T18:30:00Z" -> "20:30" (Berlin, de-DE) or "8:30 PM" (en-US) */
export function formatTime(iso: string, { timeZone, locale }: FormatOptions = {}): string {
  return new Intl.DateTimeFormat(locale, { hour: '2-digit', minute: '2-digit', timeZone }).format(
    new Date(iso),
  )
}

/** The calendar day in the viewer's time zone, for grouping matches by day */
export function localDayKey(iso: string, { timeZone }: FormatOptions = {}): string {
  // en-CA formats as YYYY-MM-DD: sortable, and the same in every browser
  return new Intl.DateTimeFormat('en-CA', {
    timeZone,
    year: 'numeric',
    month: '2-digit',
    day: '2-digit',
  }).format(new Date(iso))
}

export function formatDay(iso: string, { timeZone, locale }: FormatOptions = {}): string {
  return new Intl.DateTimeFormat(locale, {
    weekday: 'long',
    day: 'numeric',
    month: 'long',
    year: 'numeric',
    timeZone,
  }).format(new Date(iso))
}

/** "2024-08-23" (a date without time) -> "23 Aug 2024", never shifted by the time zone */
export function formatDate(isoDate: string, { locale }: FormatOptions = {}): string {
  return new Intl.DateTimeFormat(locale, {
    day: 'numeric',
    month: 'short',
    year: 'numeric',
    timeZone: 'UTC',
  }).format(new Date(`${isoDate}T00:00:00Z`))
}

/** +5, 0, -3: a goal difference always shows its sign */
export function formatDifference(value: number): string {
  return value > 0 ? `+${value}` : String(value)
}

/**
 * How many matchdays a season has. A double round robin: every team plays every other
 * twice -> 2 * (teams - 1). Bundesliga: 18 teams -> 34. Both our fixture generator and
 * OpenLigaDB's leagues follow this.
 */
export function matchdayCount(teams: number): number {
  return teams >= 2 ? 2 * (teams - 1) : 0
}

/** 0.4213 -> "42.1 %"; tiny but not zero -> "< 0.1 %" (never round a chance away) */
export function formatProbability(p: number, { locale }: FormatOptions = {}): string {
  if (p > 0 && p < 0.001)
    return `< ${new Intl.NumberFormat(locale, { style: 'percent', maximumFractionDigits: 1 }).format(0.001)}`
  if (p < 1 && p > 0.999)
    return `> ${new Intl.NumberFormat(locale, { style: 'percent', maximumFractionDigits: 1 }).format(0.999)}`
  return new Intl.NumberFormat(locale, { style: 'percent', maximumFractionDigits: 1 }).format(p)
}
