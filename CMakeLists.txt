cmake_minimum_required(VERSION 3.19)
project(QtRealtimePerformanceMonitor LANGUAGES CXX)

# 中文系统的 MSVC 包含前缀曾被 Ninja 错误解码；固定编码并探测实际诊断语言。
# launcher 在每个独立构建入口生效（包括 Qt Creator），不是依赖终端临时环境。
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
    # 有英文诊断包的电脑输出英文，没有时回退中文；配置时探测，不能硬编码系统语言。
    file(WRITE "${CMAKE_BINARY_DIR}/frame-lab-prefix-probe.h" "#pragma once\n")
    file(WRITE "${CMAKE_BINARY_DIR}/frame-lab-prefix-probe.cpp" "#include \"frame-lab-prefix-probe.h\"\n")
    execute_process(COMMAND cmd /d /c "${CMAKE_CURRENT_SOURCE_DIR}/tools/msvc-english.cmd"
        "${CMAKE_CXX_COMPILER}" /nologo /showIncludes /EP "${CMAKE_BINARY_DIR}/frame-lab-prefix-probe.cpp"
        OUTPUT_VARIABLE FRAME_LAB_INCLUDE_PROBE ERROR_VARIABLE FRAME_LAB_INCLUDE_ERROR ENCODING ANSI)
    string(REGEX MATCH "(Note: including file: |注意: 包含文件: )" FRAME_LAB_INCLUDE_PREFIX "${FRAME_LAB_INCLUDE_PROBE}${FRAME_LAB_INCLUDE_ERROR}")
    if(NOT FRAME_LAB_INCLUDE_PREFIX)
        message(FATAL_ERROR "Cannot determine MSVC showIncludes prefix; refusing an unsafe dependency cache.")
    endif()
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${FRAME_LAB_INCLUDE_PREFIX}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "cmd;/d;/c;${CMAKE_CURRENT_SOURCE_DIR}/tools/msvc-english.cmd")
endif()

