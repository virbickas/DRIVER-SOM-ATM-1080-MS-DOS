#!/bin/sh
# Build ATMDRV.EXE v1.4 (DJGPP, TSR modo protegido)
# Requer o toolchain DJGPP no PATH (i586-pc-msdosdjgpp-gcc).
set -e
cd "$(dirname "$0")/.."
i586-pc-msdosdjgpp-gcc -O2 -march=i586 -mtune=i586 -mno-sse -mno-sse2 \
  -mno-mmx -mno-3dnow -Wall -s -o ATMDRV.EXE src/atmdrv14.c src/atmac97.c
echo "ATMDRV.EXE gerado."
