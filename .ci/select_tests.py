#!/usr/bin/env python3
#
# ~~~
# This file is part of the dune-gdt project:
#   https://github.com/dune-gdt/dune-gdt
# Copyright 2009-2027 dune-gdt developers and contributors. All rights reserved.
# License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
#      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
#          with "runtime exception" (http://www.dune-project.org/license.html)
# Authors:
#   René Fritze (2027)
# ~~~

"""Select one of several equally large parts of the C++ tests, to spread them over several CI jobs.

Reads the JSON description of the tests written by ``ctest --show-only=json-v1`` and writes two
files: the build targets of the selected tests, and their names for ``ctest --tests-from-file``.

The test binaries are dealt out in turn, so that each test belongs to exactly one part (new ones
included, there is no list to be maintained) and that the similar and thus similarly expensive
variants of a templated suite are spread evenly. All tests of one binary end up in the same part.

stdlib only.

Usage: select_tests.py <ctest.json> --part 1 --of 3 --targets <file> --tests <file>
"""

import argparse
import json
import sys
from collections import defaultdict
from pathlib import Path


def tests_by_target(description):
    """Return {build target: [test names]} for all C++ tests."""
    result = defaultdict(list)
    for test in description["tests"]:
        properties = {
            entry["name"]: entry["value"] for entry in test.get("properties", [])
        }
        if "python_test" in properties.get("LABELS", []):
            continue
        # The meta-ini tests are run by a wrapper which is given the binary. All others are named after their target.
        # Their command cannot be used: ctest omits it as long as the binary does not exist.
        command = test.get("command", [])
        target = (
            Path(command[command.index("--exec") + 1]).name
            if "--exec" in command
            else test["name"]
        )
        result[target].append(test["name"])
    return dict(result)


def select(tests, part, of):
    return {target: tests[target] for target in sorted(tests)[part - 1 :: of]}


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("description", type=Path)
    parser.add_argument("--part", type=int, required=True)
    parser.add_argument("--of", type=int, required=True)
    parser.add_argument("--targets", type=Path, required=True)
    parser.add_argument("--tests", type=Path, required=True)
    args = parser.parse_args(argv)
    if not 1 <= args.part <= args.of:
        parser.error("--part has to be between 1 and --of")

    selected = select(
        tests_by_target(json.loads(args.description.read_text())), args.part, args.of
    )
    if not selected:
        print("ERROR: no tests selected", file=sys.stderr)
        return 1
    names = [name for group in selected.values() for name in group]
    args.targets.write_text("\n".join(selected) + "\n")
    args.tests.write_text("\n".join(names) + "\n")
    print(
        f"part {args.part} of {args.of}: {len(names)} tests in {len(selected)} binaries"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
