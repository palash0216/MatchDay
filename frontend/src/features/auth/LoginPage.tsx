import { type FormEvent, useRef } from 'react'
import { Navigate, useLocation, useNavigate } from 'react-router'
import { session } from '../../api/session'
import { LoadingRows } from '../../components/QueryStates'
import { redirectTarget } from './redirect'
import { loginErrorMessage, useAuth, useLogin } from './useAuth'

export function LoginPage() {
  const auth = useAuth()
  const login = useLogin()
  const navigate = useNavigate()
  const location = useLocation()
  const passwordRef = useRef<HTMLInputElement>(null)
  const target = redirectTarget(location.state)

  if (auth.status === 'loading') return <LoadingRows rows={2} label="Checking your session" />
  if (auth.status === 'authenticated') return <Navigate to={target} replace />

  // Uncontrolled inputs read once on submit: the password never sits in React state,
  // and the field is emptied after a failed attempt
  const onSubmit = (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault()
    const form = new FormData(event.currentTarget)
    session.dismissNotice()
    login.mutate(
      { email: String(form.get('email') ?? '').trim(), password: String(form.get('password') ?? '') },
      {
        onSuccess: () => void navigate(target, { replace: true }),
        onError: () => {
          if (passwordRef.current) {
            passwordRef.current.value = ''
            passwordRef.current.focus()
          }
        },
      },
    )
  }

  const error = login.isError ? loginErrorMessage(login.error) : undefined
  return (
    <div className="narrow">
      <h1>Log in</h1>
      {auth.sessionExpired && !login.isError && (
        <p role="status" className="message message--info">
          Your session has expired. Please log in again.
        </p>
      )}
      <form className="form card" onSubmit={onSubmit} noValidate={false}>
        <label className="field">
          <span>Email</span>
          <input name="email" type="email" autoComplete="username" required maxLength={254} />
        </label>
        <label className="field">
          <span>Password</span>
          <input
            ref={passwordRef}
            name="password"
            type="password"
            autoComplete="current-password"
            required
            maxLength={256}
            aria-invalid={error ? true : undefined}
            aria-describedby={error ? 'login-error' : undefined}
          />
        </label>
        {error && (
          <p id="login-error" role="alert" className="message message--error">
            {error}
          </p>
        )}
        <button type="submit" className="button button--primary" disabled={login.isPending}>
          {login.isPending ? 'Logging in…' : 'Log in'}
        </button>
      </form>
    </div>
  )
}
