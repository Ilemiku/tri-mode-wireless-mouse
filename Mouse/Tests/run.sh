#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -f "$out/policy" "$out/layers"; rmdir "$out"' EXIT
set -- -std=c99 -Wall -Wextra -Werror -O2 -ICore/Inc
cc "$@" Tests/input_policy_test.c -o "$out/policy"
"$out/policy"
cc "$@" -IDirver/Drv_dev/Inc -IDirver/Drv_per/Inc -IUsb_Device/Inc \
    -include Tests/fake_regs.h -ffunction-sections -Wl,--gc-sections \
    Tests/layers_test.c Core/Src/board.c Core/Src/mouse.c Core/Src/transport.c \
    Dirver/Drv_dev/Src/key.c Dirver/Drv_dev/Src/esp32_link.c -o "$out/layers"
"$out/layers"
