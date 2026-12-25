import { NavLink, Outlet } from 'react-router'
import { isNotFound } from '../../api/client'
import { ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { NotFoundPage } from '../../routes/NotFoundPage'
import { useSeasonId } from './params'
import { useSeason } from './queries'
import { StatusBadge } from './SeasonListPage'

/** Header with league, season and tabs; the active tab renders below (Outlet) */
export function SeasonPage() {
  const seasonId = useSeasonId()
  const { data: season, isPending, isError, error, refetch } = useSeason(seasonId ?? 0)

  if (seasonId === undefined || (isError && isNotFound(error))) {
    return <NotFoundPage what="season" />
  }
  if (isPending) return <LoadingRows rows={2} label="Loading season" />
  if (isError) return <ErrorMessage error={error} onRetry={() => void refetch()} />

  return (
    <>
      <p className="breadcrumb">{season.league.name}</p>
      <h1 className="season-title">
        {season.name} <StatusBadge status={season.status} />
      </h1>
      <nav aria-label="Season sections" className="tabs">
        <NavLink to="." end className="tab">
          Standings
        </NavLink>
        <NavLink to="matches" className="tab">
          Matches
        </NavLink>
        <NavLink to="scorers" className="tab">
          Top scorers
        </NavLink>
        <NavLink to="forecast" className="tab">
          Forecast
        </NavLink>
      </nav>
      <Outlet context={season} />
    </>
  )
}
