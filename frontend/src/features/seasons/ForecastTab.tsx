import { useOutletContext } from 'react-router'
import { ApiError } from '../../api/client'
import { EmptyMessage, ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { useAuth } from '../auth/useAuth'
import { formatKickoff, formatProbability } from './format'
import { type SeasonSummary, type SimulationRun, useLatestSimulation, useRunSimulation } from './queries'

const ITERATION_CHOICES = [10_000, 100_000, 1_000_000]

export function ForecastTab() {
  const season = useOutletContext<SeasonSummary>()
  const { isAdmin } = useAuth()
  const latest = useLatestSimulation(season.id)

  return (
    <>
      {isAdmin && <RunForecast season={season} />}
      {latest.isPending && <LoadingRows rows={8} label="Loading forecast" />}
      {latest.isError && <ErrorMessage error={latest.error} onRetry={() => void latest.refetch()} />}
      {latest.data === null && (
        <EmptyMessage>
          No forecast for this season yet.{isAdmin ? ' Run one above.' : ' An admin can run one.'}
        </EmptyMessage>
      )}
      {latest.data && <ForecastTable run={latest.data} season={season} />}
    </>
  )
}

function RunForecast({ season }: { season: SeasonSummary }) {
  const run = useRunSimulation(season.id)
  const onSubmit = (event: React.FormEvent<HTMLFormElement>) => {
    event.preventDefault()
    run.mutate(Number(new FormData(event.currentTarget).get('iterations')))
  }
  return (
    <form className="form card forecast-form" onSubmit={onSubmit}>
      <label className="field">
        <span>Simulated seasons</span>
        <select name="iterations" defaultValue={100_000}>
          {ITERATION_CHOICES.map((n) => (
            <option key={n} value={n}>
              {n.toLocaleString()}
            </option>
          ))}
        </select>
      </label>
      <button type="submit" className="button button--primary" disabled={run.isPending}>
        {run.isPending ? 'Simulating…' : 'Run forecast'}
      </button>
      {run.isError && (
        <p role="alert" className="message message--error">
          {run.error instanceof ApiError && run.error.status === 422
            ? (run.error.problem?.detail ?? 'This season cannot be simulated yet.')
            : 'The forecast could not be run. Please try again.'}
        </p>
      )}
      {season.status === 'FINISHED' && (
        <p className="field-help">This season is finished: every simulation ends with the final table.</p>
      )}
    </form>
  )
}

/** A bar as SVG: CSP-safe (no inline style attribute, which style-src 'self' blocks) */
function Bar({ value, kind }: { value: number; kind: 'title' | 'relegation' }) {
  return (
    <svg className={`bar bar--${kind}`} viewBox="0 0 100 8" preserveAspectRatio="none" aria-hidden="true">
      <rect x="0" y="0" width="100" height="8" className="bar__track" />
      <rect x="0" y="0" width={Math.max(0, Math.min(1, value)) * 100} height="8" className="bar__fill" />
    </svg>
  )
}

function ForecastTable({ run, season }: { run: SimulationRun; season: SeasonSummary }) {
  return (
    <>
      <p className="field-help">
        {run.iterations.toLocaleString()} simulated seasons · seed {run.seed} ·{' '}
        <time dateTime={run.createdAt}>{formatKickoff(run.createdAt)}</time> · {run.durationMs} ms
      </p>
      <div className="table-scroll">
        <table className="table forecast">
          <caption className="visually-hidden">Forecast for {season.name}: most likely final table</caption>
          <thead>
            <tr>
              <th scope="col">Team</th>
              <th scope="col" className="num">
                <abbr title="Average final position">Ø pos.</abbr>
              </th>
              <th scope="col" className="num wide">
                <abbr title="Expected points">Ø pts</abbr>
              </th>
              <th scope="col">Title</th>
              <th scope="col">Relegation</th>
            </tr>
          </thead>
          <tbody>
            {run.results.map((result) => (
              <tr key={result.team.id}>
                <th scope="row">{result.team.name}</th>
                <td className="num">{result.averagePosition.toFixed(1)}</td>
                <td className="num wide">{result.expectedPoints.toFixed(1)}</td>
                <td>
                  <div className="prob">
                    <Bar value={result.pTitle} kind="title" />
                    <span>{formatProbability(result.pTitle)}</span>
                  </div>
                </td>
                <td>
                  <div className="prob">
                    <Bar value={result.pRelegation} kind="relegation" />
                    <span>{formatProbability(result.pRelegation)}</span>
                  </div>
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
      {run.results.length === 0 && <EmptyMessage>The simulation returned no teams.</EmptyMessage>}
    </>
  )
}