# Windows 的主题底面使用私有 D3D/DXGI 接口，必须与已经验证的 Qt 补丁版一致。
find_package(Qt6 6.10.1 EXACT REQUIRED COMPONENTS Core Widgets Charts Sql Network Quick QuickWidgets)
if(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

qt_standard_project_setup()

if(WIN32)
    add_executable(FrameLabPermissionHost WIN32 tools/PermissionHost/main.cpp ui/icons/frame-lab-app.rc)
    target_link_libraries(FrameLabPermissionHost PRIVATE Qt6::Core shell32 advapi32 ole32 oleaut32 taskschd user32)
    target_compile_features(FrameLabPermissionHost PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(FrameLabPermissionHost PRIVATE /utf-8)
    endif()
    add_executable(FrameLabCaptureHost tools/CaptureHost/main.cpp)
    target_link_libraries(FrameLabCaptureHost PRIVATE Qt6::Core shell32 advapi32 ole32)
    target_compile_features(FrameLabCaptureHost PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(FrameLabCaptureHost PRIVATE /utf-8)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(GameArtworkTest tests/GameArtworkTest.cpp ui/GameArtwork.h ui/GameArtwork.cpp)
    target_include_directories(GameArtworkTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(GameArtworkTest PRIVATE Qt6::Core Qt6::Gui Qt6::Network)
    target_compile_features(GameArtworkTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(GameArtworkTest PRIVATE /utf-8)
    endif()
    add_test(NAME GameArtwork.AllScenarios COMMAND GameArtworkTest)
    set_tests_properties(GameArtwork.AllScenarios PROPERTIES TIMEOUT 15)
    if(WIN32)
        add_test(NAME PermissionHost.ValidationAndAcl COMMAND FrameLabPermissionHost --self-test)
        set_tests_properties(PermissionHost.ValidationAndAcl PROPERTIES TIMEOUT 10)
        add_test(NAME PermissionHost.RejectInvalidArguments COMMAND FrameLabPermissionHost --install --user invalid)
        set_tests_properties(PermissionHost.RejectInvalidArguments PROPERTIES WILL_FAIL TRUE TIMEOUT 5)
        # 无效参数必须在请求UAC之前拒绝；普通CTest不弹系统授权或启动ETW。
        add_test(NAME CaptureHost.RejectInvalidTarget COMMAND FrameLabCaptureHost --process-id 0 --session invalid)
        set_tests_properties(CaptureHost.RejectInvalidTarget PROPERTIES WILL_FAIL TRUE TIMEOUT 5)
        add_test(NAME CaptureHost.EncodingAndTail COMMAND FrameLabCaptureHost --self-test)
        set_tests_properties(CaptureHost.EncodingAndTail PROPERTIES TIMEOUT 5)
    endif()
    add_executable(LoopbackOverlayProbeTest tests/LoopbackOverlayProbeTest.cpp)
    target_include_directories(LoopbackOverlayProbeTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(LoopbackOverlayProbeTest PRIVATE Qt6::Core Qt6::Network Qt6::Gui)
    target_compile_features(LoopbackOverlayProbeTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(LoopbackOverlayProbeTest PRIVATE /utf-8)
    endif()
    add_test(NAME LoopbackOverlayProbe.AllScenarios COMMAND LoopbackOverlayProbeTest)
    set_tests_properties(LoopbackOverlayProbe.AllScenarios PROPERTIES TIMEOUT 15)
    # 新增模块文件登记到实际应用目标，测试会通过 MainWindow/核心模块复用。
    add_executable(DataReliabilityTest tests/DataReliabilityTest.cpp
        core/benchmarkanalyzer.cpp core/RealtimeFrameBuffer.cpp core/BenchmarkRecorder.cpp
        core/BenchmarkJsonExporter.cpp core/BenchmarkJsonLoader.cpp core/BenchmarkCsvExporter.cpp core/BenchmarkProtocol.cpp core/BenchmarkSessionBuilder.cpp)
    target_include_directories(DataReliabilityTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(DataReliabilityTest PRIVATE Qt6::Core)
    target_compile_features(DataReliabilityTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(DataReliabilityTest PRIVATE /utf-8)
    endif()
    add_test(NAME DataReliability.AllScenarios COMMAND DataReliabilityTest)
    add_executable(BenchmarkReportTest tests/BenchmarkReportTest.cpp core/BenchmarkSessionComparator.cpp core/BenchmarkHistoryStore.cpp core/BenchmarkJsonLoader.cpp core/BenchmarkJsonExporter.cpp core/benchmarkanalyzer.cpp core/BenchmarkProtocol.cpp)
    target_include_directories(BenchmarkReportTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(BenchmarkReportTest PRIVATE Qt6::Core)
    target_compile_features(BenchmarkReportTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(BenchmarkReportTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkReport.AllScenarios COMMAND BenchmarkReportTest)
    add_executable(BenchmarkDiagnosticsTest tests/BenchmarkDiagnosticsTest.cpp)
    target_include_directories(BenchmarkDiagnosticsTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(BenchmarkDiagnosticsTest PRIVATE Qt6::Core)
    target_compile_features(BenchmarkDiagnosticsTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(BenchmarkDiagnosticsTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkDiagnostics.AllScenarios COMMAND BenchmarkDiagnosticsTest)
endif()
option(FRAME_LAB_LIVE_MYSQL_TESTS "Run local MySQL integration tests with protected project credentials" OFF)
option(FRAME_LAB_DEVELOPMENT_SIMULATION "Expose the simulated frame source in the desktop UI" OFF)
option(FRAME_LAB_BUILD_QUICK_RESIZE_PROTOTYPE "Build isolated Qt Quick resize A/B prototype" OFF)

# 独立对照程序与正式主页复用 QML 场景；此开关只控制额外的对照 EXE。
if(FRAME_LAB_BUILD_QUICK_RESIZE_PROTOTYPE)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Quick)
    qt_add_executable(FrameLabQuickResizePrototype WIN32
        tools/QuickResizePrototype/main.cpp
        ui/QuickHomeSnapshot.h
        ui/QuickHomeSnapshot.cpp ui/GameArtwork.h ui/GameArtwork.cpp
        ui/HardwareOverview.cpp)
    target_compile_features(FrameLabQuickResizePrototype PRIVATE cxx_std_17)
    target_include_directories(FrameLabQuickResizePrototype PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(FrameLabQuickResizePrototype PRIVATE Qt6::Quick Qt6::Sql Qt6::Network)
    if(BUILD_TESTING)
        qt_add_executable(QuickHomeSnapshotTest
            tests/QuickHomeSnapshotTest.cpp
            ui/QuickHomeSnapshot.h
            ui/QuickHomeSnapshot.cpp ui/GameArtwork.h ui/GameArtwork.cpp
            ui/HardwareOverview.cpp)
        target_compile_features(QuickHomeSnapshotTest PRIVATE cxx_std_17)
        target_include_directories(QuickHomeSnapshotTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(QuickHomeSnapshotTest PRIVATE Qt6::Quick Qt6::Sql Qt6::Network)
        if(MSVC)
            target_compile_options(QuickHomeSnapshotTest PRIVATE /utf-8)
        endif()
        add_test(NAME QuickHomeSnapshot.AllScenarios COMMAND QuickHomeSnapshotTest)
        set_tests_properties(QuickHomeSnapshot.AllScenarios PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
    qt_add_resources(FrameLabQuickResizePrototype quick_resize_qml
        PREFIX "/" FILES ui/qml/qmldir ui/qml/Theme.qml ui/qml/HomeScene.qml
                         ui/icons/frame-lab-app-32.png)
    set_target_properties(FrameLabQuickResizePrototype PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/QuickResizePrototype")
    if(MSVC)
        target_compile_options(FrameLabQuickResizePrototype PRIVATE /utf-8)
    endif()
    if(WIN32)
        add_custom_command(TARGET FrameLabQuickResizePrototype POST_BUILD
            COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime --verbose 0
                --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui/qml"
                "$<TARGET_FILE:FrameLabQuickResizePrototype>"
            VERBATIM)
    endif()
endif()

# LibreHardwareMonitor 是 .NET 库；用独立只读辅助进程隔离硬件驱动访问。
# 发布为自包含 win-x64 目录，最终用户不需要另行安装 .NET Runtime。
if(WIN32)
    find_program(DOTNET_EXECUTABLE dotnet REQUIRED)
    set(HARDWARE_BRIDGE_DIR "${CMAKE_BINARY_DIR}/hardware")
    set(HARDWARE_BRIDGE_EXE "${HARDWARE_BRIDGE_DIR}/HardwareSensorBridge.exe")
    add_custom_command(
        OUTPUT "${HARDWARE_BRIDGE_EXE}"
        COMMAND "${DOTNET_EXECUTABLE}" publish
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/HardwareSensorBridge/HardwareSensorBridge.csproj"
            -c Release -r win-x64 --self-contained true --nologo
            -p:RestoreLockedMode=true
            -o "${HARDWARE_BRIDGE_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/HardwareSensorBridge/THIRD_PARTY_NOTICES.md"
            "${HARDWARE_BRIDGE_DIR}/THIRD_PARTY_NOTICES.md"
        DEPENDS
            tools/HardwareSensorBridge/HardwareSensorBridge.csproj
            tools/HardwareSensorBridge/packages.lock.json
            tools/HardwareSensorBridge/Program.cs
            tools/HardwareSensorBridge/IntelIpfTemperature.cs
            tools/HardwareSensorBridge/WindowsPackagePower.cs
            tools/HardwareSensorBridge/THIRD_PARTY_NOTICES.md
        COMMENT "Publishing read-only hardware sensor bridge"
        VERBATIM)
    add_custom_target(HardwareSensorBridge ALL DEPENDS "${HARDWARE_BRIDGE_EXE}")
    # 缓存解码辅助程序随包携带 Python 运行时；玩家无需安装或配置 Python。
    find_program(FRAME_LAB_NVAPP_PYTHON NAMES python.exe
        PATHS "${CMAKE_SOURCE_DIR}/build/Tooling/nvidia-cache-venv/Scripts" NO_DEFAULT_PATH REQUIRED)
    set(NVAPP_BRIDGE_DIR "${CMAKE_BINARY_DIR}/nvapp/FrameLabNvidiaSettingsBridge")
    set(NVAPP_BRIDGE_EXE "${NVAPP_BRIDGE_DIR}/FrameLabNvidiaSettingsBridge.exe")
    add_custom_command(OUTPUT "${NVAPP_BRIDGE_EXE}"
        COMMAND "${FRAME_LAB_NVAPP_PYTHON}" -m PyInstaller --noconfirm --clean --onedir --console
            --name FrameLabNvidiaSettingsBridge
            --distpath "${CMAKE_BINARY_DIR}/nvapp" --workpath "${CMAKE_BINARY_DIR}/nvapp-work"
            --specpath "${CMAKE_BINARY_DIR}/nvapp-work"
            --copy-metadata dfindexeddb --copy-metadata python-snappy --copy-metadata zstd
            --copy-metadata cramjam --copy-metadata pyinstaller
            "${CMAKE_SOURCE_DIR}/tools/NvidiaSettingsBridge/reader.py"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/tools/NvidiaSettingsBridge/README.md" "${NVAPP_BRIDGE_DIR}/THIRD_PARTY_NOTICES.md"
        COMMAND "${FRAME_LAB_NVAPP_PYTHON}" -c "import pathlib,sys,shutil; shutil.copyfile(pathlib.Path(sys.base_prefix)/'LICENSE.txt', pathlib.Path(r'${NVAPP_BRIDGE_DIR}')/'PYTHON_LICENSE.txt')"
        DEPENDS tools/NvidiaSettingsBridge/reader.py tools/NvidiaSettingsBridge/README.md
        COMMENT "Freezing read-only NVIDIA App settings cache bridge" VERBATIM)
    add_custom_target(NvidiaSettingsBridge ALL DEPENDS "${NVAPP_BRIDGE_EXE}")
endif()

# 独立可视化测试游戏使用 OpenGL 交换缓冲区，不改变正式应用渲染方式。
find_package(Qt6 REQUIRED COMPONENTS OpenGL)
qt_add_executable(FrameTestGame tools/FrameTestGame/main.cpp)
target_link_libraries(FrameTestGame PRIVATE Qt::Gui Qt::OpenGL)
target_compile_features(FrameTestGame PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(FrameTestGame PRIVATE /utf-8)
endif()
if(WIN32)
    add_custom_command(TARGET FrameTestGame POST_BUILD
        COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime --verbose 0
            "$<TARGET_FILE:FrameTestGame>" VERBATIM)
endif()

qt_add_executable(QtRealtimePerformanceMonitor
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    core/FrameValidation.h
    ui/BenchmarkEnvironmentWidget.h
    ui/BenchmarkEnvironmentWidget.cpp
    ui/BenchmarkResultView.h
    ui/BenchmarkResultView.cpp
    ui/WindowTitleBar.h
    ui/WindowTitleBar.cpp
    ui/AppIcon.h
    ui/BenchmarkComparisonDialog.h
    ui/BenchmarkComparisonDialog.cpp
    ui/BenchmarkHistoryDialog.h
    ui/BenchmarkHistoryDialog.cpp
    ui/ApplicationShell.h
    ui/ApplicationShell.cpp
    ui/HomePage.h
    ui/HomePage.cpp
    ui/QuickHomeSnapshot.h
    ui/QuickHomeSnapshot.cpp ui/GameArtwork.h ui/GameArtwork.cpp
    ui/QuickHomePage.h
    ui/QuickHomePage.cpp
    ui/AppSettings.h
    ui/AppSettings.cpp
    ui/RecordingShortcutController.h
    ui/QuickWorkspaceWindow.h
    ui/QuickWorkspaceWindow.cpp
    ui/QuickBusinessBridge.h
    ui/QuickBusinessBridge.cpp
    ui/PlayerExperience.h ui/PlayerExperience.cpp core/BenchmarkReport.h core/BenchmarkHistoryPage.h
    ui/WindowsSwapChainFloor.h
    ui/WindowIcon.h
    ui/SecondaryDialogStyle.h
    ui/HardwareOverview.h
    ui/HardwareOverview.cpp
    ui/CardShadow.h
    ui/OverlaySettingsPage.h
    ui/OverlaySettingsPage.cpp
    overlay/OverlayTypes.h
    overlay/OverlaySettingsStore.h
    overlay/OverlaySettingsStore.cpp
    overlay/HardwareSensorSource.h
    overlay/HardwareSensorSource.cpp
    overlay/GameWindowLocator.h
    overlay/GameWindowLocator.cpp
    overlay/RtssSharedMemoryClient.h
    overlay/RtssSharedMemoryClient.cpp
    overlay/RtssOutputHealth.h
    overlay/RtssFrameTelemetry.h
    overlay/GameDetectionService.h
    overlay/GameDetectionService.cpp
    overlay/GlobalHotkeyManager.h
    overlay/GlobalHotkeyManager.cpp
    overlay/PerformanceOverlayWindow.h
    overlay/PerformanceOverlayWindow.cpp
    overlay/OverlayController.h
    overlay/OverlayController.cpp
    core/BenchmarkHistoryStore.h
    core/BenchmarkHistoryStore.cpp
    core/MySqlConnectionSettings.h
    core/MySqlConnectionSettings.cpp
    core/MySqlHistoryRepository.h
    core/MySqlHistoryRepository.cpp
    core/MySqlHistoryWorker.h
    core/MySqlHistoryWorker.cpp
    core/SqliteHistoryRepository.h
    core/SqliteHistoryRepository.cpp
    core/BenchmarkSessionComparator.h
    core/BenchmarkSessionComparator.cpp
    collector/PresentMonCsvParser.h
    collector/PresentMonCsvParser.cpp
    collector/PresentMonFrameSource.h
    collector/PresentMonFrameSource.cpp
    ui/FrameTimeChartWidget.h
    ui/FrameTimeChartWidget.cpp
    core/benchmarkanalyzer.h core/benchmarkanalyzer.cpp
    core/FrameData.h
    core/BenchmarkResult.h
    core/BenchmarkSession.h
    core/BenchmarkProvenance.h
    core/BenchmarkProtocol.h
    core/BenchmarkProtocol.cpp
    core/BenchmarkRunController.h
    core/BenchmarkRunController.cpp
    core/GameProfile.h
    core/MockGameProfileProvider.h
    core/MockGameProfileProvider.cpp
    core/BenchmarkSessionBuilder.h
    core/BenchmarkHardwareData.h
    overlay/BenchmarkHardwareRecorder.h
    core/BenchmarkSessionBuilder.cpp
    core/RealtimeFrameBuffer.h
    core/RealtimeFrameBuffer.cpp
    core/BenchmarkCsvExporter.h
    core/BenchmarkCsvExporter.cpp
    core/BenchmarkRecorder.h
    core/BenchmarkRecorder.cpp
    core/BenchmarkJsonExporter.h
    core/BenchmarkJsonExporter.cpp
    core/BenchmarkJsonLoader.h
    core/BenchmarkJsonLoader.cpp
)

# EXE 图标只属于正式程序，不复制到 GUI 测试目标或独立测试游戏。
if(WIN32)
    target_sources(QtRealtimePerformanceMonitor PRIVATE ui/icons/frame-lab-app.rc)
endif()

target_include_directories(QtRealtimePerformanceMonitor
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

# 正式构建默认只提供 PresentMon。模拟源必须显式开启，只用于开发和自动化验证。
if(FRAME_LAB_DEVELOPMENT_SIMULATION)
    target_sources(QtRealtimePerformanceMonitor PRIVATE
        collector/SimulatedFrameSource.h
        collector/SimulatedFrameSource.cpp)
    target_compile_definitions(QtRealtimePerformanceMonitor PRIVATE FRAME_LAB_DEVELOPMENT_SIMULATION=1)
endif()
qt_add_resources(QtRealtimePerformanceMonitor dashboard_resources
    PREFIX "/" FILES ui/dashboard.qss ui/icons/check.svg ui/icons/chevron-down.svg
    ui/icons/frame-lab-app-16.png ui/icons/frame-lab-app-32.png
    ui/icons/frame-lab-app-48.png ui/icons/frame-lab-app-256.png)
set(FRAME_LAB_WORKSPACE_QML ui/qml/qmldir ui/qml/Theme.qml ui/qml/SettingsContent.qml ui/qml/HomeScene.qml ui/qml/HomeContent.qml
    ui/qml/WorkspaceScene.qml ui/qml/SurfaceCorner.qml ui/qml/DetailSheet.qml
    ui/qml/BusinessButton.qml ui/qml/BusinessLabel.qml ui/qml/BusinessField.qml
    ui/qml/ActionButton.qml ui/qml/NavigationIcon.qml ui/qml/MetricSelectionSheet.qml
    ui/qml/OverlayColorSheet.qml ui/qml/OverlayPreviewItem.qml ui/qml/OverlayFullPreview.qml
    ui/qml/BusinessCard.qml ui/qml/QuickFramePlot.qml
    ui/qml/PlayerSheet.qml ui/qml/HardwareTrendPlots.qml ui/qml/ReportDiagnostics.qml ui/qml/ReportCurveOverlay.qml ui/qml/ReportRangeControls.qml
    ui/qml/WorkspaceHeading.qml ui/qml/WorkspaceTabs.qml ui/qml/ViewportScrollBar.qml ui/qml/WorkspaceSheet.qml
    ui/qml/HistoryContent.qml ui/qml/HistoryReportPicker.qml ui/qml/BenchmarkReportContent.qml
    ui/qml/StyledComboBox.qml ui/qml/StyledTextField.qml ui/qml/StyledCheckBox.qml
    ui/qml/StyledSlider.qml ui/qml/StyledScrollBar.qml
    ui/qml/GameTestContent.qml ui/qml/OverlayContent.qml ui/qml/RtssLimitContent.qml)
qt_add_resources(QtRealtimePerformanceMonitor workspace_main_qml PREFIX "/"
    FILES ${FRAME_LAB_WORKSPACE_QML})

# 采集组件随程序部署，用户无需了解外部工具名或设置开发工程路径。
set(FRAME_LAB_PRESENTMON_EXECUTABLE "${CMAKE_CURRENT_SOURCE_DIR}/tools/PresentMon/PresentMon-2.5.1-x64.exe"
    CACHE FILEPATH "Locally built PresentMon executable with the Frame Lab Reflex patch")
if(WIN32 AND EXISTS "${FRAME_LAB_PRESENTMON_EXECUTABLE}")
    add_custom_command(TARGET QtRealtimePerformanceMonitor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtRealtimePerformanceMonitor>/capture"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${FRAME_LAB_PRESENTMON_EXECUTABLE}"
            "$<TARGET_FILE_DIR:QtRealtimePerformanceMonitor>/capture/PresentMon-2.5.1-x64.exe"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/PresentMon/README.md"
            "$<TARGET_FILE_DIR:QtRealtimePerformanceMonitor>/capture/README.md")
endif()

target_link_libraries(QtRealtimePerformanceMonitor
    PRIVATE
        Qt::Core
        Qt::Widgets
        Qt::Charts
        Qt::Sql
        Qt::Network
        Qt::Quick
        Qt::QuickWidgets
)
if(WIN32)
    target_link_libraries(QtRealtimePerformanceMonitor PRIVATE Crypt32 Psapi)
    # 私有依赖仅供 WindowsSwapChainFloor 适配；Qt 升级时由其版本守卫强制复核。
    target_link_libraries(QtRealtimePerformanceMonitor PRIVATE Qt::GuiPrivate)
    add_dependencies(QtRealtimePerformanceMonitor HardwareSensorBridge)
endif()

# 测试代码使用独立的可执行程序，
# 不与正式应用的 main.cpp 混在同一个目标中。
if(BUILD_TESTING)
    add_executable(QuickHomePageSmokeTest tests/QuickHomePageSmokeTest.cpp
        ui/QuickHomePage.h ui/QuickHomePage.cpp ui/QuickHomeSnapshot.h ui/QuickHomeSnapshot.cpp ui/GameArtwork.h ui/GameArtwork.cpp
        ui/HardwareOverview.cpp core/BenchmarkHistoryStore.cpp
        core/BenchmarkJsonExporter.cpp core/BenchmarkJsonLoader.cpp
        core/BenchmarkProtocol.cpp core/benchmarkanalyzer.cpp)
    target_include_directories(QuickHomePageSmokeTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(QuickHomePageSmokeTest PRIVATE Qt::Widgets Qt::Quick Qt::QuickWidgets Qt::Sql Qt::Network)
    target_compile_features(QuickHomePageSmokeTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(QuickHomePageSmokeTest PRIVATE /utf-8)
    endif()
    qt_add_resources(QuickHomePageSmokeTest quick_home_smoke_qml PREFIX "/" FILES
        ui/qml/qmldir ui/qml/Theme.qml ui/qml/HomeScene.qml ui/icons/frame-lab-app-32.png)
    add_test(NAME QuickHomePage.Smoke COMMAND QuickHomePageSmokeTest)
    # GUI 测试从独立构建目录启动，没有发布包的 QML 模块副本；显式指向当前 Qt Kit。
    get_filename_component(FRAME_LAB_QT_PREFIX "${Qt6_DIR}/../../.." ABSOLUTE)
    set(FRAME_LAB_TEST_QML_IMPORT "QML_IMPORT_PATH=${FRAME_LAB_QT_PREFIX}/qml")
    set_tests_properties(QuickHomePage.Smoke PROPERTIES ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    add_executable(HardwareOverviewTest tests/HardwareOverviewTest.cpp ui/HardwareOverview.cpp)
    target_include_directories(HardwareOverviewTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(HardwareOverviewTest PRIVATE Qt::Core)
    target_compile_features(HardwareOverviewTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(HardwareOverviewTest PRIVATE /utf-8)
    endif()
    add_test(NAME HardwareOverview.AllScenarios COMMAND HardwareOverviewTest)
    add_executable(MySqlDriverProbe tests/MySqlDriverProbe.cpp)
    target_link_libraries(MySqlDriverProbe PRIVATE Qt::Sql)
    target_compile_features(MySqlDriverProbe PRIVATE cxx_std_17)
    if(FRAME_LAB_LIVE_MYSQL_TESTS)
        add_test(NAME MySqlDriver.RuntimeLoading COMMAND MySqlDriverProbe)
    endif()
    add_executable(MySqlHistoryRepositoryTest tests/MySqlHistoryRepositoryTest.cpp
        core/MySqlHistoryRepository.cpp core/MySqlConnectionSettings.cpp core/BenchmarkHistoryStore.cpp
        core/BenchmarkJsonExporter.cpp core/BenchmarkJsonLoader.cpp core/BenchmarkProtocol.cpp core/benchmarkanalyzer.cpp)
    target_include_directories(MySqlHistoryRepositoryTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(MySqlHistoryRepositoryTest PRIVATE Qt::Sql)
    target_compile_features(MySqlHistoryRepositoryTest PRIVATE cxx_std_17)
    if(WIN32)
        target_link_libraries(MySqlHistoryRepositoryTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(MySqlHistoryRepositoryTest PRIVATE /utf-8)
    endif()
    if(FRAME_LAB_LIVE_MYSQL_TESTS)
        add_test(NAME MySqlHistory.LiveIntegration COMMAND MySqlHistoryRepositoryTest)
        set_tests_properties(MySqlHistory.LiveIntegration PROPERTIES TIMEOUT 30 RESOURCE_LOCK frame_lab_validation)
    endif()
    add_executable(MySqlHistoryWorkerTest tests/MySqlHistoryWorkerTest.cpp
        core/MySqlHistoryWorker.h core/MySqlHistoryWorker.cpp
        core/SqliteHistoryRepository.cpp core/BenchmarkSessionComparator.cpp
        core/MySqlHistoryRepository.cpp core/MySqlConnectionSettings.cpp core/BenchmarkHistoryStore.cpp
        core/BenchmarkJsonExporter.cpp core/BenchmarkJsonLoader.cpp core/BenchmarkProtocol.cpp core/benchmarkanalyzer.cpp)
    target_include_directories(MySqlHistoryWorkerTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(MySqlHistoryWorkerTest PRIVATE Qt::Sql)
    target_compile_features(MySqlHistoryWorkerTest PRIVATE cxx_std_17)
    if(WIN32)
        target_link_libraries(MySqlHistoryWorkerTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(MySqlHistoryWorkerTest PRIVATE /utf-8)
    endif()
    add_test(NAME MySqlHistoryWorker.Lifecycle COMMAND MySqlHistoryWorkerTest)
    set_tests_properties(MySqlHistoryWorker.Lifecycle PROPERTIES TIMEOUT 45)
    if(FRAME_LAB_LIVE_MYSQL_TESTS)
        add_test(NAME MySqlHistoryWorker.LiveIntegration COMMAND MySqlHistoryWorkerTest --live)
        set_tests_properties(MySqlHistoryWorker.LiveIntegration PROPERTIES TIMEOUT 45 RESOURCE_LOCK frame_lab_validation)
    endif()
    add_executable(BenchmarkHistoryTest tests/BenchmarkHistoryTest.cpp
        core/BenchmarkHistoryStore.cpp core/BenchmarkSessionComparator.cpp
        core/BenchmarkJsonExporter.cpp core/BenchmarkJsonLoader.cpp core/BenchmarkProtocol.cpp core/benchmarkanalyzer.cpp)
    target_include_directories(BenchmarkHistoryTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(BenchmarkHistoryTest PRIVATE Qt::Core)
    target_compile_features(BenchmarkHistoryTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(BenchmarkHistoryTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkHistory.AllScenarios COMMAND BenchmarkHistoryTest)
    add_executable(SqliteHistoryRepositoryTest tests/SqliteHistoryRepositoryTest.cpp
        core/SqliteHistoryRepository.cpp core/BenchmarkHistoryStore.cpp
        core/BenchmarkJsonExporter.cpp core/BenchmarkJsonLoader.cpp core/BenchmarkProtocol.cpp core/benchmarkanalyzer.cpp)
    target_include_directories(SqliteHistoryRepositoryTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(SqliteHistoryRepositoryTest PRIVATE Qt::Sql)
    target_compile_features(SqliteHistoryRepositoryTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(SqliteHistoryRepositoryTest PRIVATE /utf-8)
    endif()
    add_test(NAME SqliteHistory.AllScenarios COMMAND SqliteHistoryRepositoryTest)
    # 复用主目标源码，但替换入口；GUI 回归测试不启动真实 ETW 采集。
    get_target_property(dashboard_sources QtRealtimePerformanceMonitor SOURCES)
    list(FILTER dashboard_sources EXCLUDE REGEX "(^main\\.cpp$|\\.rc$|qrc_|dashboard_resources)")
    if(NOT FRAME_LAB_DEVELOPMENT_SIMULATION)
        set(dashboard_simulation_sources
            collector/SimulatedFrameSource.h
            collector/SimulatedFrameSource.cpp)
    endif()
    add_executable(BenchmarkHistoryDialogTest tests/BenchmarkHistoryDialogTest.cpp ${dashboard_sources})
    target_sources(BenchmarkHistoryDialogTest PRIVATE ${dashboard_simulation_sources})
    target_compile_definitions(BenchmarkHistoryDialogTest PRIVATE FRAME_LAB_DEVELOPMENT_SIMULATION=1)
    target_include_directories(BenchmarkHistoryDialogTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(BenchmarkHistoryDialogTest PRIVATE Qt::Widgets Qt::Charts Qt::Sql Qt::Network Qt::Quick Qt::QuickWidgets)
    target_compile_features(BenchmarkHistoryDialogTest PRIVATE cxx_std_17)
    qt_add_resources(BenchmarkHistoryDialogTest history_dialog_resources PREFIX "/" FILES ui/dashboard.qss ui/icons/check.svg ui/icons/chevron-down.svg
        ui/icons/frame-lab-app-16.png ui/icons/frame-lab-app-32.png ui/icons/frame-lab-app-48.png ui/icons/frame-lab-app-256.png)
    qt_add_resources(BenchmarkHistoryDialogTest quick_home_history_qml PREFIX "/" FILES ui/qml/qmldir ui/qml/Theme.qml ui/qml/HomeScene.qml)
    if(WIN32)
        target_link_libraries(BenchmarkHistoryDialogTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(BenchmarkHistoryDialogTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkHistoryDialog.AllScenarios COMMAND BenchmarkHistoryDialogTest)
    set_tests_properties(BenchmarkHistoryDialog.AllScenarios PROPERTIES TIMEOUT 35
        ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    add_executable(MainWindowDashboardTest tests/MainWindowDashboardTest.cpp tests/UiEventProfiler.h ${dashboard_sources})
    target_sources(MainWindowDashboardTest PRIVATE ${dashboard_simulation_sources})
    target_compile_definitions(MainWindowDashboardTest PRIVATE FRAME_LAB_DEVELOPMENT_SIMULATION=1 FRAME_LAB_RESIZE_EXPERIMENT=1)
    target_include_directories(MainWindowDashboardTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(MainWindowDashboardTest PRIVATE Qt::Widgets Qt::Charts Qt::Sql Qt::Network Qt::Quick Qt::QuickWidgets)
    if(WIN32)
        target_link_libraries(MainWindowDashboardTest PRIVATE Crypt32)
    endif()
    target_compile_features(MainWindowDashboardTest PRIVATE cxx_std_17)
    qt_add_resources(MainWindowDashboardTest dashboard_test_resources PREFIX "/" FILES ui/dashboard.qss ui/icons/check.svg ui/icons/chevron-down.svg
        ui/icons/frame-lab-app-16.png ui/icons/frame-lab-app-32.png ui/icons/frame-lab-app-48.png ui/icons/frame-lab-app-256.png)
    qt_add_resources(MainWindowDashboardTest workspace_dashboard_qml PREFIX "/" FILES ${FRAME_LAB_WORKSPACE_QML})
    if(MSVC)
        target_compile_options(MainWindowDashboardTest PRIVATE /utf-8)
    endif()
    add_test(NAME MainWindowDashboard.AllScenarios COMMAND MainWindowDashboardTest $<TARGET_FILE:FakePresentMon>)
    # 首次启动硬件桥接会枚举真实传感器，给完整 GUI 回归留出稳定余量。
    set_tests_properties(MainWindowDashboard.AllScenarios PROPERTIES TIMEOUT 180
        ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    # 独立验证正式顶层 Quick 外壳，而不是只测试仍保留的 Widgets 兼容路径。
    add_executable(QuickWorkspaceWindowTest tests/QuickWorkspaceWindowTest.cpp ${dashboard_sources})
    target_sources(QuickWorkspaceWindowTest PRIVATE ${dashboard_simulation_sources})
    target_compile_definitions(QuickWorkspaceWindowTest PRIVATE FRAME_LAB_DEVELOPMENT_SIMULATION=1 FRAME_LAB_SWAPCHAIN_FLOOR_TEST_PROBE=1)
    target_include_directories(QuickWorkspaceWindowTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(QuickWorkspaceWindowTest PRIVATE Qt::Widgets Qt::Charts Qt::Sql Qt::Network Qt::Quick Qt::QuickWidgets)
    if(WIN32)
        target_link_libraries(QuickWorkspaceWindowTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(QuickWorkspaceWindowTest PRIVATE /utf-8)
    endif()
    qt_add_resources(QuickWorkspaceWindowTest workspace_resources PREFIX "/" FILES
        ${FRAME_LAB_WORKSPACE_QML} ui/dashboard.qss ui/icons/check.svg ui/icons/chevron-down.svg
        ui/icons/frame-lab-app-16.png ui/icons/frame-lab-app-32.png ui/icons/frame-lab-app-48.png ui/icons/frame-lab-app-256.png)
    add_test(NAME QuickWorkspaceWindow.AllScenarios COMMAND QuickWorkspaceWindowTest)
    add_test(NAME BenchmarkDiagnostics.PopulatedReport COMMAND QuickWorkspaceWindowTest --report-diagnostics-preview)
    set_tests_properties(BenchmarkDiagnostics.PopulatedReport PROPERTIES TIMEOUT 60 ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    set_tests_properties(QuickWorkspaceWindow.AllScenarios PROPERTIES TIMEOUT 90
        ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    # 与开发 GUI 测试分开编译，不定义模拟宏，验证发布界面的真实来源边界。
    add_executable(ProductionCaptureModeTest tests/ProductionCaptureModeTest.cpp ${dashboard_sources})
    target_include_directories(ProductionCaptureModeTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(ProductionCaptureModeTest PRIVATE Qt::Widgets Qt::Charts Qt::Sql Qt::Network Qt::Quick Qt::QuickWidgets)
    target_compile_features(ProductionCaptureModeTest PRIVATE cxx_std_17)
    qt_add_resources(ProductionCaptureModeTest production_capture_resources PREFIX "/" FILES ui/dashboard.qss ui/icons/check.svg ui/icons/chevron-down.svg
        ui/icons/frame-lab-app-16.png ui/icons/frame-lab-app-32.png ui/icons/frame-lab-app-48.png ui/icons/frame-lab-app-256.png)
    qt_add_resources(ProductionCaptureModeTest quick_home_production_qml PREFIX "/" FILES ${FRAME_LAB_WORKSPACE_QML})
    if(WIN32)
        target_link_libraries(ProductionCaptureModeTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(ProductionCaptureModeTest PRIVATE /utf-8)
    endif()
    add_test(NAME ProductionCaptureMode.AllScenarios COMMAND ProductionCaptureModeTest)
    set_tests_properties(ProductionCaptureMode.AllScenarios PROPERTIES TIMEOUT 15
        ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    add_executable(MainWindowMySqlTest tests/MainWindowMySqlTest.cpp ${dashboard_sources})
    target_sources(MainWindowMySqlTest PRIVATE ${dashboard_simulation_sources})
    target_compile_definitions(MainWindowMySqlTest PRIVATE FRAME_LAB_DEVELOPMENT_SIMULATION=1)
    target_include_directories(MainWindowMySqlTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(MainWindowMySqlTest PRIVATE Qt::Widgets Qt::Charts Qt::Sql Qt::Network Qt::Quick Qt::QuickWidgets)
    target_compile_features(MainWindowMySqlTest PRIVATE cxx_std_17)
    qt_add_resources(MainWindowMySqlTest mysql_gui_resources PREFIX "/" FILES ui/dashboard.qss ui/icons/check.svg ui/icons/chevron-down.svg
        ui/icons/frame-lab-app-16.png ui/icons/frame-lab-app-32.png ui/icons/frame-lab-app-48.png ui/icons/frame-lab-app-256.png)
    qt_add_resources(MainWindowMySqlTest quick_home_mysql_qml PREFIX "/" FILES ui/qml/qmldir ui/qml/Theme.qml ui/qml/HomeScene.qml)
    if(WIN32)
        target_link_libraries(MainWindowMySqlTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(MainWindowMySqlTest PRIVATE /utf-8)
    endif()
    if(FRAME_LAB_LIVE_MYSQL_TESTS)
        add_test(NAME MainWindowMySql.LiveIntegration COMMAND MainWindowMySqlTest)
        set_tests_properties(MainWindowMySql.LiveIntegration PROPERTIES TIMEOUT 45
            RESOURCE_LOCK frame_lab_validation ENVIRONMENT "${FRAME_LAB_TEST_QML_IMPORT}")
    endif()
    if(WIN32)
        foreach(workspace_target BenchmarkHistoryDialogTest MainWindowDashboardTest
                QuickWorkspaceWindowTest ProductionCaptureModeTest MainWindowMySqlTest)
            target_link_libraries(${workspace_target} PRIVATE Qt::GuiPrivate)
        endforeach()
        foreach(dashboard_test BenchmarkHistoryDialogTest MainWindowDashboardTest
                               ProductionCaptureModeTest MainWindowMySqlTest)
            target_link_libraries(${dashboard_test} PRIVATE Psapi)
            add_dependencies(${dashboard_test} HardwareSensorBridge)
        endforeach()
    endif()
    add_executable(PresentMonLiveProbe tests/PresentMonLiveProbe.cpp
        collector/PresentMonFrameSource.h collector/PresentMonFrameSource.cpp
        collector/PresentMonCsvParser.h collector/PresentMonCsvParser.cpp)
    target_include_directories(PresentMonLiveProbe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(PresentMonLiveProbe PRIVATE Qt::Core)
    target_compile_features(PresentMonLiveProbe PRIVATE cxx_std_17)
    if(WIN32)
        add_dependencies(PresentMonLiveProbe FrameLabCaptureHost)
    endif()
    if(MSVC)
        target_compile_options(PresentMonLiveProbe PRIVATE /utf-8)
    endif()
    # 子进程替身不接触游戏/ETW，只提供可重复的进程与 CSV 输出场景。
    add_executable(FakePresentMon tests/FakePresentMon.cpp)
    # 单独构建界面回归时，也必须生成它实际启动的采集替身。
    add_dependencies(MainWindowDashboardTest FakePresentMon)
    add_dependencies(QuickWorkspaceWindowTest FakePresentMon)
    if(WIN32)
        add_dependencies(QuickWorkspaceWindowTest FrameTestGame)
    endif()
    add_executable(PresentMonFrameSourceTest
        tests/PresentMonFrameSourceTest.cpp
        collector/PresentMonFrameSource.h collector/PresentMonFrameSource.cpp
        collector/PresentMonCsvParser.h collector/PresentMonCsvParser.cpp
    )
    target_include_directories(PresentMonFrameSourceTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(PresentMonFrameSourceTest PRIVATE Qt::Core)
    target_compile_features(PresentMonFrameSourceTest PRIVATE cxx_std_17)
    target_compile_features(FakePresentMon PRIVATE cxx_std_17)
    add_dependencies(PresentMonFrameSourceTest FakePresentMon)
    if(MSVC)
        target_compile_options(PresentMonFrameSourceTest PRIVATE /utf-8)
        target_compile_options(FakePresentMon PRIVATE /utf-8)
    endif()
    add_test(NAME PresentMonFrameSource.AllScenarios
        COMMAND PresentMonFrameSourceTest $<TARGET_FILE:FakePresentMon>)
    set_tests_properties(PresentMonFrameSource.AllScenarios PROPERTIES TIMEOUT 60)

    add_executable(BenchmarkAnalyzerTest
        tests/BenchmarkAnalyzerTest.cpp
        core/benchmarkanalyzer.h
        core/benchmarkanalyzer.cpp
        core/BenchmarkResult.h
        core/FrameData.h
    )

    target_include_directories(BenchmarkAnalyzerTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(BenchmarkAnalyzerTest
        PRIVATE
            cxx_std_17
    )

    add_executable(RealtimeFrameBufferTest
        tests/RealtimeFrameBufferTest.cpp
        core/RealtimeFrameBuffer.h
        core/RealtimeFrameBuffer.cpp
        core/FrameData.h
    )

    target_include_directories(RealtimeFrameBufferTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(RealtimeFrameBufferTest
        PRIVATE
            cxx_std_17
    )

    add_executable(SimulatedFrameSourceTest
        tests/SimulatedFrameSourceTest.cpp
        collector/SimulatedFrameSource.h
        collector/SimulatedFrameSource.cpp
        core/FrameData.h
    )

    target_include_directories(SimulatedFrameSourceTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(SimulatedFrameSourceTest
        PRIVATE
            cxx_std_17
    )

    add_executable(PresentMonCsvParserTest
        tests/PresentMonCsvParserTest.cpp
        collector/PresentMonCsvParser.h
        collector/PresentMonCsvParser.cpp
        core/FrameData.h
    )

    target_include_directories(PresentMonCsvParserTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(PresentMonCsvParserTest
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(PresentMonCsvParserTest
        PRIVATE
            Qt::Core
    )

    add_executable(BenchmarkJsonLoaderTest
        tests/BenchmarkJsonLoaderTest.cpp
        core/BenchmarkJsonLoader.h
        core/BenchmarkJsonLoader.cpp
        core/BenchmarkProtocol.h
        core/BenchmarkProtocol.cpp
        core/benchmarkanalyzer.cpp
        core/BenchmarkSession.h
        core/BenchmarkResult.h
        core/FrameData.h
    )

    target_include_directories(BenchmarkJsonLoaderTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(BenchmarkJsonLoaderTest
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(BenchmarkJsonLoaderTest
        PRIVATE
            Qt::Core
    )

    add_executable(FrameTimeChartWidgetTest
        tests/FrameTimeChartWidgetTest.cpp
        ui/FrameTimeChartWidget.h
        ui/FrameTimeChartWidget.cpp
        core/FrameData.h
    )

    target_include_directories(FrameTimeChartWidgetTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(FrameTimeChartWidgetTest
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(FrameTimeChartWidgetTest
        PRIVATE
            Qt::Widgets
            Qt::Charts
    )

    add_executable(BenchmarkRecorderTest
        tests/BenchmarkRecorderTest.cpp
        core/BenchmarkRecorder.h
        core/BenchmarkRecorder.cpp
        core/FrameData.h
    )

    target_include_directories(BenchmarkRecorderTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(BenchmarkRecorderTest
        PRIVATE
            cxx_std_17
    )

    add_executable(BenchmarkSessionBuilderTest
        tests/BenchmarkSessionBuilderTest.cpp
        core/BenchmarkSessionBuilder.h
        core/BenchmarkSessionBuilder.cpp
        core/BenchmarkProtocol.cpp
        core/BenchmarkSession.h
        core/GameProfile.h
        core/BenchmarkAnalyzer.h
        core/benchmarkanalyzer.cpp
        core/BenchmarkResult.h
        core/FrameData.h
    )

    target_include_directories(BenchmarkSessionBuilderTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(BenchmarkSessionBuilderTest
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(BenchmarkSessionBuilderTest
        PRIVATE
            Qt::Core
    )

    add_executable(BenchmarkCsvExporterTest
        tests/BenchmarkCsvExporterTest.cpp
        core/BenchmarkCsvExporter.h
        core/BenchmarkCsvExporter.cpp
        core/BenchmarkProtocol.cpp
        core/benchmarkanalyzer.cpp
        core/BenchmarkSession.h
        core/BenchmarkResult.h
        core/FrameData.h
    )

    target_include_directories(BenchmarkCsvExporterTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(BenchmarkCsvExporterTest
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(BenchmarkCsvExporterTest
        PRIVATE
            Qt::Core
    )

    add_executable(BenchmarkJsonExporterTest
        tests/BenchmarkJsonExporterTest.cpp
        core/BenchmarkJsonExporter.h
        core/BenchmarkJsonExporter.cpp
        core/BenchmarkJsonLoader.h
        core/BenchmarkJsonLoader.cpp
        core/BenchmarkProtocol.cpp
        core/benchmarkanalyzer.cpp
        core/BenchmarkSession.h
        core/BenchmarkResult.h
        core/FrameData.h
    )

    add_executable(BenchmarkProtocolTest
        tests/BenchmarkProtocolTest.cpp
        core/BenchmarkProtocol.h
        core/BenchmarkProtocol.cpp
        core/benchmarkanalyzer.h
        core/benchmarkanalyzer.cpp
        core/BenchmarkSession.h
        core/BenchmarkResult.h
        core/FrameData.h)
    target_include_directories(BenchmarkProtocolTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(BenchmarkProtocolTest PRIVATE cxx_std_17)
    target_link_libraries(BenchmarkProtocolTest PRIVATE Qt::Core)

    add_executable(HardwareSensorSourceTest
        tests/HardwareSensorSourceTest.cpp
        overlay/HardwareSensorSource.h overlay/HardwareSensorSource.cpp
        overlay/OverlayTypes.h)
    target_include_directories(HardwareSensorSourceTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(HardwareSensorSourceTest PRIVATE cxx_std_17)
    target_link_libraries(HardwareSensorSourceTest PRIVATE Qt::Core Qt::Gui)

    add_executable(OverlayModuleTest
        tests/OverlayModuleTest.cpp
        tests/GpuOutputInspection.h tests/PresentMonServiceInspection.h tests/OutputFrameInspection.h
        tests/PresentationApiInspection.h tests/PresentationApiProbe.h
        collector/PresentMonFrameSource.h collector/PresentMonFrameSource.cpp
        collector/PresentMonCsvParser.h collector/PresentMonCsvParser.cpp
        overlay/OverlayTypes.h
        overlay/OverlaySettingsStore.h overlay/OverlaySettingsStore.cpp
        overlay/HardwareSensorSource.h overlay/HardwareSensorSource.cpp
        overlay/GameWindowLocator.h overlay/GameWindowLocator.cpp
        overlay/RtssSharedMemoryClient.h overlay/RtssSharedMemoryClient.cpp
        overlay/RtssOutputHealth.h
        overlay/RtssFrameTelemetry.h
        overlay/GameDetectionService.h overlay/GameDetectionService.cpp
        overlay/GlobalHotkeyManager.h overlay/GlobalHotkeyManager.cpp
        overlay/PerformanceOverlayWindow.h overlay/PerformanceOverlayWindow.cpp
        overlay/OverlayController.h overlay/OverlayController.cpp
        core/RealtimeFrameBuffer.h core/RealtimeFrameBuffer.cpp
        core/benchmarkanalyzer.h core/benchmarkanalyzer.cpp)
    target_include_directories(OverlayModuleTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(OverlayModuleTest PRIVATE cxx_std_17)
    target_link_libraries(OverlayModuleTest PRIVATE Qt::Widgets Qt::Network)
    if(WIN32)
        target_link_libraries(OverlayModuleTest PRIVATE Psapi d3d11 dxgi dcomp)
        add_dependencies(HardwareSensorSourceTest HardwareSensorBridge)
        add_dependencies(OverlayModuleTest HardwareSensorBridge FrameTestGame)
    endif()

    if(WIN32)
        # 独立只读诊断，不链接进正式应用，也不创建游戏内叠加或修改系统权限。
        add_executable(NativeOverlayCapabilityInspection tests/NativeOverlayCapabilityInspection.cpp tests/NativeOverlayWindowInspection.h)
        set_target_properties(NativeOverlayCapabilityInspection PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
        target_compile_features(NativeOverlayCapabilityInspection PRIVATE cxx_std_17)
        target_link_libraries(NativeOverlayCapabilityInspection PRIVATE user32 advapi32 dwmapi ole32)
        if(MSVC)
            target_compile_options(NativeOverlayCapabilityInspection PRIVATE /utf-8 /W4)
        endif()
        add_test(NAME NativeOverlayCapabilityArgumentTest COMMAND NativeOverlayCapabilityInspection --self-test)
        set_tests_properties(NativeOverlayCapabilityArgumentTest PROPERTIES LABELS "deterministic" TIMEOUT 10)

        add_executable(RtssCompatibilityTest
            tests/RtssCompatibilityTest.cpp
            overlay/RtssSharedMemoryClient.h overlay/RtssSharedMemoryClient.cpp
            overlay/RtssOutputHealth.h
            overlay/GameDetectionService.h overlay/GameDetectionService.cpp
            overlay/GameWindowLocator.h overlay/GameWindowLocator.cpp
            overlay/GlobalHotkeyManager.h overlay/GlobalHotkeyManager.cpp)
        target_include_directories(RtssCompatibilityTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        target_compile_features(RtssCompatibilityTest PRIVATE cxx_std_17)
        target_compile_options(RtssCompatibilityTest PRIVATE /utf-8)
        target_link_libraries(RtssCompatibilityTest PRIVATE Qt::Widgets)
    endif()

    add_executable(BenchmarkRunControllerTest
        tests/BenchmarkRunControllerTest.cpp
        core/BenchmarkRunController.h
        core/BenchmarkRunController.cpp
        core/BenchmarkProtocol.h
        core/BenchmarkProtocol.cpp
        core/benchmarkanalyzer.h
        core/benchmarkanalyzer.cpp
        core/BenchmarkSession.h
        core/BenchmarkResult.h
        core/FrameData.h)
    target_include_directories(BenchmarkRunControllerTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(BenchmarkRunControllerTest PRIVATE cxx_std_17)
    target_link_libraries(BenchmarkRunControllerTest PRIVATE Qt::Core)

    target_include_directories(BenchmarkJsonExporterTest
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(BenchmarkJsonExporterTest
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(BenchmarkJsonExporterTest
        PRIVATE
            Qt::Core
    )

    # MSVC 默认使用系统代码页；
    # 测试文件和核心源码包含中文注释，因此明确按 UTF-8 编译。
    if(MSVC)
        target_compile_options(BenchmarkAnalyzerTest
            PRIVATE
                /utf-8
        )

        target_compile_options(RealtimeFrameBufferTest
            PRIVATE
                /utf-8
        )

        target_compile_options(SimulatedFrameSourceTest
            PRIVATE
                /utf-8
        )

        target_compile_options(PresentMonCsvParserTest
            PRIVATE
                /utf-8
        )

        target_compile_options(BenchmarkJsonLoaderTest
            PRIVATE
                /utf-8
        )

        target_compile_options(FrameTimeChartWidgetTest
            PRIVATE
                /utf-8
        )

        target_compile_options(BenchmarkRecorderTest
            PRIVATE
                /utf-8
        )

        target_compile_options(BenchmarkSessionBuilderTest
            PRIVATE
                /utf-8
        )

        target_compile_options(BenchmarkCsvExporterTest
            PRIVATE
                /utf-8
        )

        target_compile_options(BenchmarkJsonExporterTest
            PRIVATE
                /utf-8
        )
        target_compile_options(BenchmarkProtocolTest PRIVATE /utf-8)
        target_compile_options(BenchmarkRunControllerTest PRIVATE /utf-8)
        target_compile_options(HardwareSensorSourceTest PRIVATE /utf-8)
        target_compile_options(OverlayModuleTest PRIVATE /utf-8)
    endif()

    add_test(
        NAME BenchmarkAnalyzer.AllScenarios
        COMMAND BenchmarkAnalyzerTest
    )

    add_test(
        NAME RealtimeFrameBuffer.AllScenarios
        COMMAND RealtimeFrameBufferTest
    )

    add_test(
        NAME SimulatedFrameSource.AllScenarios
        COMMAND SimulatedFrameSourceTest
    )

    add_test(
        NAME PresentMonCsvParser.AllScenarios
        COMMAND PresentMonCsvParserTest
    )

    add_test(
        NAME BenchmarkJsonLoader.AllScenarios
        COMMAND BenchmarkJsonLoaderTest
    )

    add_test(
        NAME FrameTimeChartWidget.AllScenarios
        COMMAND FrameTimeChartWidgetTest
    )

    add_test(
        NAME BenchmarkRecorder.AllScenarios
        COMMAND BenchmarkRecorderTest
    )

    add_test(
        NAME BenchmarkSessionBuilder.AllScenarios
        COMMAND BenchmarkSessionBuilderTest
    )

    add_test(
        NAME BenchmarkCsvExporter.AllScenarios
        COMMAND BenchmarkCsvExporterTest
    )

    add_test(
        NAME BenchmarkJsonExporter.AllScenarios
        COMMAND BenchmarkJsonExporterTest
    )
    add_test(NAME BenchmarkProtocol.AllScenarios COMMAND BenchmarkProtocolTest)
    add_test(NAME BenchmarkRunController.AllScenarios COMMAND BenchmarkRunControllerTest)
    if(WIN32)
        add_test(NAME HardwareSensorSource.AllScenarios
            COMMAND HardwareSensorSourceTest "${HARDWARE_BRIDGE_EXE}")
        add_test(NAME OverlayModule.AllScenarios
            COMMAND OverlayModuleTest "$<TARGET_FILE:FrameTestGame>" "${HARDWARE_BRIDGE_EXE}")
        add_test(NAME RtssCompatibility.AllScenarios COMMAND RtssCompatibilityTest)
        set_tests_properties(HardwareSensorSource.AllScenarios OverlayModule.AllScenarios
            PROPERTIES TIMEOUT 35)
    endif()
endif()

# 自编译驱动放在项目 tools 中，不覆盖 Qt 安装和 MySQL 服务配置。
# 按构建配置部署匹配的插件以及客户端依赖，重新构建时自动恢复。
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/qt-mysql/plugins/sqldrivers/qsqlmysqld.dll")
    function(deploy_project_mysql target)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/sqldrivers"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/qt-mysql/plugins/sqldrivers/qsqlmysql$<$<CONFIG:Debug>:d>.dll"
                "$<TARGET_FILE_DIR:${target}>/sqldrivers/"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/qt-mysql/libmysql.dll"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/qt-mysql/libssl-3-x64.dll"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/qt-mysql/libcrypto-3-x64.dll"
                "$<TARGET_FILE:Qt6::Sql>" "$<TARGET_FILE:Qt6::Core>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endfunction()
    deploy_project_mysql(QtRealtimePerformanceMonitor)
    if(BUILD_TESTING)
        deploy_project_mysql(MySqlDriverProbe)
        deploy_project_mysql(MySqlHistoryRepositoryTest)
        deploy_project_mysql(MySqlHistoryWorkerTest)
        deploy_project_mysql(MainWindowMySqlTest)
    endif()
endif()

# Windows 从构建目录直接启动程序时，需要把 Qt DLL 和平台插件放在程序旁边。
# 这样 Qt Creator、终端和自动测试启动程序时都会使用同一套完整运行环境。
if(WIN32)
    add_custom_command(TARGET QtRealtimePerformanceMonitor POST_BUILD
        COMMAND Qt6::windeployqt
            --no-translations
            --no-compiler-runtime
            --verbose 0
            --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui/qml"
            "$<TARGET_FILE:QtRealtimePerformanceMonitor>"
        COMMENT "Deploying Qt runtime dependencies for local testing"
        VERBATIM
    )
endif()

include(GNUInstallDirs)

# 自动采集及控制器RTSS映射隔离仅用于测试EXE，不得影响用户App的监测/显示。
foreach(monitoring_test BenchmarkHistoryDialogTest MainWindowDashboardTest QuickWorkspaceWindowTest ProductionCaptureModeTest MainWindowMySqlTest OverlayModuleTest)
    if(TARGET ${monitoring_test})
        target_compile_definitions(${monitoring_test} PRIVATE FRAME_LAB_RESIDENT_MONITORING_TEST_GUARD=1)
    endif()
endforeach()

target_sources(QtRealtimePerformanceMonitor PRIVATE
    core/BenchmarkFinalizer.h core/BoundedNetworkReply.h core/WorkerRequestMailbox.h core/AppVersion.h)

if(WIN32)
    add_dependencies(QtRealtimePerformanceMonitor FrameLabCaptureHost FrameLabPermissionHost)
    target_link_libraries(QtRealtimePerformanceMonitor PRIVATE advapi32 shell32 ole32)
    install(TARGETS FrameLabCaptureHost FrameLabPermissionHost RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(BUILD_TESTING)
        add_test(NAME PermissionHost.ApplicationStartup COMMAND QtRealtimePerformanceMonitor --check-startup)
        set_tests_properties(PermissionHost.ApplicationStartup PROPERTIES TIMEOUT 15)
    endif()
endif()

install(TARGETS QtRealtimePerformanceMonitor
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET QtRealtimePerformanceMonitor
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

# 核心算法/文件存储没有界面或开发宏差异，统一编译一次供应用和测试复用。
# 保留各目标原有文件清单与注释，集中剥离公共 .cpp，头文件仍在 Creator 中可见。
set(FRAME_LAB_SHARED_CORE_SOURCES
    core/benchmarkanalyzer.cpp core/BenchmarkProtocol.cpp
    core/BenchmarkJsonLoader.cpp core/BenchmarkJsonExporter.cpp core/BenchmarkCsvExporter.cpp
    core/RealtimeFrameBuffer.cpp core/BenchmarkRecorder.cpp core/BenchmarkSessionBuilder.cpp
    core/BenchmarkHistoryStore.cpp core/BenchmarkSessionComparator.cpp
    core/GameConfigurationDetector.cpp core/GameConfigurationRules.cpp
    core/NvidiaSettingsCache.cpp core/NvidiaSettingsCache.h core/DetailedGameSettings.h
    core/GameRulesUpdater.cpp core/GameRulesUpdater.h
    core/BenchmarkEnvironmentSnapshot.cpp core/BenchmarkEnvironmentSnapshot.h
    core/GraphicsAdapterCatalog.h core/GraphicsAdapterCatalog.cpp)
add_library(FrameLabCore STATIC ${FRAME_LAB_SHARED_CORE_SOURCES})
add_executable(FrameLabPublishRules tools/GameRulesPublisher/main.cpp)
target_link_libraries(FrameLabPublishRules PRIVATE FrameLabCore)
target_include_directories(FrameLabPublishRules PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(MSVC)
    target_compile_options(FrameLabPublishRules PRIVATE /utf-8)
endif()
if(WIN32)
    add_dependencies(QtRealtimePerformanceMonitor NvidiaSettingsBridge)
endif()
qt_add_resources(FrameLabCore game_config_rules PREFIX "/" FILES resources/game-config-rules.json)
if(BUILD_TESTING)
    add_executable(NvidiaSettingsCacheTest tests/NvidiaSettingsCacheTest.cpp)
    add_executable(AnalysisWorkflowTest tests/AnalysisWorkflowTest.cpp core/MySqlHistoryWorker.cpp
        core/MySqlHistoryRepository.cpp core/MySqlConnectionSettings.cpp core/SqliteHistoryRepository.cpp
        core/BenchmarkSessionComparator.cpp overlay/GlobalHotkeyManager.cpp)
    target_link_libraries(AnalysisWorkflowTest PRIVATE FrameLabCore Qt6::Sql Qt6::Gui)
    if(WIN32)
        target_link_libraries(AnalysisWorkflowTest PRIVATE Crypt32)
    endif()
    if(MSVC)
        target_compile_options(AnalysisWorkflowTest PRIVATE /utf-8)
    endif()
    add_test(NAME AnalysisWorkflow.AllScenarios COMMAND AnalysisWorkflowTest)
    set_tests_properties(AnalysisWorkflow.AllScenarios PROPERTIES TIMEOUT 60)
    add_executable(BenchmarkSelectionTest tests/BenchmarkSelectionTest.cpp)
    target_link_libraries(BenchmarkSelectionTest PRIVATE FrameLabCore)
    if(MSVC)
        target_compile_options(BenchmarkSelectionTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkSelection.AllScenarios COMMAND BenchmarkSelectionTest)
    add_executable(GameRulesUpdaterTest tests/GameRulesUpdaterTest.cpp)
    add_executable(GameRulesLiveIntegrationTest tests/GameRulesLiveIntegrationTest.cpp)
    target_link_libraries(GameRulesLiveIntegrationTest PRIVATE FrameLabCore)
    target_link_libraries(GameRulesUpdaterTest PRIVATE FrameLabCore)
    add_test(NAME GameRulesUpdater.AllScenarios COMMAND GameRulesUpdaterTest)
    set_tests_properties(GameRulesUpdater.AllScenarios PROPERTIES TIMEOUT 35)
    add_executable(BenchmarkEnvironmentSnapshotTest tests/BenchmarkEnvironmentSnapshotTest.cpp)
    target_link_libraries(BenchmarkEnvironmentSnapshotTest PRIVATE FrameLabCore)
    if(MSVC)
        target_compile_options(GameRulesUpdaterTest PRIVATE /utf-8)
        target_compile_options(GameRulesLiveIntegrationTest PRIVATE /utf-8)
        target_compile_options(BenchmarkEnvironmentSnapshotTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkEnvironmentSnapshot.AllScenarios COMMAND BenchmarkEnvironmentSnapshotTest)
    target_link_libraries(NvidiaSettingsCacheTest PRIVATE FrameLabCore)
    if(MSVC)
        target_compile_options(NvidiaSettingsCacheTest PRIVATE /utf-8)
    endif()
    add_test(NAME NvidiaSettingsCache.AllScenarios COMMAND NvidiaSettingsCacheTest)
    add_executable(GameConfigurationRulesTest tests/GameConfigurationRulesTest.cpp)
    target_link_libraries(GameConfigurationRulesTest PRIVATE FrameLabCore)
    if(MSVC)
        target_compile_options(GameConfigurationRulesTest PRIVATE /utf-8)
    endif()
    add_test(NAME GameConfigurationRules.AllScenarios COMMAND GameConfigurationRulesTest)
    add_executable(GameConfigurationDetectorTest tests/GameConfigurationDetectorTest.cpp)
    add_executable(BenchmarkHardwareTest tests/BenchmarkHardwareTest.cpp)
    target_link_libraries(BenchmarkHardwareTest PRIVATE FrameLabCore Qt6::Gui)
    if(MSVC)
        target_compile_options(BenchmarkHardwareTest PRIVATE /utf-8)
    endif()
    add_test(NAME BenchmarkHardware.AllScenarios COMMAND BenchmarkHardwareTest)
    target_link_libraries(GameConfigurationDetectorTest PRIVATE FrameLabCore)
    if(MSVC)
        target_compile_options(GameConfigurationDetectorTest PRIVATE /utf-8)
    endif()
    add_test(NAME GameConfigurationDetector.AllScenarios COMMAND GameConfigurationDetectorTest)
    add_executable(GameConfigurationWidgetTest tests/GameConfigurationWidgetTest.cpp
        ui/BenchmarkEnvironmentWidget.h ui/BenchmarkEnvironmentWidget.cpp)
    target_link_libraries(GameConfigurationWidgetTest PRIVATE FrameLabCore Qt6::Widgets)
    if(MSVC)
        target_compile_options(GameConfigurationWidgetTest PRIVATE /utf-8)
    endif()
    add_test(NAME GameConfigurationWidget.AllScenarios COMMAND GameConfigurationWidgetTest)
endif()
target_include_directories(FrameLabCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(FrameLabCore PUBLIC Qt6::Core Qt6::Network)
if(WIN32)
    target_link_libraries(FrameLabCore PUBLIC user32 PowrProf version)
endif()
target_compile_features(FrameLabCore PUBLIC cxx_std_17)
if(MSVC)
    target_compile_options(FrameLabCore PRIVATE /utf-8)
endif()
get_property(FRAME_LAB_BUILD_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(target IN LISTS FRAME_LAB_BUILD_TARGETS)
    get_target_property(kind ${target} TYPE)
    if(NOT kind STREQUAL "EXECUTABLE")
        continue()
    endif()
    get_target_property(sources ${target} SOURCES)
    set(filtered_sources)
    set(uses_shared_core FALSE)
    foreach(source IN LISTS sources)
        # 同时兼容当前相对路径与后续绝对路径登记。
        file(RELATIVE_PATH relative_source "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        if(IS_ABSOLUTE "${source}")
            file(RELATIVE_PATH relative_source "${CMAKE_CURRENT_SOURCE_DIR}" "${source}")
        endif()
        if(relative_source IN_LIST FRAME_LAB_SHARED_CORE_SOURCES)
            set(uses_shared_core TRUE)
        else()
            list(APPEND filtered_sources "${source}")
        endif()
    endforeach()
    if(uses_shared_core)
        set_property(TARGET ${target} PROPERTY SOURCES "${filtered_sources}")
        target_link_libraries(${target} PRIVATE FrameLabCore)
    endif()
endforeach()
