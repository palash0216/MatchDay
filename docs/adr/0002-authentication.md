# ADR 0002: Authentication with JWT access tokens and Argon2id password hashes

- **Status:** accepted
- **Date:** 2026-12-20
- **Phase:** 7 (Security)

## Context

Write operations (create clubs, generate fixtures, run simulations, manage roles)
must be restricted to authorised users. Read operations stay public. The future
React frontend (Phase 9) and other clients call the API over HTTP. The backend may
run as several instances behind a load balancer (Phases 10–12).

Two decisions are needed:

1. How does a client prove who it is on every request?
2. How are passwords stored?

## Decision 1: stateless JWT access tokens

After `POST /auth/login` the server returns a **JSON Web Token**, signed with
HMAC-SHA256 (HS256) and a server secret (`MATCHDAY_JWT_SECRET`, ≥ 32 bytes).
The client sends it as `Authorization: Bearer <token>`.

- Claims: `sub` (user id), `roles`, `iss` = `matchday`, `iat`, `exp` (1 hour).
- The server verifies signature, issuer, expiry and algorithm on every request.
- For authorization, roles are **re-read from the database** on each protected
  request, so a removed role stops working immediately, not after up to an hour.

### Alternatives

| Option | For | Against |
|---|---|---|
| **JWT (chosen)** | no session store; any instance can verify; standard in REST APIs and SPAs | cannot be revoked before expiry (mitigated: short lifetime, roles re-checked) |
| Server sessions (cookie + session table) | instant logout/revocation | shared session store needed for multiple instances; CSRF protection needed for cookies |
| HTTP Basic auth | trivial | password sent with every request; hash check (67 ms) on every request |
| External identity provider (OAuth2/OIDC, e.g. Keycloak) | industry standard for larger systems, MFA | extra service to run; too much for this phase — possible later |

### Consequences

- No refresh tokens yet: after one hour the user logs in again. Documented as a
  known limit in `docs/security.md`.
- The secret must never be committed; the server refuses to start without it.
- Tokens must only travel over HTTPS in production (Phase 13).

## Decision 2: Argon2id via libsodium

Passwords are hashed with **Argon2id** (`crypto_pwhash_str`, libsodium
"interactive" limits: 2 passes, 64 MiB memory). One hash takes ≈ 67 ms on the
development machine.

- Argon2id won the Password Hashing Competition and is the first choice in the
  OWASP Password Storage Cheat Sheet.
- It is **memory-hard**: every guess needs 64 MiB, which makes GPU/ASIC
  cracking much more expensive than for SHA-256 or even bcrypt.
- The output string contains algorithm, parameters and a random salt
  (`$argon2id$v=19$m=65536,t=2,p=1$…`), so parameters can be raised later;
  `needsRehash()` detects old hashes for an upgrade after the next login.
- libsodium is small, widely audited, available in vcpkg and free.

### Alternatives

| Option | Why not |
|---|---|
| SHA-256 (+ salt) | built to be fast: billions of guesses per second on a GPU |
| bcrypt | good, but not memory-hard and limited to 72 bytes of input |
| scrypt | memory-hard too; Argon2id is the newer recommendation |
| PBKDF2 | only CPU-hard; needs very high iteration counts (FIPS contexts) |

## Password rules

Following NIST SP 800-63B: at least 12 characters, at most 256 (hashing is
expensive by design — huge inputs would be a cheap DoS), no forced mix of
character classes, no periodic expiry.

## No self-registration

There is no public sign-up endpoint. The first administrator is created on the
server with `matchday-admin create-user … --role ADMIN`; further roles are
granted by administrators (issue #65). This avoids "whoever registers first
becomes admin" and fits an internal league-management tool.
