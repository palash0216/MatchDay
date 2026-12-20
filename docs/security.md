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
| **S**poofing | guessing / stuffing passwords | Argon2id, rate limit on login | hashing ✅ · rate limit → #66 |
| **S**poofing | forged token (`alg: none`, other secret) | signature + algorithm + issuer check | ✅ (#63) |
| **T**ampering | changing roles inside a token | signature ✅ (#63); roles re-read from DB → #64 | partly |
| **R**epudiation | "I did not change that result" | log who did what (user id) | partly (logs); audit table later |
| **I**nformation disclosure | password recovery from a DB dump | Argon2id, random salt per password | ✅ |
| **I**nformation disclosure | user enumeration via login | same answer + same timing for unknown emails | → #66 |
| **I**nformation disclosure | secrets in Git / logs | `.env` git-ignored, never log passwords/tokens | ✅ / → #66 |
| **D**enial of service | expensive hashes as a weapon | rate limit, max password length 256 | length ✅ · rate limit → #66 |
| **E**levation of privilege | PLAYER calls ADMIN endpoints | role check per endpoint, access matrix test | → #64, #67 |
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
