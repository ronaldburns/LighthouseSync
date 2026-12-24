#!/bin/sh
# In place of LHSync's update.sh, which lhsyncd runs when the PC asks for an update: LighthouseSync's releases, by its own
# installer, checked against their SHA256SUMS.
script=$HOME/.local/share/lighthousesync/install-frame.sh
[ -x "$script" ] || { echo "LighthouseSync's install-frame.sh isn't on this headset: run the one-line installer again" >&2; exit 1; }
exec "$script" --update
