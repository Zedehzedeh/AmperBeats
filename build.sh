#!/bin/sh
# AmperBeats bauen: ./build.sh [--release X.Y] [--host] ...  (fm1-base in base/, die App in app/)
# Braucht die JieLi-Toolchain und die drei AC79-SDK-Dateien: JIELI_TOOLCHAIN und AC79_SDK (base/README.md).
set -eu
cd "$(dirname "$0")"
exec python3 base/tools/build.py app "$@"
