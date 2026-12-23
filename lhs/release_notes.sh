#!/bin/bash
# The release notes, as markdown on stdout. The Release workflow runs it; to see them beforehand, in a full clone:
#
#   VERSION=1.28.6 bash lhs/release_notes.sh
#
# They start with docs/releases/<version>.md, else the version's part of CHANGELOG.md, else only list the commits.
# The dashboard shows them up to "## In detail" (Plain in src/dashboard/ui.cpp; before 1.28.3 the first 1600 characters),
# and Magisk all of them, so the short version comes first.
set -euo pipefail
cd "$(dirname "$0")/.."

: "${VERSION:?}"
server=${GITHUB_SERVER_URL:-https://github.com}
repo=${GITHUB_REPOSITORY:-ronaldburns/LighthouseSync}
sha=${GITHUB_SHA:-$(git rev-parse HEAD)}
base=${VERSION%.*}
latest="$server/$repo/releases/latest/download"
blob="$server/$repo/blob/v$VERSION"
raw="https://raw.githubusercontent.com/$repo/v$VERSION"
previous=$(git tag -l 'v[0-9]*' --merged "$sha" --sort=-v:refname | grep -vx "v$VERSION" | head -n 1 || true)
page=docs/releases/$VERSION.md

if [ -f "$page" ]; then
  # Without its title, which the release has. A release page doesn't resolve links into the repository
  sed -E -e '1{/^# /d}' \
    -e "s#!\[([^]]*)\]\(\.\./([^)]+)\)#![\1]($raw/docs/\2)#g" \
    -e "s#\]\(\.\./\.\./([^)]+)\)#]($blob/\1)#g" \
    -e "s#\]\(\.\./([^)]+)\)#]($blob/docs/\1)#g" "$page" | sed '/./,$!d'
  echo
else
  new=$(awk -v v="$VERSION" '/^## /{ on = $2 == v; next } on' CHANGELOG.md)
  if [ -n "$new" ]; then
    printf "## What's new\n%s\n\n" "$new"
  fi
fi

cat <<END
## Install or update

**PC (SteamVR):** run this in PowerShell. When SteamVR is running, the new version loads the next time it starts. After that, the dashboard's Updates page offers new versions.

\`\`\`powershell
irm $latest/install.ps1 | iex
\`\`\`

**Steam Frame:** download [the installer app]($latest/LighthouseSync-frame-installer.flatpak) in desktop mode, open it with Discover, start it and press Install. Or run this in a terminal or over ssh, which downloads less. It restarts SteamVR on the headset. After that the headset downloads new versions in the background and installs them the next time it starts.

\`\`\`sh
curl -fsSL $latest/install-frame.sh | bash
\`\`\`

**Quest or Pico 4 (rooted, with Magisk):** install \`LighthouseSync-quest-module-$VERSION.zip\` or \`LighthouseSync-pico-module-$VERSION.zip\` from Magisk's Modules page. Magisk offers new versions after that. [Other headsets]($blob/docs/headsets.md)

## About this release

LighthouseSync $VERSION, built from [\`${sha::7}\`]($server/$repo/commit/$sha) on [QuestLHSync](https://github.com/CreoleVR/QuestLHSync) $base. LighthouseSync is a fork of QuestLHSync with its own dashboard, installers and updates, and CreoleVR doesn't support it. Earlier versions are in the [changelog]($blob/CHANGELOG.md).

**Checking the files:** \`SHA256SUMS\` has every file's SHA-256, and the installers and the dashboard check their downloads against it. Every file also has a build provenance attestation, which proves this repository's Release workflow built it: \`gh attestation verify <file> --repo $repo\`.
END

if [ "${SIGNED:-}" = true ]; then
  printf '\nThe driver and the dashboard are code signed.\n'
fi
if [ -n "$previous" ]; then
  # In a code block, so mentions and issue numbers in commit subjects (QuestLHSync's too) don't link or notify anyone
  printf '\n<details>\n<summary>Every commit since %s</summary>\n\n````\n' "$previous"
  git log --no-merges --format='%h %s' "$previous..$sha"
  printf '````\n\n</details>\n'
fi
