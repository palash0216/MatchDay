/**
 * Where the access token lives: sessionStorage (decision in ADR 0004).
 *
 * - survives a reload of the tab, gone when the tab closes, not shared with other tabs
 * - expires with the token (expiresIn from the login response); an expired token is
 *   never sent
 * - XSS could read it, like any storage JavaScript can reach. Defences: React escapes
 *   output, a strict Content Security Policy blocks injected scripts, and the token is
 *   valid for one hour only. The stronger option (httpOnly cookie) needs backend work.
 *
 * Never put the token in URLs, logs or error messages.
 */

const KEY = 'matchday.session'

export interface SessionState {
  readonly token: string | null
  readonly expiresAt: number // ms since epoch; 0 without token
  readonly expiredNotice: boolean // "your session has expired" should be shown
}

type Listener = () => void

const empty: SessionState = { token: null, expiresAt: 0, expiredNotice: false }

function read(): SessionState {
  try {
    const raw = window.sessionStorage.getItem(KEY)
    if (!raw) return empty
    const parsed: unknown = JSON.parse(raw)
    if (
      typeof parsed === 'object' &&
      parsed !== null &&
      typeof (parsed as { token?: unknown }).token === 'string' &&
      typeof (parsed as { expiresAt?: unknown }).expiresAt === 'number'
    ) {
      const { token, expiresAt } = parsed as { token: string; expiresAt: number }
      return { token, expiresAt, expiredNotice: false }
    }
  } catch {
    // storage disabled (privacy mode) or garbage in it: start logged out
  }
  return empty
}

function write(state: SessionState) {
  try {
    if (state.token) {
      window.sessionStorage.setItem(KEY, JSON.stringify({ token: state.token, expiresAt: state.expiresAt }))
    } else {
      window.sessionStorage.removeItem(KEY)
    }
  } catch {
    // storage not available: the session then lives in memory only
  }
}

let state: SessionState = read()
const listeners = new Set<Listener>()

function set(next: SessionState) {
  state = next // a NEW object on every change: React's useSyncExternalStore needs that
  write(next)
  for (const listener of listeners) listener()
}

export const session = {
  /** Current state; the same object until something changes */
  snapshot: (): SessionState => state,

  subscribe(listener: Listener): () => void {
    listeners.add(listener)
    return () => listeners.delete(listener)
  },

  save(token: string, expiresInSeconds: number) {
    set({ token, expiresAt: Date.now() + expiresInSeconds * 1000, expiredNotice: false })
  },

  /** 'expired': the server rejected the token, or its time ran out -> tell the user */
  clear(reason: 'logout' | 'expired') {
    set({ token: null, expiresAt: 0, expiredNotice: reason === 'expired' })
  },

  dismissNotice() {
    if (state.expiredNotice) set({ ...state, expiredNotice: false })
  },

  /** For tests: forget everything, also in sessionStorage */
  reset() {
    set(empty)
  },
}

/** The token if it is still valid, else null */
export function validToken(current: SessionState, now = Date.now()): string | null {
  return current.token !== null && current.expiresAt > now ? current.token : null
}
