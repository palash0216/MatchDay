# Frontend

React + TypeScript single-page app in `frontend/`. Decisions: [ADR 0004](adr/0004-frontend-architecture.md).

## Run it

```bash
# once: Node.js LTS via nvm, then
cd frontend
npm ci                      # exact versions from package-lock.json

# terminal 1: backend (from backend/, with .env loaded)
./build/debug/matchday
# terminal 2: frontend
npm run dev                 # http://localhost:5173
```

```
browser ──► Vite dev server :5173 ──► /api/* forwarded ──► Drogon :8080 ──► PostgreSQL
            (serves the app)          (same origin: no CORS)
```

## Scripts

| Script | Does |
|---|---|
| `npm run dev` | dev server with hot reload and the `/api` proxy |
| `npm run build` | type-check, then a production build in `dist/` |
| `npm run typecheck` | `tsc -b` |
| `npm run lint` | oxlint, warnings fail |
| `npm run format` / `format:check` | Prettier |
| `npm test` / `test:watch` | Vitest (unit and component tests, jsdom) |
| `npm run test:coverage` | Vitest with coverage; fails below the thresholds in `vite.config.ts` |
| `npm run size` | fails when the build is over its budget (gzip: JS 140 kB, CSS 10 kB) |
| `npm run e2e` / `e2e:ui` | Playwright in a real browser, needs the backend ([e2e/README](../frontend/e2e/README.md)) |
| `npm run screenshots` | regenerate the README images in `docs/images/` |
| `npm run api:types` | regenerate `src/api/schema.d.ts` from `docs/api/openapi.yaml` |
| `npm run check` | format, lint, typecheck, tests + coverage, build, size — no backend needed |

**When the API changes:** update `docs/api/openapi.yaml`, run `npm run api:types`,
then `npm run typecheck` shows every place in the UI that must follow.

## Pages and URLs

| URL | Page |
|---|---|
| `/` | all seasons, newest first: status, "imported from OpenLigaDB", dates, progress |
| `/seasons/:id` | standings (relegation zone marked, also for screen readers) |
| `/seasons/:id/matches?matchday=12` | one matchday, grouped by day; default: last matchday of a finished season, else 1 |
| `/seasons/:id/scorers` | top 20 scorers |
| anything else, unknown or invalid season id | "Not found" |

Every tab and every matchday has its own URL: links can be shared, Back works.

**Times.** The API sends UTC. The UI formats with `Intl.DateTimeFormat` in the
**viewer's** time zone and locale (Berlin summer: 18:30 UTC → 20:30; winter: 14:30 UTC
→ 15:30; an en-US browser shows "08:30 PM"). Matches are grouped by the viewer's local
day. Tests pin `timeZone`/`locale` explicitly.

**Every data view has four states**, each with a test: loading (skeleton rows,
announced to screen readers), data, empty (a sentence saying what is missing), error
(plain words + "Try again"). An error in one tab keeps the season header.

**Accessibility basics:** real `<table>` with caption and `scope` headers, tabs as a
`<nav>` with `aria-current`, a skip link, visible focus, no information by colour
alone, no animation for `prefers-reduced-motion`. Narrow screens hide W/D/L/Goals.

**Production note (Phase 10):** URLs like `/seasons/3/matches` exist only in the
browser. The web server must answer every unknown path with `index.html` (SPA
fallback), otherwise a reload on such a URL is a 404. Vite's dev server does this
already.

## Login and the admin area

| URL | Who |
|---|---|
| `/login` | anyone; afterwards back to where they came from (default `/admin`) |
| `/admin` | ADMIN; logged out → login and back; logged in without ADMIN → "Not allowed" |

- token in **sessionStorage** (ADR 0004, Decision 8): survives a reload, not a closed
  tab, not shared with other tabs
- `src/api/session.ts` holds it; the client attaches it to every request and ends the
  session on a 401 to a request that carried it
