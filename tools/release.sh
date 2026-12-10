#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
#
# Local packaging and release-gate checks. package and gate do not push.
# trigger creates the GitHub release only when publication is authorised and
# the exact commit already has a successful CI push on main. It does not move
# an existing tag.

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "${ROOT_DIR}"

usage() {
    cat <<'EOF'
Usage: ./tools/release.sh [command]

Commands:
  package       Configure, install, and write dist/ouroboros-<version>.tar.gz plus SHA-256
  next-version  Print the next tag from include/ouroboros/version.hpp
  list          List local tags
  check         Confirm version files agree and the publish switch is off
  gate          Decide release eligibility. Used by CI. Does not publish
  trigger       Dispatch a GitHub release only when OUROBOROS_RELEASE_PUBLISH=1
  help          Show this message
EOF
}

version_tag() {
    python3 - <<'PY'
import re
from pathlib import Path
text = Path("include/ouroboros/version.hpp").read_text()
major = re.search(r"k_major\s*=\s*(\d+)", text).group(1)
minor = re.search(r"k_minor\s*=\s*(\d+)", text).group(1)
patch = re.search(r"k_patch\s*=\s*(\d+)", text).group(1)
print(f"v{major}.{minor}.{patch}")
PY
}

cmd_package() {
    local tag
    tag="$(version_tag)"
    local prefix="${ROOT_DIR}/build/package-root"
    rm -rf "${prefix}" dist
    mkdir -p dist
    cmake -S . -B build/package -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=20 \
        -DOUROBOROS_BUILD_EXAMPLES=OFF
    cmake --install build/package --prefix "${prefix}" --component ouroboros
    tar --sort=name --mtime='UTC 2026-12-10 00:00:00' --owner=0 --group=0 \
        -C "${prefix}" -cf - . | gzip -n > "dist/ouroboros-${tag}.tar.gz"
    sha256sum "dist/ouroboros-${tag}.tar.gz" | tee "dist/ouroboros-${tag}.tar.gz.sha256"
    echo "[release] Local archive only. Nothing was tagged or published."
}

cmd_check() {
    local tag
    tag="$(version_tag)"
    grep -q "VERSION 2.0.0" CMakeLists.txt
    grep -q "k_major = 2" include/ouroboros/version.hpp
    grep -q "k_minor = 0" include/ouroboros/version.hpp
    grep -q "k_patch = 0" include/ouroboros/version.hpp
    if [[ "${OUROBOROS_RELEASE_PUBLISH:-}" == "1" ]]; then
        echo "[release] OUROBOROS_RELEASE_PUBLISH is set. trigger would attempt publication."
    else
        echo "[release] Publication is disabled. ${tag} is the proposed tag and has not been created."
    fi
    python3 - <<'PY'
import json, subprocess, tempfile, os
from pathlib import Path
sha = "abc123"
runs = [{"name": "CI", "path": ".github/workflows/ci.yml", "head_sha": sha,
         "head_branch": "main", "event": "push", "conclusion": "success"}]
pulls = [{"merged_at": "2026-01-01T00:00:00Z", "merge_commit_sha": sha,
          "base": {"ref": "main"}}]
root = Path("build/release-gate")
root.mkdir(parents=True, exist_ok=True)
(root / "runs.json").write_text(json.dumps(runs))
(root / "pulls.json").write_text(json.dumps(pulls))
env = os.environ.copy()
env.update({
    "OUROBOROS_RELEASE_EVENT": "workflow_dispatch",
    "OUROBOROS_RELEASE_SHA": sha,
    "OUROBOROS_CI_RUNS_JSON": str(root / "runs.json"),
})
out = subprocess.check_output(["./tools/release.sh", "gate"], env=env, text=True)
if "should_release=true" not in out:
    raise SystemExit(out)
env["OUROBOROS_CI_RUNS_JSON"] = ""
env["OUROBOROS_RELEASE_EVENT"] = "workflow_run"
env["OUROBOROS_CI_CONCLUSION"] = "success"
env["OUROBOROS_CI_EVENT"] = "pull_request"
env["OUROBOROS_CI_HEAD_BRANCH"] = "feature"
out = subprocess.check_output(["./tools/release.sh", "gate"], env=env, text=True)
if "should_release=false" not in out:
    raise SystemExit(out)
print("[release] Gate fixtures passed.")
PY
}

