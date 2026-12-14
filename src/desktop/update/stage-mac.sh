# Run in the private staging directory beside the installed bundle.
set -eu
live=$1
archive=$2
case "${7:-Player Qt.app}" in
    "Player Qt.app") executable='Player Qt'; identifier=com.406labs.player.qt-prototype ;;
    Player.app) executable=Player; identifier=com.406labs.player ;;
    *) exit 1 ;;
esac
next="$PWD/$executable.app"
test -d "$live" && test ! -L "$live" || exit 1
test "$(/usr/bin/shasum -a 256 "$archive" | /usr/bin/cut -c1-64)" = "$3"
/usr/bin/ditto -x -k "$archive" "$PWD"
test -d "$next" && test ! -L "$next" || exit 1
check_bundle() {
    plist="$1/Contents/Info.plist"
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" = "$identifier"
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")" = "$executable"
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$plist")" = "$2"
}
check_bundle "$live" "$4"
check_bundle "$next" "$5"
minimum=$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$next/Contents/Info.plist")
/usr/bin/awk -v host="$(/usr/bin/sw_vers -productVersion)" -v need="$minimum" 'BEGIN {
    if (need !~ /^[0-9]+([.][0-9]+){0,2}$/) exit 1
    split(host, h, "[.]"); split(need, n, "[.]")
    for (i = 1; i <= 3; i++) {
        if (h[i]+0 > n[i]+0) exit 0
        if (h[i]+0 < n[i]+0) exit 1
    }
}'
arch=$6
case "$arch" in arm64|x86_64) ;; *) exit 1 ;; esac
/usr/bin/lipo "$next/Contents/MacOS/$executable" -verify_arch "$arch"
identity=$(/usr/bin/codesign -dv --verbose=4 "$live" 2>&1)
team=$(printf '%s\n' "$identity" | /usr/bin/sed -n 's/^TeamIdentifier=//p')
case "$team" in
    'not set') /usr/bin/codesign --verify --deep --strict "$next" ;;
    ''|*[!A-Z0-9]*) exit 1 ;;
    *) /usr/bin/codesign --verify --deep --strict -R "anchor apple generic and certificate leaf[subject.OU] = \"$team\"" "$next" ;;
esac
