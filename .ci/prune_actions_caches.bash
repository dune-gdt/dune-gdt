#!/usr/bin/env bash
#
# Deletes the GitHub Actions caches superseded by the one that was just saved.
#
#   prune_actions_caches.bash <key prefix> <key to keep>
#
# Caches are immutable, so each run saves a new one, and all of them share the repository's quota (10 GB by default).
# Only looks at the caches of the current ref (needs GH_TOKEN with "actions: write"). Does nothing unless the cache to
# keep exists, so that a failed save never leaves us without any.

set -euo pipefail

prefix="$1"
keep="$2"

caches="$(gh cache list --repo "${GITHUB_REPOSITORY}" --ref "${GITHUB_REF}" --key "${prefix}" --limit 100 \
  --json id,key --jq '.[] | "\(.id) \(.key)"')"

found=false
while read -r _ key; do
  [[ "${key}" == "${keep}" ]] && found=true
done <<< "${caches}"
if [[ "${found}" != true ]]; then
  echo "::warning::cache ${keep} was not saved, keeping the previous ones"
  exit 0
fi

while read -r id key; do
  if [[ "${key}" != "${keep}" ]]; then
    echo "deleting ${key}"
    gh cache delete "${id}" --repo "${GITHUB_REPOSITORY}" || true
  fi
done <<< "${caches}"
