#include "PresentMonCsvParser.h"

#include <cmath>
#include "core/FrameValidation.h"

#include <QStringList>

namespace
{

/*
 * 将一行 CSV 拆分成多个字段。
 *
 * 不能直接使用 split(',')，
 * 因为双引号包围的字段内部也可能包含逗号。
 */
bool splitCsvLine(
    const QString& line,
    QStringList& outputFields)
{
    outputFields.clear();

    QString currentField;
    bool insideQuotes = false;

    for(qsizetype index = 0;
        index < line.size();
         ++index){

        const QChar character = line.at(index);

        if(character == QLatin1Char('"')){

            /*
             * CSV 使用两个连续双引号
             * 表示字段内容中的一个双引号。
             */
            if(insideQuotes
                && index+1 < line.size()
                && line.at(index+1) == QLatin1Char('"')){
                currentField += QLatin1Char('"');
                ++index;
            }
            else{
                insideQuotes = !insideQuotes;
            }
        }
        else if(character == QLatin1Char(',')
                && !insideQuotes){
            outputFields.append(currentField);
            currentField.clear();
        }
        else{
            currentField +=character;
        }
    }

    /*
     * 行结束后仍在引号内部，
     * 说明这一行 CSV 不完整。
     */
    if(insideQuotes){
        outputFields.clear();
        return false;
    }

    /*
     * 最后一个字段后面没有逗号，
     * 因此需要在循环结束后单独加入。
     */
    outputFields.append(currentField);

    return true;
}
}

bool PresentMonCsvParser::setHeader(
    const QString& headerLine)
{

    /*
     * 每次读取新标题时都重置解析状态。
     *
     * 这样开始新一次采集时，
     * FrameData 的序号会重新从 0 开始。
     */
    frameTimeColumnIndex = -1;
    processIdColumnIndex = -1;
    swapChainColumnIndex = -1;
    presentTimeColumnIndex = -1;
    screenTimeColumnIndex = -1;
    pcLatencyColumnIndex = -1;
    presentLatencyColumnIndex = -1;
    frameTypeColumnIndex = -1;
    selectSwapChain(0, {});
    nextFrameIndex = 0.0;

    QStringList headerFields;

    if(!splitCsvLine(
            headerLine,
            headerFields)){
        return false;
    }

    /*
     * 不假设 MsBetweenPresents 永远位于固定列。
     *
     * PresentMon 的输出列可能因为版本
     * 或命令行选项发生变化。
     */
    for(qsizetype index = 0;
         index < headerFields.size();
         ++index){

        QString columnName =
            headerFields.at(index).trimmed();

        /*
         * 某些 UTF-8 CSV 文件的第一个字段
         * 可能带有 BOM 标记。
         */
        if(!columnName.isEmpty()
            && columnName.front() == QChar(0xFEFF)){
            columnName.remove(0,1);
        }

        if (columnName.compare(
                QStringLiteral("MsBetweenPresents"),
                Qt::CaseInsensitive) == 0) {

            frameTimeColumnIndex =
                static_cast<int>(index);

        }
        if (columnName.compare(QStringLiteral("ProcessID"), Qt::CaseInsensitive) == 0)
            processIdColumnIndex = static_cast<int>(index);
        if (columnName.compare(QStringLiteral("SwapChainAddress"), Qt::CaseInsensitive) == 0)
            swapChainColumnIndex = static_cast<int>(index);
        if (columnName.compare(QStringLiteral("TimeInMs"), Qt::CaseInsensitive) == 0)
            presentTimeColumnIndex = static_cast<int>(index);
        if (columnName.compare(QStringLiteral("DisplayTimeAbs"), Qt::CaseInsensitive) == 0)
            screenTimeColumnIndex = static_cast<int>(index);
        if (columnName.compare(QStringLiteral("MsPCLatency"), Qt::CaseInsensitive) == 0)
            pcLatencyColumnIndex = static_cast<int>(index);
        if (columnName.compare(QStringLiteral("MsUntilDisplayed"), Qt::CaseInsensitive) == 0)
            presentLatencyColumnIndex = static_cast<int>(index);
        if (columnName.compare(QStringLiteral("FrameType"), Qt::CaseInsensitive) == 0)
            frameTypeColumnIndex = static_cast<int>(index);
    }

    if(expectedProcessId!=0&&processIdColumnIndex<0)frameTimeColumnIndex=-1;
    return frameTimeColumnIndex >= 0;
}

bool PresentMonCsvParser::parseFrame(
    const QString& dataLine,
    FrameData& outputFrame)
{
    Row row;
    if (!inspectRow(dataLine, row) || !FrameValidation::usableTime(row.frameTimeMs)) return false;
    FrameData frame;
    DisplayedFrame displayed;
    if (!acceptRow(row, frame, displayed) || !FrameValidation::usableTime(frame.frameTimeMs)) return false;
    outputFrame = frame;
    return true;
}

