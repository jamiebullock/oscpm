#!/usr/bin/env python3
# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

"""Writes the cases of corpus/matching.txt as a C++ header for a sketch.

corpus_header.py <corpus file> <header file>

The header defines kCorpus, an array of oscpm_corpus::Case, which the
including file declares first. Pattern and address bytes are written as
escapes with explicit lengths, so a null or a byte above 0x7F survives.
"""

import re
import sys

kCaseLine = re.compile(rb'^[ \t]*"([^"]*)"[ \t]*"([^"]*)"[ \t]*(.*?)[ \t]*$')
kExpectations = {
    b"match": "Match",
    b"nomatch": "NoMatch",
    b"malformed-pattern": "MalformedPattern",
    b"malformed-address": "MalformedAddress",
}


def literal(data):
    text = []
    for byte in data:
        if 0x20 <= byte < 0x7F and byte not in b'"\\?':
            text.append(chr(byte))
        else:
            text.append("\\%03o" % byte)
    return '"' + "".join(text) + '"'


def cases(path):
    with open(path, "rb") as corpus:
        for number, line in enumerate(corpus, start=1):
            line = line.rstrip(b"\r\n")
            stripped = line.lstrip(b" \t")
            if not stripped or stripped.startswith(b"#"):
                continue
            fields = kCaseLine.match(line)
            if not fields:
                raise SystemExit(f"corpus line {number} is not a case: {line!r}")
            words = fields.group(3).split()
            if not words or words[0] not in kExpectations:
                raise SystemExit(f"corpus line {number} has no expectation: {line!r}")
            error = words[1].decode("ascii") if len(words) > 1 else ""
            yield number, fields.group(1), fields.group(2), kExpectations[words[0]], error


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    rows = [
        f"    {{ {number}, {literal(pattern)}, {len(pattern)}, {literal(address)}, {len(address)}, "
        f"oscpm_corpus::Expectation::{expectation}, \"{error}\" }},"
        for number, pattern, address, expectation, error in cases(sys.argv[1])
    ]
    if not rows:
        raise SystemExit(f"{sys.argv[1]} contains no cases")
    with open(sys.argv[2], "w", encoding="ascii") as header:
        header.write("// Generated from corpus/matching.txt by tests/arduino/corpus_header.py.\n\n")
        header.write("#pragma once\n\n")
        header.write("constexpr oscpm_corpus::Case kCorpus[] = {\n")
        header.write("\n".join(rows))
        header.write("\n};\n")
    print(f"{len(rows)} cases written to {sys.argv[2]}")


if __name__ == "__main__":
    main()
