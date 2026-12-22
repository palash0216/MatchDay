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
| `npm test` / `test:watch` | Vitest |
| `npm run api:types` | regenerate `src/api/schema.d.ts` from `docs/api/openapi.yaml` |
| `npm run check` | everything above, in the order CI will run it |

**When the API changes:** update `docs/api/openapi.yaml`, run `npm run api:types`,
then `npm run typecheck` shows every place in the UI that must follow.

## Structure

```
src/
  api/          client.ts (typed client, ApiError, unwrap) · schema.d.ts (generated, do not edit)
  features/     one folder per area: health/, seasons/, auth/, admin/ … component + its test side by side
  components/   shared UI pieces (later)
  test/         MSW server, test setup, render helpers
  main.tsx      QueryClient + root
  App.tsx       layout
```

## Tests

Component tests run against **MSW**, a fake API that intercepts `fetch`. Each test
registers exactly the answers it needs; any other request fails the test.

```ts
server.use(http.get('*/api/v1/health/ready', () => HttpResponse.json({ status: 'ok', database: 'up', version: '0.6.0' })))
```

Path parameters in MSW are written `:clubId`, not `{clubId}` as in OpenAPI.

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
