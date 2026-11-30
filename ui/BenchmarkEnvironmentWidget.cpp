#include "BenchmarkEnvironmentWidget.h"
#include <QLineEdit>
#include <QComboBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QGroupBox>
#include "core/GameConfigurationDetector.h"
#include "core/GameConfigurationRules.h"
#include "core/DetailedGameSettings.h"
#include "core/GraphicsAdapterCatalog.h"
#include <QSignalBlocker>
#include <QListView>
#include <QThreadPool>
#include <QRunnable>
#include <QPointer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QTimer>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
QString knownText(const QLineEdit* edit)
{
    const QString text = edit->text().trimmed();
    return text.isEmpty() ? QStringLiteral("Unknown") : text;
}
}

BenchmarkEnvironmentWidget::BenchmarkEnvironmentWidget(QWidget* parent, const QString& catalogPath) : QWidget(parent),
    rulesFile(catalogPath.isEmpty()?GameConfigurationRules::defaultCatalogPath():catalogPath)
{
    auto* layout = new QVBoxLayout(this);
    auto* description = new QLabel("填写本次实际使用的设置；未确认的信息请保留 Unknown。开始记录时保存配置，记录期间的修改用于下一次测试。", this);
    description->setWordWrap(true);
    layout->addWidget(description);
    // 将游戏设置与硬件确认分开，仍使用同一组字段和快照接口。
    auto section = [this, layout](const QString& title) {
        auto* card = new QGroupBox(title, this);
        auto* form = new QFormLayout(card);
        form->setContentsMargins(16, 26, 16, 16); form->setVerticalSpacing(10);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->addWidget(card);
        return form;
    };
    auto* form = section("01  游戏与画质");
    auto field = [&](const char* name, const QString& title) {
        auto* edit = new QLineEdit("Unknown", this);
        edit->setObjectName(name);
        edit->setMaxLength(256);
        form->addRow(title, edit);
        return edit;
    };
    game = field("environmentGameEdit", "游戏名称");
    resolution = field("environmentResolutionEdit", "分辨率");
    resolution->setPlaceholderText("例如 1920x1080 或 Unknown");
    preset = field("environmentPresetEdit", "画质预设");
    // 新测试直接记录逐项配置；保留旧字段承载历史兼容，不再要求用户选高中低总档位。
    form->setRowVisible(preset,false);
    rayTracing = new QComboBox(this);
    rayTracing->setObjectName("environmentRayTracingCombo");
    rayTracing->addItems({"未知", "关闭", "开启"});
    form->addRow("光线追踪", rayTracing);
    rtPreset = field("environmentRtPresetEdit", "光追档位");
    upscaling = field("environmentUpscalingEdit", "超分技术");
    upscaling->setPlaceholderText("DLSS / FSR / XeSS / Off / Unknown");
    quality = field("environmentQualityEdit", "超分质量");
    const QMap<QString,QLineEdit*> graphicsFields{{"game",game},{"resolution",resolution},{"preset",preset},
        {"rtPreset",rtPreset},{"upscaling",upscaling},{"quality",quality}};
    for(auto it=graphicsFields.cbegin();it!=graphicsFields.cend();++it)
        connect(it.value(),&QLineEdit::textEdited,this,[this,key=it.key()] {automaticValues.remove(key);});
    connect(rayTracing,&QComboBox::activated,this,[this] {automaticRayTracing=-1;});
    configurationStatus = new QLabel("选择游戏后自动读取支持的已保存配置；未识别字段可手动确认。", this);
    configurationStatus->setObjectName("gameConfigurationStatus");
    configurationStatus->setTextFormat(Qt::PlainText);
    configurationStatus->setWordWrap(true);
    layout->addWidget(configurationStatus);
    auto* readConfig = new QPushButton("重新识别游戏配置", this);
    readConfigurationButton = readConfig;
    readConfig->setEnabled(false);
    readConfig->setObjectName("detectGameConfigurationButton");
    layout->addWidget(readConfig);
    connect(readConfig, &QPushButton::clicked, this, [this] { detectGameConfiguration(selectedExecutable); });
    // 规则随程序自动装载；用户只需选择游戏，不承担文件导入或后台配置。
    QDir().mkpath(QFileInfo(rulesFile).absolutePath());
    configurationWatcher = new QFileSystemWatcher(this);
    configurationDebounce = new QTimer(this);
    configurationDebounce->setSingleShot(true); configurationDebounce->setInterval(350);
    configurationWatcher->addPath(QFileInfo(rulesFile).absolutePath());
    auto scheduleRead = [this] {configurationDebounce->start();};
    connect(configurationWatcher,&QFileSystemWatcher::fileChanged,this,scheduleRead);
    connect(configurationWatcher,&QFileSystemWatcher::directoryChanged,this,scheduleRead);
    connect(configurationDebounce,&QTimer::timeout,this,[this] {
        if (configurationPending) {configurationDebounce->start();return;}
        if (!selectedExecutable.isEmpty()) detectGameConfiguration(selectedExecutable);
        else emit configurationStateChanged();
    });
    form = section("02  本次使用的硬件");
    cpu = field("environmentCpuEdit", "CPU");
    gpu = new QComboBox(this);
    gpu->setObjectName("environmentGpuCombo");
    gpu->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    gpu->setMinimumContentsLength(20);
    gpu->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    gpu->setView(new QListView(gpu));
    gpu->setStyleSheet("QComboBox#environmentGpuCombo { padding-right: 36px; }"
        "QComboBox#environmentGpuCombo::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 32px; border: none; }"
        "QComboBox#environmentGpuCombo::down-arrow { image: url(:/ui/icons/chevron-down.svg); width: 14px; height: 14px; }"
        "QComboBox#environmentGpuCombo QAbstractItemView::item { min-height: 30px; padding: 5px 10px; }");
    form->addRow("GPU",gpu);
    connect(gpu,&QComboBox::currentIndexChanged,this,[this] {
        gpu->setToolTip(gpu->currentText());
        emit configurationStateChanged();
    });
    hardwareStatus = new QLabel(this);
    hardwareStatus->setWordWrap(true);
    hardwareStatus->setTextFormat(Qt::PlainText);
    layout->addWidget(hardwareStatus);
    auto* detect = new QPushButton("重新识别本机硬件", this);
    detect->setObjectName("detectHardwareButton");
    layout->addWidget(detect);
    connect(detect, &QPushButton::clicked, this, &BenchmarkEnvironmentWidget::detectHardware);
    game->setText("模拟测试");
    detectHardware();
}

