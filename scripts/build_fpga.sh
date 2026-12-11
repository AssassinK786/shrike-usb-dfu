#!/usr/bin/env bash
# Builds the test designs with the open flow (yosys + nextpnr-himbaechel slg47910)
# into fpga/build/<name>/bitstream_spi.bin. Needs ~/ext/forgefpga-flow built natively
# (install-native.sh) and yosys >= 0.70 on PATH. Waits for other heavy jobs.
set -euo pipefail
cd "$(dirname "$0")/../fpga"
FLOW=${FLOW:-$HOME/ext/forgefpga-flow}
count() { ps -eo comm= | grep -cxE 'ngspice|quartus_map|quartus_fit|quartus_asm|quartus_sta|quartus_sh|openroad|vivado|nextpnr-xilinx|nextpnr-himbaechel|ld-linux-x86-64|klayout' || true; }
for d in ${DESIGNS:-blink uart_echo}; do
    while [ "$(count)" -ge 2 ]; do sleep 20; done
    ENGINE=native nice -n 19 "$FLOW/flow.sh" "$d" "$d.pins" "build/$d" "$d.v"
done
