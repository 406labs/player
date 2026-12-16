# Replace the AppImage Player runs from. The staging directory is beside it, so the rename
# is atomic. The running copy keeps its mounted file until it quits.
set -eu
live=$1
next=$2
test -f "$live" && test ! -L "$live"
test "$(sha256sum "$next" | cut -c1-64)" = "$3"
# Nothing is replaced unless the new version starts on this system.
chmod 755 "$next"
test "$("$next" --headless --version)" = "PlayerQt $5"
mv -f "$next" "$live"