void BenchmarkEnvironmentWidget::detectHardware()
{
    QString cpuName;
#ifdef Q_OS_WIN
    // 只读 Windows 提供的处理器名称，不启动外部命令或申请管理员权限。
    QSettings processor("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", QSettings::NativeFormat);
    cpuName = processor.value("ProcessorNameString").toString().trimmed();
#endif
    cpu->setText(cpuName.isEmpty() ? "Unknown" : cpuName);
    const QString previous=gpu->currentData().toString();
    {
        const QSignalBlocker blocked(gpu);
        gpu->clear();
        for(const auto& adapter:GraphicsAdapterCatalog::detect()) {
            gpu->addItem(adapter.name,adapter.name);
            gpu->setItemData(gpu->count()-1,adapter.kind==GraphicsAdapterInfo::Discrete?"独立显卡"
                :adapter.kind==GraphicsAdapterInfo::Integrated?"集成显卡":"图形适配器",Qt::ToolTipRole);
        }
        if(gpu->count()==0) gpu->addItem("Unknown","Unknown");
        const int retained=gpu->findData(previous);
        gpu->setCurrentIndex(retained>=0?retained:0);
    }
    gpu->setToolTip(gpu->currentText());
    hardwareStatus->setText("默认优先独立显卡，可下拉选择本次游戏使用的 GPU。此处仅记录测试环境，不切换游戏显卡。");
    emit configurationStateChanged();
}

