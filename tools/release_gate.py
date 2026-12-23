#!/usr/bin/env python3
"""The release gate (docs/TUBE_AND_FINAL_PLAN.md sections 5 and 6; D061, D062).

It reads the real files and a test log and lists everything that still blocks a release.
Nothing passes because it was skipped: a test that is missing from the log, a comparison
that says SKIPPED, a log older than the source, or a check with no input is a blocker.
Anything only a person can confirm is a blocker until an evidence record exists.

    python3 -I tools/release_gate.py --test-log log.txt --package source.zip \\
        --artifact windows_vst3=PATH --artifact macos_vst3=PATH --artifact macos_au=PATH

Make the log with:   ctest --test-dir build -V > log.txt 2>&1
Exit code: 0 no blockers, 1 blockers, 2 the gate could not run.

An evidence record is docs/release_evidence/<item>.json:

    { "item": "listening_signoff", "who": "Name", "date": "2027-01-31",
      "result": "pass", "build": "<source fingerprint printed by this script>",
      "files": ["docs/release_evidence/listening-notes.pdf"] }

HOW TO CHANGE: do not remove a check to get a pass. A new test goes in REQUIRED_TESTS
(the gate's own tests compare that list with tests/CMakeLists.txt). A new thing only a
person can check goes in PERSON_ITEMS.

This script has only been run on Linux. It is not legal advice and does not replace one.
"""

import argparse
import datetime
import hashlib
import json
import pathlib
import re
import sys
import zipfile

MEGABYTE = 1000 * 1000
PLUGIN_LIMIT = 50 * MEGABYTE        # D061: each platform's plug-in
PACKAGE_LIMIT = 20 * MEGABYTE       # D061: the source package

REQUIRED_TESTS = [
    "core", "fast_math", "resampler_limiter", "oscillator_mixer", "filter", "modulation", "voice", "click",
    "aliasing", "t03_stability", "engine_additions", "sound_switch", "m1p_import", "q09_limits",
    "performance_features", "wave_fm", "effects", "tube", "factory", "release_sounds", "randomizer",
    "parameters", "uilogic", "t04_realtime",
    "plugin", "state", "editor", "route_history", "presets", "preset_stress", "browser", "controllers",
    "phase_plugin", "plugin_realtime", "release_gate", "multiband", "convolution",
]
# These replace system functions and exist only in the Linux build. They must pass in the
# Linux log; the Mac and Windows evidence records cover those systems.
LINUX_ONLY_TESTS = ["t04_realtime", "plugin_realtime"]

PLATFORMS = {"windows_vst3": "Windows VST3", "macos_vst3": "macOS VST3", "macos_au": "macOS Audio Unit"}

PERSON_ITEMS = {
    "license": "License chosen, and the current JUCE and VST3 SDK terms checked (D104)",
    "legal_review": "Legal review recorded, including the product name and the valve type names",
    "t01_windows_vst3": "T01 validators on the Windows VST3 (pluginval strictness 10, Steinberg validator)",
    "t01_macos_vst3": "T01 validators on the macOS VST3",
    "t01_macos_au": "T01 validators on the macOS Audio Unit, including auval",
    "t02_flstudio_windows": "T02 DAW checks 1 to 18: FL Studio on Windows",
    "t02_reaper_windows": "T02 DAW checks 1 to 18: REAPER on Windows",
    "t02_flstudio_macos": "T02 DAW checks 1 to 18: FL Studio on macOS",
    "t02_reaper_macos": "T02 DAW checks 1 to 18: REAPER on macOS",
    "t09_cpu_budget": "T09: the CPU budget met on the machine that defines it (D106)",
    "tests_windows": "The test suite run on Windows",
    "tests_macos": "The test suite run on macOS",
    "installer_windows": "Windows installer built and tested",
    "installer_macos": "macOS installer built and tested",
    "signing_windows": "Windows code signing",
    "signing_notarization_macos": "macOS signing and notarization",
    "screen_check": "The screen checked in real windows on both systems",
    "listening_signoff": "Listening sign-off by a person, including the tube voicings and factory sounds",
    "listening_randomizer": "Phase 25 listening check of the preset randomizer",
}

