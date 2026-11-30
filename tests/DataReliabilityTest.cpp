#include "core/FrameValidation.h"
#include "core/BenchmarkAnalyzer.h"
#include "core/BenchmarkRecorder.h"
#include "core/RealtimeFrameBuffer.h"
#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkCsvExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkProtocol.h"
#include "core/BenchmarkFinalizer.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QThread>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <limits>
#include <iostream>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

int main(int argc, char** argv)
{
    QCoreApplication app(argc,argv);
    int failures=0;
    auto check=[&](bool ok,const char* name) { std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';if(!ok)++failures; };
    const double huge=std::numeric_limits<double>::max();
    const double tiny=std::numeric_limits<double>::denorm_min();
    auto result=BenchmarkAnalyzer().analyze(std::vector<double>{huge,huge,tiny});
    check(result.frameCount==2 && std::isfinite(result.averageFrameTimeMs)
        && result.averageFrameTimeMs==huge && std::isfinite(result.maxFps),"finite inputs cannot overflow average or FPS");
    BenchmarkRecorder recorder;recorder.startRecording();recorder.addFrame({0,tiny});
    recorder.addFrame({std::numeric_limits<double>::infinity(),10});recorder.addFrame({0,10});
    check(recorder.frameCount()==1,"recorder rejects uncomputable frame independently");
    RealtimeFrameBuffer buffer;buffer.addFrame({0,huge});buffer.addFrame({1,20});
    check(buffer.frameCount()==1 && buffer.frames().front().frameTimeMs==20,"huge frame cannot poison following realtime window");
    RealtimeFrameBuffer giantWindow(huge);
    giantWindow.addFrame({0,huge*0.75});giantWindow.addFrame({1,huge*0.75});giantWindow.addFrame({2,10});
    check(giantWindow.frameCount()==2,"aggregate overflow cannot poison custom realtime duration");
    RealtimeFrameBuffer rolling;
    for(int i=0;i<100000;++i)rolling.addFrame({double(i),16.7});
    const auto rollingFrames=rolling.frames();
    check(rollingFrames.size()==rolling.frameCount()&&rollingFrames.size()==299
        &&rollingFrames.back().frameIndex==99999,"logical head survives repeated compaction without frame loss");
    RealtimeFrameBuffer dense;
    for(int i=0;i<100000;++i)dense.addFrame({double(i),0.000001});
    check(dense.frameCount()==50000&&dense.frames().front().frameIndex==50000,
        "realtime frame budget bounds tiny-time bursts");
    QTemporaryDir temp;QFile large(temp.filePath("large.json"));
    check(large.open(QIODevice::WriteOnly)&&large.resize(FrameValidation::MaximumJsonBytes+1),"prepare sparse oversized input");large.close();
    BenchmarkSession sentinel;sentinel.gameName="sentinel";
    check(!BenchmarkJsonLoader().loadSession(large.fileName(),sentinel)&&sentinel.gameName=="sentinel","oversized file rejected before full allocation with output intact");
    BenchmarkSession session;session.gameName="atomic fixture";session.frames={{0,10}};
    session.testTime=QDateTime::currentDateTimeUtc();
    session.result=BenchmarkAnalyzer().analyze(session.frames);
    session.captureWallDurationMs=1500;session.maximumFrameGapMs=100;
    BenchmarkSession evidence;
    check(BenchmarkJsonLoader().parse(BenchmarkJsonExporter().serialize(session),evidence)
        &&evidence.captureWallDurationMs==1500&&evidence.maximumFrameGapMs==100,
        "monotonic capture diagnostics roundtrip independently of frame-time duration");
    auto invalidIndex=session;invalidIndex.frames.front().frameIndex=std::numeric_limits<double>::infinity();
    check(BenchmarkProtocol::evaluate(invalidIndex).issues.contains("原始帧存在不可计算的数值或总时长溢出"),
        "protocol independently rejects nonfinite frame index");
    auto oversizedMetadata=QJsonDocument::fromJson(BenchmarkJsonExporter().serialize(session)).object();
    auto metadata=oversizedMetadata.value("session").toObject();
    metadata["gameName"]=QString(4097,QChar('x'));oversizedMetadata["session"]=metadata;
    check(!BenchmarkJsonLoader().parse(QJsonDocument(oversizedMetadata).toJson(),sentinel)
        &&sentinel.gameName=="sentinel","oversized metadata rejected with output intact");
    for(bool json:{false,true}) {
        const auto path=temp.filePath(json?"atomic.json":"atomic.csv");
        QFile original(path);original.open(QIODevice::WriteOnly);original.write("OLD CONTENT");original.close();
#ifdef Q_OS_WIN
        // 不允许删除/替换的只读句柄，让 commit 确定失败，而不是依赖磁盘故障。
        HANDLE held=CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()),GENERIC_READ,FILE_SHARE_READ,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        check(held!=INVALID_HANDLE_VALUE,"hold existing export against replacement");
        const bool saved=json?BenchmarkJsonExporter().exportSession(session,path):BenchmarkCsvExporter().exportSession(session,path);
        if(held!=INVALID_HANDLE_VALUE)CloseHandle(held);
        original.open(QIODevice::ReadOnly);check(!saved&&original.readAll()=="OLD CONTENT","failed atomic commit preserves old export");original.close();
#endif
        check(json?BenchmarkJsonExporter().exportSession(session,path):BenchmarkCsvExporter().exportSession(session,path),"atomic export succeeds after lock released");
    }
    BenchmarkRecorder capacity;
    capacity.startRecording();
    for(std::size_t i=0;i<FrameValidation::MaximumFrames+1;++i)capacity.addFrame({static_cast<double>(i),10});
    check(capacity.atCapacity()&&capacity.frameCount()==FrameValidation::MaximumFrames,"recorder capacity cannot grow without limit");
    capacity.stopRecording();
    auto frozen=capacity.takeFrames();frozen.resize(120000);
    BenchmarkFinalizer finalizer;bool completed=false,ownerThread=false,returned=false,afterReturn=false;int ticks=0;
    // Release 的同值帧分析可能不足一个定时周期，不能要求它故意计算到两次脉冲。
    // 空闲事件检查界面循环可工作，另独立检查回调不在 finish() 内同步执行。
    QTimer pulse;pulse.setInterval(0);QObject::connect(&pulse,&QTimer::timeout,&app,[&]{++ticks;});pulse.start();
    finalizer.finish(&app,session,std::move(frozen),[&](std::shared_ptr<BenchmarkFinalizer::Result> result){
        completed=result->error.isEmpty()&&result->session.frames.size()==120000;
        ownerThread=QThread::currentThread()==app.thread();
        afterReturn=returned;
    });
    returned=true;
    QElapsedTimer wait;wait.start();
    while(!completed&&wait.elapsed()<10000){QCoreApplication::processEvents();QThread::msleep(1);}
    check(completed&&ownerThread&&afterReturn&&ticks>0,"full finalization preserves GUI heartbeat and asynchronous owner-thread delivery");
    return failures?1:0;
}
