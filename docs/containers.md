# Containers

Docker images for Matchday (Phase 10). How the server behaves inside them (health
checks, shutdown, configuration) is in [operations.md](operations.md); why it is built
this way is in [ADR 0005](adr/0005-containers.md). The quickest way to run everything is
the README's "Run it with Docker".

## Backend image

```bash
docker build -t matchday-backend \
  --build-arg VERSION=0.8.0 --build-arg REVISION="$(git rev-parse --short HEAD)" \
  backend
```

`VERSION` and `REVISION` only fill the image labels (`docker inspect`); without them
the labels say `dev` / `unknown`.

### What is inside

| Stage | Base | Contents |
|---|---|---|
| `build` | Ubuntu 24.04 | GCC, CMake, Ninja, vcpkg at the commit pinned in `vcpkg.json`; Release build, tests off |
| `runtime` | Ubuntu 24.04 | `ca-certificates` + `/app/bin` (matchday, matchday-admin, matchday-migrate, stripped), `/app/db/migrations`, `/app/config/config.json` |

- **Same Ubuntu in both stages.** A binary built against a newer glibc does not start
  on an older one. vcpkg links the libraries statically, so the runtime image needs
  nothing else from apt.
- **CA certificates:** imports call OpenLigaDB over HTTPS. vcpkg's OpenSSL looks for
  certificates in `/etc/ssl` (its `--openssldir`), which is where Ubuntu's
  `ca-certificates` puts them.
- **Non-root:** user `matchday`, UID/GID 10001. Files belong to root, so a
  compromised process cannot change its own programs or migrations.
- **No secrets inside:** database URL and JWT secret come from the environment at
  `docker run` time. `backend/.dockerignore` keeps `.env`, keys and build output out
  of the build context.
- **Health check:** `matchday-admin healthcheck` asks
  `http://127.0.0.1:8080/api/v1/health/ready` (no curl in the image). `docker ps`
  shows `healthy` / `unhealthy`.
- **Layers:** the vcpkg dependencies have their own layer, rebuilt only when
  `vcpkg.json` changes. The first build takes a while (about 20–40 min); after a code
  change only the last steps run.
- **Migrations are not run on start.** They are a separate, deliberate step (below),
  and readiness says when one is missing.

### Run it against the dev database

The Compose database (`docker compose up -d`) is on the network `matchday_default`,
reachable there as `db`. The values come from `.env` and are passed with `-e NAME`
(no value): Docker copies them from your shell, so the password never appears on a
command line.

```bash
cd ~/projects/MatchDay
(
  set -a && source .env && set +a
  export MATCHDAY_DATABASE_URL="postgresql://${POSTGRES_USER}:${POSTGRES_PASSWORD}@db:5432/${POSTGRES_DB}"

  # migrations: a one-off container
  docker run --rm --network matchday_default -e MATCHDAY_DATABASE_URL \
    matchday-backend matchday-migrate db/migrations

  # the server, on host port 8081 (8080 may be your native backend)
  docker run -d --name matchday-backend --network matchday_default \
    -e MATCHDAY_DATABASE_URL -e MATCHDAY_JWT_SECRET \
    -p 127.0.0.1:8081:8080 matchday-backend
)
curl -s localhost:8081/api/v1/health/ready
docker ps --filter name=matchday-backend      # STATUS: (healthy) after ~10 s
docker stop matchday-backend                  # SIGTERM → graceful shutdown, exit 0
docker logs matchday-backend | tail -3
docker rm matchday-backend
```

### Checks

```bash
docker image ls matchday-backend                                   # size (budget 250 MB)
docker run --rm matchday-backend id                                # uid=10001(matchday)
docker run --rm matchday-backend ldd /app/bin/matchday             # only libc, libstdc++, libm, libgcc
docker history --no-trunc matchday-backend | grep -iE "secret|password|token" || echo "no secrets in layers"
docker inspect matchday-backend --format '{{json .Config.Labels}}'
```

## Frontend image

```bash
docker build -t matchday-frontend \
  --build-arg VERSION=0.8.0 --build-arg REVISION="$(git rev-parse --short HEAD)" \
  frontend
frontend/docker/test-image.sh        # builds it and runs every check below
```

### What is inside

| Stage | Base | Contents |
|---|---|---|
| `build` | `node:26-alpine` | `npm ci`, `npm run build` (typecheck + Vite production build with the CSP meta tag) |
| `runtime` | `nginx:1.30-alpine-slim` (official), run as user `nginx` (UID 101) | `dist/` in `/usr/share/nginx/html`, the nginx config template, the security-header snippet |

