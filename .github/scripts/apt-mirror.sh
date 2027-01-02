#!/usr/bin/env bash
# Ubuntu mirrors of a CI runner (used by .github/actions/setup-apt).
#
#   apt-mirror.sh rank         Measures the mirrors and writes those that answer, fastest first, to
#                              $EMBOITE_APT_RANKING (empty when none answers).
#   apt-mirror.sh current      Prints the mirror the runner uses now.
#   apt-mirror.sh use MIRROR   Makes apt download from MIRROR.
#   apt-mirror.sh install PKG  apt-get install with a time limit: when the mirror stalls, the next mirror
#                              of the ranking is tried (the speed test reads a small index file, and a
#                              mirror can serve it fast while its packages hang: EC2, 2026-12-08).
set -euo pipefail

ranking=${EMBOITE_APT_RANKING:-${RUNNER_TEMP:-/tmp}/emb-apt-mirrors}
mirrors=/etc/apt/apt-mirrors.txt
sources=$(ls /etc/apt/sources.list /etc/apt/sources.list.d/*.list /etc/apt/sources.list.d/*.sources 2>/dev/null || true)

# Mirrors the runner uses now: its mirror list, or its sources when it has none.
runner_mirrors() {
  if [ -f "$mirrors" ]; then
    awk '{print $1}' "$mirrors" | grep -v security
  else
    # Whole URLs ending in /ubuntu only: not packages.microsoft.com/ubuntu/24.04/prod and the like.
    grep -hoE 'https?://[^[:space:]]+' $sources /dev/null 2>/dev/null \
      | grep -E '/ubuntu/?$' | grep -v -e security -e ppa.launchpad | sort -u
  fi || true # none found: an empty list
}

rank() {
  local candidates probe mirror speed
  candidates=$(printf '%s\n' $(runner_mirrors) http://archive.ubuntu.com/ubuntu/ http://azure.archive.ubuntu.com/ubuntu/ \
    | sed 's#/*$#/#' | awk '!seen[$0]++')
  # Download speed of each mirror on a file of about 1 MB (0 when it does not answer in time).
  probe=dists/noble/main/binary-amd64/Packages.xz
  for mirror in $candidates; do
    speed=$(curl -fsS -o /dev/null --max-time 15 -w '%{speed_download}' "$mirror$probe" 2>/dev/null) || speed=0
    speed=${speed%.*}
    echo "$mirror: $((speed / 1024)) kB/s" >&2
    if [ "$speed" -gt 0 ]; then printf '%s %s\n' "$speed" "$mirror"; fi
  done | sort -rn -k1,1 -s | awk '{print $2}' > "$ranking"
}

current() {
  runner_mirrors | sed 's#/*$#/#' | head -n 1
}

use() {
  local best=$1 mirror
  if [ -f "$mirrors" ]; then
    printf '%s\tpriority:1\nhttp://security.ubuntu.com/ubuntu/\tpriority:2\n' "$best" | sudo tee "$mirrors" >/dev/null
  else
    # Runner images without the mirror list name their mirror in the sources directly.
    for mirror in $(runner_mirrors); do
      sudo sed -i "s#${mirror%/}#${best%/}#g" $sources 2>/dev/null || true
    done
  fi
}

install() {
  # About 85 MB for the build job: 2 minutes on a good mirror. Two tries fit in the step's 25 minutes.
  local limit=${EMBOITE_APT_LIMIT:-540} next
  if timeout "$limit" sudo apt-get install -y "$@"; then
    return 0
  fi
  # The fastest mirror after the one that stalled.
  next=$(grep -vxF "$(current)" "$ranking" 2>/dev/null | head -n 1 || true)
  if [ -z "$next" ]; then
    echo "::error::apt-get install did not finish in ${limit}s and no other mirror is known." >&2
    return 1
  fi
  echo "::warning::apt-get install did not finish in ${limit}s: trying again from $next." >&2
  use "$next"
  sudo dpkg --configure -a # in case the first try was stopped while installing
  sudo apt-get update
  timeout "$limit" sudo apt-get install -y "$@"
}

command=${1:-}
shift || true
case "$command" in
  rank) rank ;;
  current) current ;;
  use) use "$@" ;;
  install) install "$@" ;;
  *) echo "usage: $0 rank | current | use MIRROR | install PACKAGE..." >&2; exit 2 ;;
esac
