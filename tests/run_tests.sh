#!/bin/sh
# Alle Pruefungen im Host-Simulator: app/tests/*.txt (Tasten, MIDI, Klang, Speichern). Ein FAIL bricht ab.
set -eu
cd "$(dirname "$0")/.."
python3 base/tools/build.py app --host
out=app/build/host/tests
mkdir -p "$out"
# (einige Tests legen ein Speicherabbild in einen festen Ordner und laden es nach einem Neustart wieder)
for d in $(grep -ho "flash_dump [^ ]*" app/tests/*.txt | sed "s/flash_dump //" | xargs -n1 dirname | sort -u); do mkdir -p "$d"; done
fail=0
for t in app/tests/*.txt; do
    if app/build/host/amperbeats_host "$t" "$out" | grep -q FAIL; then
        echo "FAIL $t"
        app/build/host/amperbeats_host "$t" "$out" | grep FAIL
        fail=1
    else
        echo "ok   $t"
    fi
done
exit $fail
