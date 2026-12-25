import { Link } from 'react-router'
import { useAuth } from '../auth/useAuth'

export function AdminPage() {
  const { user } = useAuth()
  return (
    <>
      <h1>Admin</h1>
      <p className="lead">Logged in as {user?.displayName}.</p>
      <div className="admin-cards">
        <Link to="/admin/imports" className="card season-card">
          <span className="season-card__title">Imports</span>
          <span className="season-card__details">
            Bring a season in from OpenLigaDB, watch it finish, see what was skipped.
          </span>
        </Link>
        <Link to="/" className="card season-card">
          <span className="season-card__title">Forecasts</span>
          <span className="season-card__details">
            Open a season and its “Forecast” tab to run a Monte Carlo simulation.
          </span>
        </Link>
      </div>
    </>
  )
}