BenchmarkSession BenchmarkEnvironmentWidget::snapshot() const
{
    BenchmarkSession session;
    session.gameName = knownText(game);
    session.resolution = knownText(resolution);
    session.graphicsPreset = DetailedGameSettings::raw(savedGameSettings).isEmpty()?knownText(preset):QStringLiteral("逐项配置");
    session.rayTracingKnown = rayTracing->currentIndex() != 0;
    session.rayTracingEnabled = rayTracing->currentIndex() == 2;
    session.rayTracingPreset = knownText(rtPreset);
    session.upscalingMethod = knownText(upscaling);
    session.upscalingQualityMode = knownText(quality);
    session.savedGameSettings = savedGameSettings;
    session.cpuName = knownText(cpu);
    session.gpuName = gpu->currentData().toString().trimmed();
    if(session.gpuName.isEmpty()) session.gpuName="Unknown";
    session.testTime = QDateTime::currentDateTime();
    return session;
}

void BenchmarkEnvironmentWidget::setSession(const BenchmarkSession& session)
{
    // 历史恢复和新目标切换使迟到结果失效，绝不用本机配置覆盖历史快照。
    ++configurationRequest; automaticValues.clear();
    automaticRayTracing = -1; configurationPending = false;
    selectedExecutable.clear(); configurationDebounce->stop();
    const auto watched = configurationWatcher->files()+configurationWatcher->directories();
    if (!watched.isEmpty()) configurationWatcher->removePaths(watched);
    savedGameSettings = session.savedGameSettings; configurationNotes.clear();
    configurationStatus->setText(savedGameSettings.isEmpty()
        ? "选择游戏后自动读取支持的已保存配置；未识别字段可手动确认。"
        : "已恢复此记录的配置快照；尚未读取当前游戏设置。");
    configurationStatus->setToolTip(QString()); readConfigurationButton->setEnabled(false);
    game->setText(session.gameName);
    resolution->setText(session.resolution);
    preset->setText(session.graphicsPreset);
    rayTracing->setCurrentIndex(!session.rayTracingKnown ? 0 : session.rayTracingEnabled ? 2 : 1);
    rtPreset->setText(session.rayTracingPreset);
    upscaling->setText(session.upscalingMethod);
    quality->setText(session.upscalingQualityMode);
    cpu->setText(session.cpuName);
    // 旧记录可能来自另一台机器或旧版多适配器字段，原样恢复，不改写历史数据。
    for(int i=gpu->count()-1;i>=0;--i)
        if(gpu->itemData(i,Qt::UserRole+1).toBool()) gpu->removeItem(i);
    const QString savedGpu=session.gpuName.trimmed().isEmpty()?QStringLiteral("Unknown"):session.gpuName;
    int gpuIndex=gpu->findData(savedGpu);
    if(gpuIndex<0) {
        gpu->addItem(savedGpu+" · 历史快照",savedGpu); gpuIndex=gpu->count()-1;
        gpu->setItemData(gpuIndex,true,Qt::UserRole+1);
        gpu->setItemData(gpuIndex,"此记录保存的 GPU；不代表当前本机可用设备。",Qt::ToolTipRole);
    }
    gpu->setCurrentIndex(gpuIndex);
    emit configurationStateChanged();
}

void BenchmarkEnvironmentWidget::setNewTestEnvironment(const BenchmarkSession& session)
{
    const QString selectedGpu = gpu->currentData().toString();
    setSession(session);
    gpu->setCurrentIndex(gpu->findData(selectedGpu));
    detectHardware();
}

