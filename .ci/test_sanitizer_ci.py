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

"""Tests of the scripts behind .github/workflows/sanitizers.yml (run by ctest as ci_test_python)."""

import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parent))

import sanitizer_report as sr  # noqa: E402
import select_tests  # noqa: E402

ROOT = "/src/dune-gdt"
RUN = ("abc123", "https://example.com/run/1")

ASAN = f"""[ RUN      ] Foo.bar
=================================================================
==42==ERROR: AddressSanitizer: heap-use-after-free on address 0x7bc7109e0018 at pc 0x55 bp 0x7f sp 0x7f
READ of size 4 at 0x7bc7109e0018 thread T0
    #0 0x55696c7a6ccc in foo(int) {ROOT}/dune/xt/foo.hh:12:63
    #1 0x7fa71182a1c9 in main {ROOT}/dune/xt/test/foo.cc:3:1

SUMMARY: AddressSanitizer: heap-use-after-free {ROOT}/dune/xt/foo.hh:12:63 in foo(int)
Shadow bytes around the buggy address:
==42==ABORTING
"""

ASAN_IN_DEPENDENCY = f"""==42==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x7bc7109e0018 at pc 0x55 bp 0x7f sp 0x7f
    #0 0x55696c7a6ccc in bar() {ROOT}/build/p/vcpkg_installed/t/include/eigen3/a.h:1:2
    #1 0x55696c7a6ccc in foo() {ROOT}/dune/xt/foo.hh:7:1
SUMMARY: AddressSanitizer: heap-buffer-overflow {ROOT}/build/p/vcpkg_installed/t/include/eigen3/a.h:1:2 in bar()
"""

UBSAN = f"""{ROOT}/dune/xt/foo.hh:3:65: runtime error: load of misaligned address 0x7f00aa for type 'int'
    #0 0x564ce4b7cc6a in main {ROOT}/dune/xt/foo.hh:3:65

SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior {ROOT}/dune/xt/foo.hh:3:65
"""

LSAN = f"""=================================================================
==7==ERROR: LeakSanitizer: detected memory leaks

Direct leak of 16 byte(s) in 1 object(s) allocated from:
    #0 0x1 in operator new(unsigned long) (/b/test+0x11)
    #1 0x2 in std::allocator<int>::allocate(unsigned long) /usr/include/c++/13/allocator.h:151:27
    #2 0x3 in make_a() {ROOT}/dune/xt/a.hh:10:5

Direct leak of 8 byte(s) in 1 object(s) allocated from:
    #0 0x1 in operator new(unsigned long) (/b/test+0x11)
    #1 0x3 in make_b() {ROOT}/dune/xt/b.hh:20:5

Indirect leak of 8 byte(s) in 1 object(s) allocated from:
    #0 0x1 in operator new(unsigned long) (/b/test+0x11)
    #1 0x3 in make_c() {ROOT}/dune/xt/c.hh:30:5

SUMMARY: AddressSanitizer: 32 byte(s) leaked in 3 allocation(s).
"""

TSAN = f"""==================
WARNING: ThreadSanitizer: data race (pid=11)
  Write of size 4 at 0x55 by thread T1:
    #0 inc() {ROOT}/dune/xt/t.hh:5:3 (test+0x1)
SUMMARY: ThreadSanitizer: data race {ROOT}/dune/xt/t.hh:5:3 in inc()
==================
"""


class FakeGitHub:
    def __init__(self, issues=(), labels=()):
        self.issues = list(issues)
        self.labels = [{"name": name} for name in labels]
        self.calls = []

    def request(self, method, path, payload=None):
        if method == "GET":
            page = int(path.rpartition("page=")[2])
            items = self.issues if path.startswith("issues?") else self.labels
            return items[100 * (page - 1) : 100 * page]
        self.calls.append((method, path, payload))
        return {"number": 99}


def titles(output):
    return [finding["title"] for finding in sr.extract_findings(output, ROOT)]


