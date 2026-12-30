# End-to-end tests (Playwright)

The **production build** (with its Content Security Policy) in a real Chromium,
against the **real backend** and database. They catch what jsdom cannot see:
layout, timing between router and state, CSP violations, accessibility.

## Run them

```bash
# once: Playwright's Chromium (+ the Linux libraries it needs, asks for sudo)
cd frontend
npx playwright install --with-deps chromium

# terminal 1: the backend, with .env loaded (see docs/development-setup.md)
cd ~/projects/MatchDay && set -a && source .env && set +a
cd backend && ./build/debug/matchday

# terminal 2: the tests (Playwright builds the app and starts `vite preview` itself)
cd ~/projects/MatchDay && set -a && source .env && set +a
cd frontend && npm run e2e
```

Needs:

- a season with finished matches: `matchday-admin import --league bl1 --season 2024`
- for the admin tests, an ADMIN user, in `.env` (never in a command line, never
  committed):
  ```
  E2E_ADMIN_EMAIL=you@example.org
  E2E_ADMIN_PASSWORD=…
  ```
  Without them the admin tests are **skipped** (the run says so), the rest still runs.

If the backend is not running, the run stops at once with "The backend is not ready".

### Against the Docker Compose stack

```bash
docker compose --profile app up -d --build        # app on http://localhost:8000
cd frontend && set -a && source ../.env && set +a
E2E_BASE_URL=http://localhost:8000 npm run e2e
```

With `E2E_BASE_URL`, Playwright starts nothing itself and tests the app at that
address: here the real nginx with its security headers in front of the backend
container. The admin user must exist in that database (the stack uses the same
database as native development).

## What they cover

| File                  | Checks                                                                                                                                                              |
| --------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `public.spec.ts`      | season list → season → standings; matchday in the URL survives Next, reload (SPA fallback) and Back; top scorers; "not found"                                       |
| `auth.spec.ts`        | wrong password; protected page → login → back; session survives a reload; **logout ends on `/`** (#89 bug)                                                          |
| `admin.spec.ts`       | dry-run import finishes and the **history shows it at once** (#90 bug); forecast: **bars inside their columns**, **seed exactly as in the raw API JSON** (#90 bugs) |
| `a11y.spec.ts`        | axe (WCAG 2.1 A/AA) on every page, public and admin                                                                                                                 |
| every test            | fails on any **CSP violation** or uncaught JavaScript error (`fixtures.ts`)                                                                                         |
| `screenshots.spec.ts` | not a test: `npm run screenshots` makes the README images in `docs/images/`                                                                                         |

Each check was proven to fail: the old #89/#90 bugs put back, a label removed, an
image from another site added — every time the matching test went red.

## Notes

- **One worker**: all tests share one backend and database, so they run one after
  another. They add data to your dev database: forecasts and import runs (a dry run
  saves no season data, but it is listed in the history).
- Admin tests log in through the API and put the token into sessionStorage (faster);
  `auth.spec.ts` uses the real form.
- A failure keeps a **trace**: `npx playwright show-trace test-results/…/trace.zip`
  shows every step with DOM, network and console. `npm run e2e:ui` runs them
  interactively.
- Results go to `test-results/` and `playwright-report/` (git-ignored).
- axe finds what a machine can find (contrast, names, roles, landmarks), about a third
  of accessibility problems. Keyboard use and screen readers still need a person.
