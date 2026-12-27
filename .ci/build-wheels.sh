#!/bin/bash -l
set -exuo pipefail

WHEEL_DIR="${DUNE_SRC_DIR}/${WHEELDIR_RELATIVE}"
# Python version might have qoutes around it
PYTHON_BIN="python${PYTHON_VERSION//\"/}"

export CCACHE_DIR="${WHEEL_DIR}/cache"
# Hash compiler contents rather than mtime/path so the cache stays valid even
# when the pinned manylinux image is refreshed (a fresh pull changes file
# timestamps but not the compiler binary).
export CCACHE_COMPILERCHECK=content
# One full build takes 2.4 GB. The limit leaves room for that and keeps outdated
# objects from piling up, the cache counts against the quota for GitHub Actions caches.
export CCACHE_MAXSIZE=5G
# vcpkg's own binary cache, see VCPKG_BINARY_SOURCES in .github/workflows/non_docker_build.yml
mkdir -p "${WHEEL_DIR}/vcpkg-archives"
export VCPKG_BINARY_SOURCES="clear;files,${WHEEL_DIR}/vcpkg-archives,readwrite"
# Create final wheel dir, but not tmp here
mkdir -p "${WHEEL_DIR}/final" || true

# Create a temporary directory for wheel building
TMP_WHEEL_DIR=$(mktemp -d -p "${WHEEL_DIR}" tmp.XXXXXXXXXX)

cleanup() {
    rm -rf "${TMP_WHEEL_DIR}"
}
trap cleanup EXIT

# otherwise versioneer fails on mounted source directories in CI
git config --global --add safe.directory "${DUNE_SRC_DIR}"
# vcpkg runs `git fetch` as root inside .vcpkg-root/downloads/git-tmp, but when
# .vcpkg-root is restored from the actions/cache build-tree cache it is owned by
# the runner user -> git aborts with "fatal: detected dubious ownership" (exit
# 128) on the first dependency fetch. Trust all repo dirs; the container is
# ephemeral and single-purpose, so disabling the owner check here is safe.
git config --global --add safe.directory '*'

yum install -y curl zip unzip tar ccache

# some of our vcpkg deps don't build with cmake 4 yet
# the container's cmake is managed with pipx already
pipx install --force "cmake<4"

"${PYTHON_BIN}" -m venv "${WHEEL_DIR}/venv"
# shellcheck disable=SC1091
. "${WHEEL_DIR}/venv/bin/activate"
# ninja is installed explicitly so CMake's Ninja generator has a make program in
# this (freshly recreated) venv; without it the project() call fails with
# "ninja --version ... no such file or directory".
"${PYTHON_BIN}" -m pip install auditwheel wheel build ninja
cd "${DUNE_SRC_DIR}"
# the statistics are part of the restored cache
ccache -z

# Building the DUNE modules also installs their python packages into the venv activated above, which the configure step
# below needs ("No module named dune"). Restoring one of them from an archive skips that, so vcpkg always has to build
# them. That takes about 2.5 minutes, all other packages come from the archives.
drop_dune_archives() {
  local archive
  while IFS= read -r archive; do
    if unzip -Z1 "${archive}" 2>/dev/null | grep -E '^share/dune-[^/]+/vcpkg_abi_info\.txt$' > /dev/null; then
      rm -f "${archive}"
    fi
  done < <(find "${WHEEL_DIR}/vcpkg-archives" -type f -name '*.zip')
}
drop_dune_archives

# Route every compile through ccache via the compiler launcher rather than
# PATH symlinks: the manylinux container puts gcc-toolset ahead of /usr/local/bin
# in PATH, so ccache symlinks there are never reached. Passing the launcher as a
# cache variable (-D) also forces CMake to regenerate the Ninja rules when a
# cached build/wheelbuilder-release tree is restored. Mirrors the build-linux job.
# CMAKE_CXX_SCAN_FOR_MODULES=OFF: the manylinux image only ships ccache 3.7.7
# (EPEL), which predates C++20 module scanning and corrupts the P1689 scan
# command (-fmodules-ts -fdeps-format=p1689r5 -MD) -> "cc1plus: error: to
# generate dependencies you must specify either '-M' or '-MM'". dune-gdt does
# not use C++20 modules, so disabling the scan is safe and also drops a
# redundant build step. (build-linux keeps scanning on; its apt ccache is 4.x.)
# DXT_USE_UV_PYTHON=OFF: build against this container's CPython (the venv activated above), not a uv-resolved
# interpreter. The manylinux wheel must carry the container interpreter's platform tag for auditwheel, and dune-common
# installs the `dune` package into this active venv; forcing a uv interpreter desyncs that and breaks configure
# (dune_extract_static.py -> "No module named dune"). See the DXT_USE_UV_PYTHON option in the top-level CMakeLists.txt.
cmake --preset wheelbuilder-release -DDXT_DONT_LINK_PYTHON_LIB=1 -DDXT_USE_UV_PYTHON=OFF \
  -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
  -DCMAKE_CXX_SCAN_FOR_MODULES=OFF
