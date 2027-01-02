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

"""Regression tests for the test_binaries job summary."""

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parent))
import analyze_ninja_build as metrics  # noqa: E402


def test_only_new_records_and_parallel_times(capsys):
    before = "# ninja log v5\n0\t9100\t0\tlib.o\t0\n"
    outputs = [
        "dune/CMakeFiles/test_x.dir/xt/test/functions/x.tpl.cc.1d.cc.o",
        "dune/CMakeFiles/test_y.dir/xt/test/functions/x.tpl.cc.2d.cc.o",
        "dune/CMakeFiles/test_cmp_a.dir/xt/test/common/float_cmp.cc.o",
        "dune/CMakeFiles/test_cmp_b.dir/xt/test/common/float_cmp.cc.o",
        "dune/CMakeFiles/test_z.dir/gdt/test/spaces/z.cc.o",
        "dune/CMakeFiles/test_z.dir/gdt/test/spaces/z.cc.o.ddi",
        "dune/CMakeFiles/test_z.dir/CXX.dd",
        "dune/test_z",
        "dune/test_z.xml.tmp/other",
    ]
    after = before + "".join(f"100\t1600\t0\t{name}\t0\n" for name in outputs)
    metrics.summarize(metrics.new_records(before, after), 4)
    report = capsys.readouterr().out
    assert "lib.o" not in report
    assert "Wall time 4 s" in report
    assert "Average concurrent commands in these stages 3.00" in report
    assert "Compile</code> | 5 | 7.50" in report
    assert "Link test executable</code> | 1 | 1.50" in report
    assert "Scan dependencies</code> | 1 | 1.50" in report
    assert "Generate dyndep</code> | 1 | 1.50" in report
    assert "xt/test/functions</code> | 2 | 3.00" in report
    assert "xt/test/functions/x</code> | 2 | 3.00" in report
    assert "xt/test/common/float_cmp.cc</code> | 2 | 3.00" in report
    assert "gdt/test/spaces</code> | 1 | 1.50" in report


def test_rewritten_log():
    with pytest.raises(ValueError, match="rewrote"):
        list(metrics.new_records("previous build", "compacted log"))


def test_cache_deltas():
    before = dict(
        direct_cache_hit=11,
        preprocessed_cache_hit=4,
        cache_miss=20,
        cleanups_performed=9,
        cache_size_kibibyte=1024,
        max_cache_size_kibibyte=3072,
    )
    after = dict(
        before,
        direct_cache_hit=13,
        preprocessed_cache_hit=5,
        cache_miss=21,
        cleanups_performed=11,
        cache_size_kibibyte=2048,
    )
    report = metrics.cache_summary(before, after)
    assert "75.0% (hits 3, misses 1)" in report
    assert "cleanups 2, 2 MiB used (limit 3 MiB)" in report
    assert "n/a" in metrics.cache_summary(before, before)
