"""Run with python3 -m unittest discover -s tools."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import project
from ForgeDriveMC import publish


class ToolTests(unittest.TestCase):
  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name) / "sample checkout"
    self.tools = self.root / "tools"
    self.tools.mkdir(parents=True)
    for script in Path(__file__).parent.glob("*.py"):
      shutil.copy(script, self.tools)
    (self.root / "Dvp").mkdir()
    shutil.copy(Path(__file__).parents[1] / "Dvp/verify.py", self.root / "Dvp")
    self.env = dict(os.environ, FD_BUILD_ROOT="", GITHUB_OUTPUT=str(self.root / "outputs"))

  def cli(self, script, *args, code=0):
    result = subprocess.run([sys.executable, str(self.tools / script), *args], cwd=self.root.parent, env=self.env, capture_output=True, text=True)
    self.assertEqual(result.returncode, code, result.stdout + result.stderr)
    return result.stdout

  def test_same_plans(self):
    for standalone, facade in [
      ("ForgeDriveMC.py build --device STM32F401XC --release", "fd.py build mc stm32f401xc-release"),
      ("ForgeDriveMC.py generate --device host", "fd.py generate fdmc --device host"),
      ("ForgeDriveMC.py generate --device host", "fd.py ForgeDriveMC generate --device host"),
      ("Dvp.py build --target dvp_timer2", "fd.py Dvp build --target dvp_timer2"),
      ("Dvp.py generate --device stm32f401xc --release", "fd.py generate dvp --device stm32f401xc --release"),
      ("UnitTests.py build", "fd.py build UnitTests"),
      ("ForgeTool.py build --asan", "fd.py ForgeTool build --asan"),
      ("ForgeTool.py clean", "fd.py clean fdtool"),
      ("ForgeTool.py build --release", "fd.py build --release fdtool"),
      ("UnitTests.py test --asan --filter DAQ", "fd.py test asan --filter DAQ"),
      ("middleware.py --write", "fd.py middleware --write"),
    ]:
      with self.subTest(command=standalone):
        self.assertEqual(self.cli(*standalone.split(), "--dry-run"), self.cli(*facade.split(), "--dry-run"))
    self.assertFalse((self.root / ".fd").exists())

  def test_discovery(self):
    projects = json.loads(self.cli("fd.py", "list", "--json"))
    self.assertEqual(set(projects), {"ForgeDriveMC", "ForgeTool", "UnitTests", "Dvp"})
    for name, info in projects.items():
      for operation in info["operations"]:
        self.assertIn(operation, self.cli("fd.py", name, operation, "--help"))

  def test_dvp_run(self):
    self.assertIn("Dvp", self.cli("fd.py", "list"))
    self.assertIn("--host", self.cli("fd.py", "Dvp", "run", "--help"))
    self.assertIn("--usb", self.cli("fd.py", "run", "dvp", "--help"))
    self.cli("fd.py", "Dvp", "run", "--host", "--usb", code=2)
    self.cli("fd.py", "Dvp", "run", "--host", "--timeout", "0", code=2)

  def test_asan_build_trees(self):
    for name, directory, option in [("ForgeTool", "ForgeTool", "FD_TOOL_ASAN"), ("UnitTests", "test", "FD_TEST_ASAN")]:
      root = self.root / directory / "build"
      for operation in ("configure", "build", "clean"):
        plan = self.cli("fd.py", name, operation, "--debug", "--asan", "--dry-run")
        self.assertIn(str(root / "asan"), plan)
        if operation != "clean":
          self.assertIn("-DCMAKE_BUILD_TYPE=Debug", plan)
          self.assertIn(f"-D{option}=ON", plan)
      for mode in ("debug", "release"):
        plan = self.cli("fd.py", name, "build", "--" + mode, "--dry-run")
        self.assertIn(str(root / mode), plan)
        self.assertIn(f"-D{option}=OFF", plan)

  def test_clean_all(self):
    self.assertIn("No build directories", self.cli("fd.py", "clean", "-a"))
    self.assertFalse((self.root / ".fd").exists())
    self.env["FD_BUILD_ROOT"] = str(self.root / "build")
    root = self.root / "build"
    trees = ["fdmc/host/debug", "fdmc/host/release", "fdmc/part/debug", "fdtool/release", "fdtool/asan", "test/asan", "dvp/host/debug", "dvp/stm32f401xc/release"]
    for tree in trees:
      path = root / tree
      (path / "generated").mkdir(parents=True)
      (path / "generated/artifact").touch()
      if tree != "fdmc/host/release":
        (path / "CMakeCache.txt").touch()
    unrelated = root / "fdtool/notes"
    unrelated.mkdir()
    plan = self.cli("ForgeDriveMC.py", "clean", "--all", "--device", "host", "--dry-run")
    self.assertEqual(plan.count("cmake -E rm -rf"), 2)
    self.assertNotIn("part", plan)
    self.assertFalse((self.root / ".fd").exists())
    self.assertTrue(all((root / tree).is_dir() for tree in trees))
    self.cli("ForgeDriveMC.py", "clean", "-a", "--device", "host")
    for tree in trees:
      self.assertEqual((root / tree).exists(), not tree.startswith("fdmc/host/"))
    self.cli("fd.py", "clean", "-a")
    self.assertFalse(any((root / tree).exists() for tree in trees))
    self.assertTrue(unrelated.is_dir())
    self.assertFalse((root / "test/debug").exists())
    records = json.loads(self.cli("fd.py", "jobs", "--json"))
    self.assertEqual([len(record["steps"]) for record in records], [6, 2])
    self.assertFalse(list((self.root / ".fd/locks").iterdir()))

  def test_clean_all_refuses_redirected_tree_before_deleting(self):
    root = self.root / "ForgeTool/build"
    (root / "debug").mkdir(parents=True)
    try:
      (root / "release").symlink_to(self.tools, target_is_directory=True)
    except OSError as exc:
      self.skipTest(str(exc))
    self.cli("ForgeTool.py", "clean", "-a", code=2)
    self.assertTrue((root / "debug").is_dir())
    self.assertTrue((self.tools / "ForgeTool.py").is_file())

  def test_plain_clean_preserves_cache(self):
    source = self.root / "ForgeTool"
    source.mkdir()
    (source / "CMakeLists.txt").write_text(
      "cmake_minimum_required(VERSION 3.20)\nproject(Fixture NONE)\nadd_custom_command(OUTPUT artifact COMMAND ${CMAKE_COMMAND} -E touch artifact)\nadd_custom_target(fixture ALL DEPENDS artifact)\n"
    )
    path = source / "build/debug"
    self.cli("ForgeTool.py", "build")
    self.assertTrue((path / "artifact").exists())
    self.cli("ForgeTool.py", "clean")
    self.assertTrue((path / "CMakeCache.txt").is_file())
    self.assertFalse((path / "artifact").exists())

  def test_clean_all_conflicts(self):
    for args in ["UnitTests clean --all --asan", "ForgeTool clean -a --release", "ForgeTool clean -a --asan", "ForgeDriveMC clean", "ForgeDriveMC clean -a --device ../bad"]:
      self.cli("fd.py", *args.split(), "--dry-run", code=2)

  def test_invalid_targets(self):
    for args in ["build fdmc --device ../bad", "clean fdmc --device COM1", "build fdtool --asan --release", "ForgeDriveMC build --device host --asan", "test --release --asan", "test -j 0"]:
      self.cli("fd.py", *args.split(), "--dry-run", code=2)

  def test_failure_stops_before_cmake(self):
    driver = self.root / "fdlib/driver/gen/generate.py"
    driver.parent.mkdir(parents=True)
    (self.root / "ForgeDriveMC").mkdir()
    driver.write_text('print("generation failed")\nraise SystemExit(17)\n')
    self.cli("ForgeDriveMC.py", "build", "--device", "host", code=17)
    outputs = dict(line.split("=", 1) for line in (self.root / "outputs").read_text().splitlines())
    record = json.loads((self.root / outputs["run_dir"] / "result.json").read_text())
    self.assertEqual(record["id"], outputs["run_id"])
    self.assertEqual(record["status"], "failed")
    self.assertEqual(record["exit_code"], 17)
    self.assertEqual(len(record["steps"]), 1)
    self.assertIn("generation failed", self.cli("fd.py", "logs", record["id"]))
    self.assertIn(record["id"], self.cli("fd.py", "jobs"))
    self.assertEqual([record], json.loads(self.cli("fd.py", "jobs", "--json")))
    self.assertFalse(list((self.root / ".fd/locks").iterdir()))

  def test_ctest_totals(self):
    path = self.root / "tests.xml"
    path.write_text('<testsuite tests="6" failures="1" skipped="2"/>')
    self.assertEqual(project.test_summary(path), {"tests": 6, "failures": 1, "skipped": 2, "errors": 0, "disabled": 0})
    path.write_text("<testsuite")
    self.assertIn("error", project.test_summary(path))

  def test_lock_exclusion(self):
    with patch.object(project, "STATE", self.root / ".fd"):
      with project.acquire("build-a", "first", {}):
        with project.acquire("build-b", "second", {}):
          for key in ("build-a", "bindings-write"):
            with self.assertRaises(project.BusyError), project.acquire(key, "blocked", {}):
              self.fail("conflicting job admitted")

  def test_publish_preserves_unchanged_files(self):
    source = self.root / "stage"
    dest = self.root / "generated"
    source.mkdir()
    dest.mkdir()
    for directory in (source, dest):
      (directory / "same").write_text("same")
    os.utime(dest / "same", (100, 100))
    (dest / "stale").touch()
    (dest / "removed").mkdir()
    (dest / "removed/old.c").touch()
    (source / "new").write_text("new")
    publish(source, dest)
    self.assertEqual((dest / "same").stat().st_mtime, 100)
    self.assertFalse((dest / "stale").exists())
    self.assertFalse((dest / "removed").exists())
    self.assertEqual((dest / "new").read_text(), "new")