# do not save them either
drop_dune_archives
cmake --build --preset wheelbuilder-release --target bindings -- -j "$(nproc --ignore 1)" -l "$(nproc --ignore 1)"

DUNE_BUILD_DIR="${DUNE_SRC_DIR}/build/wheelbuilder-release"
"${PYTHON_BIN}" -m pip wheel "${DUNE_BUILD_DIR}/python/xt/" -w "${TMP_WHEEL_DIR}"
# xt is an exact-version dependency of gdt -> needs `--find-links`
"${PYTHON_BIN}" -m pip install "${TMP_WHEEL_DIR}"/dune_xt*whl
"${PYTHON_BIN}" -m pip wheel "${DUNE_BUILD_DIR}/python/gdt/" -w "${TMP_WHEEL_DIR}" --find-links "${TMP_WHEEL_DIR}/"

# The wheelbuilder preset builds the dune module libraries and the vcpkg dependencies shared (BUILD_SHARED_LIBS=ON +
# the x64-linux-shared triplet) so that ALUGrid, boost, dunext & co. are bundled into the wheel *once* instead of
# being statically linked into each of the ~100 extension modules. auditwheel resolves those NEEDED entries through
# the dynamic loader, so point it at the build tree: the module .so files carry a build-tree RUNPATH, but relying on
# it alone breaks as soon as a toolchain strips or rewrites it during packaging.
# Every element is appended conditionally and the trailing separator `find -printf` leaves behind is stripped: an
# empty element in LD_LIBRARY_PATH means "the current working directory" to the dynamic loader, which would let
# anything lying around in the build directory shadow a real dependency during the repair.
VCPKG_LIB_DIRS="$(find "${DUNE_BUILD_DIR}/vcpkg_installed" -mindepth 2 -maxdepth 2 -type d -name lib -printf '%p:' 2>/dev/null || true)"
VCPKG_LIB_DIRS="${VCPKG_LIB_DIRS%:}"
export LD_LIBRARY_PATH="${DUNE_BUILD_DIR}/lib${VCPKG_LIB_DIRS:+:${VCPKG_LIB_DIRS}}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"

# Bundle external shared libraries into the wheels
"${PYTHON_BIN}" -m auditwheel repair --plat "${PLATFORM}" "${TMP_WHEEL_DIR}"/*xt*.whl -w "${WHEEL_DIR}/final"
"${PYTHON_BIN}" -m auditwheel repair --plat "${PLATFORM}" "${TMP_WHEEL_DIR}"/*gdt*.whl -w "${WHEEL_DIR}/final"

# Wheels above the PyPI per-file limit cannot be published, and the failure only surfaces at upload time (i.e. on a
# push to main, long after the change that caused it merged). Fail the build instead, and warn early enough that
# there is room to react.
for whl in "${WHEEL_DIR}"/final/*.whl; do
  size_mb=$(( $(stat -c %s "${whl}") / 1000000 ))
  echo "wheel size: ${size_mb} MB  $(basename "${whl}")"
  if [[ "${size_mb}" -ge 100 ]]; then
    echo "ERROR: $(basename "${whl}") is ${size_mb} MB, above the 100 MB PyPI per-file limit." >&2
    exit 1
  elif [[ "${size_mb}" -ge 85 ]]; then
    echo "WARNING: $(basename "${whl}") is ${size_mb} MB, approaching the 100 MB PyPI per-file limit." >&2
  fi
done

deactivate
ccache -s
# cleanup will be called automatically by trap