void PresentMonCsvParser::selectSwapChain(quint32 pid, const QString& chain)
{
    selectedProcessId = pid;
    selectedSwapChain = chain;
    lastAppPresentMs = -1.0;
    lastScreenTimeMs = -1.0;
}

bool PresentMonCsvParser::acceptRow(const Row& row, FrameData& frame, DisplayedFrame& displayed)
{
    frame = {};
    displayed = {-1.0, false};
    if ((selectedProcessId && row.pid != selectedProcessId)
        || (!selectedSwapChain.isEmpty() && row.chain != selectedSwapChain)) return false;

    if (FrameValidation::usableTime(row.frameTimeMs)
        && (row.presentTimeMs < 0 || row.presentTimeMs > lastAppPresentMs)) {
        // 一个 Present() 可对应多条显示记录。原始间隔只用去重后的应用提交时间。
        const double time = lastAppPresentMs >= 0 && row.presentTimeMs >= 0
            ? row.presentTimeMs - lastAppPresentMs : row.frameTimeMs;
        if (FrameValidation::usableTime(time)) {
            frame = {nextFrameIndex++, time, row.presentTimeMs};
            if (row.presentTimeMs >= 0) lastAppPresentMs = row.presentTimeMs;
        }
    }
    if (row.screenTimeMs >= 0 && row.screenTimeMs > lastScreenTimeMs) {
        displayed = {row.screenTimeMs, row.generated, row.pcLatencyMs, row.presentLatencyMs};
        lastScreenTimeMs = row.screenTimeMs;
    }
    if (frame.frameTimeMs <= 0 && displayed.timeMs < 0) return false;
    selectedProcessId = row.pid;
    selectedSwapChain = row.chain;
    return true;
}

bool PresentMonCsvParser::inspectRow(const QString& dataLine, Row& row) const
{
    if (frameTimeColumnIndex < 0) return false;
    QStringList fields;
    if (!splitCsvLine(dataLine, fields) || frameTimeColumnIndex >= fields.size()) return false;
    Row sample;
    if (processIdColumnIndex >= 0) {
        bool validId = false;
        sample.pid = fields.value(processIdColumnIndex).trimmed().toUInt(&validId);
        if (!validId || sample.pid == 0
            || (expectedProcessId != 0 && sample.pid != expectedProcessId)) return false;
    }
    if (swapChainColumnIndex >= 0) {
        sample.chain = fields.value(swapChainColumnIndex).trimmed().toLower();
        if (sample.chain.isEmpty() || sample.chain.size() > 64 || sample.chain == QStringLiteral("na")) return false;
    }
    auto number = [&fields](int index) {
        bool valid = false;
        const double value = fields.value(index).trimmed().toDouble(&valid);
        return valid && std::isfinite(value) && value >= 0.0 ? value : -1.0;
    };
    const QString type = fields.value(frameTypeColumnIndex).trimmed().toLower();
    sample.generated = type == "intel xess-fg" || type == "amd afmf" || type == "amd fsr-fg"
        || type == "nvidia dlss" || type == "nvidia dlss-fg" || type == "nvidia dlssg";
    const bool repeated = type == "repeated";
    const double duration = number(frameTimeColumnIndex);
    sample.presentTimeMs = number(presentTimeColumnIndex);
    if (!sample.generated && !repeated && FrameValidation::usableTime(duration)) sample.frameTimeMs = duration;
    // 这里只接收带显示时间戳的真实事件；NA、未显示提交和明确重复帧不进入显示速率。
    if (!repeated) sample.screenTimeMs = number(screenTimeColumnIndex);
    if (sample.screenTimeMs >= 0) {
        const auto pc = number(pcLatencyColumnIndex);
        const auto present = number(presentLatencyColumnIndex);
        if (DisplayFrameLimits::usableLatency(pc)) sample.pcLatencyMs = pc;
        if (DisplayFrameLimits::usableLatency(present)) sample.presentLatencyMs = present;
    }
    if (sample.frameTimeMs <= 0 && sample.screenTimeMs < 0) return false;
    row = sample;
    return true;
}

bool PresentMonCsvParser::inspectFrame(const QString& dataLine, quint32& processId,
                                      QString& swapChain, double& time) const
{
    Row row;
    if (!inspectRow(dataLine, row) || !FrameValidation::usableTime(row.frameTimeMs)) return false;
    processId = row.pid;
    swapChain = row.chain;
    time = row.frameTimeMs;
    return true;
}
