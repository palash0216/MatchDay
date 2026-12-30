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

## Run it locally

Needs WSL2/Ubuntu 24.04 (or Linux), GCC 13+, CMake, vcpkg, Docker, Node.js LTS.
Full setup: [docs/development-setup.md](docs/development-setup.md).

```bash
cp .env.example .env                 # set your own passwords and JWT secret
docker compose up -d                 # PostgreSQL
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

## Tests

| | Count | Run |
|---|---|---|
| Backend unit, integration and API tests | 432 | `ctest --preset integration` (needs the test database) |
| Frontend unit and component tests | 81 | `npm run check` (also lint, types, coverage, build, bundle size) |
| End-to-end + accessibility, real browser | 11 | `npm run e2e` (needs the backend) |

Every safety mechanism has a mutation check: the fix was removed once and a test had
to fail. Details: [docs/testing.md](docs/testing.md).

## Docs

| | |
|---|---|
| [Requirements](docs/requirements.md) · [Domain model](docs/domain-model.md) | what the app does |
| [Architecture decisions](docs/adr/) | why C++/Drogon, JWT, the import design, the frontend setup |
| [API (OpenAPI)](docs/api/openapi.yaml) | every endpoint |
| [Security](docs/security.md) · [Data import](docs/data-import.md) · [Performance](docs/performance.md) | how it works and what was measured |
| [Operations](docs/operations.md) · [Containers](docs/containers.md) | configuration, health checks, graceful shutdown, Docker images |
| [Frontend](docs/frontend.md) · [E2E tests](frontend/e2e/README.md) | pages, state, tests |

## Status

| Phase | |
|---|---|
| 1–8 | Design, C++ core, database, domain logic, simulator, integration tests, security, data import ✅ |
| 9 | Frontend ✅ |
| 10 | Containers (Docker images for backend and frontend) |
| 11 | CI/CD with GitHub Actions |
| 12 | Kubernetes (kind) |
| 13 | Cloud deployment |

## License

[MIT](LICENSE)
