#!/usr/bin/env python3
"""Pre-flight verification and GitHub publisher for Plasma RTOS.

Usage examples:
  python3 push_to_github.py --dry-run
  python3 push_to_github.py -m "Initial Plasma RTOS release for MS32 and Nucleus SoC"
  python3 push_to_github.py --owner utkarsh --repo plasma --visibility public
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent

REQUIRED_FILES = (
    "LICENSE",
    "NOTICE",
    ".gitignore",
    "README.md",
    "PROGRESS.md",
    "Makefile",
    "pyproject.toml",
    "docs/ARCHITECTURE_AND_ECOSYSTEM.md",
    "docs/KERNEL_AND_MPU_DESIGN.md",
    "docs/DRIVER_AND_MIDDLEWARE_MANUAL.md",
    "docs/PORTING_AND_FPGA_HIL_GUIDE.md",
    "docs/VERIFICATION_PLAN.md",
    "include/plasma_config.h",
    "include/plasma_kernel.h",
    "include/plasma_mpu.h",
    "include/plasma_sync.h",
    "include/plasma_timer.h",
    "include/plasma_event.h",
    "include/plasma_health.h",
    "include/plasma_diag.h",
    "include/plasma_flash_kv.h",
    "include/plasma_bus_drv.h",
    "include/plasma_shell.h",
    "arch/ms32/include/ms32_csr.h",
    "arch/ms32/include/ms32_abi.h",
    "arch/ms32/include/ms32_intrinsics.h",
    "arch/ms32/include/ms32_equ.inc",
    "arch/ms32/include/nucleus_mmap.h",
)

REQUIRED_GITIGNORE_PATTERNS = (
    "build/",
    "*.o",
    "*.a",
    "*.elf",
    "*.bin",
    "*.hex",
    "*.mi",
    "*.ms32x",
    "obj_dir/",
    "impl/",
    "*.fs",
    "*.vcd",
    "*.vvp",
    "__pycache__/",
)

FORBIDDEN_UNIGNORED_EXTENSIONS = (
    ".o",
    ".a",
    ".so",
    ".elf",
    ".bin",
    ".hex",
    ".mi",
    ".ms32x",
    ".fs",
    ".vvp",
    ".vcd",
    ".pyc",
)


def run(
    cmd: list[str],
    *,
    capture: bool = False,
    check: bool = True,
    env: dict[str, str] | None = None,
) -> subprocess.CompletedProcess[str]:
    print("+", " ".join(cmd))
    return subprocess.run(
        cmd,
        cwd=ROOT,
        text=True,
        capture_output=capture,
        check=check,
        env=env,
    )


def _find_command(name: str) -> str | None:
    found = shutil.which(name)
    if found is None and name == "gh":
        for candidate in (Path.home() / ".local" / "bin" / "gh", Path.home() / "bin" / "gh"):
            if candidate.is_file() and os.access(candidate, os.X_OK):
                return str(candidate)
    return found


def resolve_command(name: str) -> str:
    found = _find_command(name)
    if found is None:
        raise SystemExit(f"Error: required tool '{name}' was not found in PATH.")
    return found


def ensure_command(name: str) -> None:
    _ = resolve_command(name)


def check_governance_and_hygiene() -> None:
    for rel in REQUIRED_FILES:
        path = ROOT / rel
        if not path.is_file() or path.stat().st_size == 0:
            raise SystemExit(f"Error: required file missing or empty: {rel}")

    gitignore_text = (ROOT / ".gitignore").read_text(encoding="utf-8")
    missing_patterns = [p for p in REQUIRED_GITIGNORE_PATTERNS if p not in gitignore_text]
    if missing_patterns:
        raise SystemExit(f"Error: .gitignore is missing required ignore rules: {missing_patterns}")


def run_preflight_tests() -> None:
    print("Running Plasma RTOS pre-flight verification suite...")
    run([sys.executable, "-m", "pytest", "-v"])


def _check_staged_paths(paths: list[str]) -> None:
    bad = [
        p
        for p in paths
        if p.endswith(FORBIDDEN_UNIGNORED_EXTENSIONS)
        or p.startswith("build/")
        or "/obj_dir/" in f"/{p}"
        or "/impl/" in f"/{p}"
    ]
    if bad:
        raise SystemExit(f"Error: build/binary artifacts would be tracked despite .gitignore: {bad}")


def dry_run_preview() -> None:
    if (ROOT / ".git").exists():
        res = run(["git", "add", "-n", "-A"], capture=True)
        lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
        staged_paths = [
            ln[5:-1] for ln in lines if ln.startswith("add '") and ln.endswith("'")
        ]
        tracked = [p for p in run(["git", "ls-files"], capture=True).stdout.splitlines() if p]
        _check_staged_paths(staged_paths + tracked)
        if lines:
            print(f"[dry-run] Verified .gitignore cleanly filters artifacts; {len(staged_paths)} file(s) would be staged:")
            for ln in lines[:40]:
                print(" ", ln)
            if len(lines) > 40:
                print(f"  ... ({len(lines) - 40} more files)")
        else:
            print("(No untracked or modified non-ignored files pending staging)")
        return

    with tempfile.TemporaryDirectory() as tmp_git:
        tmp_path = Path(tmp_git) / "gitdir"
        env = dict(os.environ)
        env["GIT_DIR"] = str(tmp_path)
        env["GIT_WORK_TREE"] = str(ROOT)
        run(["git", "init", "-q"], env=env)
        res = run(["git", "add", "-n", "-A"], capture=True, env=env)
        lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
        staged_paths = [
            ln[5:-1] for ln in lines if ln.startswith("add '") and ln.endswith("'")
        ]
        _check_staged_paths(staged_paths)
        print(f"[dry-run] Verified .gitignore cleanly filters build/binary artifacts; {len(staged_paths)} source files would be staged:")
        for ln in lines[:40]:
            print(" ", ln)
        if len(lines) > 40:
            print(f"  ... ({len(lines) - 40} more files)")


def _fetch_gh_user_profile(gh_bin: str | None) -> dict[str, str]:
    """Fetch authenticated GitHub user profile (login, name, email) via `gh api user`."""
    if gh_bin is None:
        return {}
    res = run(
        [gh_bin, "api", "user", "--jq", "{login: .login, name: .name, id: .id, email: .email}"],
        capture=True,
        check=False,
    )
    if res.returncode != 0 or not res.stdout.strip():
        return {}
    try:
        data = json.loads(res.stdout)
    except json.JSONDecodeError:
        return {}

    login = (data.get("login") or "").strip()
    name = (data.get("name") or login).strip()
    email = (data.get("email") or "").strip()
    uid = data.get("id")

    if not email and login:
        email = f"{uid}+{login}@users.noreply.github.com" if uid else f"{login}@users.noreply.github.com"
    return {"login": login, "name": name, "email": email}


def ensure_git_repo(branch: str, git_name: str | None, git_email: str | None) -> None:
    if not (ROOT / ".git").exists():
        run(["git", "init", "-b", branch])
    else:
        cur = run(["git", "branch", "--show-current"], capture=True).stdout.strip()
        if cur != branch:
            has_head = run(["git", "rev-parse", "--verify", "HEAD"], capture=True, check=False).returncode == 0
            if has_head:
                run(["git", "checkout", "-B", branch])
            else:
                run(["git", "symbolic-ref", "HEAD", f"refs/heads/{branch}"])

    if git_name:
        run(["git", "config", "user.name", git_name])
    if git_email:
        run(["git", "config", "user.email", git_email])

    cur_name = run(["git", "config", "user.name"], capture=True, check=False).stdout.strip()
    cur_email = run(["git", "config", "user.email"], capture=True, check=False).stdout.strip()

    if not cur_name or not cur_email:
        gh_profile = _fetch_gh_user_profile(_find_command("gh"))
        if not cur_name and gh_profile.get("name"):
            cur_name = gh_profile["name"]
            run(["git", "config", "user.name", cur_name])
        if not cur_email and gh_profile.get("email"):
            cur_email = gh_profile["email"]
            run(["git", "config", "user.email", cur_email])
        if cur_name and cur_email:
            print(f"Auto-configured local git identity from gh: {cur_name} <{cur_email}>")

    if (not cur_name or not cur_email) and sys.stdin.isatty():
        if not cur_name:
            entered = input("Enter Git user.name: ").strip()
            if entered:
                cur_name = entered
                run(["git", "config", "user.name", cur_name])
        if not cur_email:
            entered = input("Enter Git user.email: ").strip()
            if entered:
                cur_email = entered
                run(["git", "config", "user.email", cur_email])

    if not cur_name or not cur_email:
        raise SystemExit(
            "Error: git user.name and user.email could not be resolved automatically.\n"
            'Authenticate `gh auth login`, pass `--git-name "Your Name" --git-email "you@example.com"`, '
            "or run `git config --global user.name` / `user.email`."
        )


def stage_and_commit(message: str) -> None:
    run(["git", "add", "-A"])
    tracked = [p for p in run(["git", "ls-files"], capture=True).stdout.splitlines() if p]
    _check_staged_paths(tracked)
    has_head = run(["git", "rev-parse", "--verify", "HEAD"], capture=True, check=False).returncode == 0
    status = run(["git", "status", "--porcelain"], capture=True).stdout.strip()
    if status or not has_head:
        if not status and not has_head:
            raise SystemExit("Error: no trackable files found to commit.")
        run(["git", "commit", "-m", message])
    else:
        print("Working tree clean; no new changes to commit.")


def push_with_gh(repo_name: str, owner: str | None, remote: str, branch: str, visibility: str) -> None:
    gh_bin = resolve_command("gh")
    auth = run([gh_bin, "auth", "status"], check=False, capture=True)
    if auth.returncode != 0:
        raise SystemExit("Error: GitHub CLI is not authenticated. Run `gh auth login` and retry.")

    resolved_owner = owner
    if not resolved_owner:
        who = run([gh_bin, "api", "user", "-q", ".login"], check=False, capture=True)
        resolved_owner = who.stdout.strip() or None

    target = f"{resolved_owner}/{repo_name}" if resolved_owner else repo_name
    remotes = [r.strip() for r in run(["git", "remote"], capture=True).stdout.splitlines() if r.strip()]
    if remote in remotes:
        run(["git", "push", "-u", remote, branch])
        return

    view = run([gh_bin, "repo", "view", target], check=False, capture=True)
    if view.returncode == 0:
        url = f"https://github.com/{target}.git"
        run(["git", "remote", "add", remote, url])
        run(["git", "push", "-u", remote, branch])
    else:
        run([gh_bin, "repo", "create", target, f"--{visibility}", "--source=.", f"--remote={remote}", "--push"])


def main() -> int:
    parser = argparse.ArgumentParser(description="Pre-flight verify and push Plasma RTOS to GitHub.")
    parser.add_argument("-m", "--message", default="Initial Plasma RTOS release for MS32 & Nucleus SoC", help="Git commit message")
    parser.add_argument("--branch", default="main", help="Target Git branch (default: main)")
    parser.add_argument("--remote", default="origin", help="Git remote name (default: origin)")
    parser.add_argument("--owner", default=None, help="GitHub username or organization (optional)")
    parser.add_argument("--repo", default="plasma", help="GitHub repository name (default: plasma)")
    parser.add_argument("--visibility", choices=("public", "private"), default="public", help="GitHub visibility if creating new repo")
    parser.add_argument("--git-name", default=None, help="Set local git user.name")
    parser.add_argument("--git-email", default=None, help="Set local git user.email")
    parser.add_argument("--skip-tests", action="store_true", help="Skip pre-flight pytest suite")
    parser.add_argument("--dry-run", action="store_true", help="Validate governance, tests & .gitignore without modifying .git or pushing")
    args = parser.parse_args()

    ensure_command("git")
    check_governance_and_hygiene()
    if not args.skip_tests:
        run_preflight_tests()

    if args.dry_run:
        dry_run_preview()
        print("Dry run complete; repository not modified or pushed.")
        return 0

    ensure_git_repo(args.branch, args.git_name, args.git_email)
    stage_and_commit(args.message)
    push_with_gh(args.repo, args.owner, args.remote, args.branch, args.visibility)
    print(f"Successfully published Plasma RTOS to GitHub ({args.repo} / {args.branch}).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