cmd_gate() {
    local event="${OUROBOROS_RELEASE_EVENT:-}"
    local sha="${OUROBOROS_RELEASE_SHA:-}"
    if [[ -z ${event} || -z ${sha} ]]; then
        echo "Error: gate requires OUROBOROS_RELEASE_EVENT and OUROBOROS_RELEASE_SHA" >&2
        exit 1
    fi
    python3 tools/release_gate.py \
        --event "${event}" \
        --sha "${sha}" \
        --ci-conclusion "${OUROBOROS_CI_CONCLUSION:-}" \
        --ci-event "${OUROBOROS_CI_EVENT:-}" \
        --ci-head-branch "${OUROBOROS_CI_HEAD_BRANCH:-}" \
        --ci-repository "${OUROBOROS_CI_REPOSITORY:-}" \
        --repository "${GITHUB_REPOSITORY:-}" \
        --pulls-json "${OUROBOROS_PULLS_JSON:-}" \
        --runs-json "${OUROBOROS_CI_RUNS_JSON:-}"
}

cmd_trigger() {
    if [[ "${OUROBOROS_RELEASE_PUBLISH:-}" != "1" ]]; then
        echo "Refusing to publish. Set OUROBOROS_RELEASE_PUBLISH=1 only after explicit owner approval." >&2
        exit 1
    fi
    local sha tag
    sha="$(git rev-parse HEAD)"
    tag="$(version_tag)"
    if git rev-parse -q --verify "refs/tags/${tag}" >/dev/null; then
        echo "Refusing to move existing tag ${tag}." >&2
        exit 1
    fi
    if git rev-parse -q --verify "refs/tags/v1.0.0" >/dev/null; then
        local published
        published="$(git rev-parse v1.0.0)"
        if [[ ${published} != "df296508079fc47de9775cf9f027ac03c9cdbae9" ]]; then
            echo "Refusing to publish. v1.0.0 is not the published tag." >&2
            exit 1
        fi
    fi
    gh run list --workflow ci.yml --commit "${sha}" --branch main --json name,headSha,headBranch,event,conclusion \
        > build/release-runs.json
    python3 - <<'PY'
import json
from pathlib import Path
src = Path("build/release-runs.json")
rows = []
for run in json.loads(src.read_text() or "[]"):
    rows.append({
        "name": run.get("name"),
        "path": ".github/workflows/ci.yml",
        "head_sha": run.get("headSha"),
        "head_branch": run.get("headBranch"),
        "event": run.get("event"),
        "conclusion": run.get("conclusion"),
    })
src.write_text(json.dumps(rows))
PY
    local decision
    decision="$(OUROBOROS_RELEASE_EVENT=workflow_dispatch OUROBOROS_RELEASE_SHA="${sha}" \
        OUROBOROS_CI_RUNS_JSON=build/release-runs.json ./tools/release.sh gate)"
    printf '%s\n' "${decision}"
    if ! grep -q '^should_release=true$' <<<"${decision}"; then
        echo "Refusing to publish ${sha}. The release gate did not accept it." >&2
        exit 1
    fi
    cmd_package
    gh release create "${tag}" \
        --target "${sha}" \
        --title "${tag}" \
        --notes-file docs/ENDURANCE.md \
        "dist/ouroboros-${tag}.tar.gz" \
        "dist/ouroboros-${tag}.tar.gz.sha256"
    echo "[release] Published ${tag} at ${sha}. v1.0.0 was not moved."
}

cmd="${1:-help}"
case "${cmd}" in
    package) cmd_package ;;
    next-version) version_tag ;;
    list) git tag --list ;;
    check) cmd_check ;;
    gate) cmd_gate ;;
    trigger) cmd_trigger ;;
    help|-h|--help) usage ;;
    *) usage; exit 2 ;;
esac
