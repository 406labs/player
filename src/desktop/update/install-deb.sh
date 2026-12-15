# Only update a system installation owned by this DEB. PolicyKit handles consent.
set -eu
test "$1" = /usr/bin
test "$(/usr/bin/sha256sum "$2" | /usr/bin/cut -c1-64)" = "$3"
test "$(/usr/bin/dpkg-deb -f "$2" Package)" = player
test "$(/usr/bin/dpkg-deb -f "$2" Architecture)" = "$(/usr/bin/dpkg --print-architecture)"
current=$(printf '%s' "$4" | sed 's/-/~/')
next=$(printf '%s' "$5" | sed 's/-/~/')
# The player package replaces the preview package, player-qt-preview, on its first update.
installed=
for package in player player-qt-preview; do
    state=$(/usr/bin/dpkg-query -W -f='${db:Status-Status} ${Version}' "$package" 2>/dev/null) || continue
    case "$state" in "installed "*) installed=${state#installed }; break ;; esac
done
test "$installed" = "$current"
test "$(/usr/bin/dpkg-deb -f "$2" Version)" = "$next"
/usr/bin/dpkg --compare-versions "$next" gt "$current"
/usr/bin/pkexec /usr/bin/dpkg --install "$2"
