#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -e
cd "$(dirname "$0")"
gcc ${HOSTCFLAGS:-} -O2 -Wall -Impp/inc isp-mpp.c -Lout/mpp -Wl,-rpath,'$ORIGIN/out/mpp' -lrockchip_mpp ${HOSTLDFLAGS:-} -o isp-mpp
