# syntax=docker/dockerfile:1.7
#
# Matchday frontend: docker build -t matchday-frontend frontend
#
# Stage 1 builds the app with Node; stage 2 is a small nginx that serves dist/ and
# forwards /api to the backend. Node, npm and node_modules never reach the image.
# Base images are pinned by digest: scripts/pin-images.sh resolves the tags to the
# exact images and writes them here (docs/containers.md, "Updating base images").

ARG NODE_IMAGE=node:26-alpine@sha256:5f34ae846dc28d3666d2929d94301a3cf79ca946c36f467525ee869dfb171e33
ARG NGINX_IMAGE=nginx:1.30-alpine-slim@sha256:2192246648c6f5e77d39051cc572201eca0eb006a4bad0347eeab4768415b682

# ------------------------------------------------------------------- build stage
FROM ${NODE_IMAGE} AS build
WORKDIR /app

# Dependencies first, in their own layer: reused as long as the lock file is unchanged
COPY package.json package-lock.json ./
RUN npm ci --no-audit --no-fund

COPY . .
RUN npm run build

# ----------------------------------------------------------------- runtime stage
# The OFFICIAL nginx image, run as its built-in user nginx (UID 101) on port 8080 —
# not the nginxinc/nginx-unprivileged derivative, which does the same out of the box:
# in December 2026 the derivative still shipped nginx 1.30.6, two and a half months
# after 1.30.7 fixed a use-after-free in the resolver we use (CVE-2026-123634); the
# official image had 1.30.9. Running as non-root is three things here: our nginx.conf
# (PID file and temp files in /tmp), a writable conf.d for the rendered template, USER.
# "-alpine-slim": without curl, libxml2, libxslt, brotli and the njs module, which this
# config does not use. Fewer packages: a smaller image (first scan: 90 MB) and fewer
# vulnerabilities (most of the first scan's 39 findings were in those extras).
FROM ${NGINX_IMAGE} AS runtime

ARG VERSION=dev
ARG REVISION=unknown
LABEL org.opencontainers.image.title="matchday-frontend" \
      org.opencontainers.image.description="Matchday web app (React) behind nginx, with /api reverse proxy" \
      org.opencontainers.image.version="${VERSION}" \
      org.opencontainers.image.revision="${REVISION}" \
      org.opencontainers.image.source="https://github.com/palash0216/MatchDay" \
      org.opencontainers.image.licenses="MIT"

# Where /api goes and which DNS finds it. Defaults fit Docker Compose (service
# "backend", Docker's DNS); override with -e. The entrypoint writes them into the
# config from /etc/nginx/templates when the container starts.
ENV MATCHDAY_BACKEND=backend:8080 \
    MATCHDAY_RESOLVER=127.0.0.11

# Alpine's security fixes that came out after the base image was built (busybox, musl,
# zlib, openssl …). nginx itself comes from nginx.org's repository, not Alpine's: a
# fixed nginx needs a newer base image (scripts/pin-images.sh).
# conf.d: the entrypoint writes the rendered template there, as user nginx. The image's
# own default.conf (port 80, root's paths) must go, or both servers would load.
RUN apk upgrade --no-cache \
    && rm -f /etc/nginx/conf.d/default.conf \
    && chown 101:101 /etc/nginx/conf.d

COPY docker/nginx.conf /etc/nginx/nginx.conf

COPY docker/matchday-security-headers.conf /etc/nginx/snippets/matchday-security-headers.conf
COPY docker/default.conf.template /etc/nginx/templates/default.conf.template
COPY --from=build /app/dist /usr/share/nginx/html

# Fixed numeric UID (Kubernetes runAsNonRoot can only verify numbers). The image's
# STOPSIGNAL SIGQUIT is nginx's graceful shutdown: running requests are finished.
USER 101
EXPOSE 8080

# The frontend's own health (/healthz), independent of the backend. BusyBox wget is
# part of the Alpine base: no extra package.
HEALTHCHECK --interval=10s --timeout=3s --start-period=5s --retries=3 \
    CMD ["wget", "-q", "-O", "/dev/null", "http://127.0.0.1:8080/healthz"]
