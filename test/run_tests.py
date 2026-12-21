#!/usr/bin/env python3
"""Staged black-box automated test runner for Scheme-Pro."""

from __future__ import annotations

import argparse
import difflib
import os
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CASES_ROOT = Path(__file__).resolve().parent / "cases"

ANALYZER_COMPAT_KINDS = frozenset({
    "OK",
    "Literal",
    "Quote",
    "Variable",
    "If",
    "Define",
    "Set",
    "Call",
    "Lambda",
    "Sequence",
})


@dataclass(frozen=True)
class StageConfig:
    """Metadata describing a test stage and its supported drivers."""

    name: str
    subdir: str
    input_ext: str
    oj_mode: str
    default_driver: str
    supports_repl: bool


STAGES: tuple[StageConfig, ...] = (
    StageConfig("reader", "01_reader", ".in", "READER", "oj", False),
    StageConfig("analyzer", "02_analyzer", ".in", "ANALYZER", "oj", False),
    StageConfig("evaluator", "03_evaluator", ".scm", "EVALUATOR", "repl", True),
    StageConfig("expander", "04_expander", ".scm", "INTEGRATION", "repl", True),
    StageConfig("integration", "05_integration", ".scm", "INTEGRATION", "oj", True),
)
STAGE_BY_NAME = {stage.name: stage for stage in STAGES}


@dataclass(frozen=True)
class TestCase:
    """A single test case input/answer file pair."""

    stage: StageConfig
    name: str
    input_path: Path
    answer_path: Path


@dataclass
class CaseFailure:
    """Structured failure details for diagnostics."""

    reason: str
    diff_lines: list[str]
    returncode: int | None = None
    stderr_preview: str = ""


def normalize_lines(text: str) -> list[str]:
    """Normalize CRLF line endings and split into lines."""
    return text.replace("\r\n", "\n").replace("\r", "\n").splitlines()


def discover_cases(stage: StageConfig, name_filter: str | None) -> list[TestCase]:
    """Find sorted test cases in a stage directory matching optional filter."""
    stage_dir = CASES_ROOT / stage.subdir
    if not stage_dir.is_dir():
        return []
    cases: list[TestCase] = []
    for input_path in sorted(stage_dir.glob(f"*{stage.input_ext}")):
        answer_path = input_path.with_suffix(".ans")
        if not answer_path.is_file():
            raise FileNotFoundError(f"Missing .ans file for {input_path}")
        case_id = f"{stage.name}/{input_path.stem}"
        if name_filter and name_filter not in case_id:
            continue
        cases.append(TestCase(stage, input_path.stem, input_path, answer_path))
    return cases


def detect_repl_prompt(repl_exe: Path, timeout: float) -> str:
    """Detect whether the REPL prints a line-leading prompt when stdin is a pipe."""
    try:
        proc = subprocess.run(
            [str(repl_exe)],
            input="42\n",
            text=True,
            capture_output=True,
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired):
        return ""
    for line in normalize_lines(proc.stdout):
        if line.endswith("42"):
            return line[:-2]
    return ""


def strip_repl_prompts(stdout_text: str, prompt: str) -> list[str]:
    """Strip leading REPL prompts and trailing prompt-only lines from stdout."""
    raw_lines = normalize_lines(stdout_text)
    if not prompt:
        return raw_lines
    trimmed_prompt = prompt.rstrip()
    cleaned: list[str] = []
    for raw in raw_lines:
        if raw == "":
            cleaned.append("")
            continue
        line = raw
        while line.startswith(prompt):
            line = line[len(prompt):]
        if line == "" or (trimmed_prompt and line == trimmed_prompt):
            continue
        cleaned.append(line)
    return cleaned


def unified_diff(expected: list[str], actual: list[str]) -> list[str]:
    """Produce a readable unified diff between expected and actual stdout lines."""
    return list(
        difflib.unified_diff(
            expected,
            actual,
            fromfile="expected",
            tofile="actual",
            lineterm="",
        )
    )


