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
# Word documents: reading and laying out the samples, then thousands of damaged copies
python3 tests/litesuite/make-docx.py build-linux/litesuite-test/docx
gcc -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
    -ffunction-sections -Wl,--gc-sections -DLKX_LINUX -Iplatform/include -I. \
    -Iapps/litesuite -Ibuild -Ibuild/gen \
    tests/litesuite/docx_test.c apps/litesuite/docx.c apps/litesuite/zip.c apps/litesuite/xml.c apps/litesuite/page.c apps/litesuite/dxedit.c \
    apps/litesuite/image.c kernel/gfx.c kernel/text.c kernel/inflate.c kernel/deflate.c build/gen/uifont.c build/gen/docfont.c \
    -o build-linux/litesuite-test/docx_test
build-linux/litesuite-test/docx_test build-linux/litesuite-test/docx
# Changing them: edit_test, then a second reader over what it saved
gcc -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
    -ffunction-sections -Wl,--gc-sections -DLKX_LINUX -Iplatform/include -I. \
    -Iapps/litesuite -Ibuild -Ibuild/gen \
    tests/litesuite/edit_test.c apps/litesuite/docx.c apps/litesuite/zip.c apps/litesuite/xml.c apps/litesuite/page.c \
    apps/litesuite/dxedit.c apps/litesuite/image.c kernel/gfx.c kernel/text.c kernel/inflate.c kernel/deflate.c \
    build/gen/uifont.c build/gen/docfont.c -o build-linux/litesuite-test/edit_test
rm -rf build-linux/litesuite-test/saved
mkdir -p build-linux/litesuite-test/saved
build-linux/litesuite-test/edit_test build-linux/litesuite-test/docx build-linux/litesuite-test/saved
python3 tests/litesuite/check-docx.py build-linux/litesuite-test/saved
