import { http, HttpResponse } from 'msw'
import { setupServer } from 'msw/node'

// A fake API for component tests: no backend, no network. Each test registers the
// answers it needs with server.use(...); anything unexpected fails the test.
// Default: the health badge in the page header (on every page) sees a healthy server.
export const server = setupServer(
  http.get('*/api/v1/health/ready', () =>
    HttpResponse.json({ status: 'ok', database: 'up', version: '0.7.0' }),
  ),
)
