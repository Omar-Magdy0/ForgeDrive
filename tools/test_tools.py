"""Run with python3 -m unittest discover -s tools."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from runpy import run_path
from unittest.mock import patch

import Project
from ForgeDriveMC import Publish


class ToolTests(unittest.TestCase):
  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name) / "sample checkout"
    self.tools = self.root / "tools"
    self.tools.mkdir(parents=True)
    for script in Path(__file__).parent.glob("*.py"):
      shutil.copy(script, self.tools)
    (self.root / "ForgeDriveMC").mkdir()
    shutil.copy(Project.Root / "ForgeDriveMC/FdDrvCfg.py", self.root / "ForgeDriveMC")
    self.env = dict(os.environ, FD_BUILD_ROOT="", GITHUB_OUTPUT=str(self.root / "outputs"))

  def RunCli(self, script, *args, code=0):
    res = subprocess.run([sys.executable, str(self.tools / script), *args], cwd=self.root.parent, env=self.env, capture_output=True, text=True)
    self.assertEqual(res.returncode, code, res.stdout + res.stderr)
    return res.stdout

  def testContexts(self):
    config = self.root / ".clangd"
    state = self.root / ".fd/contexts.json"
    self.assertIn("Active: none", self.RunCli("fd.py", "context"))
    for directory in ("ForgeDriveMC/build/host/debug", "fdlib/build/asan"):
      database = self.root / directory / "compile_commands.json"
      database.parent.mkdir(parents=True)
      database.write_text(json.dumps([{"directory": str(self.root), "file": "main.cpp", "command": "c++ main.cpp"}]))
    self.RunCli("fd.py", "context", "ForgeDriveMC", "--device", "host")
    self.RunCli("fd.py", "context", "test", "--config", "asan")
    self.assertIn("Active: UnitTests", self.RunCli("fd.py", "context"))
    content = config.read_text()
    self.assertIn('CompilationDatabase: "fdlib/build/asan"', content.split("---")[0])
    self.assertIn("PathMatch: fdlib/test/.*", content)
    self.assertIn("PathMatch: ForgeDriveMC/.*", content)
    self.assertIn("ForgeDriveMC/build/host/debug", content)
    self.assertIn("PathMatch: thirdparty/.*\nIndex:\n  Background: Skip", content)
    before = state.read_bytes(), config.stat().st_mtime_ns
    self.RunCli("fd.py", "context", "test", "--config", "asan")
    self.RunCli("fd.py", "context", "ForgeTool", "--config", "release", code=2)
    self.assertEqual(before, (state.read_bytes(), config.stat().st_mtime_ns))
    self.RunCli("fd.py", "clean", "test", "--all")
    self.assertNotIn("fdlib/build/asan", config.read_text())
    self.assertIn("ForgeDriveMC/build/host/debug", config.read_text())

  def testBuildContexts(self):
    source = self.root / "ForgeTool"
    source.mkdir()
    (source / "main.cpp").write_text("int main() {}")
    (source / "CMakeLists.txt").write_text(
      "cmake_minimum_required(VERSION 3.20)\nproject(Fixture CXX)\nadd_executable(fixture main.cpp)\n"
    )
    self.RunCli("ForgeTool.py", "build")
    state = self.root / ".fd/contexts.json"
    self.assertEqual(json.loads(state.read_text())["active"], "ForgeTool")
    self.RunCli("fd.py", "build", "ForgeTool", "--release")
    before = state.read_bytes()
    (source / "main.cpp").write_text("#error failure")
    self.RunCli("fd.py", "build", "ForgeTool", code=1)
    self.assertEqual(before, state.read_bytes())
    self.RunCli("fd.py", "context", "ForgeTool", "--config", "debug")
    self.RunCli("fd.py", "context", "ForgeTool")
    self.assertEqual(before, state.read_bytes())
    self.RunCli("fd.py", "clean", "ForgeTool", "--release")
    self.assertEqual(before, state.read_bytes())

  def testSamePlans(self):
    for standalone, facade in [
      ("ForgeDriveMC.py build --device STM32F401XC --release", "fd.py build mc stm32f401xc-release"),
      ("ForgeDriveMC.py generate --device host", "fd.py generate fdmc --device host"),
      ("ForgeDriveMC.py generate --device host", "fd.py ForgeDriveMC generate --device host"),
      ("UnitTests.py build", "fd.py build UnitTests"),
      ("ForgeTool.py build --asan", "fd.py ForgeTool build --asan"),
      ("ForgeTool.py clean", "fd.py clean fdtool"),
      ("ForgeTool.py build --release", "fd.py build --release fdtool"),
      ("UnitTests.py test --asan --filter DAQ", "fd.py test asan --filter DAQ"),
      ("Middleware.py --write", "fd.py middleware --write"),
    ]:
      with self.subTest(command=standalone):
        self.assertEqual(self.RunCli(*standalone.split(), "--dry-run"), self.RunCli(*facade.split(), "--dry-run"))
    self.assertFalse((self.root / ".fd").exists())

  def testFirmwarePositionSelection(self):
    board = run_path(str(self.root / "ForgeDriveMC/FdDrvCfg.py"))
    resolve = board["drvCfg"]
    base = resolve({"device": {"platform": "host"}, "configExports": {}})
    choices = board["firmwareConfig"]
    for dev, target, platform in (("host", "host", "host"), ("stm32f401xc", "nonHost", "stm32")):
      for source in ("Hall", "Encoder", "OpenLoop", "Model"):
        with self.subTest(dev=dev, source=source):
          choices[target]["position"] = source
          ctx = {"device": {"platform": platform}, "configExports": {}}
          if source == "Model" and target == "nonHost":
            with self.assertRaisesRegex(ValueError, "requires Host SIL"):
              resolve(ctx)
            continue
          drivers = resolve(ctx)
          self.assertEqual(ctx["configExports"]["position"], source)
          expected = dict(base)
          if source in ("Hall", "Encoder"):
            expected[source] = board["positionInputs"][platform][source]
          self.assertEqual(drivers, expected)
          self.assertFalse({"Hall", "Encoder"} & base.keys())
    cfg = self.root / "ForgeDriveMC/FdDrvCfg.py"
    out = self.root / "FdDrv"
    cmd = [Project.PythonExe, Project.Root / "fdlib/driver/Gen/Gen.py", cfg, "-d", "stm32f401xc", "-o", out]
    subprocess.run(cmd, check=True)
    manifest = json.loads((out / ".fd_manifest").read_text())
    self.assertEqual(manifest["configExports"], {"position": "Hall"})
    self.assertTrue((out / "Hall.h").is_file())
    self.assertFalse((out / "Encoder.h").exists())

  def testDiscovery(self):
    projects = json.loads(self.RunCli("fd.py", "list", "--json"))
    self.assertEqual(set(projects), {"ForgeDriveMC", "ForgeTool", "Dvp", "DvpBench", "UnitTests"})
    for name, info in projects.items():
      for operation in info["operations"]:
        self.assertIn(operation, self.RunCli("fd.py", name, operation, "--help"))

  def testDvpCommands(self):
    source = self.root / "Dvp"
    for path in ("Pcd/Pcd_Timer.cpp", "platform/host/FdDrvCfg.py", "Io.cpp"):
      (source / path).parent.mkdir(parents=True, exist_ok=True)
      (source / path).touch()
    options = ["--device", "host", "--procedure", "Timer", "--release", "--dry-run"]
    for operation in ("generate", "configure", "build", "clean"):
      with self.subTest(operation=operation):
        plan = self.RunCli("Dvp.py", operation, *options)
        self.assertIn(str(source / "build/host/Timer/release"), plan)
        self.assertEqual(plan, self.RunCli("fd.py", "Dvp", operation, *options))
        self.assertEqual(plan, self.RunCli("fd.py", operation, "dvp", *options))
    self.assertEqual(self.RunCli("Dvp.py", "build", "--config", "mc", *options),
                     self.RunCli("fd.py", "build", "--config", "mc", "dvp", *options))
    self.RunCli("fd.py", "Dvp", "build", "--device", "host", "--dry-run", code=2)

  def testAsanBuildTrees(self):
    for name, directory, option in [("ForgeTool", "ForgeTool", "FD_TOOL_ASAN"), ("UnitTests", "fdlib", "FD_TEST_ASAN")]:
      root = self.root / directory / "build"
      for operation in ("configure", "build", "clean"):
        plan = self.RunCli("fd.py", name, operation, "--debug", "--asan", "--dry-run")
        self.assertIn(str(root / "asan"), plan)
        if operation != "clean":
          self.assertIn("-DCMAKE_BUILD_TYPE=Debug", plan)
          self.assertIn(f"-D{option}=ON", plan)
      for mode in ("debug", "release"):
        plan = self.RunCli("fd.py", name, "build", "--" + mode, "--dry-run")
        self.assertIn(str(root / mode), plan)
        self.assertIn(f"-D{option}=OFF", plan)

  def testCleanAll(self):
    self.assertIn("No build directories", self.RunCli("fd.py", "clean", "-a"))
    self.assertFalse((self.root / ".fd").exists())
    self.env["FD_BUILD_ROOT"] = str(self.root / "build")
    root = self.root / "build"
    trees = ["fdmc/host/debug", "fdmc/host/release", "fdmc/part/debug", "fdtool/release", "fdtool/asan", "dvp/host/Timer/debug", "dvp/part/Mc3p/release", "test/asan"]
    for tree in trees:
      path = root / tree
      (path / "generated").mkdir(parents=True)
      (path / "generated/artifact").touch()
      if tree != "fdmc/host/release":
        (path / "CMakeCache.txt").touch()
    unrelated = root / "fdtool/notes"
    unrelated.mkdir()
    plan = self.RunCli("ForgeDriveMC.py", "clean", "--all", "--device", "host", "--dry-run")
    self.assertEqual(plan.count("cmake -E rm -rf"), 2)
    self.assertNotIn("part", plan)
    self.assertFalse((self.root / ".fd").exists())
    self.assertTrue(all((root / tree).is_dir() for tree in trees))
    self.RunCli("ForgeDriveMC.py", "clean", "-a", "--device", "host")
    for tree in trees:
      self.assertEqual((root / tree).exists(), not tree.startswith("fdmc/host/"))
    self.RunCli("fd.py", "clean", "-a")
    self.assertFalse(any((root / tree).exists() for tree in trees))
    self.assertTrue(unrelated.is_dir())
    self.assertFalse((root / "test/debug").exists())
    ReadRecords = json.loads(self.RunCli("fd.py", "jobs", "--json"))
    self.assertEqual([len(rec["steps"]) for rec in ReadRecords], [len(trees) - 2, 2])
    self.assertFalse(list((self.root / ".fd/locks").iterdir()))

  def testCleanAllRefusesRedirectedTreeBeforeDeleting(self):
    root = self.root / "ForgeTool/build"
    (root / "debug").mkdir(parents=True)
    try:
      (root / "release").symlink_to(self.tools, target_is_directory=True)
    except OSError as exc:
      self.skipTest(str(exc))
    self.RunCli("ForgeTool.py", "clean", "-a", code=2)
    self.assertTrue((root / "debug").is_dir())
    self.assertTrue((self.tools / "ForgeTool.py").is_file())

  def testPlainCleanPreservesCache(self):
    source = self.root / "ForgeTool"
    source.mkdir()
    (source / "CMakeLists.txt").write_text(
      "cmake_minimum_required(VERSION 3.20)\nproject(Fixture NONE)\nadd_custom_command(OUTPUT artifact COMMAND ${CMAKE_COMMAND} -E touch artifact)\nadd_custom_target(fixture ALL DEPENDS artifact)\n"
    )
    path = source / "build/debug"
    self.RunCli("ForgeTool.py", "build")
    self.assertTrue((path / "artifact").exists())
    self.RunCli("ForgeTool.py", "clean")
    self.assertTrue((path / "CMakeCache.txt").is_file())
    self.assertFalse((path / "artifact").exists())

  def testCleanAllConflicts(self):
    for args in ["UnitTests clean --all --asan", "ForgeTool clean -a --release", "ForgeTool clean -a --asan", "ForgeDriveMC clean", "ForgeDriveMC clean -a --device ../bad"]:
      self.RunCli("fd.py", *args.split(), "--dry-run", code=2)

  def testInvalidTargets(self):
    for args in ["build fdmc --device ../bad", "clean fdmc --device COM1", "build fdtool --asan --release", "ForgeDriveMC build --device host --asan", "test --release --asan", "test -j 0"]:
      self.RunCli("fd.py", *args.split(), "--dry-run", code=2)

  def testDriverModuleNames(self):
    cfg = self.root / "FdDrvCfg.py"
    out = self.root / "FdDrv"
    cmd = [Project.PythonExe, Project.Root / "fdlib/driver/Gen/Gen.py", "-o", out]
    cfg.write_text('drvCfg = {"Systick": {}, "Timer": {"instances": [{"name": "Pulse"}]}}\n')
    subprocess.run(cmd, cwd=self.root, check=True)
    self.assertTrue((out / "Systick.cpp").is_file())
    self.assertIn("FdTimer_Pulse_Init", (out / "Timer.h").read_text())
    self.assertIn("DEVICE_CPU_CORE", (out / "device.cmake").read_text())
    manifest = json.loads((out / ".fd_manifest").read_text())
    self.assertFalse(manifest["error"])
    self.assertIn(str(out / "Timer.h"), manifest["generatedFiles"])
    self.assertTrue(all(Path(path).is_file() for path in manifest["generatedFiles"]))

    for src, diagnostic in [('config = {}', 'drvCfg'), ('drvCfg = {"timer": {}}', 'PascalCase')]:
      cfg.write_text(src)
      failure = subprocess.run(cmd, cwd=self.root, capture_output=True, text=True)
      self.assertNotEqual(failure.returncode, 0)
      self.assertIn(diagnostic, failure.stderr)
      self.assertTrue((out / "Timer.h").is_file())

  def testFailureStopsBeforeCmake(self):
    drv = self.root / "fdlib/driver/Gen/Gen.py"
    drv.parent.mkdir(parents=True)
    drv.write_text('print("generation failed")\nraise SystemExit(17)\n')
    self.RunCli("ForgeDriveMC.py", "build", "--device", "host", code=17)
    outputs = dict(line.split("=", 1) for line in (self.root / "outputs").read_text().splitlines())
    rec = json.loads((self.root / outputs["run_dir"] / "result.json").read_text())
    self.assertEqual(rec["id"], outputs["run_id"])
    self.assertEqual(rec["status"], "failed")
    self.assertEqual(rec["exit_code"], 17)
    self.assertEqual(len(rec["steps"]), 1)
    self.assertIn("generation failed", self.RunCli("fd.py", "logs", rec["id"]))
    self.assertIn(rec["id"], self.RunCli("fd.py", "jobs"))
    self.assertEqual([rec], json.loads(self.RunCli("fd.py", "jobs", "--json")))
    self.assertFalse(list((self.root / ".fd/locks").iterdir()))

  def testCtestTotals(self):
    path = self.root / "tests.xml"
    path.write_text('<testsuite tests="6" failures="1" skipped="2"/>')
    self.assertEqual(Project.ReadTestSummary(path), {"tests": 6, "failures": 1, "skipped": 2, "errors": 0, "disabled": 0})
    path.write_text("<testsuite")
    self.assertIn("error", Project.ReadTestSummary(path))

  def testLockExclusion(self):
    with patch.object(Project, "StateDir", self.root / ".fd"):
      with Project.Acquire("build-a", "first", {}):
        with Project.Acquire("build-b", "second", {}):
          for key in ("build-a", "bindings-write"):
            with self.assertRaises(Project.BusyErr), Project.Acquire(key, "blocked", {}):
              self.fail("conflicting job admitted")

  def testPublishPreservesUnchangedFiles(self):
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
    Publish(source, dest)
    self.assertEqual((dest / "same").stat().st_mtime, 100)
    self.assertFalse((dest / "stale").exists())
    self.assertFalse((dest / "removed").exists())
    self.assertEqual((dest / "new").read_text(), "new")
