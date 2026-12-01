#!/bin/bash
# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

# Compiles tests/arduino/oscpm_corpus for a board, flashes it and reads one
# full run of the corpus from its serial port. Exits 0 when every case
# passes. Linux only (stty -F).
#
#   run_on_board.sh <fqbn> <serial port>
#
# Needs arduino-cli with the board's core installed, python3, and read and
# write access to the port.

set -euo pipefail

readonly fqbn="$1"
readonly port="$2"
root="$(cd "$(dirname "$0")/../.." && pwd)"
readonly root
readonly baudRate=115200
readonly readSeconds=60

if [ ! -c "$port" ]; then
    echo "No serial device at $port: is the board connected?" >&2
    exit 1
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cp -R "$root/tests/arduino/oscpm_corpus" "$work/"
python3 "$root/tests/arduino/corpus_header.py" "$root/corpus/matching.txt" "$work/oscpm_corpus/corpus_cases.h"

arduino-cli compile --fqbn "$fqbn" --warnings all \
    --build-path "$work/build" \
    --build-property "compiler.cpp.extra_flags=-I$root/include" \
    "$work/oscpm_corpus"
arduino-cli upload --fqbn "$fqbn" --port "$port" --input-dir "$work/build" "$work/oscpm_corpus"

# The sketch repeats the corpus every few seconds, so a run that began before
# the port was opened is skipped and the next one is read whole.
stty -F "$port" "$baudRate" raw -echo -hupcl
timeout "$readSeconds" cat "$port" | tr -d '\r' | awk '
    /^oscpm corpus: begin$/ { reading = 1; next }
    reading { print }
    reading && / (pass|fail)$/ { exit }
' >"$work/run.log" || true

cat "$work/run.log"
if ! tail -n 1 "$work/run.log" | grep -Eq '^oscpm corpus: [0-9]+ of [0-9]+ pass$'; then
    echo "The corpus did not pass on the board, or no complete run was read within ${readSeconds} seconds" >&2
    exit 1
fi
