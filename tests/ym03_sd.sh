#!/bin/sh
# Exercise the patched driver with scripted controller responses on the host.
set -eu
fw=${1:-ext/rockbox}/firmware
driver=$fw/target/arm/atj2157/yotonym03/sdmmc-yotonym03.c
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# Use the actual protocol definitions, command handling and response decoding.
# Replace register I/O and the DMA transfer with the test controller.
sed -n '/^#define SD_IDLE/,$p' "$fw/export/sd.h" | sed '/^#endif/d' > "$tmp/protocol.h"
sed -n '/^#define SDMMC_RESP_NONE/,/^\/\* Possible bus voltages/p' "$fw/export/sdmmc_host.h" >> "$tmp/protocol.h"
sed -n '/^#define SD_CTL_TIMING/,/^#define SD_STATE_ERRMASK/p' "$fw/export/atj2157.h" >> "$tmp/protocol.h"
sed -n '/^static int sd_submit_command_raw/,/^static const struct sdmmc_controller_ops/{
    /^static const struct sdmmc_controller_ops/d
    p
}' "$driver" > "$tmp/driver.h"
cc -std=c11 -Wall -Wextra -Werror -I"$tmp" "$(dirname "$0")/ym03_sd.c" -o "$tmp/test"
"$tmp/test"