# Decisions that must have been answered. Each is a blocker while DECISIONS.md still
# lists it as an open question.
OPEN_DECISIONS = {
    "D101": "company name, plug-in codes and bundle ID",
    "D104": "license",
    "D106": "the machine that defines the CPU budget",
    "D120": "the product name",
    "D121": "audio-thread locks in JUCE's automation delivery (T04 fails for the plug-in)",
    "D122": "preset switching misses the Q09 limits",
    "D123": "route edits exceed the Q03 step limit",
}

PLACEHOLDERS = {
    "SYNTH_COMPANY_NAME": ["DevVendor"],
    "SYNTH_MANUFACTURER_CODE": ["Devv"],
    "SYNTH_PLUGIN_CODE": ["Sy01"],
    "SYNTH_BUNDLE_ID": ["com.devvendor.synth"],
}

SOURCE_PARTS = ["CMakeLists.txt", "cmake", "core", "uilogic", "plugin", "tools", "tests"]
SOURCE_SKIP = {"__pycache__", ".DS_Store"}


def source_files(root):
    for part in SOURCE_PARTS:
        base = root / part
        if base.is_file():
            yield base
        elif base.is_dir():
            for path in sorted(base.rglob("*")):
                if path.is_file() and not SOURCE_SKIP.intersection(path.parts):
                    yield path


def fingerprint(root):
    """Names the exact source an evidence record was made for."""
    digest = hashlib.sha256()
    for path in sorted(source_files(root), key=lambda p: p.relative_to(root).as_posix()):
        digest.update(path.relative_to(root).as_posix().encode() + b"\0")
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()[:16]


