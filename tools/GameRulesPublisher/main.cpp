#include "core/GameConfigurationRules.h"
#include <QCoreApplication>
#include <iostream>

// 仅维护人员使用，不随客户端提供玩家操作入口；复用正式完整白名单和原子替换。
int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    if(app.arguments().size()!=3){std::cerr<<"Usage: FrameLabPublishRules <new-catalog.json> <server-catalog.json>\n";return 2;}
    QString error;
    if(!GameConfigurationRules::importCatalog(app.arguments()[1],error,app.arguments()[2])) {
        std::cerr<<error.toUtf8().constData()<<'\n';return 1;
    }
    std::cout<<"Published validated rules revision "<<GameConfigurationRules::revision(app.arguments()[2])<<'\n';return 0;
}
