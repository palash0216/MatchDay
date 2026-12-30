# Development Setup

## Requirements
- Windows 11 with WSL2 and Ubuntu 24.04 (or native Linux)
- GCC 13+, CMake 3.21+, Ninja, vcpkg, VS Code with the WSL extension

## 1. Install tools (Ubuntu)
```bash
sudo apt update && sudo apt upgrade -y
sudo apt install -y build-essential cmake ninja-build git curl zip unzip tar \
  pkg-config autoconf automake libtool bison flex python3 gh
```

## 2. Install vcpkg
```bash
git clone https://github.com/microsoft/vcpkg.git ~/vcpkg
~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
echo 'export VCPKG_ROOT="$HOME/vcpkg"' >> ~/.bashrc
echo 'export PATH="$VCPKG_ROOT:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

## 3. GitHub access and clone
```bash
gh auth login && gh auth setup-git
mkdir -p ~/projects && cd ~/projects
gh repo clone <user>/matchday
```
Keep the repo inside the Linux file system (`~/projects`), not under `/mnt/c` — builds are much slower there.

## 4. Build and run the backend
```bash
cd backend
cmake --preset debug
cmake --build --preset debug
./build/debug/matchday
```

## Troubleshooting
- **"Waiting for cache lock" during apt:** the automatic updater is running. If it hangs,
  run `wsl --shutdown` in PowerShell, then `sudo dpkg --configure -a` in Ubuntu.
  Optional: `sudo systemctl disable unattended-upgrades`.
- **`code .` fails with "Exec format error":** WSL interop was unregistered (systemd bug). Fix:
  ```bash
  sudo sh -c 'echo :WSLInterop:M::MZ::/init:PF > /usr/lib/binfmt.d/WSLInterop.conf'
  sudo systemctl restart systemd-binfmt
  ```
  then `wsl --shutdown` in PowerShell.

## 5. Database (PostgreSQL in Docker)
```bash
cp .env.example .env        # then set your own password in .env
docker compose up -d
docker compose ps           # wait until STATUS shows (healthy)
docker compose exec db psql -U matchday -d matchday   # SQL shell, \q to quit
```
`docker compose down` stops the database (data is kept in the `pgdata` volume).
`docker compose down -v` also deletes the data.

## 6. Database migrations

Schema changes live in `backend/db/migrations/` as numbered SQL files:
`V001__initial_schema.sql`, `V002__...sql`, …

Rules:
- Never edit a migration that has been applied — add a new file instead.
- Versions must be unique; files are applied in version order.

Run all pending migrations:
```bash
cd ~/projects/MatchDay
set -a; source .env; set +a          # load MATCHDAY_DATABASE_URL into this terminal
cd backend
./build/debug/matchday-migrate db/migrations
```

Check what has been applied:
```bash
docker compose exec db psql -U matchday -d matchday -c "SELECT * FROM schema_migrations;"
```

### Troubleshooting
- **"MATCHDAY_DATABASE_URL is not set":** load `.env` in the current terminal (see above).
  Environment variables only exist in the terminal session where they were set.
- **"password authentication failed":** the Postgres image only reads `POSTGRES_PASSWORD`
  when the volume is first created. For a local dev database, recreate it with
  `docker compose down -v && docker compose up -d`, then run the migrations again.
  To keep the data instead: `ALTER USER matchday WITH PASSWORD '...';`
- Use only letters and digits in the local password, because special characters break the URL.

## 7. Run the backend server

The server needs `MATCHDAY_DATABASE_URL` (from `.env`) and refuses to start without it.

```bash
cd ~/projects/MatchDay
docker compose up -d                      # database
set -a; source .env; set +a               # load MATCHDAY_DATABASE_URL into this terminal
cd backend
cmake --build --preset debug
./build/debug/matchday-migrate db/migrations
./build/debug/matchday                    # stop with Ctrl + C
```

Quick check (second terminal):
```bash
curl -i http://localhost:8080/api/v1/health         # liveness: process is running
curl -i http://localhost:8080/api/v1/health/ready   # readiness: database + schema
```

| Endpoint | Meaning |
|---|---|
| `GET /api/v1/health` | Liveness: never touches the database |
| `GET /api/v1/health/ready` | Readiness: 503 if the database is down, its schema is older than the code needs, or the server is shutting down ([operations.md](operations.md)) |
| `GET/POST /api/v1/clubs`, `GET /api/v1/clubs/{id}` | Club repository (first DB-backed endpoints) |

## 8. Development seed data

A small fictional Kreisliga (8 clubs, 1 season, 4 users, 8 players) for local testing.
Never run this against production.

```bash
docker compose exec -T db psql -U matchday -d matchday \
  -v ON_ERROR_STOP=1 --single-transaction < backend/db/seed/dev_seed.sql
```
The script is idempotent: running it again changes nothing.

## 9. Running the tests

Unit tests use GoogleTest and are run with CTest. They need no database and no server.

```bash
cd ~/projects/MatchDay/backend
cmake --build --preset debug
ctest --preset debug                      # all tests, details only for failures
./build/debug/tests/matchday_tests        # same tests, GoogleTest's coloured output
```

Useful options:
```bash
ctest --preset debug -R ParseMigration    # only tests whose name matches
./build/debug/tests/matchday_tests --gtest_filter='DiscoverMigrations*'
```

Tests live in `backend/tests/`, mirroring `backend/src/`
(e.g. `src/db/Migrator.cpp` → `tests/db/MigratorTest.cpp`).
`backend/tests/.clang-tidy` relaxes two checks that don't fit GoogleTest code.

## 10. Tests and coverage

See [testing.md](testing.md) for details.

    cd backend
    set -a; source ../.env; set +a
    ctest --preset unit           # no Docker needed
    ctest --preset integration    # needs docker compose up -d
    ./scripts/coverage.sh         # HTML report in build/coverage/report/

## 11. Security setup

See [security.md](security.md) for the full model.

    # .env needs a JWT signing secret (at least 32 bytes):
    echo "MATCHDAY_JWT_SECRET=$(openssl rand -base64 48)" >> .env

    # Create the first administrator (password is asked without echo):
    cd backend
    set -a; source ../.env; set +a
    ./build/debug/matchday-admin create-user --email you@example.org --name "Your Name" --role ADMIN

    # Log in:
    curl -s -X POST -H 'Content-Type: application/json' \
      -d '{"email":"you@example.org","password":"..."}' localhost:8080/api/v1/auth/login