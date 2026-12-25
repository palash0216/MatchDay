import { useEffect, useRef } from 'react'
import { Link, NavLink, Outlet, useLocation, useNavigate } from 'react-router'
import { useAuth } from '../features/auth/useAuth'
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
        <div className="header-right">
          <HealthStatus compact />
          <UserMenu />
        </div>
      </header>
      <main id="main" className="page">
        <Outlet />
      </main>
    </>
  )
}

function UserMenu() {
  const auth = useAuth()
  const location = useLocation()
  const navigate = useNavigate()
  const loggingOut = useRef(false)

  // Log out in two steps: go to the start page, and only once that page is RENDERED
  // end the session. Ending it first, the admin guard sees "logged out" and redirects
  // to the login page. Awaiting navigate() is not enough: in a real browser it resolves
  // before the new page is rendered (the unit test passed, the browser did not).
  // Why that happens: the router renders navigations as a low-priority transition,
  // while the session change is urgent, so React renders the session change first.
  const { logout } = auth
  useEffect(() => {
    if (loggingOut.current && location.pathname === '/') {
      loggingOut.current = false
      logout()
    }
  }, [location.pathname, logout])

  if (auth.status === 'authenticated') {
    return (
      <nav aria-label="Account" className="user-menu">
        {auth.isAdmin && (
          <NavLink to="/admin" className="header-link">
            Admin
          </NavLink>
        )}
        <span className="user-name">{auth.user?.displayName}</span>
        <button
          type="button"
          className="header-link button-link"
          onClick={() => {
            if (location.pathname === '/') {
              logout() // already on the start page: nothing to wait for
              return
            }
            loggingOut.current = true
            void navigate('/')
          }}
        >
          Log out
        </button>
      </nav>
    )
  }
  if (location.pathname === '/login') return null
  return (
    <Link to="/login" state={{ from: location }} className="header-link">
      Log in
    </Link>
  )
}
