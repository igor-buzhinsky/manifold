#!/usr/bin/env python3
"""Turn the stacks in a log of the Windows build into functions, files and lines.

The game's crash handler and its watchdog log stacks as offsets in the executable, such as ``manifold.exe+0x1a2b3c``
(see DEBUGGING.md). This prints the log with the function, file and line after each such frame, looked up in the debug
information of that build: the file ``manifold.debug`` that the Windows build leaves next to ``manifold.exe`` in its
build directory. It must be of the same build as the game that wrote the log, whose first line names its commit.

Frames in other files, such as ``ntdll.dll+0x1234``, stay as they are. Needs ``addr2line`` and ``objdump`` of
MinGW-w64, which the package of the Windows compiler has.

Usage::

    scripts/symbolize_log.py manifold.log build-windows/manifold.debug
"""

import argparse
import re
import subprocess
import sys
from pathlib import Path

TOOL_PREFIX = "x86_64-w64-mingw32-"
FRAME = re.compile(r"^(\s*)manifold\.exe\+0x([0-9a-fA-F]+)\s*$")
# A frame in any file, or one that is in none.
ANY_FRAME = re.compile(r"^\s+(\S+\+)?0x[0-9a-fA-F]+\s*$")


def run_tool(name: str, arguments: list[str]) -> subprocess.CompletedProcess[str]:
    """Run a tool of MinGW-w64's binutils and capture its output.

    :raises SystemExit: if the tool can't be started, e.g. since it isn't installed.
    """
    try:
        return subprocess.run([TOOL_PREFIX + name, *arguments], capture_output=True, text=True, check=False)
    except OSError as error:
        sys.exit(f"Can't run {TOOL_PREFIX}{name}, of the package binutils-mingw-w64-x86-64: {error}")


def image_base(debug_file: Path) -> int:
    """Read the address that the executable's offsets count from.

    :raises SystemExit: if ``objdump`` fails or its output doesn't name the address.
    """
    result = run_tool("objdump", ["-p", str(debug_file)])
    match = re.search(r"^ImageBase\s+([0-9a-fA-F]+)", result.stdout, re.MULTILINE)
    if result.returncode != 0 or match is None:
        sys.exit(f"Can't read the image base of {debug_file}: {result.stderr.strip()}")
    return int(match.group(1), 16)


def symbolize(offsets: list[int], debug_file: Path, base: int) -> list[str]:
    """Look up the functions, files and lines of offsets in the executable, one text for each.

    Functions that the compiler inlined at an offset are joined with "inlined by".

    :raises SystemExit: if ``addr2line`` fails.
    """
    if not offsets:
        return []
    addresses = [hex(base + offset) for offset in offsets]
    # -p prints each address on one line, with its inlined callers on further lines that start with a space.
    result = run_tool("addr2line", ["-f", "-C", "-i", "-p", "-a", "-e", str(debug_file), *addresses])
    if result.returncode != 0:
        sys.exit(f"addr2line failed: {result.stderr.strip()}")
    texts: list[str] = []
    for line in result.stdout.splitlines():
        if line.startswith("0x"):
            texts.append(line.split(": ", 1)[1] if ": " in line else line)
        elif texts:
            texts[-1] += " " + line.strip().replace("(inlined by)", "inlined by")
    if len(texts) != len(offsets):
        sys.exit(f"addr2line gave {len(texts)} answers for {len(offsets)} addresses")
    return texts


def main() -> None:
    """Print the log with its frames of the executable symbolized.

    :raises SystemExit: if a file can't be read or a tool fails, see image_base() and symbolize().
    """
    parser = argparse.ArgumentParser(
        description=(__doc__ or "").split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("log", type=Path, help="the log, e.g. manifold.log")
    parser.add_argument("debug_file", type=Path, help="manifold.debug of the build that wrote the log")
    arguments = parser.parse_args()
    try:
        lines = arguments.log.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as error:
        sys.exit(f"Can't read {arguments.log}: {error}")
    if not arguments.debug_file.is_file():
        sys.exit(f"No such file: {arguments.debug_file}")
    matches = [FRAME.match(line) for line in lines]
    # The first frame of a stack is where the thread was. The others are where their functions go on after a call,
    # which may be the next line or, after a call that never returns, another function: one byte back is in the call.
    offsets = [
        int(match.group(2), 16) - (1 if index > 0 and ANY_FRAME.match(lines[index - 1]) else 0)
        for index, match in enumerate(matches)
        if match
    ]
    texts = iter(symbolize(offsets, arguments.debug_file, image_base(arguments.debug_file)))
    for line, match in zip(lines, matches, strict=True):
        print(f"{line.rstrip()}  {next(texts)}" if match else line)


if __name__ == "__main__":
    main()
