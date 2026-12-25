import { Navigate, Outlet, useLocation } from 'react-router'
import { ErrorMessage, LoadingRows } from '../../components/QueryStates'
import { useAuth } from './useAuth'

/**
 * Guards admin routes. This is about USABILITY, not security: hiding a page in the
 * browser protects nothing. The server checks the ADMIN role on every admin request
 * (AdminFilter, access matrix test) — that is the real protection.
 */
export function RequireAdmin() {
  const auth = useAuth()
  const location = useLocation()

  if (auth.status === 'loading') return <LoadingRows rows={3} label="Checking your session" />
  if (auth.status === 'error') return <ErrorMessage error={undefined} onRetry={auth.retry} />
  if (auth.status === 'anonymous') {
    // Come back here after logging in
    return <Navigate to="/login" replace state={{ from: location }} />
  }
  if (!auth.isAdmin) {
    return (
      <div className="message message--empty">
        <h1>Not allowed</h1>
        <p>
          You are logged in as {auth.user?.displayName}, but this area is for admins only. An admin can give
          you the ADMIN role.
        </p>
      </div>
    )
  }
  return <Outlet />
}
