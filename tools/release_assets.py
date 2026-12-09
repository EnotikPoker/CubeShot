#!/usr/bin/env python3
"""Validate release identity, assemble checksums, and publish a complete GitHub Release."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ARCHIVES = ("CubeShot-windows-x64.zip", "CubeShot-linux-x64.tar.gz")


def command(*args):
    return subprocess.check_output(args, cwd=ROOT, text=True).strip()


def project_version():
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    version = re.search(r"project\(CubeShot VERSION (\d+\.\d+\.\d+)\b", text)[1]
    if json.loads((ROOT / "vcpkg.json").read_text())["version-semver"] != version:
        raise RuntimeError("CMake and vcpkg versions differ")
    return version


def validate_tag(tag):
    if tag != "v" + project_version():
        raise RuntimeError("Release tag must match the project version")
    if command("git", "rev-parse", tag + "^{commit}") != command("git", "rev-parse", "HEAD"):
        raise RuntimeError("Checkout does not match release tag")
    subprocess.check_call(["git", "fetch", "--no-tags", "origin",
                           "refs/heads/main:refs/remotes/origin/main"], cwd=ROOT)
    subprocess.check_call(["git", "merge-base", "--is-ancestor", "HEAD", "origin/main"], cwd=ROOT)



def verified_run(sha):
    """Reuse only a successful push build of this exact commit in this repository."""
    repository = os.environ["GITHUB_REPOSITORY"]
    def api(path):
        return json.loads(command("gh", "api", f"repos/{repository}/{path}"))
    runs = api(f"actions/workflows/build.yml/runs?head_sha={sha}&status=success&event=push&per_page=100")
    expected = {f"CubeShot-Linux-{project_version()}", f"CubeShot-Windows-{project_version()}"}
    required = {
        "build (ubuntu-22.04, x64-linux)": "Verify Linux archive on clean Ubuntu 22.04 and 24.04",
        "build (windows-2022, x64-windows)": "Verify Windows player archive",
    }
    for run in runs["workflow_runs"]:
        if (run["head_sha"] != sha or run["event"] != "push" or
                run["status"] != "completed" or run["conclusion"] != "success" or
                run["path"] != ".github/workflows/build.yml"):
            continue
        jobs = api(f"actions/runs/{run['id']}/jobs?per_page=100")["jobs"]
        by_name = {job["name"]: job for job in jobs}
        for name, archive_check in required.items():
            job = by_name.get(name, {})
            steps = {step["name"]: step["conclusion"] for step in job.get("steps", [])}
            if (job.get("conclusion") != "success" or
                    any(steps.get(step) != "success" for step in
                        ("Build", "Test", "Test packaging and release safeguards", archive_check,
                         "Upload verified player archive"))):
                break
            if name.startswith("build (ubuntu") and steps.get("Build and test without SDL") != "success":
                break
        else:
            artifacts = api(f"actions/runs/{run['id']}/artifacts?per_page=100")["artifacts"]
            present = {a["name"] for a in artifacts if not a["expired"] and a["size_in_bytes"] > 0}
            if expected <= present:
                return str(run["id"])
    return ""


def payload_metadata(archive):
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as source:
            return json.loads(source.read("CubeShot/PACKAGE.json"))
    with tarfile.open(archive) as source:
        return json.load(source.extractfile("CubeShot/PACKAGE.json"))


def checksums(directory):
    version = project_version()
    lines = []
    for name in ARCHIVES:
        source = directory / name
        metadata = payload_metadata(source)
        expected_platform = "windows-x64" if name.endswith(".zip") else "linux-x64"
        if (metadata["version"] != version or not metadata["release_eligible"] or
                metadata["platform"] != expected_platform):
            raise RuntimeError(f"{name}: wrong version, platform or development build")
        lines.append(hashlib.sha256(source.read_bytes()).hexdigest() + "  " + name + "\n")
    (directory / "SHA256SUMS.txt").write_text("".join(lines), encoding="ascii")


def publish(directory, tag):
    validate_tag(tag)
    checksums(directory)
    existing = subprocess.run(["gh", "release", "view", tag, "--json", "isDraft"],
                              cwd=ROOT, text=True, capture_output=True)
    if existing.returncode == 0:
        if not json.loads(existing.stdout)["isDraft"]:
            raise RuntimeError("Release is already public; existing published assets will not be replaced")
    else:
        subprocess.check_call(["gh", "release", "create", tag, "--draft", "--verify-tag",
                               "--title", f"CubeShot {project_version()}", "--generate-notes"], cwd=ROOT)
    assets = [directory / name for name in (*ARCHIVES, "SHA256SUMS.txt")]
    subprocess.check_call(["gh", "release", "upload", tag, *map(str, assets), "--clobber"], cwd=ROOT)
    uploaded = json.loads(command("gh", "release", "view", tag, "--json", "assets"))["assets"]
    expected = {p.name: p.stat().st_size for p in assets}
    if {a["name"]: a["size"] for a in uploaded} != expected:
        raise RuntimeError("Draft assets are incomplete; release will stay unpublished")
    subprocess.check_call(["gh", "release", "edit", tag, "--draft=false", "--latest"], cwd=ROOT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="operation", required=True)
    sub.add_parser("version")
    sub.add_parser("validate-tag").add_argument("tag")
    sub.add_parser("verified-run").add_argument("sha")
    sub.add_parser("checksums").add_argument("directory", type=Path)
    publication = sub.add_parser("publish")
    publication.add_argument("directory", type=Path)
    publication.add_argument("tag")
    args = parser.parse_args()
    if args.operation == "version":
        print(project_version())
    elif args.operation == "validate-tag":
        validate_tag(args.tag)
    elif args.operation == "verified-run":
        print("run_id=" + verified_run(args.sha))
    elif args.operation == "checksums":
        checksums(args.directory.resolve())
    else:
        publish(args.directory.resolve(), args.tag)


if __name__ == "__main__":
    main()
