#!/usr/bin/env bash
# Checks both Docker images the way CI will (Phase 11):
#   1. Dockerfiles linted (hadolint)
#   2. every image reference pinned by digest (scripts/pin-images.sh)
#   3. images built (unless SKIP_BUILD=1)
#   4. size within budget (backend 250 MB, frontend 50 MB)
#   5. no secret files inside (.env, keys)
#   6. vulnerability + secret scan (Trivy): fails on HIGH/CRITICAL that have a fix,
#      and on a base system past its end of life
#
#   scripts/check-images.sh
#   SKIP_BUILD=1 BACKEND_IMAGE=img FRONTEND_IMAGE=img scripts/check-images.sh
#   BACKEND_BUDGET_MB=150 scripts/check-images.sh
#
# Exit code: 0 all passed, 1 at least one check failed, 2 could not run.
# The tools run as containers (nothing to install), pinned like the base images.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 2

HADOLINT_IMAGE="hadolint/hadolint:v2.19.0@sha256:bc75d960fda2b159d4cb351f4c0858bc96b0084ec2620de1dd64a8311f2aa202"
TRIVY_IMAGE="aquasec/trivy:0.77.0@sha256:6c905f47039ccead7e05e9c452b9a880e02d5a410d7eb6b70fa71fd9f7f54a36"

backend="${BACKEND_IMAGE:-matchday-backend:check}"
frontend="${FRONTEND_IMAGE:-matchday-frontend:check}"
# Backend 250 MB (Dec 2026: 206 MB): ~40 MB of it are Ubuntu security updates installed
# on top of the base image (see the Dockerfile); it shrinks when the base catches up.
budget_backend="${BACKEND_BUDGET_MB:-250}"
budget_frontend="${FRONTEND_BUDGET_MB:-50}"
pinned_files=(backend/Dockerfile frontend/Dockerfile compose.yaml scripts/check-images.sh)
image_pattern='(ubuntu|node|nginx|postgres|hadolint/hadolint|aquasec/trivy):[A-Za-z0-9._-]*[0-9][A-Za-z0-9._-]*(@sha256:[0-9a-f]{64})?'

failures=0
pass() { printf '  ok    %s\n' "$1"; }
fail() { printf '  FAIL  %s\n' "$1"; failures=$((failures + 1)); }

command -v docker >/dev/null || { echo "docker not found" >&2; exit 2; }

echo "1. Dockerfiles (hadolint)"
for dockerfile in backend/Dockerfile frontend/Dockerfile; do
    # stdin only, no network: the linter sees the Dockerfile and nothing else
    if output="$(docker run --rm -i --network none "$HADOLINT_IMAGE" < "$dockerfile" 2>&1)"; then
        pass "$dockerfile"
    else
        fail "$dockerfile"
        printf '%s\n' "$output" | sed 's/^/        /'
    fi
done

echo "2. image references pinned by digest"
unpinned="$(grep -oHE "$image_pattern" "${pinned_files[@]}" | grep -v '@sha256:' || true)"
if [[ -z "$unpinned" ]]; then
    pass "every base and tool image has a digest"
else
    fail "not pinned (run scripts/pin-images.sh):"
    printf '%s\n' "$unpinned" | sed 's/^/        /'
fi

if [[ "${SKIP_BUILD:-}" != "1" ]]; then
    echo "3. building"
    for pair in "$backend backend" "$frontend frontend"; do
        read -r tag context <<<"$pair"
        if ! docker build -q -t "$tag" "$context" >/dev/null; then
            echo "  build of $context failed: run 'docker build $context' to see why" >&2
            exit 2
        fi
        pass "$tag"
    done
else
    echo "3. building: skipped (SKIP_BUILD=1)"
fi

echo "4. size budgets"
for pair in "$backend $budget_backend" "$frontend $budget_frontend"; do
    read -r image budget <<<"$pair"
    if ! bytes="$(docker image inspect -f '{{.Size}}' "$image" 2>/dev/null)"; then
        echo "  image $image not found" >&2
        exit 2
    fi
    megabytes=$((bytes / 1000000))
    if ((megabytes <= budget)); then
        pass "$image: $megabytes MB (budget $budget MB)"
    else
        fail "$image: $megabytes MB, over the budget of $budget MB"
    fi
done

echo "5. no secret files in the images"
for image in "$backend" "$frontend"; do
    # As root (only for this look), so no directory is hidden from find; CA bundles
    # (public certificates) are not secrets.
    found="$(docker run --rm --user 0 --network none --entrypoint sh "$image" -c '
        find / -xdev \( -name ".env" -o -name ".env.*" -o -name "*.pem" -o -name "*.key" \
            -o -name "id_rsa*" -o -name "id_ed25519*" -o -name "*.p12" \) \
            -not -path "/proc/*" -not -path "/etc/ssl*/*" -not -path "/usr/lib/ssl/*" \
            -not -path "/usr/share/ca-certificates/*" -not -path "/etc/ca-certificates/*" \
            2>/dev/null' || true)"
    if [[ -z "$found" ]]; then
        pass "$image"
    else
        fail "$image contains:"
        printf '%s\n' "$found" | sed 's/^/        /'
    fi
done

echo "6. vulnerabilities and secrets (Trivy)"
# The image goes to Trivy as a tar file, read-only. NOT the Docker socket: with it, a
# container controls the whole machine — exactly what the March 2026 Trivy attack was
# after. The cache volume keeps the vulnerability database between runs.
# --exit-on-eol: an end-of-life distribution gets no fixes any more, so its new
# vulnerabilities all count as "unfixed" and --ignore-unfixed would hide them: the
# older the base, the cleaner the scan would look. Found by the "old base" proof.
workdir="$(mktemp -d)"
trap 'rm -rf "$workdir"' EXIT
for image in "$backend" "$frontend"; do
    docker save "$image" -o "$workdir/image.tar"
    if docker run --rm \
        -v "$workdir/image.tar:/scan/image.tar:ro" \
        -v "$PWD/.trivyignore:/scan/.trivyignore:ro" \
        -v matchday-trivy-cache:/root/.cache/trivy \
        "$TRIVY_IMAGE" image --input /scan/image.tar \
        --scanners vuln,secret --severity HIGH,CRITICAL --ignore-unfixed \
        --ignorefile /scan/.trivyignore --exit-code 1 --exit-on-eol 1 \
        --no-progress --skip-version-check \
        --quiet; then
        pass "$image: no fixable HIGH/CRITICAL vulnerability, no secret"
    else
        fail "$image: see Trivy's output above: fixable vulnerability, secret, or end-of-life base (fix: scripts/pin-images.sh / a newer tag, or a justified .trivyignore entry)"
    fi
    rm -f "$workdir/image.tar"
done

echo
if ((failures == 0)); then echo "images OK"; else echo "$failures check(s) FAILED"; fi
exit $((failures == 0 ? 0 : 1))
