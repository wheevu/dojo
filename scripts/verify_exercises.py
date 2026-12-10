#!/usr/bin/env python3
"""Validate exercise content and compile its deterministic C++ examples."""

import json
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "practice/exercises.json"
MODULE_FIELDS = {"id", "title", "summary", "answerKind", "variants"}
VARIANT_FIELDS = {
    "id", "title", "prompt", "code", "starter",
    "placeholder", "expectedOutput", "explanation", "checklist",
}


def fail(message):
    raise SystemExit(f"exercise verification failed: {message}")


def run(command, *, input_text="", cwd=None):
    result = subprocess.run(command, input=input_text.encode("utf-8"), capture_output=True, cwd=cwd)
    stderr = result.stderr.decode("utf-8", "replace")
    stdout = result.stdout.decode("utf-8", "replace")
    if result.returncode:
        fail(f"command failed ({' '.join(map(str, command))}):\n{stderr}")
    return stdout


def normalized(text):
    return " ".join(text.split())


def read_exact(path):
    with path.open("r", encoding="utf-8", newline="") as handle:
        return handle.read()


def compile_and_run(source, directory, name, extra_flags=(), *, input_text=""):
    cpp = directory / f"{name}.cpp"
    binary = directory / name
    cpp.write_text(source)
    run(["c++", "-std=c++17", *extra_flags, str(cpp), "-o", str(binary)])
    return run([str(binary)], input_text=input_text, cwd=directory)


def try_compile_and_run(source, directory, name, extra_flags=(), *, input_text=""):
    """Run a starter that is expected to fail, without aborting the verifier."""
    cpp = directory / f"{name}.cpp"
    binary = directory / name
    cpp.write_text(source)
    build = subprocess.run(
        ["c++", "-std=c++17", *extra_flags, str(cpp), "-o", str(binary)],
        text=True, capture_output=True,
    )
    if build.returncode:
        return False, "", build.stderr
    result = subprocess.run([str(binary)], input=input_text.encode("utf-8"), capture_output=True, cwd=directory)
    return True, result.stdout.decode("utf-8", "replace"), result.stderr.decode("utf-8", "replace")


def main():
    try:
        data = json.loads(DATA.read_text())
    except (OSError, json.JSONDecodeError) as error:
        fail(str(error))
    if data.get("version") != 2 or not isinstance(data.get("modules"), list):
        fail("expected version 2 and modules array")

    modules = data["modules"]
    if not modules:
        fail("expected at least one module")

    module_ids = set()
    variant_ids = set()
    variants = []
    for module in modules:
        missing = MODULE_FIELDS - module.keys()
        if missing:
            fail(f"{module.get('id', '?')} module missing fields: {sorted(missing)}")
        module_id = module["id"]
        if not isinstance(module_id, str) or not module_id:
            fail("module id must be a non-empty string")
        if module_id in module_ids:
            fail(f"duplicate module ID {module_id}")
        module_ids.add(module_id)
        if module["answerKind"] not in {"output", "code", "explain"}:
            fail(f"{module_id} has invalid answerKind")
        if not isinstance(module["title"], str) or not module["title"].strip():
            fail(f"{module_id} has no title")
        if not isinstance(module["summary"], str) or not module["summary"].strip():
            fail(f"{module_id} has no summary")
        if not isinstance(module["variants"], list) or not module["variants"]:
            fail(f"{module_id} has no variants")
        for index, variant in enumerate(module["variants"]):
            missing = VARIANT_FIELDS - variant.keys()
            if missing:
                fail(f"{module_id} variant {index + 1} missing fields: {sorted(missing)}")
            variant_id = variant["id"]
            if not isinstance(variant_id, str) or not variant_id:
                fail(f"{module_id} variant {index + 1} has no id")
            if variant_id in variant_ids:
                fail(f"duplicate variant ID {variant_id}")
            variant_ids.add(variant_id)
            if index == 0 and variant_id != module_id:
                fail(f"{module_id} must keep its row id on its first variant")
            if index > 0 and variant_id == module_id:
                fail(f"{module_id} uses its row id on more than one variant")
            if not isinstance(variant["checklist"], list) or not all(
                isinstance(item, str) for item in variant["checklist"]
            ):
                fail(f"{variant_id} checklist must be strings")
            if variant.get("judgeProblem"):
                fixture = ROOT / variant["judgeProblem"]
                if not fixture.is_dir() or not list(fixture.glob("tests/*.out")):
                    fail(f"{variant_id} judgeProblem missing fixture tests: {fixture}")
            variants.append((module, variant))

    compiler = subprocess.run(["c++", "--version"], capture_output=True, text=True)
    if compiler.returncode:
        fail("C++ compiler unavailable")
    with tempfile.TemporaryDirectory(prefix="dojo-exercises-") as temporary:
        temp = Path(temporary)
        checked = 0
        for module, variant in variants:
            if module["answerKind"] != "output":
                continue
            actual = compile_and_run(variant["code"], temp, variant["id"])
            if normalized(actual) != normalized(variant["expectedOutput"]):
                fail(f"{variant['id']} stdout mismatch\nactual:\n{actual}")
            checked += 1

        fixtures_checked = 0
        for module, variant in variants:
            judge_problem = variant.get("judgeProblem")
            if not judge_problem:
                continue
            fixture = ROOT / judge_problem
            reference = fixture / "reference.cpp"
            if not reference.exists():
                # Harness fixtures are exercised by judge --selftest and the app tests.
                continue
            tests = sorted((fixture / "tests").glob("*.in"))
            if not tests:
                fail(f"{variant['id']} fixture has no tests")
            expected_outputs = []
            for input_path in tests:
                expected_path = input_path.with_suffix(".out")
                if not expected_path.exists():
                    fail(f"missing expected output for {input_path.name}")
                expected = read_exact(expected_path)
                actual = compile_and_run(
                    reference.read_text(), temp, f"{variant['id']}-reference-{input_path.stem}",
                    ("-fsanitize=address,undefined", "-fno-omit-frame-pointer"),
                    input_text=read_exact(input_path),
                )
                if normalized(actual) != normalized(expected):
                    fail(f"{variant['id']} reference mismatch for {input_path.name}: {actual!r}")
                expected_outputs.append(normalized(expected))
            starter = variant.get("starter", "").strip()
            if starter:
                for index, input_path in enumerate(tests):
                    ok, stdout, stderr = try_compile_and_run(
                        starter, temp, f"{variant['id']}-starter-{input_path.stem}",
                        ("-fsanitize=address,undefined", "-fno-omit-frame-pointer"),
                        input_text=read_exact(input_path),
                    )
                    if ok and not stderr.strip() and normalized(stdout) == expected_outputs[index]:
                        fail(f"{variant['id']} starter already matches the reference output")
            fixtures_checked += 1

    print(
        f"Verified {len(modules)} modules and {len(variants)} variants; "
        f"{checked} compiled output programs and {fixtures_checked} sanitized fixtures passed."
    )


if __name__ == "__main__":
    main()