Node, npm and `node_modules` never reach the runtime image. The `-alpine-slim` variant
leaves out curl, libxml2, libxslt, brotli and the njs module, which this config does
not use. The first scan of the full variant: 90 MB and 39 fixable HIGH/CRITICAL
findings, most of them in exactly those extras.

**Official image, non-root by us.** `nginxinc/nginx-unprivileged` would do the non-root
part out of the box, and it was the first choice. But in December 2026 it still shipped
nginx 1.30.6, two and a half months after 1.30.7 had fixed a use-after-free in the
resolver this config uses (CVE-2026-123634). The official image had 1.30.9. So
convenience lost to being up to date. Running the official image as non-root takes:

- `frontend/docker/nginx.conf`: our main config, with the PID file and temp files in
  `/tmp`, logs to stdout/stderr, and no `user` directive (that one is for root)
- `/etc/nginx/conf.d` owned by UID 101: the entrypoint renders the template there as
  that user (if it cannot write, it only logs an error and nginx starts **without** our
  server; `test-image.sh` would catch that). The image's own `default.conf` is removed
- `USER 101`. The image's `STOPSIGNAL SIGQUIT` is nginx's graceful shutdown

### What nginx does (`frontend/docker/default.conf.template`)

| Request | Answer |
|---|---|
| `/`, `/index.html` | the app, `Cache-Control: no-cache` (it names the current asset files) |
| `/seasons/3/matches` and every other path that is not a file | `index.html` too: **SPA fallback**, so reloading a deep link works |
| `/assets/…` | the file, `public, max-age=31536000, immutable` (hashed names never change); missing → **404**, not `index.html` |
| `/api/…` | forwarded unchanged to `$MATCHDAY_BACKEND`, with `X-Forwarded-For` (appended) and `X-Forwarded-Proto` |
| `/healthz` | `ok`: the frontend's own health, independent of the backend |

- **Security headers** on every app response, errors included: the CSP from the
  `<meta>` tag **plus** `frame-ancestors 'none'` (only works as a header),
  `X-Content-Type-Options`, `X-Frame-Options`, `Referrer-Policy`, `Permissions-Policy`.
  `/api/` responses keep the backend's own headers, which are stricter for JSON.
- **The `add_header` trap:** in nginx, an `add_header` inside a `location` cancels
  *all* `add_header` lines of the server block. So the headers are a snippet included
  in each location that serves the app. Moving them to the server level puts a second
  CSP on `/api/` responses, and `check-proxy.sh` catches that.
- **Backend found at request time** (`resolver` + variable): a restarted backend
  container with a new IP is found within 10 s instead of never.
- gzip for HTML, JS, CSS, JSON, SVG; `server_tokens off`; request bodies over 1 MB → 413.

### Settings

