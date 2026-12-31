#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# TAPES's tests, no hardware: the app on the host, the update path. After ./build.sh --release X.Y:
#   sh tests/run_tests.sh build/tapes-X.Y.fwsc OLD.fwsc      (OLD: any other FM-1 package, e.g. AURORA's)
set -e
N="$(realpath "$1")"; O="$(realpath "$2")"
cd "$(dirname "$0")/.."
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
mkdir -p build/host
sh tests/run_host.sh
${CC:-cc} -w -DDINGHY_HOST -Ifirmware/hal -Ifirmware/src -Ifirmware/gen -o build/host/arp_test tests/arp_test.c && build/host/arp_test
${CC:-cc} -w -DDINGHY_HOST -Ifirmware/hal -Ifirmware/src -Ifirmware/gen -o build/host/transpose_test tests/transpose_test.c && build/host/transpose_test
${CC:-cc} -w -DDINGHY_HOST -Ifirmware/hal -Ifirmware/src -Ifirmware/gen -o build/host/transpose_test tests/transpose_test.c && build/host/transpose_test
CC="${CC:-cc} -O1 -w"
$CC -o build/host/ota_test tests/ota_test.c && build/host/ota_test "$N" | tail -1
$CC -o build/host/ldr_screen_test tests/ldr_screen_test.c && build/host/ldr_screen_test build/host | tail -1
$CC -o build/host/ldr_test tests/ldr_test.c && build/host/ldr_test "$O" "$N" | tail -1
