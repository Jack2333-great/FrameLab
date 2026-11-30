#include "collector/PresentMonCsvParser.h"

#include <cmath>
#include <iostream>

#include <QString>

namespace
{
bool nearlyEqual(
    double left,
    double right)
{
    return std::abs(left - right) < 0.000001;
}

bool frameEquals(
    const FrameData& frame,
    double expectedIndex,
    double expectedFrameTimeMs)
{
    return nearlyEqual(frame.frameIndex, expectedIndex)
        && nearlyEqual(
            frame.frameTimeMs,
            expectedFrameTimeMs);
}

bool expect(
    bool condition,
    const char* scenario)
{
    if (condition) {
        std::cout << scenario << " passed.\n";
        return true;
    }

    std::cerr << scenario << " failed.\n";
    return false;
}
}

int main()
{
    bool allScenariosPassed = true;

    PresentMonCsvParser parser;
    FrameData outputFrame{99.0, 88.0};

    /*
     * 没有读取标题时不能解析数据，
     * 并且不能修改调用者已有的输出对象。
     */
    allScenariosPassed &= expect(
        !parser.parseFrame(
            QStringLiteral("game.exe,12,16.7"),
            outputFrame)
            && frameEquals(outputFrame, 99.0, 88.0),
        "Parse before header");

    /*
     * MsBetweenPresents 不在固定列时，
     * 解析器仍应根据标题找到正确位置。
     */
    allScenariosPassed &= expect(
        parser.setHeader(QString(
            QChar(0xFEFF))
            + QStringLiteral(
                "Application,ProcessID,DisplayedTime,MsBetweenPresents")),
        "Header with BOM and reordered columns");

    allScenariosPassed &= expect(
        parser.parseFrame(
            QStringLiteral("game.exe,12,16.7,12.5"),
            outputFrame)
            && frameEquals(outputFrame, 0.0, 12.5),
        "First valid frame");

    allScenariosPassed &= expect(
        parser.parseFrame(
            QStringLiteral("game.exe,12,45.0,45.0"),
            outputFrame)
            && frameEquals(outputFrame, 1.0, 45.0),
        "Continuous frame index");

    /*
     * 前面的 CSV 字段含有逗号或转义引号时，
     * 目标列的位置不能发生错误偏移。
     */
    allScenariosPassed &= expect(
        parser.parseFrame(
            QStringLiteral(
                "\"Game, \"\"Special\"\".exe\",12,20.0,20.5"),
            outputFrame)
            && frameEquals(outputFrame, 2.0, 20.5),
        "Quoted comma and escaped quote");

    /*
     * 所有失败数据都不能修改输出对象，
     * 也不能消耗下一个有效帧序号。
     */
    const QString invalidRows[] = {
        QStringLiteral("game.exe,12,16.7,NA"),
        QStringLiteral("game.exe,12,16.7,"),
        QStringLiteral("game.exe,12,16.7,0"),
        QStringLiteral("game.exe,12,16.7,-1"),
        QStringLiteral("game.exe,12,16.7,not-a-number"),
        QStringLiteral("game.exe,12,16.7,nan"),
        QStringLiteral("game.exe,12"),
        QStringLiteral("\"unfinished,12,16.7,10.0")
    };

    bool invalidRowsRejected = true;

    for (const QString& invalidRow : invalidRows) {
        FrameData unchangedFrame{77.0, 66.0};

        if (parser.parseFrame(
                invalidRow,
                unchangedFrame)
            || !frameEquals(
                unchangedFrame,
                77.0,
                66.0)) {
            invalidRowsRejected = false;
        }
    }

    allScenariosPassed &= expect(
        invalidRowsRejected,
        "Invalid rows and output preservation");

    allScenariosPassed &= expect(
        parser.parseFrame(
            QStringLiteral("game.exe,12,10.0,10.5"),
            outputFrame)
            && frameEquals(outputFrame, 3.0, 10.5),
        "Invalid rows do not consume index");

    /*
     * 无效的新标题必须让解析器回到未配置状态，
     * 防止继续使用上一份 CSV 的旧列位置。
     */
    allScenariosPassed &= expect(
        !parser.setHeader(QStringLiteral(
            "Application,ProcessID,DisplayedTime"))
            && !parser.parseFrame(
                QStringLiteral("game.exe,12,16.7"),
                outputFrame),
        "Missing target column resets parser");

    allScenariosPassed &= expect(
        !parser.setHeader(QStringLiteral(
            "\"Application,ProcessID,MsBetweenPresents")),
        "Malformed header");

    /*
     * 新的有效标题代表新一次采集，
     * 帧序号应重新从 0 开始。
     */
    allScenariosPassed &= expect(
        parser.setHeader(QStringLiteral(
            "msbetweenpresents,Application"))
            && parser.parseFrame(
                QStringLiteral("8.25,game.exe"),
                outputFrame)
            && frameEquals(outputFrame, 0.0, 8.25),
        "New header resets index");

    allScenariosPassed &= expect(
        parser.setHeader(QStringLiteral("MsBetweenPresents,ProcessID,SwapChainAddress"))
            && parser.parseFrame(QStringLiteral("16,12,0xABC"), outputFrame)
            && !parser.parseFrame(QStringLiteral("1,13,0xABC"), outputFrame)
            && !parser.parseFrame(QStringLiteral("1,12,0xDEF"), outputFrame)
            && parser.parseFrame(QStringLiteral("17,12,0xabc"), outputFrame)
            && frameEquals(outputFrame, 1.0, 17.0),
        "PID and swap chain isolation without index gaps");
    parser.setTargetProcess(42);
    allScenariosPassed &= expect(!parser.setHeader(QStringLiteral("Application,MsBetweenPresents"))
        && !parser.parseFrame(QStringLiteral("game.exe,16"),outputFrame),"explicit PID refuses missing identity column and subsequent rows");
    allScenariosPassed &= expect(parser.setHeader(QStringLiteral("ProcessID,MsBetweenPresents"))
        && !parser.parseFrame(QStringLiteral("12,16"),outputFrame)
        && parser.parseFrame(QStringLiteral("42,16"),outputFrame),"explicit PID cannot be claimed by first other process");
    return allScenariosPassed ? 0 : 1;
}
