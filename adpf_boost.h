/*
 * SPDX-FileCopyrightText: PixelExperience-Reborn
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace pe::power {

/*
 * Android 17 paces frames with ADPF: HWUI opens a hint session for the UI
 * thread and the RenderThread of every app and reports how long each frame
 * took against its deadline, and the views send CPU_LOAD_UP on a touch down
 * (adpf_viewrootimpl_action_down_boost) and for frames they mark expensive.
 * The stock OS sends its scroll, fling and launch boosts to the Qualcomm perf
 * HAL instead, through the Qualcomm BoostFramework in its framework. This HAL
 * turns the ADPF reports into that perf HAL scroll boost, whose resources the
 * stock perfboostsconfig.xml sets per refresh rate.
 *
 * A session asks for a boost when the work runs at or past its deadline: one
 * frame over its target, or kNearFrames frames in a row at
 * kNearDeadlinePermille of it or more; a light frame resets the count.
 * CPU_LOAD_UP asks for one too. CPU_LOAD_RESET does not: HWUI sends it for
 * the first frame after 100 ms of idle, which is also every blink of a text
 * cursor, and the touch that starts a scroll already has its boost from
 * PowerManagerService (Boost::INTERACTION). Only sessions paced like frames
 * ask (a target of kMaxFrameTargetNs or less: 30 fps and up), and a paused or
 * closed session asks for nothing.
 */
class FrameBoostPolicy {
  public:
    static constexpr int64_t kMaxFrameTargetNs = 34'000'000;
    static constexpr int64_t kNearDeadlinePermille = 800;
    static constexpr int kNearFrames = 2;

    /* The SessionHint values of android.hardware.power 4. */
    static constexpr int32_t kCpuLoadUp = 0;
    static constexpr int32_t kCpuLoadDown = 1;
    static constexpr int32_t kCpuLoadReset = 2;
    static constexpr int32_t kCpuLoadResume = 3;
    static constexpr int32_t kPowerEfficiency = 4;

    explicit FrameBoostPolicy(int64_t target_ns) : target_ns_(target_ns) {}

    void SetTarget(int64_t target_ns) {
        target_ns_ = target_ns;
        near_in_a_row_ = 0;
    }

    void SetPaused(bool paused) {
        paused_ = paused;
        near_in_a_row_ = 0;
    }

    void Close() {
        closed_ = true;
        near_in_a_row_ = 0;
    }

    /* Whether a report of these frame durations (in ns) asks for a boost. */
    bool OnReport(const int64_t* actual_ns, size_t count) {
        if (!Active() || !FrameLike())
            return false;
        bool boost = false;
        for (size_t i = 0; i < count; i++) {
            const int64_t actual = actual_ns[i];
            if (actual > target_ns_) {
                boost = true;
                near_in_a_row_ = 0;
            } else if (actual * 1000 >= target_ns_ * kNearDeadlinePermille) {
                if (++near_in_a_row_ >= kNearFrames) {
                    boost = true;
                    near_in_a_row_ = 0;
                }
            } else {
                near_in_a_row_ = 0;
            }
        }
        return boost;
    }

    /* Whether this session hint asks for a boost. */
    bool OnHint(int32_t hint) const { return Active() && FrameLike() && hint == kCpuLoadUp; }

    int64_t target_ns() const { return target_ns_; }
    bool paused() const { return paused_; }
    bool closed() const { return closed_; }

  private:
    bool Active() const { return !paused_ && !closed_; }
    bool FrameLike() const { return target_ns_ > 0 && target_ns_ <= kMaxFrameTargetNs; }

    int64_t target_ns_;
    int near_in_a_row_ = 0;
    bool paused_ = false;
    bool closed_ = false;
};

/*
 * The perf HAL lock that the sessions share. A boost holds the scroll boost
 * for kHoldMs; a request while more than kRenewMs of it is left changes
 * nothing, so a run of late frames renews the lock at most every
 * kHoldMs - kRenewMs instead of calling the perf HAL for every frame. A lock
 * that is renewed while it still runs is released once the new one is held;
 * one that ran out has already gone in the perf HAL.
 */
class BoostWindow {
  public:
    static constexpr int64_t kHoldMs = 200;
    static constexpr int64_t kRenewMs = 100;

    enum class Action { kNone, kAcquire, kRenew };

    /* What a request at now_ms does; a new lock lasts kHoldMs. */
    Action Request(int64_t now_ms) {
        if (held_ && until_ms_ - now_ms > kRenewMs)
            return Action::kNone;
        const bool running = held_ && until_ms_ > now_ms;
        held_ = true;
        until_ms_ = now_ms + kHoldMs;
        return running ? Action::kRenew : Action::kAcquire;
    }

    /* The perf HAL refused the new lock: the next request tries again. */
    void Failed() { held_ = false; }

  private:
    bool held_ = false;
    int64_t until_ms_ = 0;
};

}  // namespace pe::power
