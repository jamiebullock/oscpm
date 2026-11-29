#!/usr/bin/env python3
# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

"""Runs the oscpm benchmarks and compares two revisions.

instructions  instructions per iteration under Cachegrind, base against head;
              exits 1 when a benchmark regresses past the threshold and above
              the ceiling bench/accepted.json gives it, taking the lowest
              count of each side over several heap positions once the first
              measurement is past it
time          wall-clock, base against head, in interleaved rounds
"""

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
from pathlib import Path

kRoot = Path(__file__).resolve().parent.parent
kAcceptedPath = kRoot / "bench" / "accepted.json"
kAcceptedName = kAcceptedPath.relative_to(kRoot).as_posix()
kRegressionRatio = 1.02
kRegressionFloor = 4
kProbeNoiseBudget = 100000
kMaxIterations = 500
kHeapPaddings = (16, 48, 112, 240, 496, 1008, 2032, 4080)
kRegexSpecials = set(".^$|()[]{}*+?\\")
kNanosecondsPerUnit = {"ns": 1.0, "us": 1e3, "ms": 1e6, "s": 1e9}
# Cachegrind counts rep stosb once for each byte it writes, and glibc's memset on x86-64 uses rep stosb
# for a range of sizes. This threshold keeps memset on its vector loop at every size, so that its count
# follows the number of bytes it zeroes.
kRepStosbTunable = "glibc.cpu.x86_rep_stosb_threshold"
kRepStosbThreshold = 1 << 40


def run(command, **kwargs):
    return subprocess.run(command, check=True, text=True, **kwargs)


def anchored(name):
    return "^" + "".join("\\" + c if c in kRegexSpecials else c for c in name) + "$"


def git(*arguments):
    return run(["git", "-C", str(kRoot), *arguments], capture_output=True).stdout.strip()


def configureAndBuild(sourceDir, buildDir, workDir, includeDir=None):
    # A base revision may predate BUILD_TESTING and read OSCPM_BUILD_TESTS instead.
    command = [
        "cmake", "--preset", "bench", "-B", str(buildDir),
        "-DBUILD_TESTING=OFF", "-DOSCPM_BUILD_TESTS=OFF", "-DOSCPM_BUILD_EXAMPLES=OFF", "-DOSCPM_CHECK_FORMAT=OFF",
        f"-DFETCHCONTENT_BASE_DIR={workDir / '_deps'}",
    ]
    if includeDir is not None:
        command.append(f"-DOSCPM_BENCH_INCLUDE_DIR={includeDir}")
    try:
        run(command, cwd=sourceDir, capture_output=True)
        run(["cmake", "--build", str(buildDir), "--target", "oscpm_bench"], capture_output=True)
    except subprocess.CalledProcessError as error:
        print(error.stdout, error.stderr, sep="\n", file=sys.stderr)
        return None
    return buildDir / "bench" / "oscpm_bench"


def checkOutBase(revision, workDir):
    baseSource = workDir / "base-src"
    shutil.rmtree(baseSource, ignore_errors=True)
    baseSource.mkdir(parents=True)
    archive = subprocess.run(["git", "-C", str(kRoot), "archive", revision], check=True, capture_output=True).stdout
    subprocess.run(["tar", "-x", "-m", "-C", str(baseSource)], input=archive, check=True)
    return baseSource


def buildBase(revision, workDir):
    baseSource = checkOutBase(revision, workDir)
    print(f"building head's benchmarks against {revision}'s headers", file=sys.stderr)
    binary = configureAndBuild(kRoot, workDir / "base", workDir, baseSource / "include")
    if binary is not None:
        return binary, None
    if not (baseSource / "bench" / "CMakeLists.txt").exists():
        return None, f"{revision} has no benchmarks and head's do not build against its headers; head alone."
    print(f"building {revision}'s own benchmarks", file=sys.stderr)
    shutil.rmtree(workDir / "base", ignore_errors=True)
    binary = configureAndBuild(baseSource, workDir / "base", workDir)
    if binary is None:
        sys.exit(f"{revision}'s benchmarks do not build")
    return binary, (f"Head's benchmarks do not build against {revision}'s headers, so the base column is "
                    f"{revision}'s own benchmarks: a benchmark whose workload this change edits compares "
                    f"different work.")


def benchmarkNames(binary, pattern):
    listed = run([str(binary), "--benchmark_list_tests"], capture_output=True).stdout.split()
    return [name for name in listed if pattern is None or re.search(pattern, name)]


