#!/usr/bin/env bash
# Pins every image reference to the exact image its tag points to RIGHT NOW:
#   node:26-alpine  ->  node:26-alpine@sha256:<digest>
#
#   scripts/pin-images.sh
#
# Why: a tag is a movable name. Whoever controls the registry account can point it at
# another image — in March 2026 attackers did exactly that with Trivy's tags on Docker
# Hub. A digest names one image's content; nobody can change what it points to.
# The tag stays in front for humans ("which version is this?"); Docker uses the digest.
#
# Run it to pin for the first time and whenever you WANT newer base images (security
# fixes): it re-resolves each tag and rewrites the digest. Review the diff, then run
# scripts/check-images.sh before committing.
set -euo pipefail
cd "$(dirname "$0")/.." || exit 1

files=(backend/Dockerfile frontend/Dockerfile compose.yaml scripts/check-images.sh)
# name:tag, optionally already @sha256:… — only the images this project uses
pattern='(ubuntu|node|nginx|postgres|hadolint/hadolint|aquasec/trivy):[A-Za-z0-9._-]*[0-9][A-Za-z0-9._-]*(@sha256:[0-9a-f]{64})?'

mapfile -t refs < <(grep -ohE "$pattern" "${files[@]}" | sed 's/@sha256:.*//' | sort -u)
if ((${#refs[@]} == 0)); then
    echo "no image references found" >&2
    exit 1
fi

for ref in "${refs[@]}"; do
    repo="${ref%:*}"
    echo "resolving $ref ..."
    docker pull -q "$ref" >/dev/null
    # The digest of the image INDEX (all CPU architectures), from this repository
    digests="$(docker image inspect -f '{{range .RepoDigests}}{{println .}}{{end}}' "$ref")"
    digest="$(grep -m1 "^${repo}@sha256:" <<<"$digests" | cut -d@ -f2 || true)"
    if [[ ! "$digest" =~ ^sha256:[0-9a-f]{64}$ ]]; then
        echo "could not find a digest for $ref" >&2
        exit 1
    fi
    escaped="${ref//./\\.}"
    sed -i -E "s#${escaped}(@sha256:[0-9a-f]{64})?#${ref}@${digest}#g" "${files[@]}"
    echo "  -> ${ref}@${digest}"
done

echo
echo "Pinned. Review with: git diff ${files[*]}"