class Gate:
    def __init__(self, root):
        self.root = root
        self.blockers = []              # (group, text)
        self.passed = []
        self.build = fingerprint(root)

    def block(self, group, text):
        self.blockers.append((group, text))

    def ok(self, text):
        self.passed.append(text)

    # ---------------- automated tests
    def check_test_log(self, log):
        group = "Tests"
        if log is None or not log.is_file():
            self.block(group, "No test log was given, so no automated test counts as passed")
            return
        text = log.read_text(errors="replace")
        newest = max((p.stat().st_mtime for p in source_files(self.root)), default=0.0)
        if log.stat().st_mtime < newest:
            self.block(group, "The test log is older than the source: run the tests again")
        results = {}
        pattern = re.compile(r"^\s*\d+/\d+\s+Test\s+#\s*\d+:\s+(\S+)\s+\.*\s*(.*?)\s+[\d.]+\s+sec\s*$", re.M)
        for name, outcome in pattern.findall(text):
            results.setdefault(name, []).append(outcome.strip())
        bad = 0
        for name in REQUIRED_TESTS:
            outcomes = results.get(name)
            if not outcomes:
                self.block(group, f"Not run: {name}")
                bad += 1
            elif any(o != "Passed" for o in outcomes):
                self.block(group, f"Failed: {name} ({', '.join(outcomes)})")
                bad += 1
        for name, outcomes in sorted(results.items()):
            if name not in REQUIRED_TESTS and any(o != "Passed" for o in outcomes):
                self.block(group, f"Failed: {name} ({', '.join(outcomes)})")
                bad += 1
        skipped = [line for line in text.splitlines() if re.match(r"^\d+: .*\bSKIPPED\b", line)]
        if skipped:
            self.block(group, f"{len(skipped)} line(s) in the log say SKIPPED")
            bad += 1
        if results and not re.search(r"^\d+: ", text, re.M):
            self.block(group, "The log has no test output (use ctest -V), so skipped checks cannot be seen")
            bad += 1
        if bad == 0:
            self.ok(f"All {len(REQUIRED_TESTS)} required tests passed in the log, none skipped")

    # ---------------- identity, decisions
    def check_identity(self):
        group = "Identity"
        path = self.root / "cmake" / "Identity.cmake"
        if not path.is_file():
            self.block(group, "cmake/Identity.cmake is missing")
            return
        values = dict(re.findall(r'^\s*set\s*\(\s*(SYNTH_\w+)\s+"([^"]*)"\s*\)', path.read_text(), re.M))
        for key in ["SYNTH_PRODUCT_NAME", *PLACEHOLDERS]:
            if not values.get(key, "").strip():
                self.block(group, f"{key} is not set in cmake/Identity.cmake")
        for key, bad_values in PLACEHOLDERS.items():
            if values.get(key) in bad_values:
                self.block(group, f"{key} is still the development placeholder '{values[key]}' (D101)")
        if "moog" in values.get("SYNTH_PRODUCT_NAME", "").lower():
            # Only written legal clearance can lift this while the name stays.
            problem = self.evidence_problem("name_clearance")
            if problem:
                self.block(group, f"The product name '{values['SYNTH_PRODUCT_NAME']}' contains 'Moog', another "
                                  f"company's brand (D120). Change it, or record name_clearance: {problem}")
        if not any((self.root / name).is_file() and (self.root / name).stat().st_size > 0
                   for name in ["LICENSE", "LICENSE.txt", "LICENSE.md"]):
            self.block(group, "There is no LICENSE file (D104)")

    def check_decisions(self):
        group = "Open decisions"
        path = self.root / "DECISIONS.md"
        if not path.is_file():
            self.block(group, "DECISIONS.md is missing")
            return
        text = path.read_text()
        for number, subject in OPEN_DECISIONS.items():
            # An open question is a table row whose first cell is the number and whose
            # last cell says by when it is needed ("Before ..." or a milestone).
            open_row = re.search(rf"^\|\s*{number}\s*\|.*\|\s*(Before[^|]*|M\d)\s*\|\s*$", text, re.M)
            answered = re.search(rf"^\|\s*{number}\s*\|", text, re.M) or re.search(rf"^###\s+{number}\b", text, re.M)
            if open_row:
                self.block(group, f"{number} is still open: {subject}")
            elif not answered:
                self.block(group, f"{number} is not in DECISIONS.md: {subject}")

    # ---------------- evidence only a person can give
    def evidence_problem(self, item):
        """Why the record for `item` does not count, or None if it does."""
        path = self.root / "docs" / "release_evidence" / f"{item}.json"
        if not path.is_file():
            return "no evidence record"
        try:
            record = json.loads(path.read_text())
        except (ValueError, UnicodeDecodeError):
            return "the record is not readable JSON"
        if not isinstance(record, dict) or record.get("item") != item:
            return "the record is for something else"
        if not str(record.get("who", "")).strip():
            return "the record does not say who checked"
        try:
            when = datetime.date.fromisoformat(str(record.get("date", "")))
        except ValueError:
            return "the record has no valid date"
        if when > datetime.date.today():
            return "the record is dated in the future"
        if record.get("result") != "pass":
            return "the recorded result is not 'pass'"
        if record.get("build") != self.build:
            return "the record is for a different source build"
        files = record.get("files")
        if not isinstance(files, list) or not files:
            return "the record names no evidence file"
        for name in files:
            target = (self.root / str(name)).resolve()
            if self.root.resolve() not in target.parents or not target.is_file() or target.stat().st_size == 0:
                return f"evidence file missing or empty: {name}"
            if target == path.resolve():
                return "a record cannot be its own evidence"
        return None

    def check_person_items(self):
        for item, subject in PERSON_ITEMS.items():
            problem = self.evidence_problem(item)
            if problem:
                self.block("Needs a person", f"{subject} [{item}: {problem}]")
            else:
                self.ok(f"Evidence record: {item}")

    # ---------------- sizes
    def check_artifacts(self, artifacts):
        for key, label in PLATFORMS.items():
            path = artifacts.get(key)
            if path is None or not path.exists():
                self.block("Plug-in files", f"{label}: no built file was given, so its size is unchecked")
                continue
            files = [path] if path.is_file() else [p for p in path.rglob("*") if p.is_file()]
            size = sum(p.stat().st_size for p in files)
            if size == 0:
                self.block("Plug-in files", f"{label}: the file is empty")
            elif size > PLUGIN_LIMIT:
                self.block("Plug-in files", f"{label}: {size / MEGABYTE:.1f} MB, over the 50 MB limit")
            else:
                self.ok(f"{label}: {size / MEGABYTE:.1f} MB (limit 50 MB)")

    def check_package(self, package):
        group = "Source package"
        if package is None or not package.is_file():
            self.block(group, "No source package was given, so its size and contents are unchecked")
            return
        size = package.stat().st_size
        if size > PACKAGE_LIMIT:
            self.block(group, f"{size / MEGABYTE:.1f} MB, over the 20 MB limit")
        try:
            with zipfile.ZipFile(package) as archive:
                damaged = archive.testzip()
                names = archive.namelist()
                if damaged:
                    self.block(group, f"Damaged entry in the zip: {damaged}")
                    return
                # Every source file must be in the package, byte for byte.
                inside = {}
                for name in names:
                    parts = name.split("/", 1)
                    if len(parts) == 2:
                        inside[parts[1]] = name
                    inside.setdefault(name, name)
                differing = []
                for path in source_files(self.root):
                    relative = path.relative_to(self.root).as_posix()
                    entry = inside.get(relative)
                    if entry is None or archive.read(entry) != path.read_bytes():
                        differing.append(relative)
                if "README.md" not in inside:
                    differing.append("README.md")
        except zipfile.BadZipFile:
            self.block(group, "Not a readable zip file")
            return
        if differing:
            self.block(group, f"{len(differing)} source file(s) missing or different in the package, "
                              f"first: {differing[0]}")
        elif size <= PACKAGE_LIMIT:
            self.ok(f"Source package: {size / MEGABYTE:.1f} MB (limit 20 MB), every source file present")

    def report(self):
        lines = ["Release gate", f"Source build: {self.build}", ""]
        if self.passed:
            lines.append(f"Checks met ({len(self.passed)}):")
            lines += [f"  + {text}" for text in self.passed]
            lines.append("")
        if self.blockers:
            lines.append(f"BLOCKED: {len(self.blockers)} blocker(s). Do not release this build.")
            group = None
            for name, text in self.blockers:
                if name != group:
                    group = name
                    lines.append(f"\n{group}:")
                lines.append(f"  - {text}")
        else:
            lines.append("No blockers found by this script.")
        return "\n".join(lines) + "\n"