def iterationsFor(estimate):
    return max(1, min(kMaxIterations, -(-kProbeNoiseBudget // max(1, int(estimate)))))


def filterFor(name, heapPadding):
    # The benchmark library copies the filter to the heap before a benchmark allocates, so an alternative
    # that matches no benchmark moves everything the benchmark allocates by about its length.
    return anchored(name) + (f"|^{'-' * heapPadding}$" if heapPadding else "")


def cachegrindEnvironment():
    inherited = [entry for entry in os.environ.get("GLIBC_TUNABLES", "").split(":")
                 if entry and not entry.startswith(kRepStosbTunable + "=")]
    return {**os.environ, "GLIBC_TUNABLES": ":".join([*inherited, f"{kRepStosbTunable}={kRepStosbThreshold}"])}


def instructionsAt(binary, name, iterations, heapPadding):
    completed = run([
        "valgrind", "--tool=cachegrind", "--cache-sim=no", "--cachegrind-out-file=/dev/null",
        str(binary), f"--benchmark_filter={filterFor(name, heapPadding)}", f"--benchmark_min_time={iterations}x",
    ], capture_output=True, env=cachegrindEnvironment())
    found = re.search(r"I\s+refs:\s+([\d,]+)", completed.stderr)
    if found is None:
        raise RuntimeError(f"no instruction count for {name}:\n{completed.stderr}")
    return int(found.group(1).replace(",", ""))


def instructionsPerIteration(binary, name, iterations, heapPadding=0):
    return (instructionsAt(binary, name, 2 * iterations, heapPadding)
            - instructionsAt(binary, name, iterations, heapPadding)) / iterations


def probedIterations(binary, name):
    return iterationsFor(instructionsPerIteration(binary, name, 1))


def inParallel(function, names, jobs):
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        return dict(zip(names, pool.map(function, names)))


def countInstructions(binary, iterations, jobs):
    return inParallel(lambda name: instructionsPerIteration(binary, name, iterations[name]), list(iterations), jobs)


def isRegression(base, head):
    return head > base * kRegressionRatio and head - base > kRegressionFloor


def lowestAcrossHeapPositions(binary, name, iterations, first):
    return min([first] + [instructionsPerIteration(binary, name, iterations, padding) for padding in kHeapPaddings])


def withLowest(binary, counts, iterations, names, jobs):
    lowest = inParallel(lambda name: lowestAcrossHeapPositions(binary, name, iterations[name], counts[name]),
                        names, jobs)
    return {**counts, **lowest}


def loadAccepted():
    try:
        accepted = json.loads(kAcceptedPath.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        sys.exit(f"{kAcceptedName}: {error}")
    wellFormed = isinstance(accepted, dict) and all(
        isinstance(ceiling, int) and not isinstance(ceiling, bool) and ceiling >= 0 for ceiling in accepted.values())
    if not wellFormed:
        sys.exit(f"{kAcceptedName} must map each benchmark name to its ceiling in instructions per iteration")
    return accepted


def isAccepted(name, count, accepted):
    return name in accepted and round(count) <= accepted[name]


def instructionTable(base, head, accepted):
    lines = ["| Benchmark | Base | Head | Head / base |", "|---|---:|---:|---:|"]
    regressions = []
    withinCeiling = []
    for name in sorted(set(base) | set(head)):
        if name not in head:
            lines.append(f"| {name} | {base[name]:,.0f} | removed | |")
            continue
        if name not in base:
            lines.append(f"| {name} | new | {head[name]:,.0f} | |")
            continue
        ratio = head[name] / base[name] if base[name] > 0 else float("inf")
        marker = ""
        if isRegression(base[name], head[name]):
            if isAccepted(name, head[name], accepted):
                withinCeiling.append(name)
                marker = f" accepted up to {accepted[name]:,}"
            else:
                regressions.append(name)
                marker = " **regressed**"
        lines.append(f"| {name} | {base[name]:,.0f} | {head[name]:,.0f} | {ratio:.3f}{marker} |")
    return lines, regressions, withinCeiling


def writeSummary(path, lines):
    text = "\n".join(lines) + "\n"
    print(text)
    if path:
        with open(path, "a", encoding="utf-8") as summary:
            summary.write(text)


def compareInstructions(arguments, workDir):
    accepted = loadAccepted()
    headBinary = configureAndBuild(kRoot, workDir / "head", workDir)
    if headBinary is None:
        sys.exit("head does not build")
    baseBinary, note = buildBase(arguments.base, workDir)
    names = benchmarkNames(headBinary, arguments.filter)
    iterations = inParallel(lambda name: probedIterations(headBinary, name), names, arguments.jobs)
    head = countInstructions(headBinary, iterations, arguments.jobs)
    base = {}
    remeasured = []
    if baseBinary is not None:
        baseNames = benchmarkNames(baseBinary, arguments.filter)
        baseIterations = {name: iterations.get(name) or probedIterations(baseBinary, name) for name in baseNames}
        base = countInstructions(baseBinary, baseIterations, arguments.jobs)
        remeasured = sorted(name for name in head if name in base and isRegression(base[name], head[name]))
        head = withLowest(headBinary, head, iterations, remeasured, arguments.jobs)
        base = withLowest(baseBinary, base, baseIterations, remeasured, arguments.jobs)
    (workDir / "instructions-head.json").write_text(json.dumps(head, indent=1))
    (workDir / "instructions-base.json").write_text(json.dumps(base, indent=1))

    heading = f"## Instructions per iteration, {arguments.base} against head"
    if note:
        heading += "\n\n" + note
    if not base:
        lines = [heading, "", "| Benchmark | Head |", "|---|---:|"]
        lines += [f"| {name} | {head[name]:,.0f} |" for name in sorted(head)]
        writeSummary(arguments.summary, lines)
        return 0
    table, regressions, withinCeiling = instructionTable(base, head, accepted)
    unused = sorted(name for name in accepted if name not in withinCeiling and name not in regressions)
    verdict = (f"{len(regressions)} benchmark(s) rose by more than {kRegressionRatio - 1:.0%} "
               f"and {kRegressionFloor} instructions: {', '.join(regressions)}"
               if regressions else "No benchmark regressed.")
    if withinCeiling:
        verdict += (f"\n\n{len(withinCeiling)} benchmark(s) rose past the threshold but not past the ceiling "
                    f"{kAcceptedName} gives them: {', '.join(withinCeiling)}")
    if unused:
        verdict += (f"\n\n{len(unused)} entry(ies) in {kAcceptedName} covered no regression against {arguments.base} "
                    f"and can be removed: {', '.join(unused)}")
    if remeasured:
        verdict += (f"\n\n{len(remeasured)} benchmark(s) exceeded the threshold as first measured and were measured "
                    f"again at {len(kHeapPaddings)} more heap positions; the table shows the lowest count of each "
                    f"side: {', '.join(remeasured)}")
    writeSummary(arguments.summary, [heading, "", verdict, "", *table])
    return 1 if regressions else 0


def timesByName(binary, filterPattern, extraArguments):
    command = [str(binary), "--benchmark_format=json", *extraArguments]
    if filterPattern:
        command.append(f"--benchmark_filter={filterPattern}")
    report = json.loads(run(command, capture_output=True).stdout)
    return {
        entry["run_name"]: timePerItem(entry)
        for entry in report["benchmarks"]
        if entry.get("aggregate_name", "median") == "median"
    }


def timePerItem(entry):
    return entry["real_time"] * kNanosecondsPerUnit[entry["time_unit"]] / entry.get("messages", 1)


def formatTime(nanoseconds):
    for unit, size in (("s", 1e9), ("ms", 1e6), ("us", 1e3)):
        if nanoseconds >= size:
            return f"{nanoseconds / size:.3g} {unit}"
    return f"{nanoseconds:.3g} ns"


def compareTimes(arguments, workDir):
    headBinary = configureAndBuild(kRoot, workDir / "head", workDir)
    baseBinary, note = buildBase(arguments.base, workDir)
    if note:
        print(note, file=sys.stderr)
    if headBinary is None or baseBinary is None:
        sys.exit("both revisions must build their benchmarks")
    extra = [f"--benchmark_min_time={arguments.minTime}"]
    rounds = {"base": [], "head": []}
    for index in range(arguments.rounds):
        order = [("base", baseBinary), ("head", headBinary)]
        for side, binary in order if index % 2 == 0 else reversed(order):
            print(f"round {index + 1}: {side}", file=sys.stderr)
            rounds[side].append(timesByName(binary, arguments.filter, extra))
    lines = [f"## Wall-clock, {arguments.base} against head, median of {arguments.rounds} rounds", "",
             "| Benchmark | Base | Head | Head / base |", "|---|---:|---:|---:|"]
    for name in sorted(set(rounds["head"][0]) & set(rounds["base"][0])):
        base = statistics.median(r[name] for r in rounds["base"])
        head = statistics.median(r[name] for r in rounds["head"])
        ratio = statistics.median(h[name] / b[name] for b, h in zip(rounds["base"], rounds["head"]))
        lines.append(f"| {name} | {formatTime(base)} | {formatTime(head)} | {ratio:.2f} |")
    writeSummary(arguments.summary, lines)
    return 0


def defaultBase():
    for candidate in ("origin/develop", "develop"):
        try:
            return git("rev-parse", "--short", git("merge-base", candidate, "HEAD"))
        except subprocess.CalledProcessError:
            continue
    sys.exit("no develop branch to compare against; pass --base")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("mode", choices=["instructions", "time"])
    parser.add_argument("--base", help="revision to compare against (default: merge-base with develop)")
    parser.add_argument("--filter", help="regular expression selecting benchmarks by name")
    parser.add_argument("--work-dir", dest="workDir", type=Path, default=kRoot / "build" / "compare")
    parser.add_argument("--summary", default=os.environ.get("GITHUB_STEP_SUMMARY"),
                        help="file the Markdown result is appended to")
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--min-time", dest="minTime", default="0.2s")
    arguments = parser.parse_args()

    workDir = arguments.workDir.resolve()
    workDir.mkdir(parents=True, exist_ok=True)
    if arguments.base is None:
        arguments.base = defaultBase()
    if arguments.mode == "instructions":
        return compareInstructions(arguments, workDir)
    return compareTimes(arguments, workDir)


if __name__ == "__main__":
    sys.exit(main())
