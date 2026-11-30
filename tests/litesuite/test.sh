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
# Spreadsheets: sheet_test, then a second reader over what it saved
python3 tests/litesuite/make-xlsx.py build-linux/litesuite-test/xlsx
gcc -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all \
    -ffunction-sections -Wl,--gc-sections -DLKX_LINUX -Iplatform/include -I. -Iapps/litesuite -Ibuild -Ibuild/gen \
    tests/litesuite/sheet_test.c apps/litesuite/xlsx.c apps/litesuite/formula.c apps/litesuite/xlfmt.c \
    apps/litesuite/sheetui.c apps/litesuite/zip.c apps/litesuite/xml.c kernel/text.c kernel/gfx.c kernel/theme.c \
    kernel/inflate.c kernel/deflate.c build/gen/uifont.c -lm -o build-linux/litesuite-test/sheet_test
rm -rf build-linux/litesuite-test/saved-xlsx
mkdir -p build-linux/litesuite-test/saved-xlsx
build-linux/litesuite-test/sheet_test build-linux/litesuite-test/xlsx build-linux/litesuite-test/saved-xlsx
python3 tests/litesuite/check-xlsx.py build-linux/litesuite-test/saved-xlsx

# PDF reading, with a stand-in for MuPDF's tool
gcc -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -D_GNU_SOURCE -Iapps/litesuite \
    tests/litesuite/pdf_test.c apps/litesuite/pdf.c -o build-linux/litesuite-test/pdf_test
install -m 755 tests/litesuite/fake-mutool.py build-linux/litesuite-test/fake-mutool.py
sed -i 's/\r$//' build-linux/litesuite-test/fake-mutool.py
LKX_PDF_TOOL=$PWD/build-linux/litesuite-test/fake-mutool.py build-linux/litesuite-test/pdf_test
