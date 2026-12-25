import type { TopScorer } from './queries'

// Imported players have only one name string ("A. Kramaric" in lastName, empty firstName)
export function playerName(scorer: TopScorer): string {
  return [scorer.player.firstName, scorer.player.lastName].filter((part) => part.length > 0).join(' ')
}
