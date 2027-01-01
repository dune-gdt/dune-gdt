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

"""Turn the results of the sanitizer builds into GitHub issues (see .github/workflows/sanitizers.yml).

Two subcommands:

* ``summarize`` runs at the end of each build job. It reads the JUnit file written by
  ``ctest --output-junit``, extracts the sanitizer reports from the output of the failed tests and
  writes everything worth reporting to one JSON file.
* ``update-issues`` runs once, after all build jobs. It merges those JSON files and keeps one open
  issue per build: created on the first failure, commented on for each further one and closed once
  the build passes again.

Everything taken from a build log is untrusted: it only ever reaches GitHub as the body of an API
request, inside of code blocks and with all @mentions broken up (see ``sanitize_text``).

stdlib only. Needs the gh CLI and GH_TOKEN for ``update-issues``.
"""

import argparse
import json
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

LABEL = "sanitizer"
LABEL_COLOR = "d93f0b"
LABEL_DESCRIPTION = "Reported by the weekly sanitizer builds"

# GitHub rejects anything above 65536 characters
MAX_BODY_LENGTH = 60000
MAX_LINE_LENGTH = 240
MAX_TRACE_LINES = 16
MAX_LISTED_TESTS = 50

REPORT_START = re.compile(
    r"==\d+==\s?(?:ERROR|WARNING): (?P<tool>\w+Sanitizer)|^WARNING: (?P<tsan>ThreadSanitizer)"
)
RUNTIME_ERROR = re.compile(
    r"^(?P<location>\S+:\d+(?::\d+)?): runtime error: (?P<message>.*)$"
)
SUMMARY = re.compile(r"^SUMMARY: (?P<text>\w+Sanitizer: .*)$")
LEAK = re.compile(r"^(?P<kind>Direct|Indirect) leak of ")
FUNCTION = re.compile(r"^\s*#\d+ 0x[0-9a-f]+ in (?P<function>.+?) \(?/")
ALLOCATOR = re.compile(
    r"operator new|(__interceptor_)?(malloc|calloc|realloc|strdup|posix_memalign|aligned_alloc)\b"
)
FRAME = re.compile(
    r"^\s*#\d+ 0x[0-9a-f]+ (?:in (?P<function>.*?) )?(?P<location>/\S+?:\d+(?::\d+)?)$"
)
ADDRESS = re.compile(r"\b0x[0-9a-f]+\b")


# ---------------------------------------------------------------------------------------------
# summarize
# ---------------------------------------------------------------------------------------------


def _relative(path, root):
    prefix = root.rstrip("/") + "/"
    return path.removeprefix(prefix)


def _relative_text(text, root):
    return text.replace(root.rstrip("/") + "/", "")


def _is_own_code(path, root):
    """Whether a source location belongs to this repository rather than to one of its dependencies."""
    relative = _relative(path, root)
    return relative != path and not re.search(
        r"(^|/)(vcpkg_installed|\.vcpkg-root)/", relative
    )


def _own_frame(lines, root):
    """Location of the innermost stack frame which lies in this repository, None if there is none."""
    for line in lines:
        match = FRAME.match(line)
        if match and _is_own_code(match["location"], root):
            return _relative(match["location"], root)
    return None


def _allocating_function(lines):
    """Innermost function which is not an allocator itself, for stack traces without any of our own code."""
    for line in lines:
        match = FUNCTION.match(line)
        if match and not ALLOCATOR.match(match["function"]):
            return f"in {match['function'][:120]}"
    return "at an unknown location"


def _shorten(lines, root):
    lines = [_relative_text(line.rstrip(), root) for line in lines]
    lines = [
        line if len(line) <= MAX_LINE_LENGTH else line[:MAX_LINE_LENGTH] + " [...]"
        for line in lines
    ]
    if len(lines) > MAX_TRACE_LINES:
        lines = [*lines[:MAX_TRACE_LINES], "[...]"]
    return "\n".join(lines)


def _leaks(lines, root):
    """Split one LeakSanitizer report into its leaks: each is a finding of its own."""
    blocks = []
    for line in lines:
        if LEAK.match(line):
            blocks.append([line])
        elif blocks and line.strip():
            if SUMMARY.match(line):
                break
            blocks[-1].append(line)
    # an indirect leak is only reachable from another leaked object, and goes away together with it
    direct = [block for block in blocks if LEAK.match(block[0])["kind"] == "Direct"]
    for block in direct or blocks:
        where = _own_frame(block[1:], root)
        where = f"at {where}" if where else _allocating_function(block[1:])
        yield {
            "title": f"LeakSanitizer: memory leak, allocated {where}",
            "trace": _shorten(block, root),
        }


