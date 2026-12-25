import { describe, expect, it } from 'vitest'
import { formatDate, formatDifference, formatKickoff, formatTime, localDayKey, matchdayCount } from './format'
import { playerName } from './names'
import { parseId } from './params'

const berlin = { timeZone: 'Europe/Berlin', locale: 'de-DE' }

describe('formatKickoff', () => {
  it('shows summer time in Berlin as UTC+2', () => {
    // Gladbach - Leverkusen, the 2024/25 opening match
    expect(formatKickoff('2024-08-23T18:30:00Z', berlin)).toMatch(/23\.08\.?,? 20:30/)
  })

  it('shows winter time in Berlin as UTC+1', () => {
    expect(formatKickoff('2024-12-21T14:30:00Z', berlin)).toMatch(/21\.12\.?,? 15:30/)
  })

  it('follows the viewer, not the server: the same kickoff in London', () => {
    expect(formatKickoff('2024-08-23T18:30:00Z', { timeZone: 'Europe/London', locale: 'en-GB' })).toMatch(
      /19:30/,
    )
  })
})

describe('formatTime', () => {
  it("shows only the local time, in the viewer's format", () => {
    expect(formatTime('2024-08-23T18:30:00Z', berlin)).toBe('20:30')
    expect(formatTime('2024-08-23T18:30:00Z', { timeZone: 'Europe/Berlin', locale: 'en-US' })).toMatch(
      /08:30\sPM/,
    )
  })
})

describe('localDayKey', () => {
  it('puts a late UTC kickoff on the next day in Berlin', () => {
    expect(localDayKey('2024-08-23T22:30:00Z', berlin)).toBe('2024-08-24')
    expect(localDayKey('2024-08-23T22:30:00Z', { timeZone: 'UTC' })).toBe('2024-08-23')
  })
})

describe('small helpers', () => {
  it('formats a date without shifting it by the time zone', () => {
    expect(formatDate('2024-08-23', { locale: 'en-GB' })).toBe('23 Aug 2024')
  })

  it('always shows the sign of a goal difference', () => {
    expect(formatDifference(5)).toBe('+5')
    expect(formatDifference(0)).toBe('0')
    expect(formatDifference(-3)).toBe('-3')
  })

  it('counts matchdays of a double round robin', () => {
    expect(matchdayCount(18)).toBe(34) // Bundesliga
    expect(matchdayCount(4)).toBe(6)
    expect(matchdayCount(1)).toBe(0)
  })

  it('accepts only positive integer ids from the URL', () => {
    expect(parseId('3')).toBe(3)
    for (const bad of [undefined, '', '0', '-1', '1.5', 'abc', '007', '3abc']) {
      expect(parseId(bad)).toBeUndefined()
    }
  })

  it('joins player names, also when imported players have only one', () => {
    const team = { id: 1, name: 'X' }
    expect(
      playerName({ rank: 1, player: { id: 1, firstName: '', lastName: 'H. Kane' }, team, goals: 1 }),
    ).toBe('H. Kane')
    expect(
      playerName({ rank: 1, player: { id: 2, firstName: 'Florian', lastName: 'Wirtz' }, team, goals: 1 }),
    ).toBe('Florian Wirtz')
  })
})
