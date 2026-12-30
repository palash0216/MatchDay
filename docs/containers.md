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