def extract_findings(output, root):
    """Return the distinct sanitizer reports in the output of one test as a list of title/trace dicts."""
    findings = {}

    def add(finding):
        findings.setdefault(finding["title"], finding)

    def finish(report):
        first = report[0]
        runtime_error = RUNTIME_ERROR.match(first)
        if runtime_error:
            message = ADDRESS.sub("0x...", runtime_error["message"])
            where = _relative(runtime_error["location"], root)
            add(
                {
                    "title": f"UndefinedBehaviorSanitizer: {message[:200]} at {where}",
                    "trace": _shorten(report, root),
                }
            )
            return
        if "LeakSanitizer" in first:
            leaks = list(_leaks(report, root))
            for leak in leaks:
                add(leak)
            if leaks:
                return
        summary = SUMMARY.match(report[-1])
        if summary:
            title = summary["text"]
        else:
            # without a summary the report is cut off
            title = first
        where = _own_frame(report, root)
        if where and where not in _relative_text(title, root):
            # found in a header of a dependency or of the standard library
            title += f", reached from {where}"
        title = ADDRESS.sub(
            "0x...", re.sub(r"==\d+==", "", _relative_text(title, root))
        )
        add({"title": title[:MAX_LINE_LENGTH], "trace": _shorten(report, root)})

    report = None
    for line in output.splitlines():
        if report is None:
            if REPORT_START.search(line) or RUNTIME_ERROR.match(line):
                report = [line]
            continue
        report.append(line)
        if SUMMARY.match(line):
            finish(report)
            report = None
    if report is not None:
        finish(report)
    return list(findings.values())


def read_junit(path, root):
    """Return (number of tests which ran, list of failed tests) of a file written by ctest --output-junit."""
    ran = 0
    failed = []
    for case in ET.parse(path).getroot().iter("testcase"):
        status = case.get("status")
        if status == "disabled":
            continue
        if status == "run":
            ran += 1
            continue
        message = ""
        for tag in ("failure", "error", "skipped"):
            element = case.find(tag)
            if element is not None:
                message = element.get("message") or ""
                break
        if status != "notrun":
            ran += 1
        elif message.startswith("SKIP_"):
            # the test itself asked to be skipped
            continue
        output = case.findtext("system-out") or ""
        failed.append(
            {
                "name": case.get("name") or "unknown",
                "reason": message or status or "unknown",
                "findings": extract_findings(output, root),
            }
        )
    return ran, failed


def summarize(build, shard, steps, junit, root):
    """Collect everything ``update-issues`` needs to know about one build job."""
    # a failed test step is only a problem of the build itself if it did not deliver any results
    problems = [
        f"step '{name}': {outcome}"
        for name, outcome in steps.items()
        if name != "test" and outcome != "success"
    ]
    ran, failed = 0, []
    if junit is not None and junit.is_file():
        try:
            ran, failed = read_junit(junit, root)
        except ET.ParseError as error:
            problems.append(f"the test results are unreadable: {error}")
    elif not problems:
        problems.append("there are no test results")
    test_outcome = steps.get("test", "success")
    if not problems:
        if test_outcome not in ("success", "failure"):
            problems.append(f"step 'test': {test_outcome}")
        elif test_outcome == "failure" and not failed:
            problems.append("step 'test' failed, but none of the tests did")
        elif ran == 0:
            problems.append("no test was run")
    return {
        "build": build,
        "shard": shard,
        "problems": problems,
        "ran": ran,
        "failed": failed,
    }


# ---------------------------------------------------------------------------------------------
# update-issues
# ---------------------------------------------------------------------------------------------


def sanitize_text(text):
    """Make untrusted text safe to be put into a code span or block."""
    text = "".join(c for c in text if c in "\n\t" or c.isprintable())
    # a zero width space, mentions are not expected to work in code anyway
    return text.replace("@", "@\u200b")


def code_block(text):
    text = sanitize_text(text)
    longest = max((len(run) for run in re.findall(r"`+", text)), default=0)
    fence = "`" * max(3, longest + 1)
    return f"{fence}\n{text}\n{fence}"


def code_span(text):
    return "`" + sanitize_text(text).replace("`", "'").replace("\n", " ") + "`"


