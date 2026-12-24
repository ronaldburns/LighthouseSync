#!/bin/sh
# What the updater of LighthouseSync 1.28 and older runs from this package. It hands over to this version's installer.
here=$(cd "$(dirname "$0")/.." && pwd)
exec bash "$here/lighthousesync/install-frame.sh" --from "$here"