def result(failed=(), problems=(), ran=10, build="asan-ubsan"):
    return {
        "build": build,
        "failed": list(failed),
        "problems": list(problems),
        "ran": ran,
    }


def failed_test(name="test_foo", output=ASAN, reason="Failed"):
    return {
        "name": name,
        "reason": reason,
        "findings": sr.extract_findings(output, ROOT),
    }


def open_issue(build="asan-ubsan", number=5, **extra):
    return {"number": number, "body": f"{sr.marker(build)}\ntext", **extra}


def test_extract_findings():
    assert titles(ASAN) == [
        "AddressSanitizer: heap-use-after-free dune/xt/foo.hh:12:63 in foo(int)"
    ]
    assert titles(UBSAN) == [
        "UndefinedBehaviorSanitizer: load of misaligned address 0x... for type 'int' at dune/xt/foo.hh:3:65"
    ]
    assert titles(TSAN) == ["ThreadSanitizer: data race dune/xt/t.hh:5:3 in inc()"]
    assert titles("all is well\n") == []


def test_extract_findings_names_our_code_for_errors_in_dependencies():
    (title,) = titles(ASAN_IN_DEPENDENCY)
    assert title.endswith("in bar(), reached from dune/xt/foo.hh:7:1")


def test_extract_findings_lists_each_direct_leak():
    assert titles(LSAN) == [
        "LeakSanitizer: memory leak, allocated at dune/xt/a.hh:10:5",
        "LeakSanitizer: memory leak, allocated at dune/xt/b.hh:20:5",
    ]


def test_extract_findings_names_the_function_for_leaks_without_our_code():
    lines = [
        line
        for line in LSAN.splitlines()
        if ROOT not in line and "std::allocator" not in line
    ]
    lines[
        lines.index("    #0 0x1 in operator new(unsigned long) (/b/test+0x11)") + 1 : 0
    ] = ["    #1 0x2 in lib::create(int) (/b/lib.so+0x11) (BuildId: 12)"]
    assert titles("\n".join(lines)) == [
        "LeakSanitizer: memory leak, allocated in lib::create(int)",
        "LeakSanitizer: memory leak, allocated at an unknown location",
    ]


def test_extract_findings_returns_each_finding_once():
    assert len(titles(TSAN + UBSAN + TSAN)) == 2


def test_extract_findings_of_a_report_which_is_cut_off():
    (title,) = titles("\n".join(ASAN.splitlines()[:4]))
    assert title.startswith(
        "ERROR: AddressSanitizer: heap-use-after-free on address 0x..."
    )


def write_junit(path, cases):
    from xml.sax.saxutils import escape, quoteattr

    text = "<testsuite>"
    for name, status, tag, message, output in cases:
        inner = f"<{tag} message={quoteattr(message)}/>" if tag else ""
        text += f'<testcase name="{name}" status="{status}">{inner}<system-out>{escape(output)}</system-out></testcase>'
    path.write_text(text + "</testsuite>")
    return path


STEPS = {"configure": "success", "build": "success", "test": "failure"}


def test_summarize(tmp_path):
    junit = write_junit(
        tmp_path / "junit.xml",
        [
            ("test_ok", "run", None, "", ""),
            ("test_asan", "fail", "failure", "Failed", ASAN),
            ("test_slow", "fail", "failure", "Timeout", ""),
            ("test_skip", "notrun", "skipped", "SKIP_RETURN_CODE=77", ""),
            ("test_missing", "notrun", "skipped", "Unable to find executable", ""),
        ],
    )
    report = sr.summarize("asan-ubsan", 1, STEPS, junit, ROOT)
    assert report["problems"] == []
    assert report["ran"] == 3
    assert [
        (test["name"], test["reason"], len(test["findings"]))
        for test in report["failed"]
    ] == [
        ("test_asan", "Failed", 1),
        ("test_slow", "Timeout", 0),
        ("test_missing", "Unable to find executable", 0),
    ]


