#!/usr/bin/env python3
# Recorded qualification: 18/18 applications passed per profile after simplification.
# Re-run to determine the current result.

import gzip
import os
import random
import resource
import shutil
import subprocess
import sys
import tempfile

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TIMEOUT = 60

LIBRARIES = {
    "release": ROOT / "build/release/lib/libhmm.so",
    "debug": ROOT / "build/debug/lib/libhmm.so",
}

BASE_ENV = os.environ.copy()

for key in list(BASE_ENV):
    if key.startswith(("GIT_", "PYTHON")) or key in {
        "LD_PRELOAD", "LD_AUDIT", "LD_DEBUG", "LD_DEBUG_OUTPUT"
    }:
        BASE_ENV.pop(key)

BASE_ENV.update({
    "LC_ALL": "C",
    "TZ": "UTC",
    "GIT_CONFIG_NOSYSTEM": "1",
    "GIT_CONFIG_GLOBAL": "/dev/null",
    "GIT_OPTIONAL_LOCKS": "0",
})

resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


def execute(command, directory, library=None, extra_env=None):
    environment = BASE_ENV.copy()

    if extra_env:
        environment.update(extra_env)

    if library is not None:
        environment["LD_PRELOAD"] = str(library)

    return subprocess.run(
        command,
        cwd=directory,
        env=environment,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=TIMEOUT,
        check=False,
    )


def prepare_command(command, directory):
    result = execute(command, directory)

    if result.returncode != 0:
        raise RuntimeError(
            result.stderr.decode(errors="replace")
        )

    return result.stdout


def prepare_fixtures(directory):
    tree = directory / "tree"
    tree.mkdir()

    (tree / "nested").mkdir()

    (tree / "alpha.txt").write_text(
        "apple\nbanana\norange\napple\n"
    )

    (tree / "nested/beta.txt").write_text(
        "embedded linux\nheap memory\n"
    )

    (directory / "words.txt").write_text(
        "banana\napple\norange\napple\n"
    )

    generator = random.Random(12345)

    numbers = "".join(
        f"{generator.randrange(1000000)}\n"
        for _ in range(20000)
    )

    (directory / "numbers.txt").write_text(numbers)

    data = numbers.encode()

    (directory / "numbers.gz").write_bytes(
        gzip.compress(data, mtime=0)
    )

    archive = prepare_command(
        ["tar", "-cf", "-", "tree"],
        directory,
    )

    (directory / "fixture.tar").write_bytes(archive)

    repo = directory / "repo"
    repo.mkdir()

    prepare_command(["git", "init", "-q"], repo)

    (repo / "sample.txt").write_text("original\n")

    prepare_command(["git", "add", "sample.txt"], repo)

    prepare_command([
        "git",
        "-c", "user.name=HMM Test",
        "-c", "user.email=test@example.com",
        "-c", "commit.gpgsign=false",
        "commit", "-qm", "Initial test commit"
    ], repo)

    (repo / "sample.txt").write_text("modified\n")


PYTHON_WORKLOAD = """
import hashlib
import json

objects = [
    {
        "id": i,
        "data": str(i) * 32,
        "values": list(range(i % 64))
    }
    for i in range(10000)
]

objects.sort(key=lambda item: item["data"])

encoded = json.dumps(
    objects, sort_keys=True
).encode()

print(len(objects))
print(hashlib.sha256(encoded).hexdigest())
"""


