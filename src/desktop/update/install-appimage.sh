# Replace the AppImage Player runs from. The staging directory is beside it, so the rename
# is atomic. The running copy keeps its mounted file until it quits.
# Each check is its own command, because set -e ignores a failure before && or inside test.
set -eu
live=$1
next=$2
digest=$(sha256sum < "$next")
test "${digest%% *}" = "$3"
# Nothing is replaced unless the new version starts on this system.
chmod 755 "$next"
version=$("$next" --headless --version)
test "$version" = "PlayerQt $5"
# Only replace the file Player started from. It could have been moved or replaced since.
test -f "$live"
test ! -L "$live"
stamp=$(stat -c %s:%Y "$live")
test "$stamp" = "$7"
mv -fT "$next" "$live"
