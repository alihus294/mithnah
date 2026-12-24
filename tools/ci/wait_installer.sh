#!/usr/bin/env bash
# soak.yml, soak B: waits until the ci run of THIS commit has uploaded its installer (windows-build, early in the run), then downloads it to ./inst.
# It fails at once when that run ended without one, ended red, or is of another commit (rulings 165, 877); it waits no longer than leaves the job
# timeout room for all the soak hours. Env: GITHUB_REPOSITORY GITHUB_SHA SOAK_HOURS JOB_MINUTES, RUN_ID (empty = the ci run of this commit), POLL_S.
set -u
die() { echo "::error::$*"; exit 1; }
repo="$GITHUB_REPOSITORY" sha="$GITHUB_SHA" id="${RUN_ID:-}" poll="${POLL_S:-30}"
# 15 minutes are kept for the install, the download, the report and the upload
limit="$(awk -v j="$JOB_MINUTES" -v h="$SOAK_HOURS" 'BEGIN { printf "%d", (j - h * 60 - 15) * 60 }')"
[ "$limit" -ge 0 ] || die "a soak of $SOAK_HOURS h does not fit the job's $JOB_MINUTES minutes"
errors=0
SECONDS=0
while :; do
  if [ -z "$id" ]; then
    # a green run of this commit, else one still going; a red one only says there is nothing to wait for
    if runs="$(gh run list --repo "$repo" --workflow ci.yml --commit "$sha" --limit 20 --json databaseId,status,conclusion -q '.[] | [.databaseId, .status, .conclusion] | join("|")')"; then
      id="$(printf '%s\n' "$runs" | awk -F'|' '$3 == "success" { print $1; exit }')"
      [ -n "$id" ] || id="$(printf '%s\n' "$runs" | awk -F'|' 'NF == 3 && $2 != "completed" { print $1; exit }')"
      if [ -z "$id" ] && [ -n "$runs" ]; then die "no green or running ci.yml run for $sha, so there is no installer of this commit"; fi
      # a push that asks for the soak starts ci at the same moment: give the run a few minutes to appear
      if [ -z "$id" ] && [ "$SECONDS" -ge 300 ]; then die "no ci.yml run for $sha appeared"; fi
    else
      errors=$((errors + 1))
    fi
  fi
  if [ -n "$id" ]; then
    # the run is read BEFORE its artifacts: a run that says completed has uploaded everything it ever will
    if seen="$(gh run view "$id" --repo "$repo" --json headSha,status,conclusion,workflowName -q '[.headSha, .status, .conclusion, .workflowName] | join("|")')" \
       && have="$(gh api "repos/$repo/actions/runs/$id/artifacts?per_page=100" -q '[.artifacts[] | select(.name == "mithnah-installer" and (.expired | not))] | length')"; then
      errors=0
      IFS='|' read -r head status conclusion workflow <<< "$seen"
      [ "$head" = "$sha" ] && [ "$workflow" = ci ] && { [ -z "$conclusion" ] || [ "$conclusion" = success ]; } \
        || die "ci run $id is '$head $conclusion $workflow', not a green or running ci run of $sha: soak B installs only the installer of its own commit"
      [ "$have" -gt 0 ] && break
      [ "$status" != completed ] || die "ci run $id ended without the artifact mithnah-installer"
    else
      errors=$((errors + 1))
    fi
  fi
  [ "$errors" -lt 5 ] || die "GitHub could not be asked about the ci run ($errors times in a row)"
  [ "$SECONDS" -lt "$limit" ] || die "no installer after $((SECONDS / 60)) minutes; waiting longer would cut the $SOAK_HOURS h soak short"
  sleep "$poll"
done
[ "$status" = completed ] || echo "::warning::ci run $id has not finished; this soak counts only if that run ends green"
echo "installer from ci run $id (commit $sha)"
gh run download "$id" --repo "$repo" -n mithnah-installer -D inst || die "the installer of ci run $id could not be downloaded"
ls -l inst
# windows-build logs the same value: a re-run of the ci run may have made another installer of this commit
hash="$(cd inst && sha256sum -- * 2>/dev/null)"
echo "SHA-256: $hash"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
  { echo "### Soak B"; echo "installer of ci run $id, commit $sha"; echo "SHA-256: $hash"; } >> "$GITHUB_STEP_SUMMARY"
fi