def run(root, test_log=None, package=None, artifacts=None):
    gate = Gate(root)
    gate.check_test_log(test_log)
    gate.check_identity()
    gate.check_decisions()
    gate.check_artifacts(artifacts or {})
    gate.check_package(package)
    gate.check_person_items()
    return gate


def main(argv=None):
    parser = argparse.ArgumentParser(description="List everything that still blocks a release.")
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parent.parent)
    parser.add_argument("--test-log", type=pathlib.Path)
    parser.add_argument("--package", type=pathlib.Path)
    parser.add_argument("--artifact", action="append", default=[], metavar="PLATFORM=PATH",
                        help="one of " + ", ".join(PLATFORMS))
    parser.add_argument("--report", type=pathlib.Path, help="also write the report to this file")
    parser.add_argument("--fingerprint", action="store_true", help="print the source fingerprint and stop")
    options = parser.parse_args(argv)

    if not (options.root / "core").is_dir():
        print(f"Not a project folder: {options.root}", file=sys.stderr)
        return 2
    if options.fingerprint:
        print(fingerprint(options.root))
        return 0
    artifacts = {}
    for entry in options.artifact:
        key, _, value = entry.partition("=")
        if key not in PLATFORMS or not value:
            print(f"Unknown --artifact: {entry}", file=sys.stderr)
            return 2
        artifacts[key] = pathlib.Path(value)

    gate = run(options.root, options.test_log, options.package, artifacts)
    text = gate.report()
    print(text, end="")
    if options.report:
        options.report.write_text(text)
    return 1 if gate.blockers else 0


if __name__ == "__main__":
    sys.exit(main())
