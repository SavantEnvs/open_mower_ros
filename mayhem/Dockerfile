# syntax=docker/dockerfile:1.7
#
# Commit-image Dockerfile (SMALL form, PREFERRED) — builds ON TOP of the org C/C++ base
# image (ghcr.io/savantenvs/base). The base already provides debian + clang/llvm +
# libFuzzer/afl++ + the identities + the build-contract ENV, so this only adds the
# per-commit build (built on top of the prebuilt base, rather than building the toolchain in-image).
#
# Build (from the repo root):
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile \
#       --build-arg COMMIT=$(git rev-parse HEAD) \
#       [--build-arg SOURCE_DATE_EPOCH=$(date +%s)] \
#       -t mytag .

# The org base, pinned to a fixed DATE-tagged base (YYYYMMDD; shared by all integrations
# minted against it). Use the current dated tag; pin by digest in production: ...base@sha256:<digest>.
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
# SOURCE_DATE_EPOCH stays an ARG (available to build.sh); do NOT bake it as an ENV — an
# empty value breaks clang ("must be a non-negative decimal integer") both here and for
# any in-image rebuild. build.sh unsets it when empty.
ARG SOURCE_DATE_EPOCH

# Sanitizer override: the base exports SANITIZER_FLAGS (ASan+UBSan, halting) as the default.
# To change it for a build (e.g. ASan-only, or add MSan): --build-arg SANITIZER_FLAGS="...".
# Declare it WITHOUT a default (no '='): an undefaulted ARG lets the base ENV flow through to
# build.sh when not passed, and an explicit --build-arg overrides it. (An empty default — `=` —
# would instead shadow the base ENV and silently wipe the sanitizers.)
ARG SANITIZER_FLAGS
# Coverage (optional, off by default): instrument the TEST build to measure how much of the project
# the suite exercises — --build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping".
# Empty by default (no effect on the normal oracle build); build.sh appends it to the test build only.
ARG COVERAGE_FLAGS=
# Build parallelism (optional). build.sh falls back to nproc when unset: --build-arg MAYHEM_JOBS=8
ARG MAYHEM_JOBS=

# If mayhem/build.sh needs EXTRA apt packages, install them as root before the build
# (re-pin to SOURCE_DATE_EPOCH first for reproducibility — repro-sources-list.sh ships
# in the base):
#   USER root
#   RUN [ -n "$SOURCE_DATE_EPOCH" ] && repro-sources-list.sh || true ; \
#       apt-get update && apt-get install -yq --no-install-recommends <pkgs> \
#    && rm -rf /var/lib/apt/lists/*
#   USER mayhem

# Anything the upstream build would download, or a library apt lacks or ships at the wrong version, is
# built once from pinned source into a static prefix under /opt/toolchains/deps/<name>-<version>/
# (root-owned, world-readable, no .so); build.sh just points at it, e.g. via PKG_CONFIG_PATH
# (SPEC §6.2 item 19). The source stays in $d/src and the build runs out of tree with -gdwarf-3, so
# backtraces show /opt/toolchains/deps/... paths and the harness binary stays DWARF <= 3. Example:
#   USER root
#   ARG JANSSON_VER=2.14.1
#   ARG JANSSON_SHA256=<sha256 of the tarball>
#   RUN d=/opt/toolchains/deps/jansson-${JANSSON_VER} && mkdir -p "$d/src" /tmp/dep-build \
#    && curl -fsSL --retry 5 --retry-all-errors --retry-delay 5 -o /tmp/dep.tgz \
#         https://github.com/akheron/jansson/releases/download/v${JANSSON_VER}/jansson-${JANSSON_VER}.tar.gz \
#    && echo "${JANSSON_SHA256}  /tmp/dep.tgz" | sha256sum -c - \
#    && tar -xzf /tmp/dep.tgz --strip-components=1 -C "$d/src" && cd /tmp/dep-build \
#    && "$d/src/configure" --prefix="$d" --disable-shared --enable-static CFLAGS="-O2 -g -gdwarf-3" \
#    && make -j"$(nproc)" install \
#    && cd / && rm -rf /tmp/dep-build /tmp/dep.tgz && chmod -R a+rX "$d"
#   USER mayhem

