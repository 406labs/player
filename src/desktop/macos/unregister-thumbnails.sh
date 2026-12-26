#!/bin/sh
# Running a Mac bundle adds its Quick Look extension to System Settings, where it stays
# even after the build is deleted. Take one test copy off that list again. The copy
# may be gone already. Apps in the Applications folders are left alone.
app=${1:?usage: unregister-thumbnails.sh path/to/Player\ Dev.app}
lsregister=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
[ -x /usr/bin/pluginkit ] && [ -x "$lsregister" ] || exit 0
# Both lists hold resolved paths, such as /private/var for /var.
folder=$(cd "$(dirname "$app")" 2>/dev/null && pwd -P) && app="$folder/$(basename "$app")"
case "$app" in /*) ;; *) echo "Provide the full path of a deleted build: $app" >&2; exit 2 ;; esac
folder=$app
while [ "$folder" != / ]; do
    folder=$(dirname "$folder")
    if [ "$folder" -ef /Applications ] || [ "$folder" -ef "$HOME/Applications" ]; then exit 0; fi
done
extension="$app/Contents/PlugIns/PlayerThumbnails.appex"
# Now and then one pass leaves an entry behind.
for pass in 1 2 3; do
    /usr/bin/pluginkit -r "$extension" >/dev/null 2>&1
    "$lsregister" -u "$app" >/dev/null 2>&1
    if ! { /usr/bin/pluginkit -mADvvv; "$lsregister" -dump; } 2>/dev/null | grep -Fq "$extension"; then exit 0; fi
    sleep 1
done
echo "warning: $extension is still registered" >&2
