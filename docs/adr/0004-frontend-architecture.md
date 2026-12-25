# ADR 0004: Frontend architecture

- **Status:** accepted
- **Date:** 2026-12-22
- **Phase:** 9 (Frontend)

## Context

Matchday has a complete JSON API (OpenAPI 0.6.0) but no user interface: everything
is curl or the CLI. Phase 9 adds a browser client for the public pages (seasons,
standings, matches, top scorers) and an admin area (imports, forecasts). Free tools
only; the result should look like what German companies use in practice.

## Decision 1: A single-page app with Vite, React and TypeScript

| Option | For | Against |
|---|---|---|
| **SPA: Vite + React + TS (chosen)** | the API already exists; static files, served by any web server; the most requested frontend stack in job ads | first load needs JavaScript; no SEO (not needed: no public marketing pages) |
| Next.js / server rendering | SEO, fast first paint | a second server runtime (Node) next to Drogon; more moving parts than this app needs |
| HTML templates rendered by Drogon | one process | C++ for UI changes; little interactivity; rarely asked for |

Started from the **official Vite template** (`npm create vite -- --template react-ts`).

## Decision 2: TypeScript 5.9, not 7 — and oxlint

The template now ships **TypeScript 7** (the new native compiler). `openapi-typescript`
(Decision 4) uses the TypeScript *compiler API*, which TypeScript 7 does not provide
yet, and declares `peer typescript ^5.x`. Forcing it would be "installed but broken".
→ **TypeScript 5.9** until the tools we depend on support 7. New is not automatically
better when the ecosystem has not caught up.

Settings beyond the template: `strict`, `noUncheckedIndexedAccess` (an array element
or map entry may be `undefined` — the compiler makes us check), `noImplicitOverride`.

Linting: the template uses **oxlint** (same rule names as ESLint, much faster) instead
of ESLint; kept, with `--deny-warnings`. Formatting: Prettier.

## Decision 3: TanStack Query for server data

| Option | For | Against |
|---|---|---|
| **TanStack Query (chosen)** | caching, de-duplication, retries, polling (the import status in #90), loading/error states built in | one more library and concept |
| `fetch` in `useEffect` | no dependency | every component re-implements loading, errors, races, cancelling, caching |
| Redux / Zustand | global client state | the state here is *server* data; a cache, not a store, is the right tool |

Defaults: no retries for 4xx (the same request fails the same way again), 30 s stale time.

## Decision 4: A typed API client generated from the OpenAPI file

`openapi-typescript` turns `docs/api/openapi.yaml` into TypeScript types
(`npm run api:types`); `openapi-fetch` (2 KB) uses them. A wrong path, parameter or
field name is a **compile error**, not a runtime surprise. `unwrap()` turns every
failure into an `ApiError` with the HTTP status and the server's Problem JSON.

Consequence: the OpenAPI file becomes load-bearing. **Known limit:** the backend tests
do not yet verify that responses match it (contract testing between backend and spec
is a candidate for the CI phase).

## Decision 5: Same origin — a proxy instead of CORS

In development the browser talks only to the Vite dev server (port 5173), which
forwards `/api` to the backend (port 8080). In production a reverse proxy will serve
the static files and forward `/api` the same way (Phase 10). For the browser,
frontend and API are always the **same origin**:

- no CORS configuration needed (and no risk of a too-permissive one)
- the backend's security headers pass through unchanged
- cookies would be possible later without cross-site rules

If the frontend is ever hosted on another domain, CORS gets an explicit allow-list —
never `*` together with credentials.

## Decision 6: Plain CSS with variables, semantic HTML

No component library: the app is small, and semantic HTML (`<table>`, `<nav>`,
`<button>`, labels, `role="status"`) gives accessibility for free. Colours and spacing
as CSS variables in one file. Revisit if the UI grows.

## Decision 7: Testing pyramid

| Level | Tool | What |
|---|---|---|
| unit / component | Vitest + Testing Library + **MSW** | components against a fake API: every state (loading, data, empty, error) |
| end to end | Playwright (#91) | the real backend + database in a real browser |
| accessibility | axe (#91) | automated checks on every page |

MSW intercepts `fetch` itself, so components are tested with the real client code;
unhandled requests fail the test (`onUnhandledFrame: 'error'`).

## Decision 8: The access token lives in sessionStorage (#89)

| Option | After a reload | If an attacker gets script into the page (XSS) | Verdict |
|---|---|---|---|
| localStorage | kept, shared by all tabs, survives closing the browser | can read it; it stays valid until it expires | no: the longest life for a stolen token |
| **sessionStorage (chosen)** | kept in this tab; gone when the tab closes; other tabs log in separately | can read it, valid ≤ 1 h | yes, together with a strict CSP |
| memory only | gone: log in again after every reload | harder to take away, but can still act while the page is open | no: unusable while watching an import |
| httpOnly cookie | kept | cannot read it at all | best, but needs cookie auth + CSRF protection in the backend → later phase |

Rules around it:
- the token expires with `expiresIn` from the login; an expired token is never sent
- a 401 on a request that carried the token ends the session once ("your session has
  expired"); a 401 without a token (wrong password) is just an answer
- roles come from `GET /me`, never from decoding the token in the browser
- the password is read from the form once on submit (not kept in React state), emptied
  after a failed attempt, never stored or put in a URL — tested
- after login, back to the page that asked for it, but only to paths of this app (no
  open redirect) — tested
- the production build carries a **Content Security Policy** (`script-src 'self'`, no
  inline scripts, `connect-src 'self'`, …) as a `<meta>` tag; the dev server cannot (hot
  reload needs inline scripts). `frame-ancestors` only works as an HTTP header → set by
  the reverse proxy in Phase 10
- hiding admin pages in the browser is usability, not security: the server checks
  the ADMIN role on every admin request (access matrix test)

## Open

- httpOnly cookie instead of sessionStorage, once the backend supports it.
