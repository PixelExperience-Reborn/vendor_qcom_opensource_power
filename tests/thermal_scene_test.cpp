/*
 * SPDX-FileCopyrightText: PixelExperience-Reborn
 * SPDX-License-Identifier: Apache-2.0
 */

// Host test of ThermalScenePolicy: c++ -std=c++17 tests/thermal_scene_test.cpp

#include "../thermal_scene.h"

#include <cstdio>
#include <cstdlib>

using pe::power::ThermalScenePolicy;

static int failures = 0;

static void Expect(int actual, int expected, const char* what) {
    if (actual != expected) {
        std::fprintf(stderr, "FAIL %s: %d, expected %d\n", what, actual, expected);
        ++failures;
    }
}

int main() {
    constexpr int kNoChange = ThermalScenePolicy::kNoChange;
    ThermalScenePolicy policy(30, 0);

    // Start: PowerManagerService turns INTERACTIVE on.
    Expect(policy.SetInteractive(true), 30, "screen on at start");
    Expect(policy.SetInteractive(true), kNoChange, "screen on again");

    // Screen off and on.
    Expect(policy.SetInteractive(false), 0, "screen off");
    Expect(policy.SetInteractive(false), kNoChange, "screen off again");
    Expect(policy.SetInteractive(true), 30, "screen on");

    // Battery saver wins over the screen.
    Expect(policy.SetLowPower(true), 0, "battery saver on");
    Expect(policy.SetInteractive(false), kNoChange, "screen off in battery saver");
    Expect(policy.SetInteractive(true), kNoChange, "screen on in battery saver");
    Expect(policy.SetLowPower(false), 30, "battery saver off, screen on");

    // Battery saver turned off while the screen is off.
    Expect(policy.SetInteractive(false), 0, "screen off");
    Expect(policy.SetLowPower(true), kNoChange, "battery saver on, screen off");
    Expect(policy.SetLowPower(false), kNoChange, "battery saver off, screen off");
    Expect(policy.Scene(), 0, "scene with the screen off");

    // A failed write is written again on the next update.
    Expect(policy.SetInteractive(true), 30, "screen on");
    policy.Forget();
    Expect(policy.SetInteractive(true), 30, "screen on after a failed write");

    // Battery saver before the first INTERACTIVE.
    ThermalScenePolicy early(30, 0);
    Expect(early.SetLowPower(true), 0, "battery saver first");
    Expect(early.SetInteractive(true), kNoChange, "screen on in battery saver");

    if (failures) return EXIT_FAILURE;
    std::printf("thermal_scene: OK\n");
    return EXIT_SUCCESS;
}
