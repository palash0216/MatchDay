import { screen, waitFor } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { http, HttpResponse } from 'msw'
import { beforeEach, describe, expect, it } from 'vitest'
import { session } from '../../api/session'
import { importedSeason } from '../../test/fixtures'
import { renderRoute } from '../../test/render'
import { server } from '../../test/server'

const ADMIN = { id: 1, email: 'anna@example.org', displayName: 'Anna Admin', roles: ['ADMIN'] as const }
const COACH = { id: 2, email: 'rita@example.org', displayName: 'Rita Coach', roles: ['COACH'] as const }
const PASSWORD = 'correct horse battery staple'

const problem = (status: number, title: string) =>
  HttpResponse.json({ type: `https://matchday.dev/errors/${status}`, title, status }, { status })

// What the server saw: which Authorization header /me got
let meAuthorization: string | null = null

function serverWith(user: typeof ADMIN | typeof COACH) {
  server.use(
    http.post('*/api/v1/auth/login', async ({ request }) => {
      const body = (await request.json()) as { email: string; password: string }
      return body.password === PASSWORD
        ? HttpResponse.json({ accessToken: `token-for-${user.id}`, tokenType: 'Bearer', expiresIn: 3600 })
        : problem(401, 'Invalid credentials')
    }),
    http.get('*/api/v1/me', ({ request }) => {
      meAuthorization = request.headers.get('Authorization')
      return meAuthorization === `Bearer token-for-${user.id}`
        ? HttpResponse.json(user)
        : problem(401, 'Unauthorized')
    }),
  )
}

async function logIn(password = PASSWORD) {
  await userEvent.type(await screen.findByLabelText('Email'), 'anna@example.org')
  await userEvent.type(screen.getByLabelText('Password'), password)
  await userEvent.click(screen.getByRole('button', { name: 'Log in' }))
}

beforeEach(() => {
  meAuthorization = null
})

describe('login', () => {
  it('sends anonymous visitors of /admin to the login and back after logging in', async () => {
    serverWith(ADMIN)
    const { router } = renderRoute('/admin')

    expect(await screen.findByRole('heading', { name: 'Log in' })).toBeInTheDocument()
    expect(router.state.location.pathname).toBe('/login')

    await logIn()
    expect(await screen.findByRole('heading', { name: 'Admin' })).toBeInTheDocument()
    expect(router.state.location.pathname).toBe('/admin')
    expect(meAuthorization).toBe('Bearer token-for-1')
    expect(screen.getByRole('link', { name: 'Admin' })).toBeInTheDocument()
    expect(screen.getByText('Anna Admin', { selector: '.user-name' })).toBeInTheDocument()
  })

  it('says so for a wrong password, empties the field and stays logged out', async () => {
    serverWith(ADMIN)
    renderRoute('/login')
    await logIn('wrong password')

    expect(await screen.findByRole('alert')).toHaveTextContent('Email or password is wrong.')
    expect(screen.getByLabelText('Password')).toHaveValue('')
    expect(screen.getByLabelText('Password')).toHaveAttribute('aria-invalid', 'true')
    expect(session.snapshot().token).toBeNull()
  })

  it('shows how long to wait after too many attempts', async () => {
    server.use(
      http.post('*/api/v1/auth/login', () =>
        HttpResponse.json(
          { type: 'https://matchday.dev/errors/too-many-requests', title: 'Too many requests', status: 429 },
          { status: 429, headers: { 'Retry-After': '42' } },
        ),
      ),
    )
    renderRoute('/login')
    await logIn()
    expect(await screen.findByRole('alert')).toHaveTextContent('Please wait 42 seconds')
  })

  it('never puts the password into storage or the URL', async () => {
    serverWith(ADMIN)
    const { router } = renderRoute('/login')
    await logIn()
    await screen.findByRole('heading', { name: 'Admin' })

    const stored = JSON.stringify({ ...window.sessionStorage }) + JSON.stringify({ ...window.localStorage })
    expect(stored).not.toContain(PASSWORD)
    expect(router.state.location.search + router.state.location.hash).not.toContain('horse')
  })
})

describe('roles', () => {
  it('refuses the admin area to a logged-in non-admin, and hides its link', async () => {
    serverWith(COACH)
    renderRoute('/admin')
    await logIn()

    expect(await screen.findByRole('heading', { name: 'Not allowed' })).toBeInTheDocument()
    expect(screen.getByText(/logged in as Rita Coach/)).toBeInTheDocument()
    expect(screen.queryByRole('link', { name: 'Admin' })).not.toBeInTheDocument()
  })
})

describe('session lifetime', () => {
  it('survives a reload: a stored token is used right away', async () => {
    serverWith(ADMIN)
    session.save('token-for-1', 3600) // as if the tab was reloaded while logged in
    renderRoute('/admin')
    expect(await screen.findByRole('heading', { name: 'Admin' })).toBeInTheDocument()
    expect(meAuthorization).toBe('Bearer token-for-1')
  })

  it('treats a token the server rejects as an expired session', async () => {
    serverWith(ADMIN)
    session.save('revoked-token', 3600)
    const { router } = renderRoute('/admin')

    expect(await screen.findByText('Your session has expired. Please log in again.')).toBeInTheDocument()
    expect(router.state.location.pathname).toBe('/login')
    expect(session.snapshot().token).toBeNull()
  })

  it('does not even send a token whose time ran out', async () => {
    serverWith(ADMIN)
    session.save('token-for-1', 0) // expires immediately
    renderRoute('/admin')
    expect(await screen.findByText('Your session has expired. Please log in again.')).toBeInTheDocument()
    expect(meAuthorization).toBeNull() // /me was never called
  })

  it('ends the session when ANY request with the token gets a 401', async () => {
    serverWith(ADMIN)
    session.save('token-for-1', 3600)
    server.use(http.get('*/api/v1/seasons', () => problem(401, 'Unauthorized')))
    renderRoute('/')

    expect(await screen.findByRole('link', { name: 'Log in' })).toBeInTheDocument()
    expect(session.snapshot().expiredNotice).toBe(true)
  })

  it('logs out: token gone, back to the start page', async () => {
    serverWith(ADMIN)
    server.use(http.get('*/api/v1/seasons', () => HttpResponse.json([importedSeason])))
    session.save('token-for-1', 3600)
    const { router } = renderRoute('/admin')

    await userEvent.click(await screen.findByRole('button', { name: 'Log out' }))
    await waitFor(() => expect(router.state.location.pathname).toBe('/'))
    expect(screen.getByRole('link', { name: 'Log in' })).toBeInTheDocument()
    expect(window.sessionStorage.getItem('matchday.session')).toBeNull()
    expect(session.snapshot().expiredNotice).toBe(false) // a logout is not an "expired" session
  })
})
