#!/bin/bash
# LighthouseSync for the Steam Frame: installs or updates LHSync's headset part (lhsyncd and the lhsync_frame driver) from
# the latest release, and keeps it up to date. Run it on the headset, in desktop mode's terminal or over ssh:
#
#   curl -fsSL https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install-frame.sh | bash
#
# Options (after "bash -s --" when piped): --no-auto-update, --version <tag>, --uninstall
#
# It downloads the release's Frame package, checks it against the release's SHA256SUMS and runs LHSync's own install.sh
# from it, which restarts SteamVR on the headset to load the driver. That goes to ~/.local/share/lhsync, in place of an
# LHSync that's there, and removes QuestLHSync.
#
# LighthouseSync's own things are in ~/.local/share/lighthousesync. One is its panel for the headset's SteamVR dashboard
# (lhs/panel): it runs with SteamVR, shows the headset's own status, updates and settings, and is under the dashboard's
# "Launch program" to open it. Up to version 1.28 they were in ~/.local/share/questlhsync, and move by themselves.
#
# Updates after that (unless --no-auto-update): a systemd user timer looks for a new release every 6 hours and
# downloads it, checked the same way, and a service installs it the next time the headset starts, before its SteamVR
# does, so nothing restarts while the headset is in use.
set -euo pipefail

REPO=${LHS_REPO:-@REPO@}   # the release workflow writes the repository it was built from
case $REPO in @*) REPO=ronaldburns/LighthouseSync ;; esac
DATA=$HOME/.local/share
PART=$DATA/lhsync        # LHSync's headset part, by its own install.sh
LHS=$DATA/lighthousesync # the panel, the version installed, an update waiting for the next start, the last check, this script
OLD=$DATA/questlhsync    # where 1.28 and older had all of it
UNITS=$HOME/.config/systemd/user
PANEL=$LHS/lighthousesync-panel
VRPATHREG=/opt/steamvr/bin/linuxarm64/vrpathreg
# desktop mode's terminal has XDG_RUNTIME_DIR=/run/user/<uid>/nested_plasma, where systemctl --user finds no systemd
export XDG_RUNTIME_DIR=/run/user/$(id -u)

TMP=""   # a download folder to remove on exit
trap 'rm -rf "$TMP"' EXIT

say() { printf '%s\n' "$*"; }
checked() { mkdir -p "$LHS" && printf '%s\n%s\n' "$(date +%s)" "$1" > "$LHS/checked"; }  # for the panel
fail() {
  printf 'LighthouseSync: %s\n' "$*" >&2
  [ "${mode:-}" = stage ] && checked "Couldn't check: $*"
  exit 1
}

latest_tag() {  # GitHub answers releases/latest with a redirect to releases/tag/<tag>
  local url
  url=$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/$REPO/releases/latest") || return 1
  case $url in */releases/tag/?*) printf '%s\n' "${url##*/}" ;; *) return 1 ;; esac
}

# get <tag> <file> <dir>: downloads one file of the release into dir and checks it against the release's SHA256SUMS
get() {
  local base="https://github.com/$REPO/releases/download/$1"
  [ -f "$3/SHA256SUMS" ] || curl -fsSL -o "$3/SHA256SUMS" "$base/SHA256SUMS" || fail "couldn't download $1's SHA256SUMS"
  curl -fsSL -o "$3/$2" "$base/$2" || fail "couldn't download $2 from $1"
  (cd "$3" && awk -v n="$2" '$2 == n || $2 == "*" n { print $1 "  " n }' SHA256SUMS | sha256sum -c --status 2>/dev/null) ||
    fail "$2 doesn't match the SHA-256 in $1's SHA256SUMS"
}

# fetch <tag> <dir>: the release's Frame package, checked and unpacked into dir: LHSync-frame and lighthousesync
fetch() {
  local name="LighthouseSync-frame-${1#v}.tar.gz"
  get "$1" "$name" "$2"
  tar -xzf "$2/$name" -C "$2"
  [ -f "$2/LHSync-frame/install.sh" ] || fail "$name has no LHSync-frame/install.sh"
}

installed() { cat "$LHS/version" 2>/dev/null || true; }

# What 1.28 and older left. Not while their updater is what runs this (--from): it isn't done with its folder yet
remove_old() { rm -rf "$OLD"; }

