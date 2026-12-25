import { http, HttpResponse } from 'msw'
import { session } from '../api/session'
import { server } from './server'

/** Start a test logged in, as if the tab was reloaded with a valid session */
export function loggedInAs(roles: ('ADMIN' | 'COACH' | 'PLAYER' | 'REFEREE')[], displayName = 'Anna Admin') {
  session.save('test-token', 3600)
  server.use(
    http.get('*/api/v1/me', () =>
      HttpResponse.json({ id: 1, email: 'anna@example.org', displayName, roles }),
    ),
  )
}
