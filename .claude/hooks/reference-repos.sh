#!/usr/bin/env bash
# SessionStart hook: updates the two reference repositories (scratch-blocks and
# tools-react-components) and, when one changed, tells Claude the commit range so that it
# checks whether Scratch2Arduino is affected (see the "reference-repos" memory). Silent
# when nothing changed; never fails the session (offline, local changes...).
# This folder is .claude/hooks of the repository (or of the workspace folder that holds it): the
# reference repositories sit next to the repository, or in the workspace folder itself.
root="$(cd "$(dirname "$0")/../.." && pwd)"
report=""
for repo in scratch-blocks tools-react-components; do
  dir=""
  for candidate in "$root/../$repo" "$root/$repo"; do
    [ -d "$candidate/.git" ] && dir="$candidate" && break
  done
  [ -n "$dir" ] || continue
  before="$(git -C "$dir" rev-parse --short HEAD 2>/dev/null)" || continue
  git -C "$dir" pull --ff-only --quiet >/dev/null 2>&1
  after="$(git -C "$dir" rev-parse --short HEAD 2>/dev/null)"
  if [ -n "$after" ] && [ "$before" != "$after" ]; then
    count="$(git -C "$dir" rev-list --count "$before..$after" 2>/dev/null)"
    report="${report}${repo}: ${before}..${after} (${count} new commits). "
  fi
done
[ -z "$report" ] && exit 0
context="Reference repositories updated at session start: ${report}Following the user's rule (memory reference-repos): compare these changes with what Scratch2Arduino uses; if they matter (only a fix or a minor update can), put the update on its own branch and open a PR to dev with a cumulative description of the changes (React design + blocks), and wait for the user's go before merging."
printf '{"hookSpecificOutput":{"hookEventName":"SessionStart","additionalContext":%s}}\n' "$(printf '%s' "$context" | python3 -c 'import json,sys; print(json.dumps(sys.stdin.read()))')"