# ROS 1 core message headers + rostime (Debian's own ROS packages), boost and nlohmann/json: all the
# fuzzed open_mower_ros code needs. Pinned through SOURCE_DATE_EPOCH (snapshot.debian.org) when set.
USER root
RUN ([ -z "$SOURCE_DATE_EPOCH" ] || repro-sources-list.sh) \
 && apt-get update && apt-get install -yq --no-install-recommends \
      libroscpp-dev libros-rosgraph-msgs-dev libboost-dev libboost-regex-dev xz-utils curl ca-certificates \
      python3-gencpp python3-genmsg ros-std-msgs ros-geometry-msgs libstd-msgs-dev libgeometry-msgs-dev \
      libdynamic-reconfigure-config-init-mutex-dev libpaho-mqttpp-dev libpaho-mqtt-dev \
      ros-nav-msgs libnav-msgs-dev libvisualization-msgs-dev libtf2-dev libtf2-geometry-msgs-dev \
      cmake make libboost-system-dev libboost-thread-dev libboost-filesystem-dev \
 && rm -rf /var/lib/apt/lists/*
USER mayhem

# nlohmann/json at the version upstream's src/lib/json/CMakeLists.txt FetchContent's (v3.12.0; Debian
# ships 3.11.3, which xbot_monitoring.cpp does not compile against). Header-only: src/ + include/.
USER root
ARG NLOHMANN_JSON_VER=3.12.0
ARG NLOHMANN_JSON_SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
RUN d=/opt/toolchains/deps/nlohmann_json-${NLOHMANN_JSON_VER} && mkdir -p "$d/src" \
 && curl -fsSL --retry 5 --retry-all-errors --retry-delay 5 -o /tmp/json.tar.xz https://github.com/nlohmann/json/releases/download/v${NLOHMANN_JSON_VER}/json.tar.xz \
 && echo "${NLOHMANN_JSON_SHA256}  /tmp/json.tar.xz" | sha256sum -c - \
 && tar -xJf /tmp/json.tar.xz --strip-components=1 -C "$d/src" \
 && cp -r "$d/src/include" "$d/include" \
 && rm -f /tmp/json.tar.xz && chmod -R a+rX "$d"
USER mayhem

# Slic3r at the commit slic3r_coverage_planner's ExternalProject_Add pins (ClemensElflein/Slic3r
# 026c1380, built from its src/ subdir), static libs only: the planner's geometry dependency.
USER root
ARG SLIC3R_REV=026c1380e0ad12176dd2fc8cdf8f6f181deeb071
ARG SLIC3R_SHA256=f812b1ad048d7cfd19b5fde564583b52361884bb4995523abc02b865ab4df8ca
RUN d=/opt/toolchains/deps/slic3r-026c1380 && mkdir -p "$d/src" "$d/lib" /tmp/slic3r-build \
 && curl -fsSL --retry 5 --retry-all-errors --retry-delay 5 -o /tmp/slic3r.tgz https://github.com/ClemensElflein/Slic3r/archive/${SLIC3R_REV}.tar.gz \
 && echo "${SLIC3R_SHA256}  /tmp/slic3r.tgz" | sha256sum -c - \
 && tar -xzf /tmp/slic3r.tgz --strip-components=1 -C "$d/src" \
 && cmake -S "$d/src/src" -B /tmp/slic3r-build -DSLIC3R_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_FLAGS="-g -gdwarf-3" -DCMAKE_CXX_FLAGS="-g -gdwarf-3" \
 && cmake --build /tmp/slic3r-build -j"$(nproc)" --target libslic3r clipper polypartition poly2tri BSpline admesh \
 && cp /tmp/slic3r-build/*.a "$d/lib/" \
 && rm -rf /tmp/slic3r-build /tmp/slic3r.tgz && chmod -R a+rX "$d"
USER mayhem

# wjwwood/serial 1.2.1, the ROS "serial" package xesc_2040_driver builds against (its catkin
# dependency). Only its header is used: the fuzz harness replaces the port with a mock.
USER root
ARG SERIAL_VER=1.2.1
ARG SERIAL_SHA256=0c2a789ce485a83ed640c777a7d1cd1256976890ece4c126f93751a08643917a
RUN d=/opt/toolchains/deps/serial-${SERIAL_VER} && mkdir -p "$d/src" \
 && curl -fsSL --retry 5 --retry-all-errors --retry-delay 5 -o /tmp/serial.tgz https://github.com/wjwwood/serial/archive/refs/tags/${SERIAL_VER}.tar.gz \
 && echo "${SERIAL_SHA256}  /tmp/serial.tgz" | sha256sum -c - \
 && tar -xzf /tmp/serial.tgz --strip-components=1 -C "$d/src" \
 && rm -f /tmp/serial.tgz && chmod -R a+rX "$d"
USER mayhem

# grid_map 1.6.4 (ANYbotics, the ROS noetic release mower_map's package.xml depends on): grid_map_core
# and grid_map_ros as one static lib, plus the C++ headers of grid_map_msgs generated with gencpp;
# grid_map_cv is header-only for what mower_map uses. Its ROS/OpenCV/Eigen dependencies, and rosbag
# (mower_map_service.cpp reads legacy map.bag files), are Debian packages. Debian's rosbag pulls in
# the ROS 2 style pluginlib/class_loader/rcpputils/ament_index headers, which install one directory
# deeper (/usr/include/<pkg>/<pkg>/), hence the extra -I. Eigen plugins as grid_map_core-extras.cmake.
USER root
ARG GRID_MAP_VER=1.6.4
ARG GRID_MAP_SHA256=72788e34f0b48ab25f6d4d8b0f3c5ecf2eaeb4ac536ae168a397cdfe448a9d8e
RUN ([ -z "$SOURCE_DATE_EPOCH" ] || repro-sources-list.sh) \
 && apt-get update && apt-get install -yq --no-install-recommends \
      libeigen3-dev libopencv-dev libcv-bridge-dev libsensor-msgs-dev librosbag-dev pluginlib-dev \
      librcpputils-dev libament-index-cpp-dev \
 && rm -rf /var/lib/apt/lists/* \
 && d=/opt/toolchains/deps/grid_map-${GRID_MAP_VER} && mkdir -p "$d/src" "$d/lib" "$d/include/grid_map_msgs" /tmp/gm-build \
 && curl -fsSL --retry 5 --retry-all-errors --retry-delay 5 -o /tmp/gm.tgz https://github.com/ANYbotics/grid_map/archive/refs/tags/${GRID_MAP_VER}.tar.gz \
 && echo "${GRID_MAP_SHA256}  /tmp/gm.tgz" | sha256sum -c - \
 && tar -xzf /tmp/gm.tgz --strip-components=1 -C "$d/src" \
 && for f in "$d"/src/grid_map_msgs/msg/*.msg "$d"/src/grid_map_msgs/srv/*.srv; do \
      python3 /usr/lib/gencpp/gen_cpp.py "$f" -p grid_map_msgs -o "$d/include/grid_map_msgs" -e /usr/share/gencpp \
        -I grid_map_msgs:"$d/src/grid_map_msgs/msg" -I std_msgs:/usr/share/std_msgs/msg \
        -I geometry_msgs:/usr/share/geometry_msgs/msg || exit 1; done \
 && cd /tmp/gm-build \
 && for f in "$d"/src/grid_map_core/src/*.cpp "$d"/src/grid_map_core/src/iterators/*.cpp "$d"/src/grid_map_ros/src/*.cpp; do \
      clang++ -std=c++17 -O2 -g -gdwarf-3 -I"$d/include" -I"$d/src/grid_map_core/include" -I"$d/src/grid_map_ros/include" \
        -I"$d/src/grid_map_cv/include" -I/usr/include/eigen3 -I/usr/include/opencv4 -I/usr/include/pluginlib \
        -I/usr/include/class_loader -I/usr/include/rcpputils -I/usr/include/rcutils -I/usr/include/ament_index_cpp \
        -DEIGEN_FUNCTORS_PLUGIN='"grid_map_core/eigen_plugins/FunctorsPlugin.hpp"' \
        -DEIGEN_DENSEBASE_PLUGIN='"grid_map_core/eigen_plugins/DenseBasePlugin.hpp"' \
        -c "$f" -o "$(basename "$f" .cpp).o" || exit 1; done \
 && ar rcs "$d/lib/libgrid_map.a" *.o \
 && cd / && rm -rf /tmp/gm-build /tmp/gm.tgz && chmod -R a+rX "$d"
USER mayhem

# Source enters from the build CONTEXT (the CI checkout): the FULL repo (incl. .git
# history) is copied to /mayhem as `mayhem`; build.sh builds in place.
USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

# Anything a Dockerfile step materializes into the tree (downloaded fixtures, generated headers,
# vendored deps) MUST be committed or (re)created by build.sh: rlenv's patch grader runs
# `git clean -ffdX` before every graded build, so a gitignored, untracked file is gone by then and
# every honest patch scores zero (SPEC §6.2 item 16; verify-repo.sh checks it).
#
# OPTIONAL compile-cache pre-fill (SPEC §6.2 item 18). Bases minted with /opt/mayhem/ccache/prefill
# run the build under rlenv's pinned ccache, so the patch grader's first (otherwise cold) rebuild is
# warm — this is what keeps large C/C++ targets inside the build time limit. Older bases fall back to
# the plain build; a missing or stale pre-fill only costs a cold cache. Never enable ccache in
# build.sh or via ENV/PATH, and keep the compiler resolving by name (CC=clang) or nothing is cached.
RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

# Run the project's functional tests at build time IF the repo ships them (mayhem/test.sh is
# optional — omit it only when the repo has no tests meaningful for RL). A failing suite fails the
# image build, so the commit image is guaranteed to build AND pass its own tests.
RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
