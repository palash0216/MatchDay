import { Link } from 'react-router'
import { EmptyMessage, ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { formatDate } from './format'
import { type SeasonSummary, useSeasons } from './queries'

export function SeasonListPage() {
  const { data, isPending, isError, error, refetch } = useSeasons()

  return (
    <>
      <h1>Seasons</h1>
      {isPending && <LoadingRows rows={3} label="Loading seasons" />}
      {isError && <ErrorMessage error={error} onRetry={() => void refetch()} />}
      {data?.length === 0 && (
        <EmptyMessage>No seasons yet. An admin can import one from OpenLigaDB.</EmptyMessage>
      )}
      {data && data.length > 0 && (
        <ul className="season-list">
          {data.map((season) => (
            <li key={season.id}>
              <SeasonCard season={season} />
            </li>
          ))}
        </ul>
      )}
    </>
  )
}

function SeasonCard({ season }: { season: SeasonSummary }) {
  const { total, finished } = season.matches
  return (
    <Link to={`/seasons/${season.id}`} className="card season-card">
      <span className="season-card__title">
        {season.league.name} {season.name}
      </span>
      <span className="season-card__meta">
        <StatusBadge status={season.status} />
        {season.source === 'openligadb' && <span className="tag">imported from OpenLigaDB</span>}
      </span>
      <span className="season-card__details">
        {formatDate(season.startDate)} – {formatDate(season.endDate)} · {season.teams} teams ·{' '}
        {total === 0 ? 'no matches yet' : `${finished} of ${total} matches played`}
      </span>
    </Link>
  )
}

const STATUS_LABEL: Record<SeasonSummary['status'], string> = {
  PLANNED: 'planned',
  RUNNING: 'running',
  FINISHED: 'finished',
}

export function StatusBadge({ status }: { status: SeasonSummary['status'] }) {
  return <span className={`badge badge--${status.toLowerCase()}`}>{STATUS_LABEL[status]}</span>
}
