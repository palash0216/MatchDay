#!/usr/bin/env bash
# Builds the frontend image and checks it for real: starts it next to a stub backend
# on a private Docker network and runs check-proxy.sh against it, plus checks that
# only make sense for a container (user, health status, no secrets, size).
#
#   frontend/docker/test-image.sh            (from anywhere; needs Docker)
#
# Cleans up its containers and network, also when a check fails.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
frontend="$(dirname "$here")"
image="${IMAGE:-matchday-frontend:test}"
run="matchday-fe-test-$$"   # unique names: never touches your own containers
failures=0

cleanup() {
    docker rm -f "$run-frontend" "$run-stub" >/dev/null 2>&1 || true
    docker network rm "$run-net" >/dev/null 2>&1 || true
}
trap cleanup EXIT

echo "Building $image ..."
docker build -q -t "$image" "$frontend" >/dev/null

docker network create "$run-net" >/dev/null
# The stub backend: the same image, its template swapped for one that echoes requests
docker run -d --name "$run-stub" --network "$run-net" --network-alias stub \
    -v "$here/stub-backend.conf.template:/etc/nginx/templates/default.conf.template:ro" \
    "$image" >/dev/null
docker run -d --name "$run-frontend" --network "$run-net" \
    -e MATCHDAY_BACKEND=stub:8080 -p 127.0.0.1::8080 "$image" >/dev/null
port="$(docker port "$run-frontend" 8080/tcp | head -1 | cut -d: -f2)"

echo "Waiting for the health check ..."
health=""
for _ in $(seq 1 30); do
    health="$(docker inspect -f '{{.State.Health.Status}}' "$run-frontend")"
    [[ "$health" == "healthy" ]] && break
    sleep 1
done

echo
"$here/check-proxy.sh" "http://127.0.0.1:$port" || failures=$((failures + 1))

echo
echo "container"
if [[ "$health" == "healthy" ]]; then echo "  ok    HEALTHCHECK reports healthy"
else echo "  FAIL  HEALTHCHECK: '$health'"; failures=$((failures + 1)); fi

uid="$(docker exec "$run-frontend" id -u)"
if [[ "$uid" != "0" ]]; then echo "  ok    runs as non-root (uid $uid)"
else echo "  FAIL  runs as root"; failures=$((failures + 1)); fi

leaked="$(docker run --rm --entrypoint sh "$image" -c \
    'find / -xdev \( -name ".env" -o -name ".env.*" -o -name node_modules \) 2>/dev/null | head -5')"
if [[ -z "$leaked" ]]; then echo "  ok    no .env, no node_modules in the image"
else echo "  FAIL  found in the image: $leaked"; failures=$((failures + 1)); fi

echo "  info  image size: $(docker image ls "$image" --format '{{.Size}}')"

if ((failures > 0)); then
    echo; echo "--- frontend container log ---"; docker logs "$run-frontend" 2>&1 | tail -20
    exit 1
fi
echo; echo "image OK"
