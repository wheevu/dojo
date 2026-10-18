#!/usr/bin/env python3
"""Verify every C++ block in the dojo lesson bank.

Block tags say how a block must behave, and this script enforces it:

  ```cpp            must compile, link, run, and match its documented output
  ```cpp no-run     must compile, but running it is unsafe, so syntax-check only
  ```cpp fail       must NOT compile
  ```cpp fragment   illustrative snippet, not compiled

A ```cpp block must be followed by an `Expected output:` line and a ```text
fence, and the real stdout must match what that fence claims.
"""

from __future__ import annotations

import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
LESSONS = ROOT / "practice" / "lessons" / "cpp"
CXX = "clang++"
STD = ["-std=c++17", "-Wall", "-Wextra", "-g"]
LINK = [*STD, "-pthread"]

BLOCK = re.compile(
    r"^```cpp(?P<tag>[^\n]*)\n(?P<body>.*?)^```$",
    re.DOTALL | re.MULTILINE,
)
EXPECTED = re.compile(
    r"^Expected output:[ \t]*\n+```text\n(?P<body>.*?)^```$",
    re.DOTALL | re.MULTILINE,
)


def blocks(text: str) -> list[tuple[str, str, int]]:
    """Return (tag, body, line) for every C++ fence in a lesson."""
    out = []
    for m in BLOCK.finditer(text):
        tag = (m.group("tag") or "").strip()
        line = text[: m.start()].count("\n") + 1
        out.append((tag, m.group("body"), line, m.end()))
    return out


def run(cmd: list[str], cwd: pathlib.Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        cmd, cwd=cwd, capture_output=True, text=True, timeout=180
    )


def check(path: pathlib.Path) -> list[str]:
    text = path.read_text()
    failures: list[str] = []

    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = pathlib.Path(tmp)
        binary = tmpdir / "a.out"

        for idx, (tag, body, line, end) in enumerate(blocks(text), start=1):
            label = f"{path.name}:{line} [{tag or 'cpp'}]"

            if tag == "fragment":
                continue

            src = tmpdir / f"{path.stem}_{idx}.cpp"
            src.write_text(body)

            if tag == "fail":
                proc = run([CXX, *STD, "-fsyntax-only", str(src)], tmpdir)
                if proc.returncode == 0:
                    failures.append(f"{label} COMPILED but must not compile")
                continue

            if tag == "no-run":
                proc = run([CXX, *STD, "-fsyntax-only", str(src)], tmpdir)
                if proc.returncode != 0:
                    failures.append(
                        f"{label} failed to compile:\n{proc.stderr[:1200]}"
                    )
                continue

            proc = run([CXX, *LINK, str(src), "-o", str(binary)], tmpdir)
            if proc.returncode != 0:
                failures.append(f"{label} failed to build:\n{proc.stderr[:1500]}")
                continue

            proc = run([str(binary)], tmpdir)
            if proc.returncode != 0:
                failures.append(
                    f"{label} exited {proc.returncode}:\n"
                    f"{proc.stdout[:400]}\n{proc.stderr[:400]}"
                )
                continue

            exp = EXPECTED.search(text[end:])
            if not exp:
                failures.append(f"{label} no 'Expected output:' block follows it")
                continue

            expected = exp.group("body").strip("\n").splitlines()
            actual = proc.stdout.strip("\n").splitlines()
            if actual != expected:
                failures.append(
                    f"{label} stdout mismatch\n"
                    f"  expected: {expected}\n"
                    f"  actual:   {actual}"
                )

    return failures


def main() -> int:
    files = sorted(LESSONS.glob("C*.md"))
    if not files:
        print(f"no lessons found in {LESSONS}")
        return 1

    total = 0
    all_failures: list[str] = []
    for f in files:
        n = len([b for b in blocks(f.read_text()) if b[0] != "fragment"])
        total += n
        f_failures = check(f)
        all_failures += f_failures
        status = "ok" if not f_failures else f"FAIL ({len(f_failures)})"
        print(f"{f.name}: {n} checked blocks -> {status}")

    print(f"\n{total} checked blocks across {len(files)} lessons")
    if all_failures:
        print("\n".join(["", "=" * 70, *all_failures]))
        return 1
    print(
        "all lesson code blocks compile, run, and match their documented output"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