def compare_oj_output(
    case: TestCase,
    ans_lines: list[str],
    proc: subprocess.CompletedProcess[str],
    compat_master_analyzer: bool,
) -> CaseFailure | None:
    """Validate OJ-driver stdout, stderr, and exit status."""
    expected = ["ERROR" if line == "@ERROR" else line for line in ans_lines]
    actual = normalize_lines(proc.stdout)

    if proc.returncode != 0:
        return CaseFailure(
            reason=f"Process exited with non-zero code {proc.returncode}",
            diff_lines=unified_diff(expected, actual),
            returncode=proc.returncode,
            stderr_preview=proc.stderr.strip(),
        )
    if proc.stderr.strip():
        return CaseFailure(
            reason="OJ driver produced unexpected output on stderr",
            diff_lines=unified_diff(expected, actual),
            returncode=proc.returncode,
            stderr_preview=proc.stderr.strip(),
        )

    if case.stage.name == "analyzer" and compat_master_analyzer:
        if len(expected) == len(actual) and all(
            (exp == act) or (exp == "OK" and act in ANALYZER_COMPAT_KINDS)
            for exp, act in zip(expected, actual)
        ):
            return None
        return CaseFailure(
            reason="Output mismatch (compat-master-analyzer enabled)",
            diff_lines=unified_diff(expected, actual),
            returncode=proc.returncode,
        )

    if actual != expected:
        return CaseFailure(
            reason="Output mismatch",
            diff_lines=unified_diff(expected, actual),
            returncode=proc.returncode,
        )
    return None


def compare_repl_output(
    ans_lines: list[str],
    proc: subprocess.CompletedProcess[str],
    prompt: str,
) -> CaseFailure | None:
    """Validate REPL stdout (ignoring prompts), stderr diagnostics, and exit status."""
    expected_stdout = [line for line in ans_lines if line != "@ERROR"]
    expected_errors = sum(1 for line in ans_lines if line == "@ERROR")
    actual_stdout = strip_repl_prompts(proc.stdout, prompt)
    stderr_lines = [line for line in normalize_lines(proc.stderr) if line.strip()]

    if proc.returncode != 0:
        return CaseFailure(
            reason=f"REPL exited with non-zero code {proc.returncode}",
            diff_lines=unified_diff(expected_stdout, actual_stdout),
            returncode=proc.returncode,
            stderr_preview=proc.stderr.strip(),
        )
    if actual_stdout != expected_stdout:
        return CaseFailure(
            reason="REPL stdout mismatch",
            diff_lines=unified_diff(expected_stdout, actual_stdout),
            returncode=proc.returncode,
            stderr_preview=proc.stderr.strip(),
        )
    if expected_errors == 0 and stderr_lines:
        return CaseFailure(
            reason="Expected no errors, but REPL wrote to stderr",
            diff_lines=[],
            returncode=proc.returncode,
            stderr_preview=proc.stderr.strip(),
        )
    if expected_errors > 0 and len(stderr_lines) < expected_errors:
        return CaseFailure(
            reason=(
                f"Expected at least {expected_errors} error line(s) on stderr, "
                f"got {len(stderr_lines)}"
            ),
            diff_lines=[],
            returncode=proc.returncode,
            stderr_preview=proc.stderr.strip(),
        )
    return None


def repro_command(case: TestCase, driver: str, exe_path: Path) -> str:
    """Format a copy-pasteable shell command to manually reproduce a test case."""
    try:
        rel_in = case.input_path.relative_to(ROOT)
    except ValueError:
        rel_in = case.input_path
    try:
        rel_exe = exe_path.resolve().relative_to(ROOT)
        exe_str = f"./{rel_exe}" if "/" not in str(rel_exe) else f"./{rel_exe}"
    except ValueError:
        exe_str = str(exe_path)

    if driver == "repl" or case.stage.input_ext == ".in":
        return f"{exe_str} < {rel_in}"
    return f"{{ echo {case.stage.oj_mode}; cat {rel_in}; }} | {exe_str}"