# the panel: before LHSync's install.sh, whose SteamVR restart then starts it (WantedBy=steamvr.service)
install_panel() {  # <unpacked dir>
  local src=$1/lighthousesync n
  [ -f "$src/lighthousesync-panel" ] || return 0
  mkdir -p "$LHS" "$UNITS" "$DATA/applications"
  install -m 755 "$src/lighthousesync-panel" "$PANEL.new" && mv -f "$PANEL.new" "$PANEL"  # a running one keeps its copy
  install -m 644 "$src/lighthousesync-panel.service" "$UNITS/lighthousesync-panel.service"
  sed "s|@BINARY@|$PANEL|" "$src/lighthousesync.desktop" > "$DATA/applications/lighthousesync.desktop"
  for n in 48 128 256; do  # Steam looks in hicolor/<size>/apps, and not for a 256-only icon
    install -Dm644 "$src/icons/lighthousesync-$n.png" "$DATA/icons/hicolor/${n}x${n}/apps/lighthousesync.png"
  done
  systemctl --user daemon-reload
  systemctl --user enable lighthousesync-panel.service >/dev/null 2>&1 || true
}

remove_panel() {
  local n
  systemctl --user disable --now lighthousesync-panel.service >/dev/null 2>&1 || true
  rm -f "$UNITS/lighthousesync-panel.service" "$DATA/applications/lighthousesync.desktop" "$PANEL"
  for n in 48 128 256; do rm -f "$DATA/icons/hicolor/${n}x${n}/apps/lighthousesync.png"; done
}

install_package() {  # <unpacked dir> <tag> [LHSync's install.sh's options]
  install_panel "$1"
  sh "$1/LHSync-frame/install.sh" "${@:3}"
  mkdir -p "$LHS"
  printf '%s\n' "$2" > "$LHS/version"
  if [ -f "$PANEL" ] && systemctl --user is-active --quiet steamvr.service; then
    systemctl --user start lighthousesync-panel.service >/dev/null 2>&1 || true
  fi
}

write_units() {
  mkdir -p "$UNITS"
  cat > "$UNITS/lighthousesync-update.service" <<EOF
[Unit]
Description=LighthouseSync: download a new release for the next start

[Service]
Type=oneshot
Environment=LHS_REPO=$REPO
ExecStart=%h/.local/share/lighthousesync/install-frame.sh --stage
EOF
  cat > "$UNITS/lighthousesync-update.timer" <<'EOF'
[Unit]
Description=LighthouseSync: look for a new release every 6 hours

[Timer]
OnBootSec=5min
OnUnitActiveSec=6h
RandomizedDelaySec=10min

[Install]
WantedBy=timers.target
EOF
  # before the headset's SteamVR loads the driver, so LHSync's install.sh has nothing to restart
  cat > "$UNITS/lighthousesync-apply.service" <<'EOF'
[Unit]
Description=LighthouseSync: install a downloaded release before SteamVR starts
ConditionPathExists=%h/.local/share/lighthousesync/staged/LHSync-frame/install.sh
Before=steamvr.service

[Service]
Type=oneshot
ExecStart=%h/.local/share/lighthousesync/install-frame.sh --apply

[Install]
WantedBy=default.target
EOF
}

remove_units() {
  systemctl --user disable --now lighthousesync-update.timer lighthousesync-apply.service >/dev/null 2>&1 || true
  rm -f "$UNITS"/lighthousesync-update.service "$UNITS"/lighthousesync-update.timer "$UNITS"/lighthousesync-apply.service
  systemctl --user daemon-reload
}

do_install() {
  local tag=$1 auto=$2
  [ -x "$VRPATHREG" ] || fail "SteamVR not found in /opt/steamvr: run this on a Steam Frame"
  [ -n "$tag" ] || tag=$(latest_tag) || fail "couldn't find $REPO's latest release"
  TMP=$(mktemp -d)
  say "Downloading LighthouseSync $tag for the Steam Frame from $REPO"
  fetch "$tag" "$TMP"
  say "SHA-256 matches"
  install_package "$TMP" "$tag"
  rm -rf "$LHS/staged"
  get "$tag" install-frame.sh "$TMP"
  install -m 755 "$TMP/install-frame.sh" "$LHS/install-frame.sh"
  set_updates "$auto"
  remove_old
  if [ "$auto" = 1 ]; then
    say "Automatic updates are on: new releases download in the background and install when the headset restarts."
  else
    say "Automatic updates are off. Run this again to update, or turn them on in LighthouseSync's page on the headset."
  fi
  say "LighthouseSync $tag is installed on the headset."
}

