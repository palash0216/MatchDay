# Security

Security model of the Matchday backend. Started in Phase 7, step 1 (issue #62);
completed in step 6 (issue #67).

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
| **E**levation of privilege | PLAYER calls ADMIN endpoints | role check per endpoint ✅ (#64), access matrix test → #67 | partly |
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
| `GET` clubs, standings, matches, top scorers, simulations/latest, health | public |
| `POST /auth/login` | public |
| `GET /me` | any logged-in user |
| `POST /clubs`, `POST /seasons/{id}/fixtures`, `POST /seasons/{id}/simulations` | ADMIN |
| `PUT` / `DELETE /users/{userId}/roles/{role}` | ADMIN |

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
- **Logs:** a test captures all server logs at trace level during login, `/me`
  and a role change and checks that no password, token or signing secret appears.

Limits: counters are per instance and reset on restart; behind a reverse proxy
the client IP must come from a trusted `X-Forwarded-For` (Phase 12).

## Creating the first administrator

```bash
cd backend
set -a; source ../.env; set +a
./build/debug/matchday-admin create-user --email you@example.org --name "Your Name" --role ADMIN
# Password: (hidden)
# Repeat password: (hidden)
```

For scripts: `printf '%s\n' "$PASSWORD" | matchday-admin create-user …`

## Known limits (so far)

- No HTTPS in local development — production TLS is part of Phase 13.
- No refresh tokens; no MFA; no email verification or password reset.
- No audit log table yet.
