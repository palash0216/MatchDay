#!/usr/bin/env bash
# Checks a running frontend (image or local nginx) against the rules of the reverse
# proxy: caching, SPA fallback, 404 for missing assets, security headers, /api
# forwarding, body limit. Needs the stub backend (stub-backend.conf.template) behind /api.
#
#   docker/check-proxy.sh http://127.0.0.1:8000
#
# Exit code 0 = every check passed, 1 = at least one failed (each failure is printed).
set -uo pipefail

BASE="${1:?usage: check-proxy.sh BASE_URL}"
failures=0
pass() { printf '  ok    %s\n' "$1"; }
fail() { printf '  FAIL  %s\n' "$1"; failures=$((failures + 1)); }
check() { if [[ "$2" == "$3" ]]; then pass "$1"; else fail "$1 (expected '$3', got '$2')"; fi; }
contains() { if [[ "$2" == *"$3"* ]]; then pass "$1"; else fail "$1 ('$3' not in '$2')"; fi; }

# headers of one response, lower-case names; "header NAME" picks one (last if repeated)
fetch() { HEADERS="$(curl -s -o /tmp/check-proxy-body -D - "$@" | tr -d '\r')"; BODY="$(tr -d '\000' < /tmp/check-proxy-body)"; }  # \000: binary (gzip) bodies
status() { head -1 <<<"$HEADERS" | cut -d' ' -f2; }
header() { grep -i "^$1:" <<<"$HEADERS" | tail -1 | cut -d' ' -f2- ; }
count() { grep -ci "^$1:" <<<"$HEADERS"; }

expected_csp=""
security_headers() {  # $1 = label
    check "$1: CSP = meta CSP + frame-ancestors" "$(header content-security-policy)" "$expected_csp"
    check "$1: X-Content-Type-Options" "$(header x-content-type-options)" "nosniff"
    check "$1: X-Frame-Options" "$(header x-frame-options)" "DENY"
    check "$1: Referrer-Policy" "$(header referrer-policy)" "strict-origin-when-cross-origin"
    check "$1: Permissions-Policy" "$(header permissions-policy)" "camera=(), microphone=(), geolocation=()"
    check "$1: Server without version" "$(header server)" "nginx"
}

echo "Checking $BASE"

echo "health"
fetch "$BASE/healthz"
check "/healthz answers 200" "$(status)" "200"
check "/healthz body" "$BODY" "ok"

echo "index.html"
fetch "$BASE/"
check "/ answers 200" "$(status)" "200"
contains "/ is HTML" "$(header content-type)" "text/html"
check "/ is never cached" "$(header cache-control)" "no-cache"
meta_csp="$(grep -o '<meta http-equiv="Content-Security-Policy" content="[^"]*"' <<<"$BODY" | sed 's/.*content="//; s/"$//')"
if [[ -n "$meta_csp" ]]; then pass "index.html has a CSP meta tag"
else fail "index.html has no CSP meta tag (not a production build?)"; fi
expected_csp="${meta_csp}; frame-ancestors 'none'"
security_headers "/"
asset="$(grep -o '/assets/[^"]*\.js' <<<"$BODY" | head -1)"
if [[ -n "$asset" ]]; then pass "index.html names its script ($asset)"
else fail "no /assets/*.js in index.html"; fi

echo "SPA fallback"
fetch "$BASE/seasons/3/matches?matchday=2"
check "deep link answers 200" "$(status)" "200"
contains "deep link gets index.html" "$BODY" '<div id="root">'
check "deep link is never cached" "$(header cache-control)" "no-cache"
security_headers "deep link"

echo "assets"
fetch -H 'Accept-Encoding: gzip' "$BASE$asset"
check "asset answers 200" "$(status)" "200"
check "asset cached for a year" "$(header cache-control)" "public, max-age=31536000, immutable"
check "asset gzip-compressed" "$(header content-encoding)" "gzip"
contains "asset Vary: Accept-Encoding" "$(header vary)" "Accept-Encoding"
security_headers "asset"
fetch "$BASE/assets/does-not-exist.js"
check "missing asset is 404, not index.html" "$(status)" "404"
security_headers "404"

echo "/api forwarding"
fetch -H 'X-Forwarded-For: 6.6.6.6' "$BASE/api/v1/health?probe=1"
check "/api answers 200" "$(status)" "200"
check "/api reaches the backend" "$(header x-stub)" "yes"
contains "/api path and query passed unchanged" "$BODY" '"uri":"/api/v1/health?probe=1"'
xff=""
if [[ "$BODY" =~ \"xff\":\"([^\"]*)\" ]]; then xff="${BASH_REMATCH[1]}"; fi
if [[ "$xff" =~ ^6\.6\.6\.6,\ ([0-9]{1,3}(\.[0-9]{1,3}){3}|[0-9a-f]*:[0-9a-f:]+)$ ]]; then
    pass "X-Forwarded-For: real client APPENDED after the invented entry ($xff)"
else
    fail "X-Forwarded-For should be '6.6.6.6, <client>', got '$xff'"
fi
contains "X-Forwarded-Proto passed" "$BODY" '"proto":"http"'
check "/api keeps the backend's own CSP (exactly one)" "$(count content-security-policy)" "1"
check "/api CSP is the backend's" "$(header content-security-policy)" "default-src 'none'; frame-ancestors 'none'"
check "/api gets no HTML headers from the proxy" "$(count permissions-policy)" "0"

echo "limits"
fetch -X POST --data-binary @<(head -c 1100000 /dev/zero) -H 'Content-Type: application/json' "$BASE/api/v1/auth/login"
check "body over 1 MB refused" "$(status)" "413"

echo
if ((failures == 0)); then echo "all checks passed"; else echo "$failures check(s) FAILED"; fi
exit $((failures == 0 ? 0 : 1))
