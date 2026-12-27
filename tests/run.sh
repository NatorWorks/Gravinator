#!/bin/sh
# usage: tests/run.sh  - needs simavr (apt install libsimavr-dev arduino-core-avr) and a build with -DOE_SELFTEST=ON in bt/
cd "$(dirname "$0")/.." || exit 1
gcc -O2 tests/sim.c -o /tmp/sim -lsimavr -lelf || exit 1
HANG=${HANG:-00800613} timeout 500 /tmp/sim /tmp/ttyLaser /tmp/sim.log /usr/share/arduino/hardware/arduino/avr/bootloaders/optiboot/optiboot_atmega328.hex firmware/grbl_1.1h_laser.hex >/tmp/sim.out 2>&1 &
S=$!; sleep 1
QT_QPA_PLATFORM=offscreen timeout 490 bt/gravinator --selftest /tmp/ttyLaser
kill $S