def run_case(
    case: TestCase,
    driver: str,
    exe_path: Path,
    timeout: float,
    prompt: str,
    compat_master_analyzer: bool,
) -> CaseFailure | None:
    """Execute one test case against the chosen driver and check its output."""
    raw_input = case.input_path.read_text(encoding="utf-8")
    ans_lines = normalize_lines(case.answer_path.read_text(encoding="utf-8"))

    if driver == "oj" and case.stage.input_ext == ".scm":
        stdin_data = f"{case.stage.oj_mode}\n{raw_input}"
        if not stdin_data.endswith("\n"):
            stdin_data += "\n"
    else:
        stdin_data = raw_input

    try:
        proc = subprocess.run(
            [str(exe_path)],
            input=stdin_data,
            text=True,
            capture_output=True,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired:
        return CaseFailure(reason=f"Timed out after {timeout:.1f}s", diff_lines=[])
    except OSError as exc:
        return CaseFailure(reason=f"Failed to launch {exe_path}: {exc}", diff_lines=[])

    if driver == "repl":
        return compare_repl_output(ans_lines, proc, prompt)
    return compare_oj_output(case, ans_lines, proc, compat_master_analyzer)


def resolve_driver(stage: StageConfig, requested_driver: str) -> str:
    """Resolve the active driver for a stage."""
    if not stage.supports_repl:
        return "oj"
    return stage.default_driver if requested_driver == "auto" else requested_driver


def check_executables(
    active_plan: list[tuple[StageConfig, str, list[TestCase]]],
    oj_exe: Path,
    repl_exe: Path,
) -> bool:
    """Verify required executables exist and are runnable before executing tests."""
    needed: dict[str, Path] = {}
    for _, driver, cases in active_plan:
        if not cases:
            continue
        if driver == "oj":
            needed["oj"] = oj_exe
        else:
            needed["repl"] = repl_exe

    ok = True
    for kind, path in needed.items():
        if not path.is_file() or not os.access(path, os.X_OK):
            hint = (
                "build target `code` (`src/oj_main.cpp`)"
                if kind == "oj"
                else "build target `SCHEME_INT` (`src/main.cpp`)"
            )
            print(
                f"Error: {kind} executable not found or not executable: {path}\n"
                f"Hint: {hint}, or pass --{kind}-exe <path>.",
                file=sys.stderr,
            )
            ok = False
    return ok


def print_failure(case: TestCase, driver: str, exe_path: Path, failure: CaseFailure) -> None:
    """Print clear diagnostics for a failed test case."""
    print(f"[FAIL] {case.stage.name}/{case.name} (driver={driver}): {failure.reason}")
    print(f"  Input : {case.input_path}")
    print(f"  Answer: {case.answer_path}")
    print(f"  Repro : {repro_command(case, driver, exe_path)}")
    if failure.stderr_preview:
        print("  Stderr:")
        for line in failure.stderr_preview.splitlines()[:10]:
            print(f"    {line}")
    if failure.diff_lines:
        print("  Diff:")
        for line in failure.diff_lines[:40]:
            print(f"    {line}")
        if len(failure.diff_lines) > 40:
            print(f"    ... ({len(failure.diff_lines) - 40} more diff lines)")


def parse_args(argv: list[str]) -> argparse.Namespace:
    """Parse CLI arguments."""
    parser = argparse.ArgumentParser(
        description="Run staged black-box tests for Scheme-Pro."
    )
    parser.add_argument(
        "--stage",
        action="append",
        choices=[s.name for s in STAGES],
        help="Stage(s) to run (repeatable). Defaults to all 5 stages.",
    )
    parser.add_argument(
        "--driver",
        choices=["auto", "repl", "oj"],
        default="auto",
        help="Override driver for evaluator/expander/integration (default: auto).",
    )
    parser.add_argument(
        "--oj-exe",
        default="./code",
        help="Path to the OJ driver executable built from src/oj_main.cpp (default: ./code).",
    )
    parser.add_argument(
        "--repl-exe",
        default="./build/SCHEME_INT",
        help="Path to the REPL executable built from src/main.cpp (default: ./build/SCHEME_INT).",
    )
    parser.add_argument(
        "--filter",
        default=None,
        help="Only run cases whose '<stage>/<name>' contains this substring.",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=3.0,
        help="Per-case timeout in seconds (default: 3.0).",
    )
    parser.add_argument(
        "-x",
        "--fail-fast",
        action="store_true",
        help="Stop immediately on the first failed test case.",
    )
    parser.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="Print every passing test case.",
    )
    parser.add_argument(
        "--list",
        action="store_true",
        help="List all stages and matching test cases without running them.",
    )
    parser.add_argument(
        "--compat-master-analyzer",
        action="store_true",
        help="Accept master oj_main.cpp AST node names as equivalent to OK in analyzer stage.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    """Entry point for the Scheme-Pro test runner."""
    args = parse_args(argv if argv is not None else sys.argv[1:])

    selected_names = args.stage if args.stage else [s.name for s in STAGES]
    # Preserve canonical stage order while deduplicating repeated --stage flags.
    selected_stages = [s for s in STAGES if s.name in selected_names]

    plan: list[tuple[StageConfig, str, list[TestCase]]] = []
    for stage in selected_stages:
        if args.driver == "repl" and not stage.supports_repl and args.stage:
            print(
                f"Note: stage '{stage.name}' requires OJ driver ({stage.oj_mode} mode); "
                "using oj driver.",
                file=sys.stderr,
            )
        driver = resolve_driver(stage, args.driver)
        cases = discover_cases(stage, args.filter)
        plan.append((stage, driver, cases))

    if args.list:
        total = 0
        for stage, driver, cases in plan:
            print(f"[{stage.name}] default/active driver={driver} ({len(cases)} cases)")
            for case in cases:
                print(f"  {stage.name}/{case.name}")
            total += len(cases)
        print(f"Total: {total} case(s)")
        return 0

    total_cases = sum(len(cases) for _, _, cases in plan)
    if total_cases == 0:
        print("Error: no matching test cases found.", file=sys.stderr)
        return 1

    oj_exe = Path(args.oj_exe).resolve()
    repl_exe = Path(args.repl_exe).resolve()
    if not check_executables(plan, oj_exe, repl_exe):
        return 1

    prompt = ""
    if any(driver == "repl" and cases for _, driver, cases in plan):
        prompt = detect_repl_prompt(repl_exe, args.timeout)

    total_passed = 0
    total_failed = 0
    stage_summaries: list[str] = []

    for stage, driver, cases in plan:
        if not cases:
            continue
        exe_path = repl_exe if driver == "repl" else oj_exe
        passed = 0
        failed = 0
        print(f"=== Stage: {stage.name} ({len(cases)} cases, driver={driver}) ===")
        for case in cases:
            failure = run_case(
                case,
                driver,
                exe_path,
                args.timeout,
                prompt,
                args.compat_master_analyzer,
            )
            if failure is None:
                passed += 1
                if args.verbose:
                    print(f"[PASS] {stage.name}/{case.name}")
            else:
                failed += 1
                print_failure(case, driver, exe_path, failure)
                if args.fail_fast:
                    total_passed += passed
                    total_failed += failed
                    print(
                        f"\nStopped early: {total_passed} passed, {total_failed} failed."
                    )
                    return 1
        total_passed += passed
        total_failed += failed
        stage_summaries.append(f"  {stage.name:<12} {passed}/{passed + failed} passed")
        if not args.verbose and failed == 0:
            print(f"  All {passed} case(s) passed.")

    print("\nSummary:")
    for line in stage_summaries:
        print(line)
    print(f"Total: {total_passed}/{total_passed + total_failed} passed")
    return 0 if total_failed == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
