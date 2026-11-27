#!/usr/bin/env bash
# LiteSuite's file reading and writing, and its editor buffer, on their own. In WSL:
#   bash tests/litesuite/test.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
make -s -f platform/Makefile > /dev/null
mkdir -p build-linux/litesuite-test
# with the compiler's checks for reading or writing out of bounds
gcc -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -DLKX_LINUX -I. -Iapps/litesuite -Ibuild \
    tests/litesuite/test.c apps/litesuite/doc.c apps/litesuite/buf.c kernel/text.c build/gen/uifont.c \
    -o build-linux/litesuite-test/test
build-linux/litesuite-test/test
