# ~~~
# This file is part of the dune-gdt project:
#   https://github.com/dune-gdt/dune-gdt
# Copyright 2009-2027 dune-gdt developers and contributors. All rights reserved.
# License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
#      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
#          with "runtime exception" (http://www.dune-project.org/license.html)
# Authors:
#   dune-gdt contributors (2027)
# ~~~

"""Summarize the test_binaries step on Linux, using only the standard library.

Save the Ninja log and ccache counters before the build. Run again without
--snapshot after the build, before compiling bindings. See non_docker_build.yml.
"""

import argparse
import html
import re
import subprocess
from collections import defaultdict
from pathlib import Path


def new_records(before, after):
    # Ninja times restart at zero on every invocation. If Ninja compacted the
    # log, we cannot safely attribute the remaining records to this step.
    if not after.startswith(before):
        raise ValueError("Ninja rewrote the log during the build")
    for line in after[len(before) :].splitlines():
        if line.startswith("# ninja log"):
            continue
        start, end, _, output, _ = line.split("\t", 4)
        yield int(end) - int(start), output


def cache_summary(before, after):
    def delta(key):
        return after[key] - before[key]

    hits = delta("direct_cache_hit") + delta("preprocessed_cache_hit")
    misses = delta("cache_miss")
    total = hits + misses
    rate = f"{hits / total:.1%}" if total else "n/a"
    cleanups = delta("cleanups_performed")
    size = after["cache_size_kibibyte"] / 1024
    limit = after["max_cache_size_kibibyte"] / 1024
    return (
        f"ccache hit rate {rate} (hits {hits}, misses {misses}), "
        f"cleanups {cleanups}, {size:.0f} MiB used (limit {limit:.0f} MiB)."
    )


def table(title, rows):
    print(f"\n| {title} | Count | Total seconds |")
    print("| --- | ---: | ---: |")
    for name, durations in rows:
        label = html.escape(name).replace("|", "&#124;")
        print(
            f"| <code>{label}</code> | {len(durations)} | {sum(durations) / 1000:.2f} |"
        )


def summarize(records, wall_seconds):
    stages = defaultdict(list)
    directories = defaultdict(list)
    families = defaultdict(list)
    objects = []
    for duration, output in records:
        if output.endswith(".o"):
            stages["Compile"].append(duration)
            objects.append((duration, output))
            # Both hand-written and generated sources are relative to dune/.
            # .mini variants share a source. .tpl variants add a grid suffix.
            source = output.partition(".dir/")[2].removesuffix(".o")
            if source.startswith(("xt/test/", "gdt/test/")):
                directories["/".join(source.split("/")[:3])].append(duration)
                family = source.split(".tpl.cc.", 1)[0]
                families[family].append(duration)
        elif re.fullmatch(r"dune/test_[^/]+", output):
            stages["Link test executable"].append(duration)
        elif output.endswith(".ddi"):
            stages["Scan dependencies"].append(duration)
        elif output.endswith(".dd"):
            stages["Generate dyndep"].append(duration)

    print(
        f"Wall time {wall_seconds} s. Totals sum elapsed command times across parallel jobs."
    )
    if wall_seconds:
        work = sum(sum(times) for times in stages.values())
        print(
            f"Average concurrent commands in these stages {work / 1000 / wall_seconds:.2f}."
        )
    table("Stage", stages.items())
    print("\nDirectory and family totals cover object builds, including cache hits.")

    def expensive_first(items):
        return sorted(items, key=lambda item: sum(item[1]), reverse=True)

    table("Test directory", expensive_first(directories.items()))
    repeated = [(name, times) for name, times in families.items() if len(times) > 1]
    if repeated:
        table("Repeated source or template", expensive_first(repeated))
    print("\n<details><summary>Slowest object builds (up to 30)</summary>\n")
    slowest = sorted(objects, reverse=True)[:30]
    table("Object", [(name, [duration]) for duration, name in slowest])
    print("\n</details>")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("snapshot_dir", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--snapshot", action="store_true")
    mode.add_argument("--wall-seconds", type=int)
    args = parser.parse_args()
    log = args.build_dir / ".ninja_log"
    old_log = args.snapshot_dir / "before.ninja_log"
    old_stats = args.snapshot_dir / "before.ccache"
    if args.snapshot:
        old_log.write_bytes(log.read_bytes() if log.exists() else b"")
        old_stats.write_bytes(subprocess.check_output(["ccache", "--print-stats"]))
        return

    print(f"## Test build ({args.build_dir.name})\n")
    summarize(new_records(old_log.read_text(), log.read_text()), args.wall_seconds)

    def counters(data):
        return {key: int(value) for key, value in map(str.split, data.splitlines())}

    stats = subprocess.check_output(["ccache", "--print-stats"], text=True)
    print("\n" + cache_summary(counters(old_stats.read_text()), counters(stats)))


if __name__ == "__main__":
    main()
