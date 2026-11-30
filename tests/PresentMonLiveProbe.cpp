#include "collector/PresentMonFrameSource.h"
#include <QCoreApplication>
#include <QTimer>
#include <QProcess>
#include <QFile>
#include <QElapsedTimer>
#include <algorithm>
#include <iostream>
#include <vector>

// 手动运行的真实集成探针，不加入普通 CTest，避免默认测试触发 ETW。
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 4) { std::cerr << "Usage: probe PresentMon.exe FrameTestGame.exe 30|60 [stutter]\n"; return 2; }
    // --attach PID Process.exe seconds output.csv：现有商业游戏只读采集，不启动/退出或修改游戏。
    if (QString::fromLocal8Bit(argv[2]) == "--attach") {
        if (argc != 8 && (argc != 9 || QString::fromLocal8Bit(argv[8]) != "--allow-elevation")) return 2;
        bool ok; const quint32 pid = QString::fromLocal8Bit(argv[3]).toUInt(&ok);
        const int seconds = QString::fromLocal8Bit(argv[5]).toInt();
        if (!ok || !pid || seconds < 5 || seconds > 300) return 2;
        QFile output(QString::fromLocal8Bit(argv[6]));
        if (!output.open(QIODevice::WriteOnly|QIODevice::Truncate)) return 2;
        QFile diagnostic(output.fileName() + ".log");
        if (!diagnostic.open(QIODevice::WriteOnly|QIODevice::Truncate)) return 2;
        // argv[7] 为测试场景标签，写入日志，不把推断当作图形API/独占模式证据。
        std::cout << "scenario=" << argv[7] << " pid=" << pid << '\n';
        diagnostic.write("scenario=" + QByteArray(argv[7]) + " pid=" + QByteArray::number(pid) + "\n"); diagnostic.flush();
        output.write("frameIndex,frameTimeMs\n");
        PresentMonFrameSource capture; int count = 0; bool failure = false, stopped = false;
        QElapsedTimer wall; wall.start();
        QObject::connect(&capture, &PresentMonFrameSource::streamSelected, &app, [&](const QString& description) {
            std::cout << description.toStdString() << std::endl;
            diagnostic.write(description.toUtf8()+"\n"); diagnostic.flush();
        });
        QObject::connect(&capture, &PresentMonFrameSource::frameReceived, &app, [&](const FrameData& frame) {
            ++count; output.write(QByteArray::number(frame.frameIndex)+","+QByteArray::number(frame.frameTimeMs,'g',17)+"\n");
        });
        QObject::connect(&capture, &PresentMonFrameSource::captureError, &app, [&](const QString& error) {
            failure = true; std::cerr << error.toStdString() << std::endl;
            diagnostic.write(error.toUtf8()+"\n"); diagnostic.flush();
        });
        QObject::connect(&capture, &PresentMonFrameSource::captureStopped, &app, [&] { stopped = true; app.quit(); });
        capture.startCapture(QString::fromLocal8Bit(argv[1]), QString::fromLocal8Bit(argv[4]), pid, argc == 9);
        QTimer::singleShot(seconds * 1000, &app, &QCoreApplication::quit);
        app.exec();
        if (capture.isCapturing()) {
            QTimer::singleShot(7000, &app, &QCoreApplication::quit);
            capture.stopCapture(); app.exec();
        }
        // 提前退出或未正常收尾不能算完成指定时长的实测。
        failure = failure || !stopped || wall.elapsed() < seconds * 1000 - 500;
        std::cout << "frames=" << count << " wall_ms=" << wall.elapsed() << " stopped=" << stopped << std::endl;
        diagnostic.write("frames="+QByteArray::number(count)+" wall_ms="+QByteArray::number(wall.elapsed())
                         +" stopped="+(stopped?"true":"false")+" failed="+(failure?"true":"false")+"\n"); diagnostic.flush();
        return !failure && count > 30 ? 0 : 1;
    }
    PresentMonFrameSource source;
    QProcess game;
    bool failed = false;
    QObject::connect(&game, &QProcess::errorOccurred, &app, [&](QProcess::ProcessError) {
        failed = true;
        std::cerr << "Test game launch/runtime error: " << game.errorString().toStdString() << '\n';
        source.stopCapture();
    });
    std::vector<double> times;
    // 不依赖 PresentMon 对 OpenGL 游戏进程退出的识别，主动请求停止采集。
    QObject::connect(&game, &QProcess::finished, &app,
                     [&](int code, QProcess::ExitStatus status) {
        std::cout << "game_exit=" << code << " " << game.readAllStandardOutput().toStdString() << std::flush;
        std::cerr << game.readAllStandardError().toStdString();
        if (code != 0 || status != QProcess::NormalExit) failed = true;
        source.stopCapture();
    });
    QObject::connect(&source, &PresentMonFrameSource::frameReceived, &app,
                     [&](const FrameData& frame) { times.push_back(frame.frameTimeMs); });
    QObject::connect(&source, &PresentMonFrameSource::captureError, &app,
                     [&](const QString& error) { std::cerr << error.toStdString() << '\n'; failed = true; });
    QObject::connect(&source, &PresentMonFrameSource::captureStopped, &app, &QCoreApplication::quit);
    // 先启动采集，随后启动独立游戏进程，游戏自动退出触发自然收尾。
    source.startCapture(QString::fromLocal8Bit(argv[1]), "FrameTestGame.exe");
    QTimer::singleShot(1500, &app, [&] {
        if (failed) return;
        QStringList arguments{"--fps", QString::fromLocal8Bit(argv[3]), "--seconds", "10"};
        if (argc > 4) arguments << "--stutter";
        game.start(QString::fromLocal8Bit(argv[2]), arguments);
    });
    QTimer::singleShot(18000, &app, [&] { std::cerr << "capture timeout\n"; failed = true; source.stopCapture(); });
    QTimer::singleShot(22000, &app, &QCoreApplication::quit);
    app.exec();
    if (game.state() != QProcess::NotRunning) { game.kill(); game.waitForFinished(1000); }
    if (!times.empty()) {
        std::sort(times.begin(), times.end());
        std::cout << "frames=" << times.size() << " median_ms=" << times[times.size()/2]
                  << " max_ms=" << times.back() << '\n';
    }
    return !failed && times.size() > 30 ? 0 : 1;
}
