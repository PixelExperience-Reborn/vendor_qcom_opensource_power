/*
 * SPDX-FileCopyrightText: PixelExperience-Reborn
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

namespace pe::power {

/*
 * Picks the scene of a thermal daemon that reads its scene from a node, such
 * as mi_thermald, which reads /sys/class/thermal/thermal_message/sconfig and
 * changes its configuration on every write. On its stock OS a system app
 * writes that node; this HAL writes it from the modes PowerManagerService
 * sends: the interactive scene while the screen is on, the idle scene while
 * it is off or dozing (always-on display) and while battery saver is on.
 *
 * Update() and the setters return the scene to write, or kNoChange when the
 * last written scene still holds. Call Forget() when a write failed, so that
 * the next update writes again.
 */
class ThermalScenePolicy {
  public:
    static constexpr int kNoChange = -1;

    ThermalScenePolicy(int interactiveScene, int idleScene)
        : mInteractiveScene(interactiveScene), mIdleScene(idleScene) {}

    int SetInteractive(bool interactive) {
        mInteractive = interactive;
        return Update();
    }

    int SetLowPower(bool lowPower) {
        mLowPower = lowPower;
        return Update();
    }

    int Scene() const { return mInteractive && !mLowPower ? mInteractiveScene : mIdleScene; }

    void Forget() { mWritten = kNoChange; }

  private:
    int Update() {
        const int scene = Scene();
        if (scene == mWritten) return kNoChange;
        mWritten = scene;
        return scene;
    }

    const int mInteractiveScene;
    const int mIdleScene;
    // PowerManagerService sends INTERACTIVE on when it starts, and battery
    // saver when its state is known.
    bool mInteractive = true;
    bool mLowPower = false;
    int mWritten = kNoChange;
};

}  // namespace pe::power
