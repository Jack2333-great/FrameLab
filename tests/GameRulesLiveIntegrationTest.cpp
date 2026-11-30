#include "core/GameRulesUpdater.h"
#include "core/GameConfigurationRules.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>
#include <iostream>

// 由本机后端验收脚本启动，规则目标始终是临时目录，不污染玩家已有规则。
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);if(argc!=2)return 2;QTemporaryDir temp;
    const auto path=temp.filePath("game-rules/catalog.json");GameRulesUpdater updater(path);
    int checks=0;bool installed=false;
    QObject::connect(&updater,&GameRulesUpdater::checked,&app,[&](bool changed,const QString& note){++checks;installed=changed;std::cout<<note.toUtf8().constData()<<std::endl;});
    updater.startForService(QUrl(QString::fromLocal8Bit(argv[1])));
    QElapsedTimer clock;clock.start();
    while(checks==0 && clock.elapsed()<14000){app.processEvents();QThread::msleep(10);}
    if(checks!=1 || !installed || GameConfigurationRules::revision(path)<2)return 1;
    updater.checkNow();clock.restart();
    while(checks==1 && clock.elapsed()<10000){app.processEvents();QThread::msleep(10);}
    if(checks!=2 || installed)return 1;
    std::cout<<"PASS real HTTP service -> automatic client rules installation -> conditional no-change check\n";return 0;
}
