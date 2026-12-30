# syntax=docker/dockerfile:1.7
#
# Matchday backend: docker build -t matchday-backend backend
#
# Two stages: everything needed to BUILD (compiler, CMake, vcpkg — about 2 GB) stays in
# the first; the image people run gets only the programs, migrations and config.
# The base image is pinned by digest: scripts/pin-images.sh resolves the tag to the
# exact image and writes it here (docs/containers.md, "Updating base images").

ARG UBUNTU_IMAGE=ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09

# ------------------------------------------------------------------- build stage
FROM ${UBUNTU_IMAGE} AS build

# bash with pipefail: in "a | b" a failing a must fail the step, not be hidden by b
SHELL ["/bin/bash", "-o", "pipefail", "-c"]

# Build tools only. vcpkg needs git/curl/zip to fetch and unpack its ports;
# bison/flex/autotools/python for some ports (libpq, libsodium).
# DL3008 (pin apt versions): not done on purpose — Ubuntu removes old package versions
# from its archive, so pinned versions break the build within weeks. Instead the base
# image is pinned by digest and the result is scanned (scripts/check-images.sh).
# hadolint ignore=DL3008
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        autoconf autoconf-archive automake bison build-essential ca-certificates cmake curl flex git \
        libtool ninja-build pkg-config python3 tar unzip zip \
    && rm -rf /var/lib/apt/lists/*

# vcpkg at EXACTLY the commit vcpkg.json pins ("builtin-baseline"), read from that
# file: one place to change, the same library versions as every developer build
WORKDIR /src
COPY vcpkg.json ./
RUN set -eu; \
    baseline="$(grep -o '"builtin-baseline"[^"]*"[0-9a-f]\{40\}"' vcpkg.json | grep -o '[0-9a-f]\{40\}')"; \
    test -n "$baseline"; \
    git init -q /opt/vcpkg; \
    git -C /opt/vcpkg fetch -q --depth 1 https://github.com/microsoft/vcpkg.git "$baseline"; \
    git -C /opt/vcpkg checkout -q FETCH_HEAD; \
    /opt/vcpkg/bootstrap-vcpkg.sh -disableMetrics

# Dependencies in their OWN layer: it is rebuilt only when vcpkg.json changes, not on
# every code change (the first build takes a while; later ones reuse this layer).
# x64-linux-release: release libraries only, about half the build time.
# The cache mount keeps vcpkg's binary cache between builds even when the layer is rebuilt.
RUN --mount=type=cache,target=/root/.cache/vcpkg \
    /opt/vcpkg/vcpkg install --triplet=x64-linux-release \
        --x-install-root=/opt/vcpkg_installed --clean-after-build

# Now the code. Tests are not built: the image needs only the programs
# (tests run before, in development and later in CI).
COPY . .
RUN cmake -S . -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=/opt/vcpkg/scripts/buildsystems/vcpkg.cmake \
        -DVCPKG_TARGET_TRIPLET=x64-linux-release \
        -DVCPKG_INSTALLED_DIR=/opt/vcpkg_installed \
        -DVCPKG_MANIFEST_INSTALL=OFF \
        -DMATCHDAY_BUILD_TESTS=OFF \
    && cmake --build build -j"$(nproc)" \
    && cmake --install build --prefix /app --strip

# ----------------------------------------------------------------- runtime stage
# The same Ubuntu as the build stage: a binary built against a newer glibc does not
# start on an older one. vcpkg links the libraries statically, so the image needs
# only glibc, libstdc++ (both in the base image) and CA certificates: imports call
# OpenLigaDB over HTTPS, and OpenSSL (built with --openssldir=/etc/ssl) checks the
# server certificate against /etc/ssl/certs.
FROM ${UBUNTU_IMAGE} AS runtime

ARG VERSION=dev
ARG REVISION=unknown
LABEL org.opencontainers.image.title="matchday-backend" \
      org.opencontainers.image.description="Matchday REST API (C++20, Drogon)" \
      org.opencontainers.image.version="${VERSION}" \
      org.opencontainers.image.revision="${REVISION}" \
      org.opencontainers.image.source="https://github.com/palash0216/MatchDay" \
      org.opencontainers.image.licenses="MIT"

# DL3008: see the build stage. "upgrade": base images are rebuilt only every few
# weeks, Ubuntu's security fixes come out in between (found by the first scan: a HIGH
# in login/passwd, fixed in the archive but not yet in the image). The base stays
# pinned by digest; the packages on top get today's fixes; scripts/check-images.sh
# checks the result.
# hadolint ignore=DL3008
RUN apt-get update \
    && apt-get upgrade -y --no-install-recommends \
    && apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && groupadd --gid 10001 matchday \
    && useradd --uid 10001 --gid matchday --no-create-home --no-log-init \
        --home-dir /nonexistent --shell /usr/sbin/nologin matchday

# Owned by root, only readable by the app user: a compromised process cannot
# change its own programs or migrations
COPY --from=build /app /app
WORKDIR /app
ENV PATH=/app/bin:$PATH

# Fixed numeric UID, not a name: Kubernetes (runAsNonRoot) can only verify numbers
USER 10001:10001
EXPOSE 8080

# Readiness, not liveness: Compose starts the frontend only when the backend can
# really serve (database reachable, schema migrated). No curl in the image: the
# check is a subcommand of matchday-admin.
HEALTHCHECK --interval=10s --timeout=3s --start-period=10s --retries=3 \
    CMD ["matchday-admin", "healthcheck"]

# The server handles SIGTERM itself (graceful shutdown, docs/operations.md). Exec
# form: matchday is PID 1 and receives the signal directly, no shell in between.
STOPSIGNAL SIGTERM
CMD ["matchday", "config/config.json"]
