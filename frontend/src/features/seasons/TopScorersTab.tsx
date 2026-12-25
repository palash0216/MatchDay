import { useOutletContext } from 'react-router'
import { EmptyMessage, ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { playerName } from './names'
import { type SeasonSummary, useTopScorers } from './queries'

export function TopScorersTab() {
  const season = useOutletContext<SeasonSummary>()
  const { data, isPending, isError, error, refetch } = useTopScorers(season.id)

  if (isPending) return <LoadingRows rows={10} label="Loading top scorers" />
  if (isError) return <ErrorMessage error={error} onRetry={() => void refetch()} />
  if (data.length === 0) return <EmptyMessage>No goals recorded yet.</EmptyMessage>

  return (
    <div className="table-scroll">
      <table className="table scorers">
        <caption className="visually-hidden">Top scorers {season.name}</caption>
        <thead>
          <tr>
            <th scope="col" className="num">
              <abbr title="Rank">#</abbr>
            </th>
            <th scope="col">Player</th>
            <th scope="col">Team</th>
            <th scope="col" className="num">
              Goals
            </th>
          </tr>
        </thead>
        <tbody>
          {data.map((scorer) => (
            <tr key={scorer.player.id}>
              <td className="num">{scorer.rank}</td>
              <th scope="row">{playerName(scorer)}</th>
              <td>{scorer.team.name}</td>
              <td className="num strong">{scorer.goals}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  )
}