| Variable | Default | Meaning |
|---|---|---|
| `MATCHDAY_BACKEND` | `backend:8080` | where `/api/` goes (host:port) |
| `MATCHDAY_RESOLVER` | `127.0.0.11` | DNS server that finds it (Docker's DNS on user-defined networks; Kubernetes in Phase 12) |

### Tests

`frontend/docker/check-proxy.sh URL` checks a running instance: 48 checks covering
every rule above, including that the header CSP equals the meta CSP + `frame-ancestors`
(so the two copies cannot drift apart). `test-image.sh` builds the image, starts it with
a stub backend (the same image with an echo config) on a private network, runs
`check-proxy.sh`, and adds container checks: `healthy`, non-root, no `.env` or
`node_modules` inside, size.

Mutation checks on the config (Dec 2026), each caught: headers at server level (the
`add_header` trap), missing asset served as `index.html`, headers without `always`
(missing on 404), CSP drifted from the meta tag, no SPA fallback, `index.html` cacheable.

## The whole stack (Docker Compose)

```bash
cp .env.example .env                              # once; set your own passwords and secret
docker compose --profile app up -d --build        # database, migrations, backend, frontend
open http://localhost:8000                        # (WSL: just open it in the Windows browser)
scripts/check-stack.sh                            # checks the running stack
docker compose --profile app down                 # stop; data stays in the pgdata volume
```

`docker compose up -d` **without** the profile still starts only PostgreSQL, for native
development, exactly as before.

| Service | Image | Starts when | Reachable from the host |
|---|---|---|---|
| `db` | `postgres:17-alpine` | at once | `127.0.0.1:5432` (native development, integration tests) |
| `migrate` | `matchday-backend:local` | `db` healthy; runs `matchday-migrate`, then exits | no |
| `backend` | `matchday-backend:local` | `db` healthy and `migrate` exited with 0 | **no**: only through the frontend's `/api` |
| `frontend` | `matchday-frontend:local` | `backend` healthy (readiness) | `127.0.0.1:8000` |

**Networks.** `default` holds db, migrate, backend (and gives the backend internet
access for imports). `proxy` (`10.250.250.0/24`) holds only frontend and backend. The
frontend cannot even resolve the name `db`.

**Trusted proxy: one address, not the network.** The frontend has the fixed address
`10.250.250.10`, and the backend trusts exactly that (`MATCHDAY_TRUSTED_PROXIES`).
Trusting the whole `proxy` network looks equivalent but is a hole: requests from the
host arrive at nginx from the network's *gateway* (`.1`). With `.1` trusted, the
backend would skip it and believe whatever the client wrote into `X-Forwarded-For`,
so anyone could pick a fresh address for every login attempt. `check-stack.sh` checks
this from the outside, and `ResolveClientIpComposeTest` in the backend documents both
cases.

**Database deviation from issue #101:** the issue planned the database as internal in
the `app` profile. It keeps its port on `127.0.0.1` because native development and the
integration tests use it. Making it profile-dependent would need a second database
service and volume. Bound to localhost, it is not reachable from other machines.

### Settings (.env)

| Variable | Default | Meaning |
|---|---|---|
| `POSTGRES_DB`, `POSTGRES_USER`, `POSTGRES_PASSWORD` | — | as before; the backend's database URL is built from them (`…@db:5432/…`). Avoid `@ : / ? #` in the password, they would break the URL |
| `MATCHDAY_JWT_SECRET` | — | required by the backend; empty → it stops with `FATAL` (`docker compose logs backend`) |
| `MATCHDAY_HTTP_PORT` | `8000` | host port of the app |
| `MATCHDAY_PROXY_SUBNET`, `MATCHDAY_PROXY_IP` | `10.250.250.0/24`, `10.250.250.10` | change both together if the range collides with a network on your machine ("Pool overlaps") |

### Checks

`scripts/check-stack.sh`:
- every service healthy, `migrate` exited with 0
- app and readiness (schema current) through the proxy, CSP header present
- frontend on `127.0.0.1` only, backend not published, database on `127.0.0.1` only
- frontend reaches the backend but cannot resolve `db`
- **client IP:** 5 failed logins with invented `X-Forwarded-For` → the 6th is 429 (the
  invented addresses did not help), and a second, real client (a request made inside
  the frontend container) is not blocked. Without the trusted proxy both would be
  "the frontend", so that second request would be 429.

Wait a minute between runs: the login checks count against the rate limit.

End-to-end tests against the stack: `cd frontend && E2E_BASE_URL=http://localhost:8000 npm run e2e`
([e2e/README.md](../frontend/e2e/README.md)).

### Troubleshooting

| Symptom | Cause |
|---|---|
| `frontend` never starts, `backend` "unhealthy" | `docker compose logs backend`: often `FATAL` (secret missing) or the database URL (special characters in the password) |
| `migrate` exited with 1 | `docker compose logs migrate`: the database refused, or a migration file changed after it was applied |
| "Pool overlaps with other one on this address space" | `MATCHDAY_PROXY_SUBNET` collides: set another range and `MATCHDAY_PROXY_IP` inside it |
| port 8000 in use | `MATCHDAY_HTTP_PORT=8001` in `.env` |
| old code after a change | `--build` forgotten: `docker compose --profile app up -d --build` |

## Image checks

```bash
scripts/check-images.sh          # builds both images, then checks them; exit 0 = all passed
```

| # | Check | Tool | Fails when |
|---|---|---|---|
| 1 | Dockerfiles | hadolint (container, no network) | a rule is broken and not justified inline (`# hadolint ignore=…` with a reason) |
| 2 | pinned | grep | any base or tool image has no `@sha256:` digest |
| 3 | build | docker | a Dockerfile does not build (exit code 2) |
| 4 | size | `docker image inspect` | backend > 250 MB, frontend > 50 MB (`BACKEND_BUDGET_MB`, `FRONTEND_BUDGET_MB`) |
| 5 | secret files | `find` inside the image, as root | `.env`, `*.key`, `*.pem` (except CA bundles), SSH keys, `*.p12` |
| 6 | vulnerabilities + secrets | Trivy | a HIGH or CRITICAL vulnerability **with a fix available**, a secret in any layer, or a base system **past its end of life** |

Existing images instead of building: `SKIP_BUILD=1 BACKEND_IMAGE=… FRONTEND_IMAGE=… scripts/check-images.sh`.
Exit codes are the ones CI will use (Phase 11): 0 passed, 1 a check failed, 2 could not run.

**Budgets.** Frontend 50 MB (43 MB in Dec 2026). Backend 250 MB (206 MB): the issue
planned 200, but about 40 MB of the image are the Ubuntu security updates below.
An updated package does not replace the base image's files, it adds new copies in a
layer on top. Dropping the updates to meet a number would trade a known fix for a
smaller figure. The share shrinks when the base image catches up.

**Security updates at build time.** Base images are rebuilt only every few weeks;
distributions publish fixes in between. Both runtime stages therefore install pending
updates (`apt-get upgrade`, `apk upgrade`) on top of the pinned base. The first scan
showed why: a HIGH in Ubuntu's `login`/`passwd`, already fixed in the archive but not
yet in the base image. The price is that two builds a month apart are not bit-for-bit
identical. The scan checks every build, so that trade is worth it. The limit:
nginx itself comes from nginx.org's own repository, so a fixed nginx needs a newer base
image (`scripts/pin-images.sh`), not an upgrade inside it.

**Why "with a fix available" (`--ignore-unfixed`):** a vulnerability without a fix cannot
be solved by updating, so failing on it would only teach people to ignore the check.
Fixable ones mean "update the base image": `scripts/pin-images.sh`. A finding we
decide to live with goes into `.trivyignore`, with a reason and a review date.

**The end-of-life trap (found by the "old base" proof below):** with only
`--ignore-unfixed`, an image on nginx 1.24 passed. Its Alpine release is past its end
of life, gets no fixes any more, and so every newer vulnerability counts as "unfixed".
The older and more abandoned the base, the cleaner the scan looked. `--exit-on-eol`
closes that: an end-of-life base fails the check by itself.

The secret scanner (Trivy) finds known patterns: private keys, cloud and GitHub
tokens. A `.env` line like `MATCHDAY_JWT_SECRET=…` matches none of them, which is why
step 5 looks for the files themselves.

### Pinned images, and the Trivy lesson

Every image this project uses, both base images and tools, is written as
`name:tag@sha256:digest`. The tag is for people ("Node 26"). Docker uses only the
digest, which names one exact image and cannot be pointed elsewhere.

That this matters was shown by Trivy itself: in March 2026 attackers used stolen
credentials to point Trivy's tags (`latest`, `0.69.4`–`0.69.6`) on Docker Hub, and its
GitHub Action tags, at malware that stole CI secrets. Everyone who pulled by tag got
it. Consequences here:

- tools pinned by digest like base images, never `latest`
- Trivy gets the image as a **read-only tar file**, not the Docker socket (a container
  with the socket controls the whole machine) and no secrets
- hadolint gets only the Dockerfile on stdin, with no network

A digest pins what you pinned. It cannot tell you that the image was clean the day you
pinned it. Verifying the publisher's signatures is the next step (Phase 11).

### Updating base images

```bash
scripts/pin-images.sh                        # re-resolves every tag to today's digest
git diff                                     # which images changed
scripts/check-images.sh                      # build + scan with the new images
docker compose --profile app up -d --build   # and try the app
```

Do this when the scan reports fixable vulnerabilities, and regularly (monthly) for
security fixes. Changing a version (e.g. `node:26` → `node:28`): edit the tag, then run
`pin-images.sh`. Automated update pull requests (Dependabot/Renovate) come with CI.

### Proving the checks work

Each check was made to fail once on purpose:

```bash
# size: an impossible budget
BACKEND_BUDGET_MB=10 SKIP_BUILD=1 scripts/check-images.sh            # step 4 fails

# secret file: an image with a .env inside (a fake value)
mkdir -p /tmp/leak && echo "MATCHDAY_JWT_SECRET=not-a-real-secret" > /tmp/leak/.env
printf 'FROM matchday-frontend:check\nCOPY .env /usr/share/nginx/html/.env\n' |
  docker build -q -t matchday-frontend:leak -f - /tmp/leak
FRONTEND_IMAGE=matchday-frontend:leak SKIP_BUILD=1 scripts/check-images.sh   # step 5 fails

# old base image: nginx 1.24 (end of life) with its known, fixed vulnerabilities
docker build -q -t matchday-frontend:old --build-arg NGINX_IMAGE=nginx:1.24-alpine-slim frontend
FRONTEND_IMAGE=matchday-frontend:old SKIP_BUILD=1 scripts/check-images.sh    # step 6 fails (end of life)
```
