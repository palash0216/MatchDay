# ADR 0005: Containers

- **Status:** accepted
- **Date:** 2026-12-30
- **Phase:** 10 (Containers)

## Context

Until Phase 9, running Matchday meant installing GCC, CMake, vcpkg, Node and
PostgreSQL, and following a long setup guide. Phase 10 packages it so that one
command starts the whole application, the same way on any machine, in CI (Phase 11)
and in Kubernetes (Phase 12). Free tools only. The images must be small, run as
non-root, contain no secrets, and be checked like code.

## Decision 1: Multi-stage builds

Each Dockerfile has a **build** stage (compiler or Node, about 2 GB) and a
**runtime** stage that gets only the result. Build tools never reach the image people
run: smaller, and less software an attacker could use.

## Decision 2: Backend: Ubuntu 24.04 in both stages, vcpkg inside the build

- **vcpkg at the commit pinned in `vcpkg.json`**, read from the file: the image uses
  exactly the library versions every developer builds with. Dependencies get their own
  layer, so a code change rebuilds only the last steps.
- **Same Ubuntu in both stages:** a binary built against a newer glibc does not start
  on an older one. vcpkg links statically, so the runtime image needs only glibc,
  libstdc++ and CA certificates.
- **Rejected:** Debian 12 / distroless (older glibc than the build), Alpine (musl: a
  different C library than development, hard-to-reproduce differences), the binary
  from the host (works on one machine only).

## Decision 3: Frontend: nginx serves the app and proxies /api

nginx serves `dist/` (SPA fallback, caching, security headers) and forwards `/api` to
the backend, so the browser sees one origin and needs no CORS (ADR 0004, Decision 5).

- **The official `nginx` image, run as UID 101 by us**, not the
  `nginxinc/nginx-unprivileged` derivative that does this out of the box: in December
  2026 the derivative still shipped nginx 1.30.6, two and a half months after a fix for
  a resolver use-after-free that affects this config (CVE-2026-123634). Being up to date
  beat convenience. The cost is our own `nginx.conf` (PID and temp files in `/tmp`) and
  a writable `conf.d`.
- **`-alpine-slim`:** no curl, libxml2, libxslt, brotli or njs, none of which we use.
  90 → 33 MB, and most of the first scan's findings were in those extras.
- **Security headers per location**, not at server level (nginx's `add_header`
  inheritance trap); `/api` keeps the backend's own headers.

## Decision 4: Non-root, numeric UIDs, no secrets in images

Backend UID 10001, frontend UID 101; files owned by root. Numeric, because Kubernetes
(`runAsNonRoot`) can only verify numbers. Secrets come from the environment at run
time, never from the image; `.dockerignore` keeps `.env` and keys out of the build.

## Decision 5: Migrations are a separate, deliberate step

`matchday-migrate` runs as a one-off container (Compose: the `migrate` service; the
backend starts only after it exited with 0), not automatically at server start. Several
backend instances must not race to migrate, and a schema change should be a visible
step. The backend refuses to be ready when the schema is behind (readiness 503).

## Decision 6: Health checks

- **Backend:** `matchday-admin healthcheck` checks **readiness**, because Compose should
  start the frontend only when the backend can serve. There is no curl in the image
  (smaller, less to patch); the subcommand needs no database URL and no secret.
- **Frontend:** its own `/healthz`, independent of the backend.
- **Graceful shutdown** on SIGTERM (`docs/operations.md`): the server is PID 1 (exec
  form) and finishes running requests.

## Decision 7: One Compose file, two uses

`docker compose up -d` starts only PostgreSQL for native development, as before.
`--profile app` adds migrate, backend and frontend. Only the frontend is published.
The frontend sits on a separate network and cannot resolve the database. The backend
trusts **exactly the frontend's fixed address** for `X-Forwarded-For`, not its network:
host requests arrive from the network's gateway, and a trusted gateway would let every
client choose its address (found while writing it).

## Decision 8: Pinned, updated and scanned

- **Every image by digest**, tools included (`scripts/pin-images.sh`). A tag can be moved
  to another image by whoever controls the account; in March 2026 attackers did exactly
  that with Trivy's own tags.
- **Security updates at build time** (`apt-get upgrade`, `apk upgrade`): base images lag
  behind distribution fixes by weeks. Two builds are then not bit-for-bit identical; the
  scan checks every build. The backend budget grew from 200 to 250 MB for this.
- **`scripts/check-images.sh`:** hadolint, pinning, size budgets, no secret files, Trivy
  (fixable HIGH/CRITICAL, secrets, end-of-life base). Trivy gets the image as a
  read-only tar, never the Docker socket. Each check was made to fail once; the
  "old base" proof found that `--ignore-unfixed` alone let an end-of-life base pass.

## Consequences

- One command runs the application; the images are ready for CI and Kubernetes.
- Base image updates are a deliberate step (`pin-images.sh` → `check-images.sh`),
  to be automated with Dependabot/Renovate in Phase 11.
- The first backend image build takes 20–40 minutes (vcpkg); later builds reuse layers.

## Open

- Verify publisher signatures of base and tool images, not only pin digests (Phase 11).
- Read-only root filesystem (needs writable mounts for `/tmp` and nginx's `conf.d`):
  Phase 12, with Kubernetes `securityContext`.
- The database container's fixed name (`matchday-db`) prevents two stacks side by side.
