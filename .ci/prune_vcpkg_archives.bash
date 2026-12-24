#!/usr/bin/env bash
#
# Prepares vcpkg's binary cache (the "files" provider: one zip archive per package, named after the package's ABI hash)
# for being saved by actions/cache.
#
#   prune_vcpkg_archives.bash <archive dir> <vcpkg_installed dir>
#
# Removes the archives of all packages which are not part of the given install tree, so that the cache does not grow
# with every change of a dependency or of the runner's toolchain, and appends "digest=<hash of the remaining archives>" to
# ${GITHUB_OUTPUT}. The digest goes into the cache key, to only save the archives if they differ from the restored ones.

set -euo pipefail

archives="$1"
installed="$2"

wanted="$(mktemp)"
trap 'rm -f "${wanted}"' EXIT

# vcpkg installs the text its ABI hash is computed from along with each package
find "${installed}" -type f -name vcpkg_abi_info.txt -exec sha256sum {} + | cut -d' ' -f1 | sort -u > "${wanted}"

present=0
removed=0
while IFS= read -r archive; do
  if grep -qxF "$(basename "${archive}" .zip)" "${wanted}"; then
    present=$((present + 1))
  else
    rm -f "${archive}"
    removed=$((removed + 1))
  fi
done < <(find "${archives}" -type f -name '*.zip')

if [[ "${present}" -eq 0 ]]; then
  echo "ERROR: ${archives} holds no archive for any of the packages in ${installed}" >&2
  exit 1
fi

# Includes the contents: vcpkg replaces an unreadable archive by one of the same name, which has to be saved.
digest="$(cd "${archives}" && find . -type f -name '*.zip' -exec sha256sum {} + | sort | sha256sum | cut -c1-16)"
echo "kept ${present} vcpkg archives ($(du -sh "${archives}" | cut -f1)), removed ${removed}, digest ${digest}"
echo "digest=${digest}" >> "${GITHUB_OUTPUT:-/dev/stdout}"