# Purpose: Check real executable behavior beyond isolated allocator calls.
# Logic: Run each command natively, then under release and debug LD_PRELOAD.
# Expected result: Native exit matches the listed code; both profiles match
# native exit, stdout and stderr byte-for-byte. A timeout is a failure.
def test_cases():
    return [
        # Minimal startup and exit: detects basic loader/interposition failures.
        ("true", ["true"], 0, {}),
        # Recursive directory listing: exercises allocation of names and traversal state.
        ("ls", ["ls", "-R", "tree"], 0, {}),
        # Text sorting: regression for the original Rust sort compatibility issue.
        ("sort-text", ["sort", "words.txt"], 0, {}),
        # Sort 20,000 numbers: exercises a larger sorting workload.
        ("sort-numeric", ["sort", "-n", "numbers.txt"], 0, {}),
        # Search existing text: preserve matching output and success status.
        ("grep-match", ["grep", "apple", "words.txt"], 0, {}),
        # Search absent text: preserve the expected nonzero status (1).
        ("grep-no-match", ["grep", "missing", "words.txt"], 1, {}),
        # Text substitution: preserve transformed output.
        ("sed", ["sed", "s/apple/pear/g", "words.txt"], 0, {}),
        # Associative counting: exercise string and table processing.
        (
            "awk",
            ["awk", "{a[$0]++} END {print a[\"apple\"]}", "words.txt"],
            0, {}
        ),
        # Recursive file traversal: preserve the list of discovered files.
        ("find", ["find", "tree", "-type", "f"], 0, {}),
        # Compress deterministic input with no filename/timestamp in the header.
        ("gzip-compress", ["gzip", "-nc", "numbers.txt"], 0, {}),
        # Decode the fixture: preserve the original numeric text.
        ("gzip-decompress", ["gzip", "-dc", "numbers.gz"], 0, {}),
        # Create an archive from fixed fixtures: preserve archive bytes.
        ("tar-create", ["tar", "-cf", "-", "tree"], 0, {}),
        # Extract a specific member: preserve its contents.
        (
            "tar-read",
            ["tar", "-xOf", "fixture.tar", "tree/alpha.txt"],
            0, {}
        ),
        # Construct, sort and serialize 10,000 objects using default Python allocation.
        (
            "python-default",
            [sys.executable, "-I", "-S", "-c", PYTHON_WORKLOAD],
            0, {}
        ),
        # Repeat with PYTHONMALLOC=malloc to exercise replacement allocation more directly.
        (
            "python-malloc",
            [sys.executable, "-s", "-S", "-c", PYTHON_WORKLOAD],
            0, {"PYTHONMALLOC": "malloc"}
        ),
        # Inspect a fixed repository with working-tree changes: preserve porcelain output.
        (
            "git-status",
            ["git", "-C", "repo", "status", "--porcelain=v1"],
            0, {}
        ),
        # Read commit metadata: preserve the commit hash and subject.
        (
            "git-log",
            ["git", "-C", "repo", "log", "-1", "--format=%H %s"],
            0, {}
        ),
        # Compare tracked content: preserve the exact diff.
        (
            "git-diff",
            ["git", "-C", "repo", "diff", "--no-color"],
            0, {}
        ),
    ]


def compare(native, candidate):
    differences = []

    if native.returncode != candidate.returncode:
        differences.append(
            f"exit: {native.returncode} != {candidate.returncode}"
        )

    if native.stdout != candidate.stdout:
        differences.append(
            f"stdout differs: {len(native.stdout)} vs "
            f"{len(candidate.stdout)} bytes"
        )

    if native.stderr != candidate.stderr:
        differences.append("stderr differs")

    return differences


def main():
    required = [
        "true", "ls", "sort", "grep", "sed",
        "awk", "find", "gzip", "tar", "git"
    ]

    missing = [
        name for name in required
        if shutil.which(name) is None
    ]

    if missing:
        print("Missing applications:", ", ".join(missing))
        return 1

    for library in LIBRARIES.values():
        if not library.is_file():
            print(f"Missing library: {library}")
            return 1

    totals = {profile: 0 for profile in LIBRARIES}
    failures = []

    cases = test_cases()

    with tempfile.TemporaryDirectory(
        prefix="hmm-applications-"
    ) as temporary:

        directory = Path(temporary)

        prepare_fixtures(directory)

        print(
            f"{'Application':24s}"
            f"{'Native':>10s}"
            f"{'Release':>10s}"
            f"{'Debug':>10s}"
        )

        print("-" * 54)

        for name, command, expected, extra_env in cases:

            try:
                native = execute(
                    command, directory, extra_env=extra_env
                )
            except subprocess.TimeoutExpired:
                failures.append((name, "native", "timeout"))
                print(f"{name:24s} NATIVE TIMEOUT")
                continue

            if native.returncode != expected:
                failures.append((
                    name,
                    "native",
                    f"unexpected exit {native.returncode}: "
                    f"{native.stderr[:300]!r}"
                ))
                print(f"{name:24s} NATIVE FAIL")
                continue

            statuses = []

            for profile, library in LIBRARIES.items():
                try:
                    candidate = execute(
                        command,
                        directory,
                        library,
                        extra_env
                    )

                    differences = compare(native, candidate)

                    if differences:
                        statuses.append("FAIL")

                        failures.append((
                            name,
                            profile,
                            "; ".join(differences) +
                            f"; stderr={candidate.stderr[:500]!r}"
                        ))
                    else:
                        totals[profile] += 1
                        statuses.append("PASS")

                except subprocess.TimeoutExpired:
                    statuses.append("TIMEOUT")
                    failures.append((name, profile, "timeout"))

            print(
                f"{name:24s}"
                f"{'PASS':>10s}"
                f"{statuses[0]:>10s}"
                f"{statuses[1]:>10s}",
                flush=True
            )

    print("\nSummary")

    for profile, count in totals.items():
        print(f"{profile}: {count}/{len(cases)} passed")

    if failures:
        print("\nFailure details:")

        for name, profile, reason in failures:
            print(f"{name} [{profile}]: {reason}")

        return 1

    print("\nAll application compatibility tests passed.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
