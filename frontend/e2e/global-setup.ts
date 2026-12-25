import type { FullConfig } from '@playwright/test'

/** Fails early, with a clear message, when the backend or test data is missing */
export default async function globalSetup(config: FullConfig) {
  const base = config.projects[0]?.use.baseURL ?? 'http://127.0.0.1:4173'
  let health: Response
  try {
    health = await fetch(`${base}/api/v1/health/ready`)
  } catch {
    throw new Error(`Frontend not reachable at ${base}.`)
  }
  if (!health.ok) {
    throw new Error(
      `The backend is not ready (GET /api/v1/health/ready → ${health.status}).\n` +
        'Start it first in another terminal — see frontend/e2e/README.md.',
    )
  }
  const seasons = (await (await fetch(`${base}/api/v1/seasons`)).json()) as {
    matches: { finished: number }
  }[]
  if (!seasons.some((season) => season.matches.finished > 0)) {
    throw new Error(
      'No season with finished matches. Import one first: matchday-admin import --league bl1 --season 2024',
    )
  }
  if (!process.env.E2E_ADMIN_EMAIL || !process.env.E2E_ADMIN_PASSWORD) {
    console.warn('E2E_ADMIN_EMAIL / E2E_ADMIN_PASSWORD not set: admin tests are skipped.')
  }
}
