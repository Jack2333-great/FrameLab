#include "core/BenchmarkRunController.h"

#include <iostream>
#include <limits>

int main()
{
    int failures = 0;
    auto check = [&](bool condition, const char* name) {
        std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
        if (!condition) ++failures;
    };

    BenchmarkRunController controller;
    check(!controller.isRunning() && controller.progress().progressPercent == 0,
          "initial state is idle");

    controller.start();
    controller.observeFrame({0.0, 0.0});
    controller.observeFrame({1.0, -1.0});
    controller.observeFrame({2.0, std::numeric_limits<double>::quiet_NaN()});
    check(controller.progress().validFrameCount == 0
          && controller.progress().durationMs == 0.0,
          "invalid frames do not advance standard run");

    for (int index = 0; index < 1199; ++index)
        controller.observeFrame({static_cast<double>(index), 100.0});
    check(!controller.progress().readyToComplete
          && controller.progress().remainingFrameCount == 1
          && controller.progress().remainingDurationMs == 100.0,
          "run remains active below both two-minute thresholds");

    const auto completed = controller.observeFrame({1199.0, 100.0});
    check(completed.readyToComplete
          && completed.durationMs == BenchmarkProtocol::MinimumDurationMs
          && completed.validFrameCount == BenchmarkProtocol::MinimumFrameCount
          && completed.progressPercent == 100,
          "two minutes and 1200 valid frames complete the run");

    controller.stop();
    controller.observeFrame({1200.0, 100.0});
    check(!controller.isRunning()
          && controller.progress().validFrameCount == 1200,
          "stopped controller ignores later frames and retains progress");

    BenchmarkRunController durationOnly;
    durationOnly.start();
    for (int index = 0; index < 300; ++index)
        durationOnly.observeFrame({static_cast<double>(index), 400.0});
    check(!durationOnly.progress().readyToComplete
          && durationOnly.progress().remainingDurationMs == 0.0
          && durationOnly.progress().remainingFrameCount == 900,
          "duration alone cannot complete a low-frame-count run");

    BenchmarkRunController framesOnly;
    framesOnly.start();
    for (int index = 0; index < 1200; ++index)
        framesOnly.observeFrame({static_cast<double>(index), 99.0});
    check(!framesOnly.progress().readyToComplete
          && framesOnly.progress().remainingFrameCount == 0
          && framesOnly.progress().remainingDurationMs > 0.0,
          "frame count alone cannot complete a short run");

    controller.start();
    check(controller.isRunning() && controller.progress().validFrameCount == 0,
          "starting again resets previous progress");

    BenchmarkRunController compact(1000.0, 10);
    compact.start();
    for (int index = 0; index < 5; ++index)
        compact.observeFrame({static_cast<double>(index), 100.0});
    check(compact.progress().progressPercent == 50,
          "progress follows the slower requirement");

    BenchmarkRunController infiniteTarget(std::numeric_limits<double>::infinity(), 1);
    infiniteTarget.start();
    infiniteTarget.observeFrame({0.0, BenchmarkProtocol::MinimumDurationMs});
    check(infiniteTarget.progress().readyToComplete
          && infiniteTarget.progress().progressPercent == 100,
          "infinite requested duration falls back to the finite protocol threshold");

    return failures ? 1 : 0;
}
