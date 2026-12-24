#!/usr/bin/env bash
# Host unit tests (plain gcc + sanitizers). Extra args: real bitstreams to validate.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
gcc -Wall -Wextra -Werror -fsanitize=address,undefined -o "$out/test_core" \
    tests/test_core.c src/dfu_core.c src/slg47910.c src/store.c
"$out/test_core" "$@"
# old SPI-peripheral sequence, compile option kept for comparison
gcc -Wall -Wextra -Werror -DSLG_LEGACY_LOAD -fsanitize=address,undefined -o "$out/test_core_legacy" \
    tests/test_core.c src/dfu_core.c src/slg47910.c src/store.c
"$out/test_core_legacy"
rm -rf "$out"
