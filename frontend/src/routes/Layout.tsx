import { Link, Outlet } from 'react-router'
import { HealthStatus } from '../features/health/HealthStatus'

export function Layout() {
  return (
    <>
      <a href="#main" className="skip-link">
        Skip to content
      </a>
      <header className="site-header">
        <Link to="/" className="brand">
          <span aria-hidden="true">⚽</span> Matchday
        </Link>
        <HealthStatus compact />
      </header>
      <main id="main" className="page">
        <Outlet />
      </main>
    </>
  )
}
