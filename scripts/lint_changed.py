#!/usr/bin/env python3
"""Lints the changed sources, or all of them: the same checks as the `lint` target.

Checks the formatting of the changed sources with clang-format, then runs clang-tidy on the changed .cpp
files and on every .cpp file that includes a changed header, directly or through other headers.

By default, "changed" means different from HEAD: staged, unstaged and untracked files under src/ and
tests/. Use --base to compare with another commit, or name the files or folders to lint. If a .clang-tidy,
.clang-format or CMakeLists.txt file, or anything in external/ or cmake/, changed, all sources are linted,
since any of them may be affected. --all lints all sources, as the `lint` target does.

--shard K/N lints only the K-th of N shares of the files, so that N jobs can split the work, as CI does: each
file is checked by exactly one of them. A share takes every N-th file in the order of their paths, which spreads
the slow files evenly: in a measured lint of all sources, each of three shares took within 1% of a third of the
time.

Uses the tools found by CMake (see CMakeCache.txt in the build directory) and its compilation database,
so only files that are built are linted: tests only when MANIFOLD_BUILD_TESTS is on.

Usage::

    scripts/lint_changed.py                     # what changed since the last commit
    scripts/lint_changed.py --base HEAD~1       # also what the last commit changed
    scripts/lint_changed.py src/game.hpp        # this file, and the .cpp files that include it
    scripts/lint_changed.py src/level           # the files in this folder, and the .cpp files that include them
    scripts/lint_changed.py --all --shard 2/3   # the second of three shares of all sources
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import TypeVar

ROOT = Path(__file__).resolve().parent.parent
SOURCE_DIRS = ("src", "tests")
SOURCE_SUFFIXES = (".cpp", ".hpp")
# Changes to files with these names, anywhere, may affect the lint result of any source.
CONFIG_NAMES = (".clang-tidy", ".clang-format", "CMakeLists.txt")
# So may changes to files in these folders, e.g. the headers of third-party code.
CONFIG_DIRS = ("external", "cmake")
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)
T = TypeVar("T")


def git_lines(*args: str) -> list[str]:
    """Runs git in the repository and returns the lines of its output.

    :param args: Arguments of git, e.g. ``"diff", "--name-only"``.
    :returns: The non-empty lines of the output.
    :raises SystemExit: If git fails. Its error messages go to stderr.
    """
    result = subprocess.run(["git", *args], cwd=ROOT, stdout=subprocess.PIPE, text=True)  # Errors go to stderr.
    if result.returncode:
        sys.exit(f"git {' '.join(args)} failed")
    return [line for line in result.stdout.splitlines() if line]


def changed_files(base: str) -> list[str]:
    """The files that differ from a commit or are untracked.

    :param base: The commit to compare with, e.g. ``HEAD``.
    :returns: Paths relative to the repository, sorted.
    :raises SystemExit: If git fails, e.g. because ``base`` is not a commit.
    """
    untracked = git_lines("ls-files", "--others", "--exclude-standard")
    return sorted(set(git_lines("diff", "--name-only", base)) | set(untracked))


def named_files(names: list[str]) -> list[str]:
    """The named files and the files in the named folders, searched recursively.

    :param names: Paths of files or folders, relative to the current directory or absolute.
    :returns: Paths relative to the repository.
    :raises SystemExit: If a name does not exist or is outside the repository, so that a typo doesn't pass as
        clean.
    """
    paths = []
    for name in names:
        path = Path(name).resolve()
        if not path.exists():
            sys.exit(f"No such file or folder: {name}")
        if not path.is_relative_to(ROOT):
            sys.exit(f"Outside the repository: {name}")
        paths.extend(sorted(path.rglob("*")) if path.is_dir() else [path])
    return [str(path.relative_to(ROOT)) for path in paths if path.is_file()]


def is_config(name: str) -> bool:
    """Checks whether a change to a file may affect the lint result of any source.

    :param name: Path of the file, relative to the repository.
    :returns: Whether it is a lint or build configuration file, or in a folder with such files.
    """
    path = Path(name)
    return path.name in CONFIG_NAMES or path.parts[0] in CONFIG_DIRS


def all_sources() -> list[Path]:
    """All .cpp and .hpp files under the source directories."""
    return sorted(
        path
        for folder in SOURCE_DIRS
        for path in (ROOT / folder).rglob("*")
        if path.suffix in SOURCE_SUFFIXES and path.is_file()
    )


def resolve_include(name: str, including: Path) -> Path | None:
    """The source file that an ``#include "name"`` refers to.

    The name is looked up as the compiler does for quoted includes: first next to the including file, then in the
    source directories.

    :param name: The name in quotes.
    :param including: The file with the include.
    :returns: The absolute path of the included file, or ``None`` if it isn't one of ours, e.g. a library header.
    """
    for folder in (including.parent, *(ROOT / folder for folder in SOURCE_DIRS)):
        candidate = (folder / name).resolve()
        if candidate.is_file():
            return candidate
    return None


def translation_units(changed: set[Path], sources: list[Path]) -> set[Path]:
    """The .cpp files that need linting after some sources changed.

    :param changed: Absolute paths of the changed sources.
    :param sources: Absolute paths of all sources, searched for includes.
    :returns: The .cpp files among ``changed``, plus those that include a changed file, directly or not.
    """
    included_by: dict[Path, set[Path]] = {}
    for source in sources:
        for name in INCLUDE.findall(source.read_text(encoding="utf-8")):
            header = resolve_include(name, source)
            if header is not None:
                included_by.setdefault(header, set()).add(source)
    affected = set(changed)
    pending = list(changed)
    while pending:
        for includer in included_by.get(pending.pop(), set()):
            if includer not in affected:
                affected.add(includer)
                pending.append(includer)
    return {path for path in affected if path.suffix == ".cpp"}


def cmake_cache(build_dir: Path) -> dict[str, str]:
    """The entries of the CMake cache.

    :param build_dir: The CMake build directory.
    :returns: The values of the entries, by name without type.
    :raises SystemExit: If the build directory has no ``CMakeCache.txt``.
    """
    cache_file = build_dir / "CMakeCache.txt"
    if not cache_file.is_file():
        sys.exit(f"{cache_file} not found: configure first with cmake -S . -B build")
    entries = {}
    for line in cache_file.read_text(encoding="utf-8").splitlines():
        match = re.match(r"^([A-Za-z0-9_]+):[A-Z]+=(.*)$", line)
        if match:
            entries[match.group(1)] = match.group(2)
    return entries


def tool(cache: dict[str, str], name: str, package: str) -> str:
    """The path of a tool found by CMake.

    :param cache: The entries of the CMake cache, see :func:`cmake_cache`.
    :param name: The name of the cache entry with the tool's path, e.g. ``CLANG_FORMAT_EXE``.
    :param package: The apt package with the tool, for the hint when it's missing.
    :returns: The path of the tool.
    :raises SystemExit: If CMake didn't find the tool, with a hint on how to install it.
    """
    path = cache.get(name, "")
    if not path or path.endswith("-NOTFOUND"):
        sys.exit(f"{name} not found: sudo apt install {package}, then re-run cmake -S . -B build")
    return path


def parse_shard(text: str) -> tuple[int, int]:
    """Parses the value of ``--shard``.

    :param text: The value, ``K/N`` with ``1 <= K <= N``, e.g. ``2/3``.
    :returns: The index of the share, counted from 0, and the number of shares.
    :raises argparse.ArgumentTypeError: If the value is not of that form.
    """
    match = re.fullmatch(r"(\d+)/(\d+)", text)
    if not match or not 1 <= int(match.group(1)) <= int(match.group(2)):
        raise argparse.ArgumentTypeError(f"expected K/N with 1 <= K <= N, got {text!r}")
    return int(match.group(1)) - 1, int(match.group(2))


def share(items: list[T], shard: tuple[int, int]) -> list[T]:
    """The items of one share: every N-th item, starting with the K-th.

    :param items: All items, in a fixed order, e.g. sorted.
    :param shard: The index of the share, counted from 0, and the number of shares, see :func:`parse_shard`.
    :returns: The items of the share, in their order.
    """
    index, count = shard
    return items[index::count]


def main() -> int:
    """Lints the sources given on the command line, or the changed ones.

    :returns: The exit code: 0 if all checks passed, nonzero if clang-format or clang-tidy found an issue.
    :raises SystemExit: With code 2 if the arguments are wrong, or if git fails or the build directory isn't set
        up, see the other functions.
    """
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("files", nargs="*", help="files to lint instead of the changed ones")
    parser.add_argument("--base", default="HEAD", help="commit to compare with (default: HEAD)")
    parser.add_argument("--all", action="store_true", help="lint all sources, as the lint target does")
    parser.add_argument(
        "--shard",
        type=parse_shard,
        default=(0, 1),
        metavar="K/N",
        help="lint only the K-th of N shares of the files, e.g. 2/3 (default: 1/1, all of them)",
    )
    parser.add_argument("--build-dir", default=str(ROOT / "build"), help="CMake build directory (default: build)")
    args = parser.parse_args()
    if args.all and args.files:
        parser.error("--all lints all sources, so it takes no files")

    build_dir = Path(args.build_dir).resolve()
    cache = cmake_cache(build_dir)
    sources = all_sources()

    names = [] if args.all else named_files(args.files) if args.files else changed_files(args.base)
    if args.all:
        print("Linting all sources", flush=True)
        changed = set(sources)
    elif any(is_config(name) for name in names):
        print("Lint configuration or build changed: linting all sources", flush=True)
        changed = set(sources)
    else:
        changed = {(ROOT / name).resolve() for name in names} & set(sources)
    if not changed:
        print("No changed sources under src/ or tests/ to lint", flush=True)
        return 0

    to_format = share(sorted(str(path) for path in changed), args.shard)
    print(f"Checking formatting of {len(to_format)} file(s)", flush=True)
    clang_format = tool(cache, "CLANG_FORMAT_EXE", "clang-format")
    if to_format and subprocess.run([clang_format, "--dry-run", "--Werror", *to_format]).returncode:
        return 1

    database_file = build_dir / "compile_commands.json"
    if not database_file.is_file():
        sys.exit(f"{database_file} not found: build first with cmake --build build")
    entries = json.loads(database_file.read_text(encoding="utf-8"))
    database = {(Path(entry["directory"]) / entry["file"]).resolve() for entry in entries}
    units = translation_units(changed, sources)
    for skipped in sorted(units - database):
        print(f"Not in the compilation database, not linted: {skipped.relative_to(ROOT)}", flush=True)
    units = share(sorted(units & database, key=str), args.shard)
    if not units:
        print("No translation units to lint", flush=True)
        return 0
    listed = " ".join(str(unit.relative_to(ROOT)) for unit in units)
    print(f"Running clang-tidy on {len(units)} file(s): {listed}", flush=True)
    # run-clang-tidy takes regexes on paths in the compilation database; anchoring them keeps out other files.
    regexes = ["^" + re.escape(str(unit)) + "$" for unit in units]
    return subprocess.run(
        [
            tool(cache, "RUN_CLANG_TIDY_EXE", "clang-tidy"),
            "-quiet",
            "-clang-tidy-binary",
            tool(cache, "CLANG_TIDY_EXE", "clang-tidy"),
            "-p",
            str(build_dir),
            *regexes,
        ]
    ).returncode


if __name__ == "__main__":
    sys.exit(main())
