set -eu
pid=$1
live=$2
stage=$3
bundle=${5:-Player Qt.app}
case "$bundle" in Player.app|"Player Qt.app") ;; *) exit 1 ;; esac
while kill -0 "$pid" 2>/dev/null; do
    test -d "$stage" || exit 1
    /bin/sleep 0.2
done
test "$(/usr/bin/stat -f %i "$live")" = "$4" || exit 1
if /usr/bin/open -n "$live"; then
    /bin/rm -rf "$stage"
elif /bin/mv "$live" "$stage/failed.app" && /bin/mv "$stage/$bundle" "$live"; then
    /usr/bin/open -n "$live"
fi
