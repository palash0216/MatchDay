#!/usr/bin/env bash
# Checks the running Compose stack:   docker compose --profile app up -d --build
#
#   scripts/check-stack.sh
#
# Health of every service, what is published to the host, network separation, and
# that the backend tells clients behind the proxy apart (trusted X-Forwarded-For).
# Exit code 0 = all passed. Wait a minute between runs: the login checks use the
# backend's rate limit (20 failures per client and minute).
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1

port="${MATCHDAY_HTTP_PORT:-8000}"
base="http://127.0.0.1:$port"
failures=0
pass() { printf '  ok    %s\n' "$1"; }
fail() { printf '  FAIL  %s\n' "$1"; failures=$((failures + 1)); }
check() { if [[ "$2" == "$3" ]]; then pass "$1"; else fail "$1 (expected '$3', got '$2')"; fi; }

container() { docker compose --profile app ps -aq "$1"; }

# Right after "up" a container is "starting" until its first health check ran:
# wait up to 60 s for each one instead of failing at once
health() { docker inspect -f '{{.State.Health.Status}}' "$1"; }
echo "services"
for service in db backend frontend; do
    id="$(container "$service")"
    if [[ -z "$id" ]]; then fail "$service is not running"; continue; fi
    for _ in $(seq 1 60); do
        [[ "$(health "$id")" == "starting" ]] || break
        sleep 1
    done
    check "$service is healthy" "$(health "$id")" "healthy"
done
id="$(container migrate)"
if [[ -n "$id" ]]; then
    check "migrate ran and finished cleanly" "$(docker inspect -f '{{.State.Status}} {{.State.ExitCode}}' "$id")" "exited 0"
else
    fail "migrate never ran"
fi

echo "the app on $base"
headers="$(curl -s -D - -o /dev/null "$base/" | tr -d '\r')"
check "/ answers 200" "$(head -1 <<<"$headers" | cut -d' ' -f2)" "200"
if grep -qi "^content-security-policy:.*frame-ancestors 'none'" <<<"$headers"; then
    pass "security headers from the frontend proxy"
else
    fail "no CSP header with frame-ancestors"
fi
ready="$(curl -s -w ' %{http_code}' "$base/api/v1/health/ready")"
check "/api/v1/health/ready through the proxy" "${ready##* }" "200"
if [[ "$ready" =~ \"current\":([0-9]+),\"required\":([0-9]+) ]] &&
    [[ "${BASH_REMATCH[1]}" == "${BASH_REMATCH[2]}" ]]; then
    pass "schema up to date (V${BASH_REMATCH[1]})"
else
    fail "schema not up to date: $ready"
fi

echo "what the host can reach"
check "frontend published on localhost only" "$(docker compose --profile app port frontend 8080 2>/dev/null)" "127.0.0.1:$port"
# The container's real port bindings, "ip:port" each. Versions differ in how they
# show "nothing published" (empty, ":0"), so only bindings with a real host port count.
host_ports() {
    docker inspect -f '{{range $port, $bindings := .NetworkSettings.Ports}}{{range $bindings}}{{.HostIp}}:{{.HostPort}} {{end}}{{end}}' "$1" |
        tr ' ' '\n' | grep -Ev '^:?$|:0$' | tr '\n' ' '
}
check "backend not published at all" "$(host_ports "$(container backend)")" ""
db_port="$(docker compose --profile app port db 5432 2>/dev/null)"
if [[ "$db_port" == 127.0.0.1:* ]]; then pass "database on localhost only ($db_port, for native development)"
else fail "database published as '$db_port'"; fi

echo "networks"
# The frontend is only on the proxy network: it must find the backend, not the database
if docker compose --profile app exec -T frontend wget -q -T 3 -O /dev/null http://backend:8080/api/v1/health 2>/dev/null; then
    pass "frontend reaches the backend"
else
    fail "frontend cannot reach the backend"
fi
db_answer="$(docker compose --profile app exec -T frontend wget -q -T 3 -O /dev/null http://db:5432/ 2>&1)"
if [[ "$db_answer" == *"bad address"* ]]; then pass "frontend cannot even see the database"
else fail "frontend can resolve the database: '$db_answer'"; fi

echo "client IP behind the proxy"
email="stack-check-$(date +%s)@example.org"
login() {  # extra curl arguments; prints the HTTP status
    curl -s -o /dev/null -w '%{http_code}' -H 'Content-Type: application/json' "$@" \
        --data "{\"email\":\"$email\",\"password\":\"wrong-password\"}" "$base/api/v1/auth/login"
}
codes=""
for i in 1 2 3 4 5; do codes+="$(login -H "X-Forwarded-For: 6.6.6.$i") "; done
check "5 failed logins from this machine (with invented X-Forwarded-For)" "$codes" "401 401 401 401 401 "
check "6th is blocked: the invented addresses did not help" "$(login -H 'X-Forwarded-For: 7.7.7.7')" "429"
# A second, REAL client: a request made inside the frontend container reaches nginx from
# 127.0.0.1, not from this machine. The backend must see a different client and not
# block it. Without MATCHDAY_TRUSTED_PROXIES both would be "the frontend" -> 429.
other="$(docker compose --profile app exec -T frontend wget -q -S -O /dev/null \
    --header 'Content-Type: application/json' \
    --post-data "{\"email\":\"$email\",\"password\":\"wrong-password\"}" \
    http://127.0.0.1:8080/api/v1/auth/login 2>&1 | grep -o 'HTTP/1.1 [0-9]*' | tail -1)"
check "another client behind the same proxy is not blocked" "$other" "HTTP/1.1 401"

echo
if ((failures == 0)); then echo "stack OK"; else echo "$failures check(s) FAILED"; fi
exit $((failures == 0 ? 0 : 1))
