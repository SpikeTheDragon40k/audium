#!/usr/bin/env bash
# Extracts the translatable strings into po/audium.pot and merges them into
# every existing translation (po/<language>/audium.po).
#
# Usage: scripts/update-translations.sh
# Start a new language with: msginit -i po/audium.pot -o po/<language>/audium.po -l <language>
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
pot=po/audium.pot
mkdir -p po

# KDE's i18n functions, for C++ and QML.
keywords=(--keyword=i18n:1 --keyword=i18nc:1c,2 --keyword=i18np:1,2 --keyword=i18ncp:1c,2,3
          --keyword=ki18n:1 --keyword=ki18nc:1c,2 --keyword=ki18np:1,2 --keyword=ki18ncp:1c,2,3)
common=(--from-code=UTF-8 --add-comments=i18n --package-name=audium --msgid-bugs-address=https://github.com/SpikeTheDragon40k/audium/issues
        --sort-by-file --no-wrap)

find app/src -name '*.cpp' -o -name '*.h' | sort > "$root/po/.files-cpp"
find app/qml -name '*.qml' -o -name '*.js' | sort > "$root/po/.files-qml"
trap 'rm -f "$root/po/.files-cpp" "$root/po/.files-qml"' EXIT

xgettext --language=C++ --c++ "${keywords[@]}" "${common[@]}" --files-from=po/.files-cpp -o "$pot"
xgettext --language=JavaScript "${keywords[@]}" "${common[@]}" --files-from=po/.files-qml -j -o "$pot"

for po in po/*/audium.po; do
    [[ -e "$po" ]] || continue
    msgmerge --quiet --update --backup=none --no-wrap "$po" "$pot"
done
echo "$(grep -c '^msgid "' "$pot") strings in $pot"