set_updates() {  # 1: on, 0: off. The units stay either way, for the panel's Check now
  write_units
  systemctl --user daemon-reload
  if [ "$1" = 1 ]; then
    systemctl --user enable --now lighthousesync-update.timer >/dev/null
    systemctl --user enable lighthousesync-apply.service >/dev/null 2>&1
  else
    systemctl --user disable --now lighthousesync-update.timer >/dev/null 2>&1 || true
    systemctl --user disable lighthousesync-apply.service >/dev/null 2>&1 || true
  fi
}

# The updater of 1.28 and older runs this, through the QuestLHSync-frame/install.sh it finds in the package. It has its
# folder and this package in it, and goes on there after this: the next check from here removes that
do_from() {  # <unpacked dir>
  local tag auto=0
  tag=$(cat "$1/lighthousesync/version")
  if [ -e "$UNITS/timers.target.wants/lighthousesync-update.timer" ]; then auto=1; fi
  install_package "$1" "$tag"
  install -m 755 "$1/lighthousesync/install-frame.sh" "$LHS/install-frame.sh"
  set_updates "$auto"
}

# timer: download a newer release into $LHS/staged for the next start
do_stage() {
  local tag
  if [ -f "$LHS/version" ]; then remove_old; fi
  tag=$(latest_tag) || fail "couldn't find $REPO's latest release"
  [ "$tag" = "$(installed)" ] && { say "$tag is installed"; checked "$tag is the latest release"; return; }
  [ "$tag" = "$(cat "$LHS/staged/version" 2>/dev/null || true)" ] && {
    say "$tag is waiting for the next start"
    checked "$tag is downloaded"
    return
  }
  TMP=$(mktemp -d "$LHS/staging.XXXXXX")
  fetch "$tag" "$TMP"
  get "$tag" install-frame.sh "$TMP"
  printf '%s\n' "$tag" > "$TMP/version"
  rm -rf "$LHS/staged"
  mv "$TMP" "$LHS/staged"
  TMP=""
  say "Downloaded $tag: it installs when the headset restarts"
  checked "Downloaded $tag"
}

# at login, before SteamVR: install what do_stage downloaded
do_apply() {
  local staged=$LHS/staged tag
  [ -f "$staged/LHSync-frame/install.sh" ] || return 0
  tag=$(cat "$staged/version")
  install_package "$staged" "$tag" "$@"
  install -m 755 "$staged/install-frame.sh" "$LHS/install-frame.sh"  # the updater from the same release
  rm -rf "$staged"
  say "Installed $tag"
}

# The PC asks for an update (the package's update.sh, in lhsyncd's own service, which installing stops): in a unit of its
# own, like the panel's Install. SteamVR on the headset isn't restarted, as it's in use
do_update() {
  do_stage
  [ -f "$LHS/staged/version" ] || return 0
  systemd-run --user --collect --quiet --unit=lighthousesync-install "$LHS/install-frame.sh" --apply --keep-steamvr ||
    fail "couldn't start the installation"
  say "installing $(cat "$LHS/staged/version" 2>/dev/null || true)"
}

do_uninstall() {
  remove_panel
  remove_units
  if [ -f "$PART/uninstall.sh" ]; then sh "$PART/uninstall.sh"; fi
  if [ -f "$UNITS/questlhsync.service" ]; then  # 1.28 and older, or QuestLHSync
    systemctl --user disable --now questlhsync.service 2>/dev/null || true
    rm -f "$UNITS/questlhsync.service"
    systemctl --user daemon-reload
    "$VRPATHREG" removedriver "$OLD/questlhsync_frame" >/dev/null 2>&1 || true
  fi
  rm -rf "$LHS" "$OLD"
  say "LighthouseSync removed from the headset (restart SteamVR on the headset to unload its driver)."
}

mode=install tag="" auto=1 from="" keep=()
while [ $# -gt 0 ]; do
  case $1 in
    --no-auto-update) auto=0 ;;
    --version) tag=${2:?--version needs a tag}; shift ;;
    --uninstall) mode=uninstall ;;
    --stage) mode=stage ;;
    --apply) mode=apply ;;
    --update) mode=update ;;
    --keep-steamvr) keep=(--keep-steamvr) ;;
    --from) mode=from from=${2:?--from needs a folder}; shift ;;
    *) fail "unknown option $1" ;;
  esac
  shift
done
case $mode in
  install) do_install "$tag" "$auto" ;;
  stage) do_stage ;;
  apply) do_apply "${keep[@]}" ;;
  update) do_update ;;
  from) do_from "$from" ;;
  uninstall) do_uninstall ;;
esac
