# Matchday

A web app for football leagues: standings, matches and top scorers, a Monte Carlo
forecast of how the season ends, and an admin area that imports real Bundesliga data.
C++20 backend, React frontend, PostgreSQL, built step by step as a learning project
with issues, pull requests, tests and docs for every step.

![Standings of a season](docs/images/standings.png)

| Matches by matchday | Season forecast (admin) |
|---|---|
| ![Matches](docs/images/matches.png) | ![Forecast](docs/images/forecast.png) |

## Features

- **Public pages**: seasons, standings (relegation zone marked), matches per matchday
  in your local time, top scorers, the latest forecast
- **Forecast**: simulates the rest of a season 10,000 to 1,000,000 times (Elo + Poisson
  goal model, multi-threaded); reproducible with its seed
- **Import** from [OpenLigaDB](https://www.openligadb.de/): clubs, matches, results,
  goals. Safe to repeat (upserts), validated, with a report of every skipped record
- **Roles**: admin, coach, player, referee. Login with JWT; the API checks every
  request, the UI only hides what you cannot use
- **API**: REST, JSON, errors as Problem JSON (RFC 9457), described in
  [OpenAPI](docs/api/openapi.yaml)

## Tech stack

| Part | Tools |
|---|---|
| Backend | C++20, [Drogon](https://github.com/drogonframework/drogon) (coroutines), libpq, jwt-cpp, libsodium (Argon2id), CMake + vcpkg |
| Database | PostgreSQL 17 (Docker), plain SQL migrations |
| Frontend | React 19, TypeScript, Vite, React Router, TanStack Query, types generated from OpenAPI |
| Tests | GoogleTest, Google Benchmark, Vitest + Testing Library + MSW, Playwright, axe |
| Quality | clang-tidy, clang-format, sanitizers, gcovr, oxlint, Prettier, mutation checks |

```
browser ──► React app ──► /api/v1 ──► Drogon (C++) ──► PostgreSQL
                                          │
                                          └──► OpenLigaDB (import, admin only)
```

## Run it with Docker

Needs only **Git and Docker with Compose v2** (Docker Desktop on Windows/macOS, Docker
Engine on Linux or WSL2). No compiler, no Node.

```bash
git clone https://github.com/palash0216/MatchDay.git && cd MatchDay
cp .env.example .env
# your own database password and token secret, written into .env (never shown)
sed -i "s|^POSTGRES_PASSWORD=.*|POSTGRES_PASSWORD=$(openssl rand -hex 16)|; s|^MATCHDAY_JWT_SECRET=.*|MATCHDAY_JWT_SECRET=$(openssl rand -base64 48)|" .env

docker compose --profile app up -d --build   # first build 20–40 min: the C++ libraries compile once
docker compose --profile app ps              # wait until backend and frontend say "healthy"
```

Then an admin account (asks for a password) and a real season from OpenLigaDB:

```bash
docker compose run --rm migrate matchday-admin create-user --email you@example.org --name "Your Name" --role ADMIN
docker compose run --rm migrate matchday-admin import --league bl1 --season 2024
```

Open **http://localhost:8000**: the 2024/25 Bundesliga. Log in to run forecasts and
imports from the admin pages.

```bash
docker compose --profile app down      # stop (the data stays)
docker compose --profile app down -v   # stop and delete the data
```

What runs where, settings and troubleshooting: [docs/containers.md](docs/containers.md).
If you keep the placeholder secret from `.env.example`, the backend refuses to start:
everyone can read that one.

## Develop natively

For working on the code: WSL2/Ubuntu 24.04 (or Linux), GCC 13+, CMake, vcpkg, Docker,
Node.js LTS. Full setup: [docs/development-setup.md](docs/development-setup.md).

```bash
cp .env.example .env                 # set your own passwords and JWT secret
docker compose up -d                 # only PostgreSQL
set -a && source .env && set +a      # load the settings into this terminal

cd backend
cmake --preset debug && cmake --build --preset debug -j 2
./build/debug/matchday-migrate db/migrations
./build/debug/matchday-admin create-user --email you@example.org --name "You" --role ADMIN
./build/debug/matchday-admin import --league bl1 --season 2024
./build/debug/matchday               # API on http://127.0.0.1:8080

# second terminal
cd frontend && npm ci && npm run dev # http://localhost:5173
```

Want to contribute? Start with [CONTRIBUTING.md](CONTRIBUTING.md).

## Tests

| | Count | Run |
|---|---|---|
| Backend unit, integration and API tests | 437 | `ctest --preset debug` (needs the test database) |
| Frontend unit and component tests | 81 | `npm run check` (also lint, types, coverage, build, bundle size) |
| End-to-end + accessibility, real browser | 11 | `npm run e2e`, or against the Docker stack with `E2E_BASE_URL` |
| Images: lint, pinning, size, secrets, vulnerabilities | 6 steps | `scripts/check-images.sh` |
| Running stack: health, ports, networks, client IP | 16 checks | `scripts/check-stack.sh` |

Every safety mechanism has a mutation check: the fix was removed once and a test had
to fail. Details: [docs/testing.md](docs/testing.md).

## Docs

| | |
|---|---|
| [Requirements](docs/requirements.md) · [Domain model](docs/domain-model.md) | what the app does |
| [Architecture decisions](docs/adr/) | why C++/Drogon, JWT, the import design, the frontend setup, the containers |
| [API (OpenAPI)](docs/api/openapi.yaml) | every endpoint |
| [Security](docs/security.md) · [Data import](docs/data-import.md) · [Performance](docs/performance.md) | how it works and what was measured |
| [Operations](docs/operations.md) · [Containers](docs/containers.md) | configuration, health checks, graceful shutdown, Docker images |
| [Frontend](docs/frontend.md) · [E2E tests](frontend/e2e/README.md) | pages, state, tests |
| [Contributing](CONTRIBUTING.md) | setup, workflow, checks before a pull request |

## Status

| Phase | |
|---|---|
| 1–8 | Design, C++ core, database, domain logic, simulator, integration tests, security, data import ✅ |
| 9 | Frontend ✅ |
| 10 | Containers: Docker images, the whole stack with one command, image checks ✅ |
| 11 | CI/CD with GitHub Actions |
| 12 | Kubernetes (kind) |
| 13 | Cloud deployment |

## License

[MIT](LICENSE)
