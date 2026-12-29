# SPDX-FileCopyrightText: PixelExperience-Reborn
# SPDX-License-Identifier: Apache-2.0
"""Thermal daemon scene: the policy on the host, and how the HAL uses it."""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read(name):
    return (ROOT / name).read_text()


class ThermalScenePolicyTest(unittest.TestCase):
    def test_host_program(self):
        compiler = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
        if not compiler:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "thermal_scene_test"
            subprocess.run(
                [compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-o", str(binary),
                 str(ROOT / "tests" / "thermal_scene_test.cpp")],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("thermal_scene: OK", result.stdout)


class ThermalSceneWiringTest(unittest.TestCase):
    def test_board_options(self):
        bp = read("Android.bp")
        for name, flag in (("thermal_scene_node", r'-DTHERMAL_SCENE_NODE=\"%s\"'),
                           ("thermal_scene_interactive", "-DTHERMAL_SCENE_INTERACTIVE=%s"),
                           ("thermal_scene_idle", "-DTHERMAL_SCENE_IDLE=%s")):
            self.assertIn(f'"{name}",', bp)
            self.assertIn(f'{name}: {{\n            cflags: ["{flag}"],', bp)

    def test_modes_drive_the_scene(self):
        src = read("Power.cpp")
        self.assertIn('#include "thermal_scene.h"', src)
        # Off unless the board sets all three options.
        self.assertIn("#error", src)
        self.assertRegex(src, r"case Mode::INTERACTIVE:\s*setInteractive\(enabled\);\s*"
                              r"#ifdef PE_THERMAL_SCENE\s*setThermalSceneInteractive\(enabled\);")
        # First in the switch: no other case falls through into it.
        self.assertRegex(src, r"switch \(type\) \{\s*#ifdef PE_THERMAL_SCENE\s*case Mode::LOW_POWER:\s*"
                              r"setThermalSceneLowPower\(enabled\);\s*break;\s*#endif")
        self.assertRegex(src, r"#ifndef PE_THERMAL_SCENE\s*case Mode::LOW_POWER:\s*#endif")
        # LOW_POWER is reported as supported, or PowerManagerService never sends it.
        supported = src.split("Power::isModeSupported", 1)[1].split("Power::setBoost", 1)[0]
        self.assertRegex(supported, r"#ifdef PE_THERMAL_SCENE[^#]*case Mode::LOW_POWER:")
        # One lock around the policy and the write; a failed write is retried.
        self.assertEqual(src.count("std::lock_guard<std::mutex> lock(gThermalSceneLock);"), 2)
        self.assertIn("gThermalScene.Forget();", src)


if __name__ == "__main__":
    unittest.main()
