#!/usr/bin/env python3

import csv
import os
import shutil
import subprocess
import tempfile

from pathlib import Path
from statistics import median

ROOT = Path(__file__).resolve().parents[1]

EXECUTABLE = ROOT / "build/libc_comparison"
LIBRARY = ROOT / "build/release/lib/libhmm.so"

RESULTS = ROOT / "benchmarks/results/libc-comparison"

TRIALS = 5

WORKLOADS = {
    "Small": "0",
    "Mixed": "1",
    "Bimodal": "2",
}

FIELDS = [
    "Allocations",
    "Reallocations",
    "Frees",
    "Alloc_ns",
    "Realloc_ns",
    "Free_ns",
    "Workload_seconds",
]

environment = os.environ.copy()

for key in list(environment):
    if key.startswith(("LD_", "MALLOC_")) or key == "GLIBC_TUNABLES":
        environment.pop(key)

environment["LC_ALL"] = "C"

assert EXECUTABLE.is_file()
assert LIBRARY.is_file()

RESULTS.mkdir(parents=True, exist_ok=True)

timeProgram = shutil.which("time")
envProgram = shutil.which("env")

assert envProgram is not None

if timeProgram:
    version = subprocess.run(
        [timeProgram, "--version"],
        capture_output=True,
        text=True
    )

    if "GNU" not in version.stdout:
        timeProgram = None

results = []

with tempfile.TemporaryDirectory() as temporary:

    memoryFile = Path(temporary) / "rss.txt"

    for workload, argument in WORKLOADS.items():

        expected = None

        for trial in range(TRIALS):

            profiles = ["glibc", "hmm"]

            if trial % 2:
                profiles.reverse()

            for profile in profiles:

                command = [envProgram]

                if profile == "hmm":
                    command.append(f"LD_PRELOAD={LIBRARY}")

                command.extend([str(EXECUTABLE), argument])

                if timeProgram:
                    command = [
                        timeProgram,
                        "-f", "%M",
                        "-o", str(memoryFile),
                    ] + command

                result = subprocess.run(
                    command,
                    env=environment,
                    capture_output=True,
                    text=True,
                    timeout=120,
                    check=True
                )

                assert not result.stderr, result.stderr

                values = result.stdout.strip().split(",")

                assert len(values) == len(FIELDS)

                operationCounts = tuple(map(int, values[:3]))

                if expected is None:
                    expected = operationCounts

                assert operationCounts == expected

                row = dict(zip(FIELDS, values))

                row.update({
                    "Workload": workload,
                    "Profile": profile,
                    "Trial": trial + 1,
                    "Peak_RSS_KiB": (
                        memoryFile.read_text().strip()
                        if timeProgram else ""
                    ),
                })

                results.append(row)

                print(
                    f"{workload:8s} "
                    f"Trial {trial + 1}: "
                    f"{profile:6s} PASS",
                    flush=True
                )

output = RESULTS / "raw-results.csv"

with output.open("w", newline="") as file:

    writer = csv.DictWriter(
        file,
        fieldnames=list(results[0]),
        lineterminator="\n"
    )

    writer.writeheader()
    writer.writerows(results)

metrics = [
    ("Alloc_ns", "Allocation latency (ns)"),
    ("Realloc_ns", "Realloc latency (ns)"),
    ("Free_ns", "Free latency (ns)"),
    ("Workload_seconds", "Execution time (s)"),
]

if timeProgram:
    metrics.append(("Peak_RSS_KiB", "Peak RSS (KiB)"))

for workload in WORKLOADS:

    print(f"\n========== {workload.upper()} ==========")

    print(f"{'Metric':28s} {'glibc':>12s} {'HMM':>12s} {'Ratio':>10s}")

    for key, label in metrics:

        values = []

        for profile in ["glibc", "hmm"]:

            values.append(median(
                float(row[key])
                for row in results
                if row["Workload"] == workload
                and row["Profile"] == profile
            ))

        glibc, hmm = values

        ratio = f"{hmm / glibc:.2f}x" if glibc else "N/A"

        print(f"{label:28s} {glibc:12.3f} {hmm:12.3f} {ratio:>10s}")

print("\nMatching operation counts: PASS")
print("All correctness assertions: PASS")
print(f"Results saved to: {output}")

if not timeProgram:
    print("Peak RSS unavailable: GNU time was not found.")
