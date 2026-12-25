import type { Location } from 'react-router'

/**
 * Where to go after logging in: the page that sent the user to the login (router
 * state), else the admin area. Only paths inside this app: a crafted
 * "from=https://evil.example" must never become a redirect (open redirect).
 */
export function redirectTarget(state: unknown, fallback = '/admin'): string {
  const from = (state as { from?: Partial<Location> } | null)?.from
  const path = from?.pathname
  if (typeof path !== 'string' || !path.startsWith('/') || path.startsWith('//')) return fallback
  if (path === '/login') return fallback
  return path + (from?.search ?? '')
}