def merge(build, expected_shards, reports):
    """Merge the reports of all jobs of one build. A job without a report counts as a problem."""
    by_shard = {
        report["shard"]: report for report in reports if report["build"] == build
    }
    problems, failed, ran = [], [], 0
    for shard in range(1, expected_shards + 1):
        report = by_shard.get(shard)
        if report is None:
            problems.append(
                f"job {shard} of {expected_shards}: no report, it was cancelled or ran out of time"
            )
            continue
        problems += [
            f"job {shard} of {expected_shards}: {problem}"
            for problem in report["problems"]
        ]
        failed += report["failed"]
        ran += report["ran"]
    return {"build": build, "problems": problems, "ran": ran, "failed": failed}


def distinct_findings(failed):
    """Return [(finding, names of the tests which report it)], most frequent first."""
    findings = {}
    for test in failed:
        for finding in test["findings"]:
            findings.setdefault(finding["title"], (finding, []))[1].append(test["name"])
    return sorted(findings.values(), key=lambda entry: -len(entry[1]))


def headline(result):
    parts = []
    if result["failed"]:
        findings = len(distinct_findings(result["failed"]))
        parts.append(
            f"{len(result['failed'])} failed tests, {findings} distinct findings"
        )
    if result["problems"]:
        parts.append("the build did not finish")
    return "; ".join(parts) or "passed"


def render(result, commit, run_url):
    """Describe a failed build in Markdown, within the size limit of GitHub."""
    sections = [
        f"**{headline(result)}** ({result['ran']} tests run)",
        f"Commit {commit}, [workflow run]({run_url}). The complete logs are attached to the run as artifacts.",
    ]
    if result["problems"]:
        sections.append(
            "### Broken run\n\nThese are failures of the build itself, not findings of the sanitizers. "
            "Some tests may not have been run.\n\n"
            + "\n".join(
                f"- {code_span(problem)}"
                for problem in result["problems"][:MAX_LISTED_TESTS]
            )
        )

    findings = distinct_findings(result["failed"])
    other = [test for test in result["failed"] if not test["findings"]]
    if other:
        listed = [
            f"- {code_span(test['name'])}: {code_span(test['reason'])}"
            for test in other[:MAX_LISTED_TESTS]
        ]
        if len(other) > MAX_LISTED_TESTS:
            listed.append(f"- and {len(other) - MAX_LISTED_TESTS} more")
        sections.append(
            "### Failed tests without a sanitizer report\n\n" + "\n".join(listed)
        )
    if findings:
        sections.append("### Findings")

    body = "\n\n".join(sections)
    for index, (finding, tests) in enumerate(findings):
        names = ", ".join(code_span(name) for name in tests[:5])
        if len(tests) > 5:
            names += f" and {len(tests) - 5} more"
        section = f"{index + 1}. {code_span(finding['title'])}\n\nReported by {names}.\n\n{code_block(finding['trace'])}"
        # leaves room for the note below
        if len(body) + len(section) > MAX_BODY_LENGTH - 200:
            body += f"\n\n{len(findings) - index} more findings do not fit in here, see the artifacts of the run."
            break
        body += "\n\n" + section
    return body


class GitHub:
    """The few calls of the GitHub API we need, by means of the gh CLI."""

    def __init__(self, repository):
        self.prefix = f"repos/{repository}"

    def request(self, method, path, payload=None):
        command = ["gh", "api", "--method", method, f"{self.prefix}/{path}"]
        if payload is not None:
            command += ["--input", "-"]
        result = subprocess.run(
            command,
            input=None if payload is None else json.dumps(payload),
            stdout=subprocess.PIPE,
            text=True,
            check=True,
        )
        return json.loads(result.stdout) if result.stdout.strip() else None


def marker(build):
    return f"<!-- sanitizer-build: {build} -->"


def find_issue(github, build):
    """Return the open issue of a build, None if there is none."""
    page = 1
    while True:
        issues = github.request(
            "GET",
            f"issues?labels={LABEL}&state=open&direction=asc&per_page=100&page={page}",
        )
        for issue in issues:
            # only the first line counts: the rest of the body contains untrusted text
            first_line = (issue.get("body") or "").split("\n", 1)[0].strip()
            if "pull_request" not in issue and first_line == marker(build):
                return issue
        if len(issues) < 100:
            return None
        page += 1