void BenchmarkEnvironmentWidget::detectGameConfiguration(const QString& executable)
{
    selectedExecutable = executable;
    const quint64 request = ++configurationRequest;
    if (executable.isEmpty()) {
        configurationPending=false; readConfigurationButton->setEnabled(false);
        savedGameSettings.clear(); configurationNotes={"无法读取目标进程路径；请手动确认配置。"};
        configurationStatus->setText(configurationNotes.first());
        emit configurationStateChanged(); emit configurationDetected(); return;
    }
    configurationPending=true; readConfigurationButton->setEnabled(false);
    QMap<QString, QLineEdit*> edits{{"game", game}, {"resolution", resolution}, {"preset", preset},
                                  {"rtPreset", rtPreset}, {"upscaling", upscaling}, {"quality", quality}};
    QMap<QString, QString> before;
    for (auto it = edits.cbegin(); it != edits.cend(); ++it) before[it.key()] = it.value()->text();
    const int beforeRt = rayTracing->currentIndex();
    configurationStatus->setText("正在只读识别游戏配置…");
    emit configurationStateChanged();
    const QPointer<BenchmarkEnvironmentWidget> guarded(this);
    const QString local = qEnvironmentVariable("LOCALAPPDATA"), home = QDir::homePath(), roaming = qEnvironmentVariable("APPDATA");
    const auto rulesPath=rulesFile;
    QThreadPool::globalInstance()->start(QRunnable::create([guarded, request, executable, local, home, roaming, before, beforeRt,rulesPath] {
        const auto result = GameConfigurationDetector::detect(executable, local, home, roaming,{},0,rulesPath);
        // 通过应用事件循环投递，后台不解引用界面对象；对话框销毁后自动忽略。
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guarded, request, result, before, beforeRt] {
            if (!guarded || guarded->configurationRequest != request) return;
            auto* self = guarded.data();
            QMap<QString, QLineEdit*> fields{{"game", self->game}, {"resolution", self->resolution},
                {"preset", self->preset}, {"rtPreset", self->rtPreset}, {"upscaling", self->upscaling}, {"quality", self->quality}};
            int applied = 0;
            for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
                auto* edit = it.value(); const QString current = edit->text();
                if (current != before.value(it.key())) continue;
                if (!current.trimmed().isEmpty() && current.compare("Unknown", Qt::CaseInsensitive) != 0
                    && current != self->automaticValues.value(it.key())) continue;
                // 文件被删除或字段消失时撤销旧自动值，手动值保持不变。
                edit->setText(result.fields.value(it.key(),"Unknown"));
                self->automaticValues.remove(it.key());
                if (result.fields.contains(it.key())) {self->automaticValues[it.key()] = edit->text(); ++applied;}
            }
            if (self->rayTracing->currentIndex() == beforeRt && (beforeRt == 0 || beforeRt == self->automaticRayTracing)) {
                const int next=result.fields.contains("rayTracing") ? (result.fields.value("rayTracing") == "true" ? 2 : 1) : 0;
                self->rayTracing->setCurrentIndex(next); self->automaticRayTracing=next ? next : -1;
                if(next) ++applied;
            }
            self->savedGameSettings=result.details;
            self->configurationNotes=result.notes;
            if (!result.files.isEmpty() && (!result.details.isEmpty() || result.fields.size()>(result.fields.contains("game")?1:0))) {
                self->savedGameSettings["来源文件"]=QFileInfo(result.files.first()).fileName();
                self->savedGameSettings["读取时间"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            }
            // 同时观察父目录以覆盖游戏用临时文件原子替换配置的写法。
            {
                const auto watched=self->configurationWatcher->files()+self->configurationWatcher->directories();
                if (!watched.isEmpty()) self->configurationWatcher->removePaths(watched);
                if(!result.watchPaths.isEmpty())self->configurationWatcher->addPaths(result.watchPaths);
            }
            self->configurationPending=false; self->readConfigurationButton->setEnabled(true);
            const QString status = applied || !result.details.isEmpty()
                ? QString("已自动读取游戏设置；未获取项可补充确认。")
                : QString("暂未读取到游戏设置，不影响帧率测试。可按需补充确认。");
            self->configurationStatus->setText(status);
            emit self->configurationStateChanged();
            emit self->configurationDetected();
        }, Qt::QueuedConnection);
    }));
}

