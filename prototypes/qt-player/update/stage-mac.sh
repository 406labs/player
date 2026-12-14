# Run in the private staging directory beside the installed bundle.
set -eu
live=$1
archive=$2
next="$PWD/Player Qt.app"
test -d "$live" && test ! -L "$live" || exit 1
test "$(/usr/bin/shasum -a 256 "$archive" | /usr/bin/cut -c1-64)" = "$3"
/usr/bin/ditto -x -k "$archive" "$PWD"
test -d "$next" && test ! -L "$next" || exit 1
check_bundle() {
    plist="$1/Contents/Info.plist"
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" = com.406labs.player.qt-prototype
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")" = 'Player Qt'
    test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$plist")" = "$2"
}
check_bundle "$live" "$4"
check_bundle "$next" "$5"
arch=$6
case "$arch" in arm64|x86_64) ;; *) exit 1 ;; esac
/usr/bin/lipo "$next/Contents/MacOS/Player Qt" -verify_arch "$arch"
identity=$(/usr/bin/codesign -dv --verbose=4 "$live" 2>&1)
team=$(printf '%s\n' "$identity" | /usr/bin/sed -n 's/^TeamIdentifier=//p')
case "$team" in
    'not set') /usr/bin/codesign --verify --deep --strict "$next" ;;
    ''|*[!A-Z0-9]*) exit 1 ;;
    *) /usr/bin/codesign --verify --deep --strict -R "anchor apple generic and certificate leaf[subject.OU] = \"$team\"" "$next" ;;
esac
