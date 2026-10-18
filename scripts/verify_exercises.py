#!/usr/bin/env python3
"""Validate exercise content and compile its deterministic C++ examples."""

import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "practice/exercises.json"
FIELDS = {
    "id", "title", "summary", "prompt", "code", "answerKind", "starter",
    "placeholder", "expectedOutput", "explanation", "checklist",
}


def fail(message):
    raise SystemExit(f"exercise verification failed: {message}")


def run(command, *, input_text=""):
    result = subprocess.run(command, input=input_text, text=True, capture_output=True)
    if result.returncode:
        fail(f"command failed ({' '.join(map(str, command))}):\n{result.stderr}")
    return result.stdout


def normalized(text):
    return " ".join(text.split())


def compile_and_run(source, directory, name, extra_flags=()):
    cpp = directory / f"{name}.cpp"
    binary = directory / name
    cpp.write_text(source)
    run(["c++", "-std=c++17", *extra_flags, str(cpp), "-o", str(binary)])
    return run([str(binary)])


def main():
    try:
        data = json.loads(DATA.read_text())
    except (OSError, json.JSONDecodeError) as error:
        fail(str(error))
    if data.get("version") != 1 or not isinstance(data.get("exercises"), list):
        fail("expected version 1 and exercises array")

    seen = set()
    exercises = data["exercises"]
    for exercise in exercises:
        missing = FIELDS - exercise.keys()
        if missing:
            fail(f"{exercise.get('id', '?')} missing fields: {sorted(missing)}")
        if exercise["id"] in seen:
            fail(f"duplicate ID {exercise['id']}")
        seen.add(exercise["id"])
        if exercise["answerKind"] not in {"output", "code", "explain"}:
            fail(f"{exercise['id']} has invalid answerKind")
        if not isinstance(exercise["checklist"], list) or not all(
            isinstance(item, str) for item in exercise["checklist"]
        ):
            fail(f"{exercise['id']} checklist must be strings")
        if exercise.get("judgeProblem"):
            fixture = ROOT / exercise["judgeProblem"]
            if not fixture.is_dir() or not list(fixture.glob("tests/*.out")):
                fail(f"{exercise['id']} judgeProblem missing fixture tests: {fixture}")

    compiler = subprocess.run(["c++", "--version"], capture_output=True, text=True)
    if compiler.returncode:
        fail("C++ compiler unavailable")
    with tempfile.TemporaryDirectory(prefix="dojo-exercises-") as temporary:
        temp = Path(temporary)
        checked = 0
        for exercise in exercises:
            if exercise["answerKind"] != "output":
                continue
            actual = compile_and_run(exercise["code"], temp, exercise["id"])
            if normalized(actual) != normalized(exercise["expectedOutput"]):
                fail(f"{exercise['id']} stdout mismatch\nactual:\n{actual}")
            checked += 1

        fixture = ROOT / "practice/exercises/vector-repair"
        reference = fixture / "reference.cpp"
        actual = compile_and_run(
            reference.read_text(), temp, "vector-repair",
            ("-fsanitize=address,undefined", "-fno-omit-frame-pointer"),
        )
        for input_path in sorted((fixture / "tests").glob("*.in")):
            expected_path = input_path.with_suffix(".out")
            if not expected_path.exists():
                fail(f"missing expected output for {input_path.name}")
            # This no-input fixture is compiled once and must match its test output.
            if normalized(actual) != normalized(expected_path.read_text()):
                fail(f"vector repair stdout mismatch for {input_path.name}: {actual!r}")

    print(f"Verified {len(exercises)} exercises; {checked} compiled output programs and sanitized vector fixture passed.")


if __name__ == "__main__":
    main()
