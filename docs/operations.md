# Running the backend

How the server behaves when something else starts, watches and stops it: Docker,
Docker Compose, later Kubernetes. For building and local development see
[development-setup.md](development-setup.md); for the Docker images see
[containers.md](containers.md).

## Configuration

Everything comes from environment variables. `config/config.json` holds only
non-secret defaults (listener, threads, log level) and is in Git.

| Variable | Required | Meaning |
|---|---|---|
| `MATCHDAY_DATABASE_URL` | yes | PostgreSQL connection, e.g. `postgresql://user:pw@db:5432/matchday` |
| `MATCHDAY_JWT_SECRET` | yes | token signing secret, at least 32 bytes (`openssl rand -base64 48`) |
| `MATCHDAY_TRUSTED_PROXIES` | no | reverse proxies whose `X-Forwarded-For` is believed, comma-separated addresses or ranges, e.g. `172.18.0.0/16`. Unset: none |
| `MATCHDAY_SHUTDOWN_TIMEOUT_SECONDS` | no | how long a graceful shutdown waits for running work, 1–300, default 8 |

A missing required variable or an invalid optional one stops the server at startup
with a `FATAL` log line and exit code 1. Wrong configuration fails loudly, at once.

## Health checks

| Endpoint | Question | Answer |
|---|---|---|
| `GET /api/v1/health` | Liveness: is the process alive? | 200 while the event loop runs. Never touches the database |
| `GET /api/v1/health/ready` | Readiness: should it get traffic? | 200, or 503 with `status` and `reason` |

Readiness is 503 when

- the **database is unreachable** (`"database": "down"`),
- the **schema is older than the code** (`"schema": {"current": 2, "required": 3}`,
  reason: `run matchday-migrate`). The required version is the newest
  `db/migrations/V###__*.sql`, compiled into the binary. A *newer* database is fine,
  because migrations only add,
- a **graceful shutdown** has started (`"status": "shutting-down"`).

Restart a container only when **liveness** fails. A database outage is not fixed by
restarting the backend, so readiness failures only take the instance out of traffic.

At startup the server checks the schema once and logs either
`Database schema V3 (needs V3)` or `Not ready: database schema is at V2, this server
needs V3: run matchday-migrate`. It keeps running in that state (alive, not ready),
so an orchestrator can run the migration and then send traffic.

## Graceful shutdown

`docker stop` sends **SIGTERM** and kills the process 10 s later. What happens:

1. readiness answers **503 shutting-down**, so a load balancer stops sending traffic.
   Requests that still arrive are served.
2. **no new imports** (`POST /imports` → 503 `shutting-down`). Queued imports, and
   imports that have fetched their data but not started writing, end as FAILED
   `interrupted by shutdown`. An import already inside its write transaction is
   finished (it takes seconds).
3. the server waits until no request and no import is running, checked every 50 ms.
   Then it stops: log `Shutdown: all requests and imports finished`, **exit code 0**.
4. if that takes longer than `MATCHDAY_SHUTDOWN_TIMEOUT_SECONDS` (default 8 s), or a
   **second** SIGTERM/SIGINT arrives: log line, **exit code 1** at once. Waiting any
   longer would only end in SIGKILL. PostgreSQL rolls back any open transaction when
   the connection ends. An import killed this way stays RUNNING until the 30-minute
   stale rule marks it FAILED.

Ctrl + C (SIGINT) in a terminal does the same as SIGTERM.

Tested with the real binary in its own process (`GracefulShutdownTest`): idle stop,
a running forecast that is finished and answered while readiness says 503, the
second signal, and the deadline.

## Behind a reverse proxy

The proxy is the backend's only client, so the backend must be told which address
to believe for rate limiting. See [security.md](security.md#hardening), "Client IP
behind a reverse proxy". Set `MATCHDAY_TRUSTED_PROXIES` to the proxy's **own address**, and only that: a
trusted address can name any client it likes. Not the proxy's whole network: in Docker,
requests from the host arrive from the network's gateway, which would then count as a
proxy too ([containers.md](containers.md#the-whole-stack-docker-compose)).

## Logs

To stdout and stderr, one line per event, level INFO. Containers collect stdout;
no log files. Never run below INFO outside local debugging: at TRACE, Drogon logs
raw requests including passwords and tokens (security.md).
