import { describe, expect, it } from 'vitest'
import { redirectTarget } from './redirect'

describe('redirectTarget', () => {
  it('returns to the page that asked for the login, with its query', () => {
    expect(redirectTarget({ from: { pathname: '/seasons/3/matches', search: '?matchday=5' } })).toBe(
      '/seasons/3/matches?matchday=5',
    )
  })

  it('falls back to the admin area', () => {
    expect(redirectTarget(null)).toBe('/admin')
    expect(redirectTarget({})).toBe('/admin')
    expect(redirectTarget({ from: { pathname: '/login' } })).toBe('/admin') // no loop
  })

  it('never leaves the app (no open redirect)', () => {
    for (const pathname of [
      'https://evil.example',
      '//evil.example/x',
      'evil.example',
      'javascript:alert(1)',
    ]) {
      expect(redirectTarget({ from: { pathname } })).toBe('/admin')
    }
  })
})
