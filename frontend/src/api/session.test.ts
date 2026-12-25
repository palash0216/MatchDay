import { describe, expect, it } from 'vitest'
import { session, validToken } from './session'

describe('session', () => {
  it('keeps the token until it expires', () => {
    session.save('t0k3n', 3600)
    const state = session.snapshot()
    expect(validToken(state)).toBe('t0k3n')
    expect(validToken(state, state.expiresAt - 1)).toBe('t0k3n')
    expect(validToken(state, state.expiresAt)).toBeNull() // expired: never sent again
  })

  it('stores it in sessionStorage (this tab only) and nowhere else', () => {
    session.save('t0k3n', 3600)
    expect(window.sessionStorage.getItem('matchday.session')).toContain('t0k3n')
    expect(window.localStorage.length).toBe(0)
    session.clear('logout')
    expect(window.sessionStorage.getItem('matchday.session')).toBeNull()
  })

  it('remembers why it ended: a notice for "expired", none for "logout"', () => {
    session.save('t', 60)
    session.clear('expired')
    expect(session.snapshot().expiredNotice).toBe(true)
    session.dismissNotice()
    expect(session.snapshot().expiredNotice).toBe(false)

    session.save('t', 60)
    session.clear('logout')
    expect(session.snapshot().expiredNotice).toBe(false)
  })

  it('gives React a new object only when something changed', () => {
    const before = session.snapshot()
    expect(session.snapshot()).toBe(before)
    session.save('t', 60)
    expect(session.snapshot()).not.toBe(before)
  })

  it('tells subscribers about changes', () => {
    let calls = 0
    const unsubscribe = session.subscribe(() => (calls += 1))
    session.save('t', 60)
    session.clear('logout')
    unsubscribe()
    session.save('t', 60)
    expect(calls).toBe(2)
  })
})