def test_summarize_reports_broken_runs(tmp_path):
    missing = tmp_path / "missing.xml"
    good = write_junit(tmp_path / "good.xml", [("test_ok", "run", None, "", "")])
    empty = write_junit(tmp_path / "empty.xml", [])
    truncated = tmp_path / "truncated.xml"
    truncated.write_text("<testsuite><testcase")
    passed = {**STEPS, "test": "success"}

    def problems(steps, junit):
        return sr.summarize("asan-ubsan", 1, steps, junit, ROOT)["problems"]

    assert problems(passed, good) == []
    assert problems(
        {"configure": "failure", "build": "skipped", "test": "skipped"}, missing
    ) == [
        "step 'configure': failure",
        "step 'build': skipped",
    ]
    assert problems({**passed, "build": "failure"}, good) == ["step 'build': failure"]
    assert problems(passed, missing) == ["there are no test results"]
    assert problems(passed, empty) == ["no test was run"]
    assert problems({**passed, "test": "cancelled"}, good) == ["step 'test': cancelled"]
    assert problems(STEPS, good) == ["step 'test' failed, but none of the tests did"]
    assert "unreadable" in problems(passed, truncated)[0]


def test_merge_requires_a_report_of_each_job():
    first = {"build": "asan-ubsan", "shard": 1, "problems": [], "ran": 3, "failed": []}
    other = {**first, "build": "tsan", "shard": 2}
    merged = sr.merge("asan-ubsan", 2, [first, other])
    assert merged["ran"] == 3
    assert len(merged["problems"]) == 1
    assert sr.merge("asan-ubsan", 1, [first, other])["problems"] == []


def test_creates_an_issue_and_the_missing_label():
    github = FakeGitHub()
    sr.update_issue(github, result([failed_test()]), *RUN)
    (label, issue) = github.calls
    assert label[:2] == ("POST", "labels")
    assert issue[:2] == ("POST", "issues")
    assert issue[2]["labels"] == ["sanitizer"]
    assert issue[2]["body"].split("\n")[0] == sr.marker("asan-ubsan")
    for expected in ("heap-use-after-free", "test_foo", *RUN):
        assert expected in issue[2]["body"]


def test_broken_runs_are_recognizable():
    github = FakeGitHub(labels=["sanitizer"])
    sr.update_issue(github, result(problems=["step 'configure': failure"]), *RUN)
    ((_, _, payload),) = github.calls
    assert "### Broken run" in payload["body"]
    assert "### Findings" not in payload["body"]


def test_comments_on_the_open_issue():
    github = FakeGitHub([open_issue("tsan", 4), open_issue(number=5)])
    sr.update_issue(github, result([failed_test()]), *RUN)
    assert [call[:2] for call in github.calls] == [("POST", "issues/5/comments")]


def test_closes_the_issue_once_the_build_passes():
    github = FakeGitHub([open_issue()])
    sr.update_issue(github, result(), *RUN)
    assert [call[:2] for call in github.calls] == [
        ("POST", "issues/5/comments"),
        ("PATCH", "issues/5"),
    ]
    assert github.calls[1][2]["state"] == "closed"


def test_does_nothing_if_all_is_well():
    github = FakeGitHub()
    sr.update_issue(github, result(), *RUN)
    assert github.calls == []


def test_find_issue():
    forged = {"number": 1, "body": f"quoting a log\n{sr.marker('asan-ubsan')}"}
    pull_request = open_issue(number=2, pull_request={})
    empty = {"number": 3, "body": None}
    filler = [{"number": 1000 + i, "body": ""} for i in range(100)]
    issues = [forged, pull_request, empty, *filler, open_issue(number=7)]
    assert sr.find_issue(FakeGitHub(issues), "asan-ubsan")["number"] == 7
    assert sr.find_issue(FakeGitHub(issues[:-1]), "asan-ubsan") is None


def test_untrusted_text_cannot_escape():
    output = ASAN.replace("foo(int)", "foo(int) @someone ```` \x1b[31m")
    body = sr.render(result([failed_test(output=output, name="a`b @you")]), *RUN)
    assert "@someone" not in body and "@you" not in body and "\x1b" not in body
    assert "a'b" in body
    # a fence longer than any sequence of backticks in the log
    assert body.count("`````") == 2


