# Containers

Docker images for Matchday (Phase 10). How the server behaves inside them (health
checks, shutdown, configuration) is in [operations.md](operations.md).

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
docker image ls matchday-backend                                   # size (target < 200 MB)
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
| `runtime` | `nginxinc/nginx-unprivileged:1.30-alpine` | `dist/` in `/usr/share/nginx/html`, the nginx config template, the security-header snippet |

Node, npm and `node_modules` never reach the runtime image. nginx-unprivileged runs as
user `nginx` (UID 101) on port 8080.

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
