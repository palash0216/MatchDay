# syntax=docker/dockerfile:1.7
#
# Matchday frontend: docker build -t matchday-frontend frontend
#
# Stage 1 builds the app with Node; stage 2 is a small nginx that serves dist/ and
# forwards /api to the backend. Node, npm and node_modules never reach the image.
# Base images are pinned in Issue "Image checks" (versions + digests).

ARG NODE_VERSION=26
ARG NGINX_VERSION=1.30

# ------------------------------------------------------------------- build stage
FROM node:${NODE_VERSION}-alpine AS build
WORKDIR /app

# Dependencies first, in their own layer: reused as long as the lock file is unchanged
COPY package.json package-lock.json ./
RUN npm ci --no-audit --no-fund

COPY . .
RUN npm run build

# ----------------------------------------------------------------- runtime stage
# nginx-unprivileged: the official nginx, but as user nginx (UID 101) on port 8080
FROM nginxinc/nginx-unprivileged:${NGINX_VERSION}-alpine AS runtime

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

COPY docker/matchday-security-headers.conf /etc/nginx/snippets/matchday-security-headers.conf
COPY docker/default.conf.template /etc/nginx/templates/default.conf.template
COPY --from=build /app/dist /usr/share/nginx/html

EXPOSE 8080

# The frontend's own health (/healthz), independent of the backend. BusyBox wget is
# part of the Alpine base: no extra package.
HEALTHCHECK --interval=10s --timeout=3s --start-period=5s --retries=3 \
    CMD ["wget", "-q", "-O", "/dev/null", "http://127.0.0.1:8080/healthz"]