def test_body_respects_the_size_limit():
    failed = [
        failed_test(
            f"test_{i}",
            ASAN.replace("foo.hh:12", f"foo.hh:{i}").replace("bp 0x7f", "x" * 5000),
        )
        for i in range(500)
    ]
    failed += [failed_test(f"test_slow_{i}", "", "Timeout") for i in range(500)]
    body = sr.render(result(failed, ["problem"] * 500), *RUN)
    assert len(body) <= sr.MAX_BODY_LENGTH
    assert "more findings do not fit in here" in body
    assert "- and 450 more" in body


def test_update_issues_end_to_end(tmp_path, capsys):
    junit = write_junit(
        tmp_path / "junit.xml", [("test_asan", "fail", "failure", "Failed", ASAN)]
    )
    (tmp_path / "a").mkdir()
    steps = [
        arg
        for name, outcome in STEPS.items()
        for arg in ("--step", f"{name}={outcome}")
    ]
    common = ["--build", "asan-ubsan", "--shard", "1", "--root", ROOT]
    sr.main(
        [
            "summarize",
            *common,
            *steps,
            "--junit",
            str(junit),
            "--output",
            str(tmp_path / "a" / "report-1.json"),
        ]
    )
    arguments = [
        "--reports",
        str(tmp_path),
        "--repository",
        "a/b",
        "--commit",
        "abc",
        "--run-url",
        "https://e.com",
    ]
    sr.main(["update-issues", *arguments, "--builds", "asan-ubsan=1", "--dry-run"])
    assert (
        "# asan-ubsan: 1 failed tests, 1 distinct findings\n" in capsys.readouterr().out
    )


def test_failing_api_calls_are_not_ignored(monkeypatch):
    def fail(*args, **kwargs):
        raise sr.subprocess.CalledProcessError(1, "gh")

    monkeypatch.setattr(sr.subprocess, "run", fail)
    with pytest.raises(sr.subprocess.CalledProcessError):
        sr.update_issue(sr.GitHub("a/b"), result(), *RUN)


def ctest_description():
    def test(name, *command, labels=("dune-gdt-test",)):
        return {
            "name": name,
            "command": list(command),
            "properties": [{"name": "LABELS", "value": list(labels)}],
        }

    return {
        "tests": [
            *({"name": f"test_{i}"} for i in range(5)),
            test(
                "test_mini__a_1",
                "python",
                "wrapper.py",
                "--exec",
                "/build/test_mini__a",
                "--ini",
                "1.ini",
            ),
            test(
                "test_mini__a_2",
                "python",
                "wrapper.py",
                "--exec",
                "/build/test_mini__a",
                "--ini",
                "2.ini",
            ),
            test("xt_test_python", "uv", labels=("dune-gdt-test", "python_test")),
        ]
    }


def test_select_tests_covers_each_test_once():
    tests = select_tests.tests_by_target(ctest_description())
    assert tests["test_mini__a"] == ["test_mini__a_1", "test_mini__a_2"]
    assert "xt_test_python" not in tests
    parts = [select_tests.select(tests, part, 4) for part in range(1, 5)]
    assert sorted(target for part in parts for target in part) == sorted(tests)


def test_select_tests_command_line(tmp_path):
    description = tmp_path / "ctest.json"
    description.write_text(json.dumps(ctest_description()))
    files = ["--targets", str(tmp_path / "targets"), "--tests", str(tmp_path / "tests")]
    assert (
        select_tests.main([str(description), "--part", "1", "--of", "1", *files]) == 0
    )
    assert len((tmp_path / "targets").read_text().split()) == 6
    assert len((tmp_path / "tests").read_text().split()) == 7
    assert (
        select_tests.main([str(description), "--part", "7", "--of", "7", *files]) == 1
    )
    with pytest.raises(SystemExit):
        select_tests.main([str(description), "--part", "3", "--of", "2", *files])
