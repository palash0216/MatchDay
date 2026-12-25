import { useOutletContext, useSearchParams } from 'react-router'
import { EmptyMessage, ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { formatDay, formatKickoff, formatTime, localDayKey, matchdayCount } from './format'
import { type Match, type SeasonSummary, useMatchday } from './queries'

/** Finished season: start at the last matchday. Otherwise at the first. */
function defaultMatchday(season: SeasonSummary, count: number): number {
  return season.status === 'FINISHED' && count > 0 ? count : 1
}

export function MatchesTab() {
  const season = useOutletContext<SeasonSummary>()
  const [searchParams, setSearchParams] = useSearchParams()
  const count = matchdayCount(season.teams)
  const requested = Number(searchParams.get('matchday'))
  const matchday =
    Number.isInteger(requested) && requested >= 1 && requested <= Math.max(count, 1)
      ? requested
      : defaultMatchday(season, count)

  // The matchday lives in the URL (?matchday=12): shareable, and Back works
  const goTo = (day: number) => setSearchParams({ matchday: String(day) })

  return (
    <>
      <div className="matchday-nav">
        <button type="button" className="button" onClick={() => goTo(matchday - 1)} disabled={matchday <= 1}>
          ← Previous
        </button>
        <label>
          <span className="visually-hidden">Matchday</span>
          <select value={matchday} onChange={(event) => goTo(Number(event.target.value))}>
            {Array.from({ length: Math.max(count, 1) }, (_, i) => (
              <option key={i + 1} value={i + 1}>
                Matchday {i + 1}
              </option>
            ))}
          </select>
        </label>
        <button
          type="button"
          className="button"
          onClick={() => goTo(matchday + 1)}
          disabled={matchday >= Math.max(count, 1)}
        >
          Next →
        </button>
      </div>
      <MatchdayList seasonId={season.id} matchday={matchday} />
    </>
  )
}

function MatchdayList({ seasonId, matchday }: { seasonId: number; matchday: number }) {
  const { data, isPending, isError, error, refetch } = useMatchday(seasonId, matchday)

  if (isPending) return <LoadingRows rows={9} label={`Loading matchday ${matchday}`} />
  if (isError) return <ErrorMessage error={error} onRetry={() => void refetch()} />
  if (data.items.length === 0) return <EmptyMessage>No matches on matchday {matchday}.</EmptyMessage>

  // Group by calendar day in the viewer's time zone (a 23:30 UTC kickoff is the
  // next day in Berlin)
  const days = new Map<string, Match[]>()
  for (const match of [...data.items].sort((a, b) => a.kickoffAt.localeCompare(b.kickoffAt))) {
    const key = localDayKey(match.kickoffAt)
    days.set(key, [...(days.get(key) ?? []), match])
  }

  return (
    <div className="matchday">
      {[...days.values()].map((matches) => {
        const first = matches[0]
        if (!first) return null
        return (
          <section key={first.kickoffAt} aria-label={formatDay(first.kickoffAt)}>
            <h2 className="day-heading">{formatDay(first.kickoffAt)}</h2>
            <ul className="match-list">
              {matches.map((match) => (
                <MatchRow key={match.id} match={match} />
              ))}
            </ul>
          </section>
        )
      })}
    </div>
  )
}

function MatchRow({ match }: { match: Match }) {
  const finished = match.status === 'FINISHED' && match.homeGoals != null && match.awayGoals != null
  return (
    <li className="match">
      {/* The day is in the heading above; the row only needs the time. The full date
          and time stay available as a tooltip and in the machine-readable dateTime. */}
      <time className="match__time" dateTime={match.kickoffAt} title={formatKickoff(match.kickoffAt)}>
        {formatTime(match.kickoffAt)}
      </time>
      <span className="match__team match__team--home">{match.homeTeam.name}</span>
      <span className={`match__score${finished ? '' : ' match__score--open'}`}>
        {finished ? `${match.homeGoals} : ${match.awayGoals}` : '– : –'}
      </span>
      <span className="match__team">{match.awayTeam.name}</span>
      {match.status === 'ABANDONED' && <span className="tag">abandoned</span>}
    </li>
  )
}