- `useAuth()`: status (anonymous · loading · authenticated · error), user from `/me`,
  `isAdmin`, logout; `useLogin()`: the login request
- `RequireAdmin`: the guard for `/admin/*` routes
- error messages: 401 "Email or password is wrong", 429 "wait N seconds" (from
  `Retry-After`), unreachable, server problem
- **CSP** in the production build only (`npm run build` → `dist/index.html`)

**Logout pitfall** (found in a real browser, not by the unit test): ending the session
before the start page is rendered makes the admin guard redirect to the login page.
The router renders navigations as a low-priority transition, the session change is
urgent. Logout therefore navigates first and ends the session in an effect once `/`
is rendered. The memory router in the unit test has different timing, so the test
passed with the bug: one reason for real-browser tests (#91).

## Admin: imports and forecasts

| URL | What |
|---|---|
| `/admin` | cards to the two admin tasks |
| `/admin/imports` | start an import (league, season, dry run) + the 20 latest runs |
| `/admin/imports/:importId` | one run: status, counts, error, rejected records |
| `/seasons/:id/forecast` | everyone sees the latest forecast; admins also get "Run forecast" (10k / 100k / 1M seasons) |

- the form checks the same rules as the API (`importRules.ts`) and sends nothing invalid;
  the API still checks everything — the browser can be bypassed
- a started run is **polled**: every 1 s at first, then less often up to 5 s
  (`pollDelay`), and only while the page is open; the history refreshes every 3 s
  while a run in it is RUNNING
- when a run finishes: its new state is written into the cached history at once, the
  history is reloaded, and after a real (not dry) import the season pages are reloaded
- 409 "already running" and 429 "queue full, try again in N s" get their own messages
- forecast bars are SVG (`<rect>` with a width attribute), no `style` at all. (React's
  `style` prop would pass the CSP: it is set via JavaScript, and `style-src` only blocks
  `style="…"` in HTML and `<style>` tags — found by an e2e mutation check, #91)

**Three bugs found in the real browser** (all unit tests were green):

1. *Stale history.* Back from a finished run, the history still said "running". The
   app's QueryClient has `staleTime: 30 s` (cached data is shown without a request),
   but the tests built their own client without it, so in tests every page refetched.
   Fix: one `createQueryClient()` (`src/api/queryClient.ts`) used by `main.tsx` AND the
   tests, and the finished run updates the cached history. The regression test fails
   without the fix.
2. *Rounded seed.* A forecast showed seed `5998818858655920000`. The backend chose
   random seeds up to 2^63 − 1, but JavaScript numbers are exact only up to
   2^53 − 1 (`Number.MAX_SAFE_INTEGER`); `JSON.parse` silently rounded it, so "rerun with
   the same seed" would give a different result. Fix in the **API** (0.7.1), not in the
   page: seeds are 0 … 2^53 − 1, random ones too; a larger seed in a request → 400. That
   keeps the contract safe for every client, not only ours.
3. *Bars in the wrong column.* `display: flex` on a `<td>` makes it stop being a table
   cell; both bars ended up under "Title". Fix: the flex layout is on a `<div>` inside
   the cell. jsdom computes no layout, so this is checked in the browser (#91).

## Docker image

In production a small nginx serves the built app and forwards `/api` to the backend:
`frontend/Dockerfile`, config in `frontend/docker/`. Build and check it with
`frontend/docker/test-image.sh`. What nginx does (SPA fallback, caching, security
headers, `/api` proxy) and its settings: [containers.md](containers.md#frontend-image).

## Structure

```
src/
  api/          client.ts (typed client, ApiError, unwrap) · session.ts (token) · queryClient.ts
                (cache settings for app AND tests) · schema.d.ts (generated, do not edit)
  features/     one folder per area: health/, seasons/, auth/, admin/ … component + its test side by side
                seasons/: queries.ts (TanStack Query hooks + cache keys), format.ts, pages and tabs
  components/   shared UI pieces: QueryStates (loading, error with retry, empty)
  routes/       routes.tsx (one route table for app AND tests), Layout, NotFoundPage
  test/         MSW server, test setup, render helpers
  main.tsx      root: createQueryClient() + App
  App.tsx       layout
```

## Tests

Component tests run against **MSW**, a fake API that intercepts `fetch`. Each test
registers exactly the answers it needs; any other request fails the test.

```ts
server.use(http.get('*/api/v1/health/ready', () => HttpResponse.json({ status: 'ok', database: 'up', version: '0.6.0' })))
```

Path parameters in MSW are written `:clubId`, not `{clubId}` as in OpenAPI.

Page tests render the **real route table** at a URL (`renderRoute('/seasons/3/matches')`
in `src/test/render.tsx`), so they navigate exactly like the app. Shared fake data is in
`src/test/fixtures.ts`. The health badge (on every page) has a default answer.

**Three levels:**

| Level | Tool | Needs | Catches |
|---|---|---|---|
| unit/component (79) | Vitest + Testing Library + MSW, jsdom | nothing | logic, rendering, states, cache behaviour |
| end-to-end (11) | Playwright, real Chromium, production build | backend + data | layout, real timing, CSP, SPA fallback, real API |
| accessibility | axe in the e2e run | backend + data | contrast, names, roles, landmarks |

Coverage (Dec 2026): 94 % lines, 84 % branches; thresholds 90 / 80. Bundle: 117 kB
JS gzip, budget 140 kB.

Tests use the **same QueryClient settings as the app** (`createQueryClient({ retry:
false })`): a test client with other cache rules hid the stale-history bug.

Mutation checks so far: relegation zone off by one, kickoff shown in UTC instead of
local time, "always matchday 1", history not refreshed after a run — each caught by the
expected tests.

## Pages (wireframes, numbers illustrative)

```
/                                        /seasons/:id
┌──────────────────────────────────┐     ┌──────────────────────────────────────────┐
│ ⚽ Matchday              [Log in] │     │ ⚽ Matchday                      [Log in] │
├──────────────────────────────────┤     ├──────────────────────────────────────────┤
│ Seasons                          │     │ 1. Fußball-Bundesliga · 2024/25 FINISHED │
│ ┌──────────────────────────────┐ │     │ [Standings] [Matches] [Top scorers]      │
│ │ 1. Fußball-Bundesliga 2024/25│ │     │  #  Team          P  W  D  L  GD  Pts    │
│ │ finished · imported        → │ │     │  1  FC Bayern    34 25  7  2 +68   82    │
│ └──────────────────────────────┘ │     │  2  Leverkusen   34 19 12  3 +29   69    │
│ ┌──────────────────────────────┐ │     │  …                                       │
│ │ Weimar Kreisliga 2026/27     │ │     │ 17  Kiel         34  6  7 21 -31   25 ▼  │
│ │ running · hand-made        → │ │     │ 18  Bochum       34  6  7 21 -34   25 ▼  │
│ └──────────────────────────────┘ │     └──────────────────────────────────────────┘
└──────────────────────────────────┘

/login                                   /admin/imports
┌──────────────────────────────────┐     ┌──────────────────────────────────────────┐
│ Log in                           │     │ Import from OpenLigaDB                   │
│ Email    [________________]      │     │ League [bl1 ] Season [2024] [ ] dry run  │
│ Password [________________]      │     │ [Start import]                           │
│ [Log in]                         │     │ ● RUNNING … → ✓ SUCCEEDED                │
│ ⚠ Too many attempts — wait 60 s  │     │   1565 unchanged · 9 skipped [details]   │
└──────────────────────────────────┘     │ History: #5 ✓ bl1 2024 · #4 ✓ … · #1 ✗  │
                                         └──────────────────────────────────────────┘
```
