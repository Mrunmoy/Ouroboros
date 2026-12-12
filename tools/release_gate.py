# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

"""Decide whether an Ouroboros commit may be published.

This module does not create tags or GitHub Releases. The release workflow
calls it, and the local tests feed it fixture JSON instead of the GitHub API.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any


def load_json_list(path: str | None) -> list[dict[str, Any]]:
    """Load a JSON list. An empty path yields an empty list."""
    if not path:
        return []
    payload = json.loads(Path(path).read_text(encoding="utf-8"))
    if not isinstance(payload, list):
        raise ValueError(f"{path} must contain a JSON list")
    return payload


def _field(record: dict[str, Any], *names: str) -> Any:
    """Return the first present field. Accepts the gate names and the gh CLI names."""
    for name in names:
        if name in record and record.get(name) not in (None, ""):
            return record.get(name)
    return None


def _is_successful_main_push(run: dict[str, Any], sha: str) -> bool:
    """True when this CI record is a green push of sha on main."""
    name = run.get("name")
    path = run.get("path")
    if name is not None and name != "CI":
        return False
    if path is not None and not str(path).endswith("/ci.yml") and path != "ci.yml":
        return False
    return (
        _field(run, "head_sha", "headSha") == sha
        and _field(run, "head_branch", "headBranch") == "main"
        and run.get("event") == "push"
        and run.get("conclusion") == "success"
    )


def _base_ref(pull: dict[str, Any]) -> str:
    """Return the pull request base branch from either JSON shape."""
    named = _field(pull, "baseRefName")
    if isinstance(named, str) and named:
        return named
    base = pull.get("base") or {}
    ref = base.get("ref")
    return ref if isinstance(ref, str) else ""


def _merged_to_main(pulls: list[dict[str, Any]], sha: str) -> bool:
    """True when sha is the merge commit of a pull request into main."""
    for pull in pulls:
        merged_at = _field(pull, "merged_at", "mergedAt")
        if not merged_at:
            continue
        if _base_ref(pull) != "main":
            continue
        merge = pull.get("mergeCommit") or {}
        merge_sha = _field(pull, "merge_commit_sha") or merge.get("oid")
        if merge_sha != sha:
            continue
        return True
    return False


def decide(
    event: str,
    sha: str,
    *,
    ci_conclusion: str = "",
    ci_event: str = "",
    ci_head_branch: str = "",
    ci_repository: str = "",
    repository: str = "",
    pulls: list[dict[str, Any]] | None = None,
    runs: list[dict[str, Any]] | None = None,
) -> tuple[bool, str]:
    """Return whether sha may be published, and a short reason."""
    if not sha:
        return False, "missing commit"
    pulls = pulls or []
    runs = runs or []

    if event == "workflow_dispatch":
        if any(_is_successful_main_push(run, sha) for run in runs):
            return True, "successful CI push on main for the selected commit"
        return False, "no successful CI push on main for the selected commit"

    if event != "workflow_run":
        return False, f"unsupported event {event}"
    if ci_conclusion != "success":
        return False, "CI conclusion is not success"
    if ci_event != "push":
        return False, "CI event is not a push to main"
    if ci_head_branch != "main":
        return False, "CI did not run on main"
    if repository and ci_repository and ci_repository != repository:
        return False, "CI ran for a different repository"
    if _merged_to_main(pulls, sha):
        return True, "merged pull request targeting main"
    return False, "no merged pull request targeting main for this commit"


def main(argv: list[str] | None = None) -> int:
    """Print should_release and release_sha. Exit 0 after a decision."""
    parser = argparse.ArgumentParser(description="Decide whether a commit may be released.")
    parser.add_argument("--event", required=True)
    parser.add_argument("--sha", required=True)
    parser.add_argument("--ci-conclusion", default="")
    parser.add_argument("--ci-event", default="")
    parser.add_argument("--ci-head-branch", default="")
    parser.add_argument("--ci-repository", default="")
    parser.add_argument("--repository", default="")
    parser.add_argument("--pulls-json", default="")
    parser.add_argument("--runs-json", default="")
    args = parser.parse_args(argv)

    allowed, reason = decide(
        args.event,
        args.sha,
        ci_conclusion=args.ci_conclusion,
        ci_event=args.ci_event,
        ci_head_branch=args.ci_head_branch,
        ci_repository=args.ci_repository,
        repository=args.repository,
        pulls=load_json_list(args.pulls_json),
        runs=load_json_list(args.runs_json),
    )
    print(f"should_release={'true' if allowed else 'false'}")
    print(f"release_sha={args.sha}")
    print(f"reason={reason}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
