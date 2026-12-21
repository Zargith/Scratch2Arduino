#!/usr/bin/env bash
# SessionStart hook: installs the skills versioned in .claude/skills of the repository (ponytail,
# graphify) in ~/.claude/skills when they are missing, so that they work on every machine and
# from the workspace folder above the repository, whatever folder Claude Code starts in.
# Never overwrites an existing skill (graphify updates its own copy); to update one, delete it.
# Never fails the session.
root="$(cd "$(dirname "$0")/../.." && pwd)"
src=""
for candidate in "$root/.claude/skills" "$root/Scratch2Arduino/.claude/skills"; do
  [ -d "$candidate" ] && src="$candidate" && break
done
[ -n "$src" ] || exit 0
dest="${HOME}/.claude/skills"
mkdir -p "$dest" || exit 0
for skill in "$src"/*/; do
  [ -d "$skill" ] || continue
  name="$(basename "$skill")"
  { [ -e "$dest/$name" ] || [ -L "$dest/$name" ]; } && continue
  # copy aside then move, so that an interrupted copy never leaves a half skill that is skipped later
  tmp="$(mktemp -d "$dest/.sync.XXXXXX")" || continue
  cp -R "$skill" "$tmp/$name" 2>/dev/null && mv "$tmp/$name" "$dest/$name" 2>/dev/null
  rm -rf "$tmp"
done
exit 0
