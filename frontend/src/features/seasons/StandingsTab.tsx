import { useOutletContext } from 'react-router'
import { EmptyMessage, ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { formatDifference } from './format'
import { type SeasonSummary, useStandings } from './queries'

export function StandingsTab() {
  const season = useOutletContext<SeasonSummary>()
  const { data, isPending, isError, error, refetch } = useStandings(season.id)

  if (isPending) return <LoadingRows rows={10} label="Loading standings" />
  if (isError) return <ErrorMessage error={error} onRetry={() => void refetch()} />
  if (data.length === 0) return <EmptyMessage>No teams in this season yet.</EmptyMessage>

  const relegatedFrom = data.length - season.relegationSpots + 1
  return (
    <div className="table-scroll">
      <table className="table standings">
        <caption className="visually-hidden">
          Standings {season.league.name} {season.name}
        </caption>
        <thead>
          <tr>
            <th scope="col" className="num">
              <abbr title="Position">#</abbr>
            </th>
            <th scope="col">Team</th>
            <th scope="col" className="num">
              <abbr title="Played">P</abbr>
            </th>
            <th scope="col" className="num wide">
              <abbr title="Won">W</abbr>
            </th>
            <th scope="col" className="num wide">
              <abbr title="Drawn">D</abbr>
            </th>
            <th scope="col" className="num wide">
              <abbr title="Lost">L</abbr>
            </th>
            <th scope="col" className="num wide">
              Goals
            </th>
            <th scope="col" className="num">
              <abbr title="Goal difference">GD</abbr>
            </th>
            <th scope="col" className="num">
              <abbr title="Points">Pts</abbr>
            </th>
          </tr>
        </thead>
        <tbody>
          {data.map((row) => {
            const relegation = season.relegationSpots > 0 && row.position >= relegatedFrom
            return (
              <tr key={row.team.id} className={relegation ? 'relegation' : undefined}>
                <td className="num">{row.position}</td>
                <th scope="row">
                  {row.team.name}
                  {relegation && <span className="visually-hidden"> (relegation zone)</span>}
                </th>
                <td className="num">{row.played}</td>
                <td className="num wide">{row.won}</td>
                <td className="num wide">{row.drawn}</td>
                <td className="num wide">{row.lost}</td>
                <td className="num wide">
                  {row.goalsFor}:{row.goalsAgainst}
                </td>
                <td className="num">{formatDifference(row.goalDifference)}</td>
                <td className="num strong">{row.points}</td>
              </tr>
            )
          })}
        </tbody>
      </table>
      {season.relegationSpots > 0 && (
        <p className="legend">
          <span className="legend__swatch" aria-hidden="true" /> Relegation zone (last{' '}
          {season.relegationSpots})
        </p>
      )}
    </div>
  )
}
