/*
 * Copyright (c) 2023 Qualcomm Innovation Center, Inc. All rights reserved.
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#include "PowerHintSession.h"

#include <android-base/logging.h>

#include <chrono>

#include "power-common.h"

#define LOG_TAG "QTI PowerHAL"

using aidl::android::hardware::power::IPowerHintSession;
using aidl::android::hardware::power::SessionHint;
using aidl::android::hardware::power::WorkDuration;
using pe::power::BoostWindow;

namespace {

std::mutex gBoostLock;
BoostWindow gBoostWindow;
int gBoostHandle = 0;

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
}

/* Takes or renews the perf HAL scroll boost that the sessions share. */
void FrameBoost() {
    std::lock_guard<std::mutex> lock(gBoostLock);
    const BoostWindow::Action action = gBoostWindow.Request(NowMs());
    if (action == BoostWindow::Action::kNone) return;
    const int handle = process_frame_boost(BoostWindow::kHoldMs);
    if (handle <= 0) {
        gBoostWindow.Failed();
        return;
    }
    if (action == BoostWindow::Action::kRenew) release_frame_boost(gBoostHandle);
    gBoostHandle = handle;
}

}  // namespace

std::shared_ptr<IPowerHintSession> setPowerHintSession(int64_t targetDurationNanos) {
    return ndk::SharedRefBase::make<PowerHintSessionImpl>(targetDurationNanos);
}

int64_t getSessionPreferredRate() {
    return 16666666L;
}

PowerHintSessionImpl::PowerHintSessionImpl(int64_t targetDurationNanos)
    : mPolicy(targetDurationNanos) {}

ndk::ScopedAStatus PowerHintSessionImpl::updateTargetWorkDuration(int64_t in_targetDurationNanos) {
    if (in_targetDurationNanos <= 0) return ndk::ScopedAStatus::ok();
    std::lock_guard<std::mutex> lock(mLock);
    mPolicy.SetTarget(in_targetDurationNanos);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus PowerHintSessionImpl::reportActualWorkDuration(
        const std::vector<WorkDuration>& in_durations) {
    std::vector<int64_t> actual;
    actual.reserve(in_durations.size());
    for (const WorkDuration& duration : in_durations) actual.push_back(duration.durationNanos);
    bool boost;
    {
        std::lock_guard<std::mutex> lock(mLock);
        boost = mPolicy.OnReport(actual.data(), actual.size());
    }
    if (boost) FrameBoost();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus PowerHintSessionImpl::pause() {
    std::lock_guard<std::mutex> lock(mLock);
    mPolicy.SetPaused(true);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus PowerHintSessionImpl::resume() {
    std::lock_guard<std::mutex> lock(mLock);
    mPolicy.SetPaused(false);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus PowerHintSessionImpl::close() {
    std::lock_guard<std::mutex> lock(mLock);
    mPolicy.Close();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus PowerHintSessionImpl::sendHint(SessionHint hint) {
    bool boost;
    {
        std::lock_guard<std::mutex> lock(mLock);
        boost = mPolicy.OnHint(static_cast<int32_t>(hint));
    }
    if (boost) FrameBoost();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus PowerHintSessionImpl::setThreads(const std::vector<int32_t>& threadIds) {
    if (threadIds.empty()) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    /* The boost is system wide: the threads of the session do not change it. */
    return ndk::ScopedAStatus::ok();
}