def ensure_label(github):
    page = 1
    while True:
        labels = github.request("GET", f"labels?per_page=100&page={page}")
        if any(label["name"] == LABEL for label in labels):
            return
        if len(labels) < 100:
            break
        page += 1
    github.request(
        "POST",
        "labels",
        {"name": LABEL, "color": LABEL_COLOR, "description": LABEL_DESCRIPTION},
    )


def update_issue(github, result, commit, run_url):
    """Create, comment on or close the issue of one build. Returns what was done."""
    build = result["build"]
    issue = find_issue(github, build)
    if not result["failed"] and not result["problems"]:
        if issue is None:
            return f"{build}: passed, there is no open issue"
        number = issue["number"]
        body = f"Passed again: {result['ran']} tests at {commit}, [workflow run]({run_url})."
        github.request("POST", f"issues/{number}/comments", {"body": body})
        github.request(
            "PATCH",
            f"issues/{number}",
            {"state": "closed", "state_reason": "completed"},
        )
        return f"{build}: passed, closed #{number}"

    body = render(result, commit, run_url)
    if issue is not None:
        number = issue["number"]
        github.request("POST", f"issues/{number}/comments", {"body": body})
        return f"{build}: {headline(result)}, commented on #{number}"
    ensure_label(github)
    intro = (
        f"The scheduled `{build}` sanitizer build of `main` fails. Further failures are added as comments, and the "
        "issue is closed automatically once the build passes again. See the section on sanitizers in `AGENTS.md` for "
        "how to reproduce a finding locally."
    )
    created = github.request(
        "POST",
        "issues",
        {
            "title": f"Sanitizer build {build} fails",
            "body": f"{marker(build)}\n{intro}\n\n{body}",
            "labels": [LABEL],
        },
    )
    return f"{build}: {headline(result)}, created #{created['number']}"


def parse_builds(text):
    """Parse "asan-ubsan=3 tsan=2" into {"asan-ubsan": 3, "tsan": 2}."""
    builds = {}
    for item in text.split():
        name, _, shards = item.partition("=")
        builds[name] = int(shards)
    if not builds:
        raise ValueError("no build given")
    return builds


def _key_value(text):
    name, separator, value = text.partition("=")
    if not separator:
        raise argparse.ArgumentTypeError(f"'{text}' is not of the form name=value")
    return name, value


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    commands = parser.add_subparsers(dest="command", required=True)

    command = commands.add_parser(
        "summarize", help="write the JSON report of one build job"
    )
    command.add_argument("--build", required=True)
    command.add_argument("--shard", type=int, required=True)
    command.add_argument(
        "--step",
        type=_key_value,
        action="append",
        default=[],
        help="name=outcome of a step",
    )
    command.add_argument("--junit", type=Path)
    command.add_argument(
        "--root", required=True, help="the source directory, to shorten paths"
    )
    command.add_argument("--output", type=Path, required=True)

    command = commands.add_parser(
        "update-issues", help="create, update or close the issues"
    )
    command.add_argument(
        "--reports",
        type=Path,
        required=True,
        help="searched recursively for report-*.json",
    )
    command.add_argument(
        "--builds",
        type=parse_builds,
        required=True,
        help='expected builds: "name=number of jobs ..."',
    )
    command.add_argument("--repository", required=True)
    command.add_argument("--commit", required=True)
    command.add_argument("--run-url", required=True)
    command.add_argument(
        "--dry-run", action="store_true", help="print the issue texts instead"
    )
    args = parser.parse_args(argv)

    if args.command == "summarize":
        report = summarize(
            args.build, args.shard, dict(args.step), args.junit, args.root
        )
        args.output.write_text(json.dumps(report, indent=1))
        print(
            f"{args.build}, job {args.shard}: {headline(report)} ({report['ran']} tests run)"
        )
        for finding, tests in distinct_findings(report["failed"]):
            print(f"  {len(tests)}x {finding['title']}")
        return 0

    reports = [
        json.loads(path.read_text())
        for path in sorted(args.reports.rglob("report-*.json"))
    ]
    for build, shards in args.builds.items():
        result = merge(build, shards, reports)
        if args.dry_run:
            print(
                f"# {build}: {headline(result)}\n\n{render(result, args.commit, args.run_url)}\n"
            )
        else:
            print(
                update_issue(GitHub(args.repository), result, args.commit, args.run_url)
            )
    return 0


if __name__ == "__main__":
    sys.exit(main())
