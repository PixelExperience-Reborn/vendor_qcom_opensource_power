# SPDX-FileCopyrightText: PixelExperience-Reborn
# SPDX-License-Identifier: Apache-2.0
"""ADPF hint sessions: the boost logic on the host, and how the HAL uses it."""

import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read(name):
    return (ROOT / name).read_text()


class AdpfBoostLogicTest(unittest.TestCase):
    def test_host_program(self):
        compiler = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
        if not compiler:
            self.skipTest("no host C++ compiler")
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / "adpf_boost_test"
            subprocess.run(
                [compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-o", str(binary),
                 str(ROOT / "tests" / "adpf_boost_test.cpp")],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("adpf_boost: OK", result.stdout)


class AdpfSessionWiringTest(unittest.TestCase):
    def test_power_v4_everywhere(self):
        bp = read("Android.bp")
        self.assertIn('"android.hardware.power-V4-ndk"', bp)
        self.assertNotRegex(bp, r"android\.hardware\.power-V[0-35-9]-ndk")
        self.assertRegex(read("power.xml"),
                         r"<name>android\.hardware\.power</name>\s*<version>4</version>")

    def test_session_has_the_v4_methods(self):
        header = read("PowerHintSession.h")
        for method in ("updateTargetWorkDuration", "reportActualWorkDuration", "pause",
                       "resume", "close", "sendHint", "setThreads"):
            self.assertRegex(header, rf"ndk::ScopedAStatus {method}\([^)]*\) override;")
        self.assertIn("pe::power::FrameBoostPolicy mPolicy;", header)

    def test_session_feeds_the_policy_and_boosts(self):
        src = read("PowerHintSession.cpp")
        self.assertIn("mPolicy.OnReport(", src)
        self.assertIn("mPolicy.OnHint(", src)
        self.assertIn("mPolicy.SetTarget(", src)
        self.assertIn("mPolicy.SetPaused(true)", src)
        self.assertIn("mPolicy.SetPaused(false)", src)
        self.assertIn("mPolicy.Close()", src)
        self.assertEqual(src.count("if (boost) FrameBoost();"), 2)
        # The perf HAL is called outside the session lock.
        self.assertRegex(src, r"boost = mPolicy\.OnReport\([^;]*;\s*\}\s*if \(boost\) FrameBoost\(\);")
        # An empty thread list is refused, as VTS expects of power 4.
        self.assertRegex(src, r"threadIds\.empty\(\)\) return ndk::ScopedAStatus::fromExceptionCode"
                              r"\(EX_ILLEGAL_ARGUMENT\)")
        # A renewed lock releases the old one; one that ran out is not released.
        self.assertRegex(src, r"Action::kRenew\) release_frame_boost\(gBoostHandle\);")

    def test_the_session_gets_its_target(self):
        self.assertIn("*_aidl_return = setPowerHintSession(durationNanos);", read("Power.cpp"))

    def test_the_boost_is_the_perf_hal_scroll_boost(self):
        src = read("power-common.c")
        body = re.search(r"int process_frame_boost\(int duration_ms\) \{(.*?)\n\}", src, re.S)
        self.assertIsNotNone(body)
        self.assertIn("process_boost(VENDOR_HINT_SCROLL_BOOST, duration_ms, SCROLL_VERTICAL)",
                      body.group(1))
        header = read("power-common.h")
        self.assertIn("int process_frame_boost(int duration_ms);", header)
        self.assertIn("void release_frame_boost(int handle);", header)


if __name__ == "__main__":
    unittest.main()
