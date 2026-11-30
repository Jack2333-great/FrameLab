#pragma once
#include "BenchmarkSession.h"
#include "BenchmarkHistoryPage.h"
#include <QSqlDatabase>
#include <QStringList>

/* 本机 SQLite 历史仓库。
 * 它是桌面版的主要持久化存储，不需要用户安装数据库服务；完整 Session
 * 仍沿用严格 JSON 表示，索引列只负责快速检索和一致性核对。
 */
class SqliteHistoryRepository
{
public:
    SqliteHistoryRepository();
    ~SqliteHistoryRepository();
    SqliteHistoryRepository(const SqliteHistoryRepository&)=delete;
    SqliteHistoryRepository& operator=(const SqliteHistoryRepository&)=delete;
    bool open(const QString& filePath,QString* error=nullptr,bool deferBackfill=false);
    // 每批最多处理指定数量，游标越过损坏记录但不改写原始数据。
    int backfillSummaries(QString& afterId,int maximum,QString* error=nullptr);
    void close();
    bool isOpen() const { return database.isOpen(); }
    QString filePath() const { return path; }
    bool save(const BenchmarkSession& session,QString* error=nullptr);
    std::vector<BenchmarkSession> previous(const BenchmarkSession& current,QStringList* warnings=nullptr) const;
    std::vector<BenchmarkSession> all(QStringList* warnings=nullptr) const;
    // 软删除保留 payload，迁移/再次保存同一指纹不会让它重新出现。
    bool setTrashed(const QString& id, bool trashed, QString* error=nullptr);
    bool isTrashed(const QString& id) const;
    std::vector<BenchmarkSession> trash(QStringList* warnings=nullptr) const;
    BenchmarkHistoryPage page(const BenchmarkHistoryQuery& query);
    QVariantMap runContext(const QString& id,QString* error=nullptr) const;
    bool updateNotes(const QString& id,const QString& group,const QString& notes,QString* error=nullptr);
    QVariantMap groupStatistics(const QString& game,const QString& group,QString* error=nullptr) const;
    bool load(const QString& id, BenchmarkSession& session, QString* error=nullptr) const;
    // 只读数据库字节；调用者必须在 CPU 线程严格解析并核对指纹后才能使用。
    QByteArray loadPayload(const QString& id,QString* error=nullptr) const;
    BenchmarkSummaryList summaries(const QString& gameKey, qint64 beforeMs=0,QString* error=nullptr) const;
    BenchmarkSummaryList byIds(const QStringList& ids,QString* error=nullptr) const;
    BenchmarkHistorySummary latest(const QString& gameKey,QString* error=nullptr) const;
    // 主页只取各游戏最新摘要和 SQL 计数，返回最多五条，不加载原始帧。
    BenchmarkSummaryList overview(int& nativeCount,int& gameCount,int& eligibleCount,QString* error=nullptr);
private:
    friend class MySqlHistoryWorker;
    // 仅后台服务可写入已经在计算线程严格验证的字节；普通入口始终自行验证。
    bool savePrepared(const BenchmarkSession& session,const QByteArray& payload,const QString& id,const QByteArray& metadata,QString* error,const QVariantMap& context={});
    QString connectionName;
    QString path;
    QSqlDatabase database;
    // 仅保留上一页的20条摘要；相邻翻页走索引游标，不缓存完整记录。
    BenchmarkHistoryQuery cursorQuery;
    BenchmarkHistoryPage cursorPage;
    qint64 cursorDataVersion=-1,cursorChanges=-1;
    // 位置缓存最多16页，仅存第一条记录的时间/ID，不保存额外帧或整页对象。
    struct PagePosition { int page; qint64 time; QString id; };
    std::vector<PagePosition> pagePositions;
    static constexpr std::size_t MaximumPagePositions=16;
    bool initializeSchema(QString* error);
    bool saveSummary(const QString& id,const BenchmarkSession& session,const QByteArray& payload,QString* error,const QByteArray& metadata={});
    std::vector<BenchmarkSession> read(bool trashed, QStringList* warnings,const QString& gameKey=QString(),qint64 beforeMs=0) const;
};
