import { setupServer } from 'msw/node'

// A fake API for component tests: no backend, no network. Each test registers the
// answers it needs with server.use(...); anything unexpected fails the test.
export const server = setupServer()
