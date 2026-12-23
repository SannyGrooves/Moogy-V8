#!/usr/bin/env python3
"""Tests of the release gate itself (D062): with made-up input folders it must fail for
each missing item, and pass only when every item is present."""

import contextlib
import datetime
import importlib.util
import io
import json
import os
import pathlib
import re
import sys
import tempfile
import time
import unittest
import zipfile

sys.dont_write_bytecode = True
PROJECT = pathlib.Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("release_gate", PROJECT / "tools" / "release_gate.py")
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)

GOOD_IDENTITY = """set(SYNTH_PRODUCT_NAME      "Example Synth")
set(SYNTH_COMPANY_NAME      "Example Company")
set(SYNTH_MANUFACTURER_CODE "Exco")
set(SYNTH_PLUGIN_CODE       "Ex01")
set(SYNTH_BUNDLE_ID         "com.example.synth")
"""


class Made:
    """A made-up project in which every item is present."""

    def __init__(self, folder):
        self.base = pathlib.Path(folder)
        self.root = self.base / "project"
        for name in ["core", "uilogic", "plugin", "tools", "tests", "cmake", "docs/release_evidence"]:
            (self.root / name).mkdir(parents=True)
        self.write("CMakeLists.txt", "project(made_up)\n")
        self.write("core/a.cpp", "int a;\n")
        self.write("README.md", "# Made up\n")
        self.write("LICENSE", "made-up licence\n")
        self.write("cmake/Identity.cmake", GOOD_IDENTITY)
        self.write("DECISIONS.md", "".join(f"| {n} | answered: yes | the owner | 2026-01-01 |\n"
                                           for n in gate.OPEN_DECISIONS))
        self.write("docs/release_evidence/notes.txt", "notes\n")
        for item in gate.PERSON_ITEMS:
            self.record(item)
        self.log_lines = {name: "Passed" for name in gate.REQUIRED_TESTS}
        self.extra_log = ""
        self.log = self.base / "log.txt"
        self.write_log()
        self.artifacts = {}
        for key in gate.PLATFORMS:
            path = self.base / key
            path.mkdir()
            (path / "binary").write_bytes(b"x" * 1000)
            self.artifacts[key] = path
        self.package = self.base / "source.zip"
        self.write_package()

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def record(self, name, /, **changes):
        record = {"item": name, "who": "A Person", "date": "2026-01-02", "result": "pass",
                  "build": gate.fingerprint(self.root), "files": ["docs/release_evidence/notes.txt"]}
        record.update(changes)
        self.write(f"docs/release_evidence/{name}.json", json.dumps(record))

    def write_log(self, verbose=True):
        lines = ["1: some test output"] if verbose else []
        total = len(self.log_lines)
        for number, (name, outcome) in enumerate(self.log_lines.items(), 1):
            mark = outcome if outcome == "Passed" else "***" + outcome
            lines.append(f"{number:>3}/{total} Test {"#" + str(number):>4}: {name} ......................   {mark}    0.01 sec")
        self.log.write_text("\n".join(lines) + "\n" + self.extra_log)
        later = time.time() + 5
        os.utime(self.log, (later, later))

    def write_package(self, leave_out=None):
        with zipfile.ZipFile(self.package, "w") as archive:
            for path in [*gate.source_files(self.root), self.root / "README.md"]:
                name = path.relative_to(self.root).as_posix()
                if name != leave_out:
                    archive.write(path, "made-up/" + name)

    def run(self, **changes):
        arguments = {"test_log": self.log, "package": self.package, "artifacts": self.artifacts}
        arguments.update(changes)
        return gate.run(self.root, **arguments)


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.made = Made(self.folder.name)

    def tearDown(self):
        self.folder.cleanup()

    def assert_blocked(self, words, **changes):
        result = self.made.run(**changes)
        texts = [text for _, text in result.blockers]
        self.assertTrue(any(words in text for text in texts), f"'{words}' not in {texts}")

    def command(self):
        arguments = ["--root", str(self.made.root), "--test-log", str(self.made.log), "--package", str(self.made.package)]
        for key, path in self.made.artifacts.items():
            arguments += ["--artifact", f"{key}={path}"]
        with contextlib.redirect_stdout(io.StringIO()):
            return gate.main(arguments)

    def test_everything_present_passes(self):
        self.assertEqual(self.made.run().blockers, [])
        self.assertEqual(self.command(), 0)

    def test_nothing_given_is_never_a_pass(self):
        result = self.made.run(test_log=None, package=None, artifacts={})
        groups = {group for group, _ in result.blockers}
        self.assertTrue({"Tests", "Plug-in files", "Source package"} <= groups)

    def test_each_missing_evidence_record_blocks(self):
        for item in gate.PERSON_ITEMS:
            path = self.made.root / "docs/release_evidence" / f"{item}.json"
            kept = path.read_text()
            path.unlink()
            self.assert_blocked(f"[{item}: no evidence record]")
            path.write_text(kept)
        self.assertEqual(self.made.run().blockers, [])
        self.assertEqual(len(gate.PERSON_ITEMS), 19)

    def test_bad_evidence_does_not_count(self):
        cases = [({"result": "fail"}, "not 'pass'"), ({"who": " "}, "who checked"), ({"date": "soon"}, "valid date"),
                 ({"date": str(datetime.date.today() + datetime.timedelta(days=2))}, "future"),
                 ({"build": "0000000000000000"}, "different source build"), ({"files": []}, "names no evidence"),
                 ({"files": ["docs/release_evidence/none.pdf"]}, "missing or empty"),
                 ({"files": ["../outside.txt"]}, "missing or empty"),
                 ({"files": ["docs/release_evidence/legal_review.json"]}, "its own evidence"),
                 ({"item": "license"}, "something else")]
        (self.made.base / "outside.txt").write_text("outside the project\n")
        for changes, words in cases:
            self.made.record("legal_review", **changes)
            self.assert_blocked(words)
        self.made.write("docs/release_evidence/legal_review.json", "{ not json")
        self.assert_blocked("not readable JSON")

    def test_changing_the_source_voids_evidence_and_package(self):
        self.made.write("core/a.cpp", "int changed;\n")
        self.made.write_log()
        self.assert_blocked("different source build")
        self.assert_blocked("missing or different in the package")

    def test_each_required_test_must_be_there_and_pass(self):
        for name in gate.REQUIRED_TESTS:
            del self.made.log_lines[name]
            self.made.write_log()
            self.assert_blocked(f"Not run: {name}")
            self.made.log_lines[name] = "Failed"
            self.made.write_log()
            self.assert_blocked(f"Failed: {name}")
            self.made.log_lines[name] = "Passed"

    def test_skips_stale_logs_and_quiet_logs_block(self):
        for outcome in ["Skipped", "Not Run", "Timeout", "Exception: SegFault"]:
            self.made.log_lines["filter"] = outcome
            self.made.write_log()
            self.assert_blocked("Failed: filter")
        self.made.log_lines["filter"] = "Passed"
        self.made.extra_log = "12: ; audio comparison SKIPPED in this build\n"
        self.made.write_log()
        self.assert_blocked("say SKIPPED")
        self.made.extra_log = ""
        self.made.write_log(verbose=False)
        self.assert_blocked("no test output")
        self.made.write_log()
        os.utime(self.made.log, (1000, 1000))
        self.assert_blocked("older than the source")
        self.made.log_lines["extra"] = "Failed"
        self.made.write_log()
        self.assert_blocked("Failed: extra")

    def test_identity_licence_and_decisions(self):
        for key, bad_values in gate.PLACEHOLDERS.items():
            changed = re.sub(rf'({key}\s+)"[^"]*"', rf'\1"{bad_values[0]}"', GOOD_IDENTITY)
            self.made.write("cmake/Identity.cmake", changed)
            self.assert_blocked(f"{key} is still the development placeholder")
        self.made.write("cmake/Identity.cmake", GOOD_IDENTITY.replace("Example Synth", "Moogy-V8"))
        self.assert_blocked("contains 'Moog'")
        self.made.record("name_clearance")
        self.assertFalse(any("contains 'Moog'" in text for _, text in self.made.run().blockers))
        self.made.write("cmake/Identity.cmake", "")
        self.assert_blocked("SYNTH_PRODUCT_NAME is not set")
        (self.made.root / "LICENSE").unlink()
        self.assert_blocked("no LICENSE file")
        for number in gate.OPEN_DECISIONS:
            self.made.write("DECISIONS.md", f"| {number} | a question | a default | Before sharing any build |\n")
            self.assert_blocked(f"{number} is still open")
            self.made.write("DECISIONS.md", "")
            self.assert_blocked(f"{number} is not in DECISIONS.md")

    def test_sizes_and_package_contents(self):
        big = self.made.artifacts["macos_au"] / "binary"
        with open(big, "wb") as handle:
            handle.truncate(gate.PLUGIN_LIMIT + 1)
        self.assert_blocked("over the 50 MB limit")
        with open(big, "wb") as handle:
            handle.truncate(gate.PLUGIN_LIMIT)
        self.assertEqual(self.made.run().blockers, [])
        for key in gate.PLATFORMS:
            some = dict(self.made.artifacts)
            del some[key]
            self.assert_blocked(f"{gate.PLATFORMS[key]}: no built file", artifacts=some)
        self.made.write_package(leave_out="core/a.cpp")
        self.assert_blocked("missing or different")
        self.made.write_package(leave_out="README.md")
        self.assert_blocked("README.md")
        self.made.write_package()
        with zipfile.ZipFile(self.made.package, "a") as archive:
            archive.writestr("made-up/large.bin", os.urandom(gate.PACKAGE_LIMIT + 1))
        self.assert_blocked("over the 20 MB limit")
        self.made.package.write_bytes(b"not a zip")
        self.assert_blocked("Not a readable zip")
        self.assertEqual(self.command(), 1)

    def test_the_required_list_covers_every_ctest_entry(self):
        text = (PROJECT / "tests" / "CMakeLists.txt").read_text()
        names = set(re.findall(r"^\s*add_(?:core|plugin)_test\(\s*(\w+)", text, re.M))
        names |= set(re.findall(r"add_test\(NAME\s+(\w+)", text))
        names.discard("name")
        self.assertEqual(sorted(names - set(gate.REQUIRED_TESTS)), [])
        self.assertEqual(sorted(set(gate.REQUIRED_TESTS) - names), [])


if __name__ == "__main__":
    unittest.main(verbosity=2)
