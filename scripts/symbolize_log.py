#!/usr/bin/env python3
"""Turn the stacks in a log of the Windows build into functions, files and lines.

The game's crash handler and its watchdog log stacks as offsets in the executable, such as ``manifold.exe+0x1a2b3c``
(see DEBUGGING.md). This prints the log with the function, file and line after each such frame, looked up in the debug
information of that build: the file ``manifold.debug`` that the Windows build leaves next to ``manifold.exe`` in its
build directory. It must be of the same build as the game that wrote the log: the debug information of another build,
also of the same commit, gives other functions and lines without a sign that they are wrong. The log's first line has
the id of its build, the time when the executable was linked, which the file has too, and the script stops if they
differ. A log without the id, as older versions of the game wrote, is taken as it is, with a warning, and so is one
of another build with ``--any-build``, for an executable whose header was written again after the build, e.g. by
``cmake --install --strip``.

Frames in other files, such as ``ntdll.dll+0x1234``, stay as they are. Needs ``addr2line`` and ``objdump`` of
MinGW-w64, which the package of the Windows compiler has.

Usage::

    scripts/symbolize_log.py manifold.log build-windows/manifold.debug
"""

import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

TOOL_PREFIX = "x86_64-w64-mingw32-"
FRAME = re.compile(r"^(\s*)manifold\.exe\+0x([0-9a-fA-F]+)\s*$")
# The id of the build in the line that starts the log, see log_start() in src/main.cpp.
BUILD_ID = re.compile(r"\] Manifold \S+ \(commit [^)]*build ([0-9a-f]{8})\)")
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


def file_build_id(debug_file: Path) -> int:
    """Read the time when the executable was linked from the header that its debug information keeps.

    :raises SystemExit: if the file can't be read or isn't of a Windows executable.
    """
    try:
        with debug_file.open("rb") as file:
            header = file.read(0x40)
            # The DOS header ends with the offset of the PE header, whose third field is the time.
            (offset,) = struct.unpack_from("<I", header, 0x3C)
            file.seek(offset)
            signature, _machine, _sections, time = struct.unpack("<4sHHI", file.read(12))
    except OSError as error:
        sys.exit(f"Can't read {debug_file}: {error}")
    except struct.error:
        sys.exit(f"{debug_file} isn't the debug information of a Windows executable")
    if header[:2] != b"MZ" or signature != b"PE\0\0":
        sys.exit(f"{debug_file} isn't the debug information of a Windows executable")
    return time


def check_build(lines: list[str], debug_file: Path, any_build: bool) -> None:
    """Stop if the log names another build than the one that the debug information is of; warn if it names none.

    An id of 0 is none: a linker that is told to leave the time out writes it.

    :param any_build: Whether another build only gives a warning.
    :raises SystemExit: if they differ and ``any_build`` isn't set, or the file can't be read, see file_build_id().
    """
    file_id = file_build_id(debug_file)
    log_id = next((int(match.group(1), 16) for line in lines[:20] if (match := BUILD_ID.search(line))), None)
    if not log_id or not file_id:
        print("Warning: the log doesn't name its build, so the debug information may be of another", file=sys.stderr)
    elif log_id != file_id:
        message = f"{debug_file} is of another build ({file_id:08x}) than the game that wrote the log ({log_id:08x})"
        if not any_build:
            sys.exit(f"{message}, so its functions and lines would be wrong (--any-build symbolizes anyway)")
        print(f"Warning: {message}", file=sys.stderr)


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

    :raises SystemExit: if a file can't be read, the debug information is of another build than the log (without
        ``--any-build``), or a tool fails, see check_build(), image_base() and symbolize(); also from argparse.
    """
    parser = argparse.ArgumentParser(
        description=(__doc__ or "").split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("log", type=Path, help="the log, e.g. manifold.log")
    parser.add_argument("debug_file", type=Path, help="manifold.debug of the build that wrote the log")
    parser.add_argument(
        "--any-build", action="store_true", help="only warn if the debug information is of another build than the log"
    )
    arguments = parser.parse_args()
    try:
        lines = arguments.log.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as error:
        sys.exit(f"Can't read {arguments.log}: {error}")
    if not arguments.debug_file.is_file():
        sys.exit(f"No such file: {arguments.debug_file}")
    check_build(lines, arguments.debug_file, arguments.any_build)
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
