#include "ui/BenchmarkEnvironmentWidget.h"
#include "core/GameConfigurationRules.h"
#include "core/GraphicsAdapterCatalog.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QApplication>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QTimer>
#include <QEventLoop>
#include <QSaveFile>
#include <QElapsedTimer>
#include <iostream>

int main(int argc, char** argv)
{
    QApplication app(argc, argv); int failures = 0;
    auto check = [&](bool ok, const char* name) { std::cout << (ok?"PASS ":"FAIL ") << name << '\n'; if (!ok) ++failures; };
    QTemporaryDir temp; QDir root(temp.path());
    root.mkpath("Example/Binaries/Win64"); root.mkpath("Example/Saved/Config/Windows");
    QFile file(temp.filePath("Example/Saved/Config/Windows/GameUserSettings.ini"));
    const QByteArray original="[/Script/Engine.GameUserSettings]\nResolutionSizeX=2560\nResolutionSizeY=1440\nbRayTracingEnabled=True\n";
    file.open(QIODevice::WriteOnly); file.write(original); file.close();
    QString exe = temp.filePath("Example/Binaries/Win64/Example-Win64-Shipping.exe");
    const auto rulesFile=temp.filePath("rules/catalog.json");
    BenchmarkEnvironmentWidget widget(nullptr,rulesFile);
    // 顺序、品牌和保留显存不能替代驱动的核显/独显属性。
    const auto choices=GraphicsAdapterCatalog::selectable({
        {"AMD Radeon Integrated",GraphicsAdapterInfo::Integrated},
        {"GameViewer Virtual Display Adapter",GraphicsAdapterInfo::Unknown},
        {"Intel Arc A770",GraphicsAdapterInfo::Discrete},
        {"NVIDIA GeForce RTX 5070 Ti Laptop GPU",GraphicsAdapterInfo::Discrete},
        {"Software Renderer",GraphicsAdapterInfo::Unknown,false},
        {"Remote Adapter",GraphicsAdapterInfo::Discrete,true,true},
        {"intel arc a770",GraphicsAdapterInfo::Discrete}});
    check(choices.size()==3 && choices[0].name=="Intel Arc A770"
        && choices[1].name.startsWith("NVIDIA") && choices[2].kind==GraphicsAdapterInfo::Integrated,
        "real GPUs only, discrete first without assuming Intel is always integrated, outputs deduplicated");
    check(GraphicsAdapterCatalog::selectable({{"GameViewer Virtual Display Adapter"},{"WARP",GraphicsAdapterInfo::Unknown,false}}).isEmpty(),
        "virtual or software-only machine cannot fabricate a usable GPU");
    auto* gpu=widget.findChild<QComboBox*>("environmentGpuCombo");
    const auto localAdapters=GraphicsAdapterCatalog::detect();
    check(gpu && !gpu->isEditable() && gpu->count()==qMax(1,int(localAdapters.size()))
        && widget.snapshot().gpuName==(localAdapters.isEmpty()?QStringLiteral("Unknown"):localAdapters.first().name),
        "environment defaults to one preferred real GPU with a safe Unknown fallback");
    for(int i=0;i<gpu->count();++i)
        check(!gpu->itemData(i).toString().contains("GameViewer",Qt::CaseInsensitive),"virtual display absent from detected options");
    if(gpu->count()>1) {
        gpu->setCurrentIndex(1);
        const auto gpuFrozen=widget.snapshot();
        widget.findChild<QPushButton*>("detectHardwareButton")->click();
        check(widget.snapshot().gpuName==gpuFrozen.gpuName,"hardware refresh preserves the user's available GPU choice");
        gpu->setCurrentIndex(0);
        check(widget.snapshot().gpuName!=gpuFrozen.gpuName && gpuFrozen.gpuName==gpu->itemData(1).toString(),
            "changing the GPU only affects the next environment snapshot");
    }
    auto historical=widget.snapshot();historical.gpuName="Old GPU / GameViewer Virtual Display Adapter";
    widget.setSession(historical);
    check(widget.snapshot().gpuName==historical.gpuName && gpu->currentText().contains("历史快照"),
        "legacy or off-machine GPU metadata is restored exactly and marked historical");
    widget.findChild<QPushButton*>("detectHardwareButton")->click();
    check(gpu->findData(historical.gpuName)<0 && gpu->currentIndex()==0,
        "explicit hardware detection discards a legacy selection and uses a single real default");
    const int selectedLocal = gpu->count()>1 ? 1 : 0;
    gpu->setCurrentIndex(selectedLocal);
    const auto preferredLocal = widget.snapshot().gpuName;
    widget.setNewTestEnvironment(historical);
    check(widget.snapshot().gpuName==preferredLocal && gpu->findData(historical.gpuName)<0,
        "new test rejects an inherited historical multi-GPU string and retains the current available GPU");
    widget.setSession(historical);
    widget.setNewTestEnvironment(historical);
    check(widget.snapshot().gpuName==(localAdapters.isEmpty()?QStringLiteral("Unknown"):localAdapters.first().name),
        "new test from a historical selection redetects the preferred real local GPU");
    auto pump = [] { QEventLoop loop; QTimer::singleShot(500, &loop, &QEventLoop::quit); loop.exec(); };
    widget.detectGameConfiguration(exe); pump();
    check(widget.snapshot().resolution == "2560x1440", "async detection fills unknown");
    const auto frozen=widget.snapshot();
    auto awaitResolution=[&](const QString& wanted) {
        QElapsedTimer elapsed;elapsed.start();
        while(widget.snapshot().resolution!=wanted && elapsed.elapsed()<2500) pump();
        return widget.snapshot().resolution==wanted;
    };
    QSaveFile replacement(file.fileName());replacement.open(QIODevice::WriteOnly);
    replacement.write("[/Script/Engine.GameUserSettings]\nResolutionSizeX=3840\nResolutionSizeY=2160\nbRayTracingEnabled=False\n");
    replacement.commit();
    check(awaitResolution("3840x2160") && widget.snapshot().rayTracingKnown && !widget.snapshot().rayTracingEnabled,
        "atomic configuration replacement refreshes automatic values including ray tracing");
    check(frozen.resolution=="2560x1440" && frozen.rayTracingEnabled
          && frozen.savedGameSettings.contains("来源文件"),"recording snapshot is independent of later file changes");
    QFile::remove(file.fileName());
    check(awaitResolution("Unknown") && !widget.snapshot().rayTracingKnown
          && widget.snapshot().savedGameSettings.isEmpty(),"removed config clears stale automatic values");
    file.open(QIODevice::WriteOnly);file.write(original);file.close();
    check(awaitResolution("2560x1440"),"parent directory watcher detects configuration recreation");
    auto* edit = widget.findChild<QLineEdit*>("environmentResolutionEdit");
    edit->setText("1920x1080"); widget.detectGameConfiguration(exe); pump();
    check(widget.snapshot().resolution == "1920x1080", "manual override preserved");
    edit->setText("Unknown"); widget.detectGameConfiguration(exe);
    edit->setText("3840x2160"); pump();
    check(widget.snapshot().resolution == "3840x2160", "typing while detection runs preserved");
    widget.detectGameConfiguration(exe); auto saved = widget.snapshot(); saved.resolution = "1280x720";
    widget.setSession(saved); pump();
    check(widget.snapshot().resolution == "1280x720", "late detection never changes restored history");
    check(!widget.isConfigurationPending(),"restoring history cancels the pending configuration state");
    auto update=GameConfigurationRules::builtinCatalog();update["revision"]=2;
    auto rules=update["rules"].toArray();auto unreal=rules.last().toObject();
    auto outputs=unreal["outputs"].toArray();outputs.append(QJsonObject{{"kind","enum"},{"key","settings/bRayTracingEnabled"},
        {"label","规则新增选项"},{"lowercase",true},{"values",QJsonObject{{"true","已读取"}}}});
    unreal["outputs"]=outputs;rules[rules.size()-1]=unreal;update["rules"]=rules;
    const auto updatePath=temp.filePath("update.json");QFile updateFile(updatePath);
    updateFile.open(QIODevice::WriteOnly);updateFile.write(QJsonDocument(update).toJson());updateFile.close();QString error;
    check(widget.importGameRules(updatePath,error) && widget.snapshot().resolution=="1280x720",
        "rules import leaves restored historical fields unchanged");
    widget.setSession(BenchmarkSession{});widget.detectGameConfiguration(exe);pump();
    check(widget.snapshot().savedGameSettings.value("规则新增选项")=="已读取"
        && widget.snapshot().savedGameSettings.value("规则库版本")=="2","import re-reads selected configuration");
    const auto frozenRules=widget.snapshot();
    update["revision"]=3;auto values=outputs.last().toObject();values["values"]=QJsonObject{{"true","更新后"}};
    outputs[outputs.size()-1]=values;unreal["outputs"]=outputs;rules[rules.size()-1]=unreal;update["rules"]=rules;
    QSaveFile rulesReplacement(rulesFile);rulesReplacement.open(QIODevice::WriteOnly);
    rulesReplacement.write(QJsonDocument(update).toJson());rulesReplacement.commit();
    QElapsedTimer updated;updated.start();
    while(widget.snapshot().savedGameSettings.value("规则库版本")!="3" && updated.elapsed()<3000)pump();
    check(widget.snapshot().savedGameSettings.value("规则新增选项")=="更新后"
        && frozenRules.savedGameSettings.value("规则新增选项")=="已读取","atomic rule replacement refreshes and preserves recording snapshot");
    edit->setText("1600x900");widget.detectGameConfiguration(exe);pump();
    check(widget.snapshot().resolution=="1600x900","manual values survive a rule-triggered reread");
    { auto* shortLived = new BenchmarkEnvironmentWidget(nullptr,rulesFile); shortLived->detectGameConfiguration(exe); delete shortLived; }
    pump(); check(true, "destroyed editor ignores completion safely");
    return failures ? 1 : 0;
}
