# Security

Security model of the Matchday backend, built in Phase 7 (issues #62–#67).

Decisions and alternatives: [ADR 0002](adr/0002-authentication.md).

## What we protect (assets)

| Asset | Why it matters |
|---|---|
| User accounts and password hashes | account takeover; reused passwords elsewhere |
| ADMIN role | can change fixtures, roles and all league data |
| League data (matches, results, reports) | integrity — results must not be faked |
| Personal data (names, emails) | GDPR (NFR4) |
| JWT signing secret | whoever has it can create valid tokens for anyone |
| Database credentials | full access to everything |

## Who might attack (actors)

- **Anonymous internet user** — can call every public endpoint.
- **Logged-in user with a low role** (PLAYER, COACH) — tries to do ADMIN things.
- **Attacker with a stolen database dump** — tries to recover passwords.
- **Attacker with a stolen token** — tries to use it as long as possible.

## Threats (STRIDE) and countermeasures

| STRIDE | Threat | Countermeasure | Status |
|---|---|---|---|
| **S**poofing | guessing / stuffing / spraying passwords | Argon2id, login rate limits per account and per IP | ✅ (#62, #66) |
| **S**poofing | forged token (`alg: none`, other secret) | signature + algorithm + issuer check | ✅ (#63) |
| **T**ampering | changing roles inside a token | signature ✅ (#63); roles re-read from DB ✅ (#64) | ✅ |
| **R**epudiation | "I did not change that result" | audit log lines for role changes (user id) ✅ (#65) | partly; audit table later |
| **I**nformation disclosure | password recovery from a DB dump | Argon2id, random salt per password | ✅ |
| **I**nformation disclosure | user enumeration via login | same answer ✅ (#63) + same timing via dummy hash ✅ (#66) | ✅ |
| **I**nformation disclosure | secrets in Git / logs | `.env` git-ignored; log capture test: no passwords/tokens/secret in logs | ✅ (#66) — one dev password leaked earlier, rotated |
| **D**enial of service | expensive hashes / huge bodies as a weapon | rate limit checked before hashing, hashing off the I/O threads, max password 256, max body 64 KiB | ✅ (#66) |
| **E**levation of privilege | PLAYER calls ADMIN endpoints | role check per endpoint ✅ (#64), access matrix test over every route ✅ (#67) | ✅ |
| **E**levation of privilege | "first sign-up becomes admin" | no self-registration; admin created by CLI | ✅ |

## Passwords

- Argon2id (libsodium "interactive": 2 passes, 64 MiB, ≈ 67 ms per hash).
- The application only ever stores the hash string; the plain password exists
  in memory only for the moment of hashing / verifying.
- Rules: 12–256 characters, no composition rules (NIST SP 800-63B).
- `matchday-admin` reads passwords without echo, never from command-line
  arguments (shell history, `ps`).

## Tokens

- JWT, HS256, signed with `MATCHDAY_JWT_SECRET` (≥ 32 bytes; the server refuses
  to start without it). Generate one with `openssl rand -base64 48`.
- Claims: `iss` = `matchday`, `sub` = user id, `roles`, `iat`, `exp` (1 hour).
- Verification accepts **only** HS256 with our secret and our issuer, and rejects
  expired, unsigned (`alg: none`) and tampered tokens (unit tests for each).
- A token is only base64url-encoded, not encrypted: anyone can read the payload,
  so it never contains secrets.
- Login responses carry `Cache-Control: no-store`.
- Wrong password and unknown email give the identical 401 response.

## Authorization

- Drogon filters run before the controller: `AuthenticatedFilter` (any logged-in
  user) and `AdminFilter` (role ADMIN), attached per route in `ADD_METHOD_TO`.
- No / malformed `Authorization` header → **401** with `WWW-Authenticate: Bearer realm="matchday"`.
- Invalid, expired or forged token, or the user was deleted → **401** with `error="invalid_token"`.
- Valid user without the required role → **403**.
- Roles are **re-read from the database** on every protected request; the roles
  inside the token are informational only. Removing or granting a role works on
  the next request, without waiting for the token to expire.
- Read endpoints stay public; a broken token on them is ignored.

| Endpoint | Access |
|---|---|
| `GET` seasons, clubs, standings, matches, top scorers, simulations/latest, health | public |
| `POST /auth/login` | public |
| `GET /me` | any logged-in user |
| `POST /clubs`, `POST /seasons/{id}/fixtures`, `POST /seasons/{id}/simulations` | ADMIN |
| `PUT` / `DELETE /users/{userId}/roles/{role}` | ADMIN |
| `POST /imports`, `GET /imports`, `GET /imports/{id}` | ADMIN |

## Role management

- `PUT /users/{id}/roles/{role}` grants, `DELETE` revokes; both answer **204** and
  are idempotent (repeating them changes nothing).
- Unknown user **404**, unknown role or bad id **400**.
- An administrator cannot remove their **own** ADMIN role (**409**), so nobody can
  lock themselves — and possibly everyone — out.
- Every change is logged: `Audit: user 1 granted ADMIN to user 7`.
  (A real audit table is a known limit.)

## Error responses and the database

- Database **unreachable** (lost connection, timeout) → **503** "try again".
- Constraint violation with SQLSTATE 23xxx → **409** with a generic message
  (no table or column names). Drogon 1.8 reports some violations without
  SQLSTATE; they become **500**.
- Any other unexpected error → **500**; details only in the server log.

## Hardening

- **Login rate limits** (in memory, per server instance), on failed attempts only:
  5 per minute per (IP, email) and 20 per minute per IP (against password
  spraying). Then **429** with `Retry-After`. Checked *before* the database and
  the hash, so a flood costs almost nothing. A successful login resets the
  account counter. The email is lower-cased in the key.
- **Timing:** an unknown email is verified against a dummy Argon2id hash, so it
  takes as long as a wrong password (measured without it: 1 ms vs 68 ms).
- **Hashing runs on its own thread** ("password-hashing"), never on an I/O thread.
- **Security headers on every response:** `X-Content-Type-Options: nosniff`,
  `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`,
  `Content-Security-Policy: default-src 'none'; frame-ancestors 'none'`.
  No `Server` header. `Strict-Transport-Security` comes with HTTPS (Phase 13).
- **Request bodies** over 64 KiB → **413**.
- **Client IP behind a reverse proxy** (Phase 10): behind a proxy every request comes
  from the proxy's address, so one client's failed logins would block everybody. The
  real client is in `X-Forwarded-For` — but anyone can send that header. So it is used
  **only** when the request comes from a proxy listed in `MATCHDAY_TRUSTED_PROXIES`
  (default: none), and then from the **right**: each proxy appends what it saw, entries
  further left were written by the client and may be invented
  (`"6.6.6.6, 1.2.3.4"` → `1.2.3.4`). A broken header falls back to the proxy address,
  never to a value the client chose. A bad entry in the list stops the server at
  startup. Trust the proxy's own address, not its network: in the Compose stack the
  host's requests come from the Docker network's gateway, and a trusted gateway would
  let every client choose its address (found while writing #101; checked by
  `scripts/check-stack.sh`). Code: `src/security/ClientIp.cpp`; tests: `ClientIpTest`,
  `ClientIpApiTest`.
- **Logs:** a test captures all server logs at DEBUG level during login, `/me`
  and a role change and checks that no password, token or signing secret appears.
- **Never run below INFO outside local debugging.** At TRACE, Drogon 1.9 writes raw
  request data to the log — including login bodies (passwords) and `Authorization`
  headers (tokens). Found by the log test, which first ran at TRACE. The server logs
  a warning at startup when the level is below INFO.

Limits: counters are per instance and reset on restart.

## Creating the first administrator

```bash
cd backend
set -a; source ../.env; set +a
./build/debug/matchday-admin create-user --email you@example.org --name "Your Name" --role ADMIN
# Password: (hidden)
# Repeat password: (hidden)
```

For scripts: `printf '%s\n' "$PASSWORD" | matchday-admin create-user …`

## Access matrix test

`tests/integration/AccessMatrixTest.cpp` holds one table — every endpoint with its
access level (public / logged in / ADMIN) — and checks it against 7 kinds of
callers: anonymous, invalid token, no roles, PLAYER, COACH, REFEREE, ADMIN
(15 endpoints × 7 callers = 105 checks).

- Denied callers must get **exactly** the access-control answer: 401 with Problem
  type `unauthorized`, or 403 with type `forbidden`. (The login's own 401
  `invalid-credentials` is a business answer, not a denial.)
- Allowed callers must not be denied and must not cause a 5xx.
- A second test compares the table with Drogon's registered routes
  (`getHandlersInfo()`): **a new endpoint without an entry fails the build**, so
  nobody can add a route and forget to decide who may call it.
- Mutation-checked: removing `AdminFilter` from a route, or adding a route
  without a table entry, makes the tests fail.

## OWASP Top 10 (2021) — where we stand

| Risk | Status in Matchday |
|---|---|
| A01 Broken Access Control | ✅ filters per route, roles from DB, access matrix over every route, lock-out protection |
| A02 Cryptographic Failures | ✅ Argon2id, HS256 with ≥ 256-bit secret · ⏳ HTTPS/TLS in Phase 13 |
| A03 Injection | ✅ only parameterised SQL (`$1`, `$2` …), no string-built queries |
| A04 Insecure Design | ✅ threat model (STRIDE), no self-registration, rate limits checked before expensive work |
| A05 Security Misconfiguration | ✅ secrets only from the environment, server refuses weak/missing secret, no `Server` header, security headers · ⏳ container hardening Phase 10 |
| A06 Vulnerable Components | ⏳ pinned versions via vcpkg baseline; automated dependency scanning in CI (Phase 11) |
| A07 Identification & Authentication Failures | ✅ rate limits, no enumeration (answer + timing), password policy, short-lived tokens |
| A08 Software & Data Integrity Failures | ✅ signed tokens, migration checksums · ⏳ signed builds/images later |
| A09 Logging & Monitoring Failures | ✅ audit lines for role changes, test that no secrets are logged · ⏳ central logging and alerts Phase 12 |
| A10 Server-Side Request Forgery | ✅ the only outgoing requests (Phase 8 import) go to a base URL fixed in code; paths are checked against a strict allow-list; redirects are not followed; tests try `..`, `//host`, `?`, `%2e`, `@`, CRLF and a redirect to a metadata address (see `docs/data-import.md`) |

## Known limits

- **No HTTPS** in local development — TLS and `Strict-Transport-Security` in Phase 13.
- **No refresh tokens:** users log in again after one hour. No token revocation
  list (roles are re-checked, but a valid token of an existing user works until it expires).
- **No MFA, no email verification, no password reset** (no mail service yet).
- **Rate-limit counters** are per instance and lost on restart; with several
  instances they need a shared store (Phase 12).
- **Audit trail** is log lines only, no tamper-resistant audit table.
- **CORS** not configured — and not needed: the browser reaches app and API on the
  same origin through a proxy (ADR 0004, Decision 5). If that ever changes: an
  explicit allow-list, never `*` with credentials.
- **Secret rotation:** changing `MATCHDAY_JWT_SECRET` logs everyone out; no key IDs (`kid`) yet.
- A real dev database password was once committed to `.env.example`; it was rotated,
  and `.env.example` now holds placeholders only.

## Frontend (Phase 9)

- **Token storage:** sessionStorage, expires with the token, ended on any 401 that
  carried it (ADR 0004, Decision 8). Never in URLs, logs or error messages.
- **Content Security Policy** in the production build: scripts, styles, data and
  images only from our own origin, no inline scripts, `object-src 'none'`,
  `base-uri 'self'`, `form-action 'self'`. Verified in a real browser: no violations.
- **XSS:** React escapes everything it renders; no `dangerouslySetInnerHTML`.
- **Open redirect:** the "back to where you came from" after login only accepts paths
  of this app.
- **Same origin:** frontend and API behind one origin (dev proxy, Phase 10 reverse
  proxy) → no CORS configuration.
- **Client-side guards are usability only.** The server enforces roles on every request.
