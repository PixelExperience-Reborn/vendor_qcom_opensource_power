/*
 * SPDX-FileCopyrightText: PixelExperience-Reborn
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host test of adpf_boost.h: tests/test_adpf_boost.py builds and runs it.
 */

#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../adpf_boost.h"

using pe::power::BoostWindow;
using pe::power::FrameBoostPolicy;

static int failures = 0;

#define EXPECT(cond)                                                  \
    do {                                                              \
        if (!(cond)) {                                                \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                               \
        }                                                             \
    } while (0)

static bool Report(FrameBoostPolicy& p, std::vector<int64_t> frames) {
    return p.OnReport(frames.data(), frames.size());
}

int main() {
    const int64_t k120 = 8'333'333, k60 = 16'666'667;

    /* A frame over its target asks for a boost; one on time does not. */
    FrameBoostPolicy p(k120);
    EXPECT(!Report(p, {4'000'000}));
    EXPECT(Report(p, {9'000'000}));
    EXPECT(!Report(p, {}));

    /* Two frames in a row at 80% of the target or more ask for one. */
    EXPECT(!Report(p, {7'000'000}));
    EXPECT(Report(p, {7'000'000}));
    /* The count starts again after a boost and after a light frame. */
    EXPECT(!Report(p, {7'000'000}));
    EXPECT(!Report(p, {2'000'000}));
    EXPECT(!Report(p, {7'000'000}));
    EXPECT(Report(p, {6'700'000, 1'000'000, 6'700'000, 6'700'000}));
    /* 80% exactly counts, just under does not. */
    FrameBoostPolicy edge(10'000'000);
    EXPECT(!Report(edge, {8'000'000}));
    EXPECT(Report(edge, {8'000'000}));
    EXPECT(!Report(edge, {7'999'999, 7'999'999}));
    EXPECT(!Report(edge, {10'000'000}));
    EXPECT(Report(edge, {10'000'001}));

    /* A new target restarts the count and changes the deadline. */
    FrameBoostPolicy t(k120);
    EXPECT(!Report(t, {7'000'000}));
    t.SetTarget(k60);
    EXPECT(!Report(t, {7'000'000, 9'000'000}));
    EXPECT(Report(t, {17'000'000}));
    EXPECT(t.target_ns() == k60);

    /* Work not paced like frames (below 30 fps) never asks. */
    FrameBoostPolicy slow(1'000'000'000);
    EXPECT(!Report(slow, {2'000'000'000}));
    FrameBoostPolicy fps30(FrameBoostPolicy::kMaxFrameTargetNs);
    EXPECT(Report(fps30, {FrameBoostPolicy::kMaxFrameTargetNs + 1}));
    FrameBoostPolicy fps29(FrameBoostPolicy::kMaxFrameTargetNs + 1);
    EXPECT(!Report(fps29, {FrameBoostPolicy::kMaxFrameTargetNs * 2}));
    FrameBoostPolicy zero(0);
    EXPECT(!Report(zero, {1}));
    EXPECT(!zero.OnHint(FrameBoostPolicy::kCpuLoadUp));
    EXPECT(!slow.OnHint(FrameBoostPolicy::kCpuLoadUp));

    /* Only CPU_LOAD_UP of the hints asks for a boost. */
    FrameBoostPolicy h(k120);
    EXPECT(h.OnHint(FrameBoostPolicy::kCpuLoadUp));
    EXPECT(!h.OnHint(FrameBoostPolicy::kCpuLoadDown));
    EXPECT(!h.OnHint(FrameBoostPolicy::kCpuLoadReset));
    EXPECT(!h.OnHint(FrameBoostPolicy::kCpuLoadResume));
    EXPECT(!h.OnHint(FrameBoostPolicy::kPowerEfficiency));
    EXPECT(!h.OnHint(5));
    EXPECT(!h.OnHint(-1));

    /* A paused session asks for nothing until it resumes; a closed one never. */
    FrameBoostPolicy s(k120);
    EXPECT(!Report(s, {7'000'000}));
    s.SetPaused(true);
    EXPECT(s.paused());
    EXPECT(!Report(s, {20'000'000}));
    EXPECT(!s.OnHint(FrameBoostPolicy::kCpuLoadUp));
    s.SetPaused(false);
    EXPECT(!Report(s, {7'000'000}));
    EXPECT(Report(s, {7'000'000}));
    s.Close();
    EXPECT(s.closed());
    EXPECT(!Report(s, {20'000'000}));
    EXPECT(!s.OnHint(FrameBoostPolicy::kCpuLoadUp));
    s.SetPaused(false);
    EXPECT(!Report(s, {20'000'000}));

    /* The shared window: the first request takes the lock. */
    using A = BoostWindow::Action;
    BoostWindow w;
    EXPECT(w.Request(1000) == A::kAcquire);
    /* While more than kRenewMs is left, requests change nothing. */
    EXPECT(w.Request(1000) == A::kNone);
    EXPECT(w.Request(1000 + BoostWindow::kHoldMs - BoostWindow::kRenewMs - 1) == A::kNone);
    /* With kRenewMs or less left it renews the running lock. */
    const int64_t renew = 1000 + BoostWindow::kHoldMs - BoostWindow::kRenewMs;
    EXPECT(w.Request(renew) == A::kRenew);
    EXPECT(w.Request(renew + 1) == A::kNone);
    /* Once the lock ran out, a request takes a new one, with nothing to release. */
    EXPECT(w.Request(renew + BoostWindow::kHoldMs) == A::kAcquire);
    EXPECT(w.Request(renew + BoostWindow::kHoldMs + 1) == A::kNone);
    /* A refused lock is asked for again at the next request. */
    BoostWindow f;
    EXPECT(f.Request(5000) == A::kAcquire);
    f.Failed();
    EXPECT(f.Request(5001) == A::kAcquire);
    /* Renewal rate: a request every 8 ms for a second calls the perf HAL at most
       1000 / (kHoldMs - kRenewMs) + 1 times. */
    BoostWindow r;
    int calls = 0;
    for (int64_t now = 0; now < 1000; now += 8)
        if (r.Request(now) != A::kNone) calls++;
    EXPECT(calls <= 1000 / (BoostWindow::kHoldMs - BoostWindow::kRenewMs) + 1);
    EXPECT(calls >= 1000 / BoostWindow::kHoldMs);

    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("adpf_boost: OK");
    return 0;
}