QVariantMap BenchmarkEnvironmentWidget::configurationSnapshot() const
{
    QVariantList rows, details;
    const QMap<QString,QLineEdit*> fields{{"resolution",resolution},{"preset",preset},
        {"rtPreset",rtPreset},{"upscaling",upscaling},{"quality",quality}};
    const QMap<QString,QString> labels{{"resolution","分辨率"},{"preset","画质预设"},
        {"rtPreset","光追档位"},{"upscaling","超分技术"},{"quality","超分质量"}};
    for(const auto& key:{"resolution","preset","rayTracing","rtPreset","upscaling","quality"}) {
        QString value, origin;
        if(QString(key)=="rayTracing") {
            const int index=rayTracing->currentIndex(); value=index==0?"未获取":index==1?"关闭":"开启";
            origin=index==0?"未获取":index==automaticRayTracing?"自动读取":"手动确认";
        } else {
            value=fields.value(key)->text().trimmed();
            const bool unknown=value.isEmpty() || value.compare("Unknown",Qt::CaseInsensitive)==0;
            origin=unknown?"未获取":value==automaticValues.value(key)?"自动读取":"手动确认";
            if(unknown)value="未获取";
        }
        rows.append(QVariantMap{{"label",QString(key)=="rayTracing"?"光线追踪":labels.value(key)},
            {"value",value},{"origin",origin}});
    }
    // 溯源信息保存在测试快照中，玩家页面只呈现实际画质选项。
    const bool detailed=!DetailedGameSettings::raw(savedGameSettings).isEmpty();
    if(detailed)rows.clear();
    for(auto it=savedGameSettings.cbegin();it!=savedGameSettings.cend();++it) {
        if(DetailedGameSettings::metadata(it.key()))continue;
        if(detailed && !it.key().startsWith("驱动 · "))
            rows.append(QVariantMap{{"label",it.key()},{"value",it.value()},{"origin","自动读取"}});
        else details.append(QVariantMap{{"label",it.key()},{"value",it.value()}});
    }
    QString note=savedGameSettings.isEmpty()?"暂未获取的设置不影响帧率测试，可按需补充。"
        :"已读取游戏保存的设置；尚未保存的调整可能不同。";
    if(savedGameSettings.value("@source")=="NVIDIA App 本地缓存") {
        const auto updated=QDateTime::fromString(savedGameSettings.value("@cacheTime"),Qt::ISODateWithMs);
        note="NVIDIA App 已保存的当前设置";
        if(updated.isValid())note+=" · 更新于 "+updated.toLocalTime().toString("MM-dd HH:mm");
        note+="。游戏内更改后，需 NVIDIA App 刷新配置。";
    }
    return {{"pending",configurationPending},{"rows",rows},{"details",details},{"detailed",detailed},
        {"status",configurationPending?"读取中":!selectedExecutable.isEmpty()
            ?savedGameSettings.isEmpty()?"未获取":"已读取":savedGameSettings.isEmpty()?"等待选择":"历史快照"},
        {"notes",note}};
}

bool BenchmarkEnvironmentWidget::importGameRules(const QString& path, QString& error)
{
    if(!GameConfigurationRules::importCatalog(path,error,rulesFile))return false;
    if(!selectedExecutable.isEmpty())detectGameConfiguration(selectedExecutable);
    emit configurationStateChanged();return true;
}

QString BenchmarkEnvironmentWidget::summary() const
{
    const auto environment = snapshot();
    return QString("%1  ·  %2  ·  %3")
        .arg(environment.gameName, environment.resolution, environment.graphicsPreset);
}
