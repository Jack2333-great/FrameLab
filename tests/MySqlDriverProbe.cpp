#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlDriver>
#include <iostream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    // 只验证插件及依赖 DLL 能实际加载；不连接、不修改用户数据库。
    {
        auto database = QSqlDatabase::addDatabase("QMYSQL", "driver-probe");
        if (!database.isValid() || !database.driver()) {
            std::cerr << "FAIL QMYSQL runtime loading\n"; return 1;
        }
        std::cout << "PASS QMYSQL runtime loading (no server connection attempted)\n";
    }
    QSqlDatabase::removeDatabase("driver-probe");
    return 0;
}
