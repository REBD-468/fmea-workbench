#pragma once
#include "QtSharedOrmGlobal.h"
#include <QObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QVariant>
#include <QList>
#include <QVariantMap>
#include <QPair>

#include "CLog/clog.h"
#define ORM_LOG_INFO(msg)  Tools::CLog::getInstance().printOut((msg), "info")
#define ORM_LOG_WARN(msg)  Tools::CLog::getInstance().printOut((msg), "warn")
#define ORM_LOG_ERROR(msg) Tools::CLog::getInstance().printOut((msg), "error")

class OrmRepository;
class ReliabilityModule;

// OrmManager：轻量级数据库管理器
// 目标：统一管理 SQLite 连接、事务、错误，并提供简单的 CRUD/列表与原始 SQL 执行入口。
// 特性：
// - 单例访问（instance）
// - 自动维护连接名与文件路径，避免重复打开与误用
// - 统一事务管理（beginTransaction/commit/rollback）
// - 提供通用的保存、查询、删除、列表接口（基于 OrmRepository）
// - 支持执行原始非查询 SQL（executeNonQuery）
// - 在打开 SQLite 成功后可创建内置表（如 project_memo）
class QTSHAREDORM_EXPORT OrmManager : public QObject
{
    Q_OBJECT
public:
    // 获取全局唯一实例
    /**
     * Prompt:
     * 业务需求：
     * 1. 统一管理项目 SQLite 连接、连接名和数据库文件路径。
     * 2. 提供通用 save/find/list/remove 与原始 SQL 执行入口。
     * 3. 统一事务边界，避免仓储嵌套保存时重复 commit/rollback。
     * 4. 记录 lastError，供上层 UI 和日志定位数据库问题。
     *
     * 【离线维护指南】：如果连接名、事务嵌套或项目库模板规则变化，优先修改 openSQLite、beginTransaction、commit、rollback 和 ensureEmptyProjectTemplateFile。
     */
    static OrmManager& instance();

    // 使用外部创建的数据库连接替换内部连接（慎用）。
    // 通常优先调用 openSQLite 打开并管理连接。
    void setDatabase(const QSqlDatabase& db);

    // 打开一个 SQLite 数据库文件（如不存在会自动创建）。
    // filePath：数据库文件路径
    // connName：Qt 连接名（默认 rel_db）
    // 返回 true 表示打开成功或已打开相同连接；false 表示失败
    bool openSQLite(const QString& filePath, const QString& connName = QStringLiteral("rel_db"));

    /**
     * 在 exe 旁等工作线程中预建「空项目」SQLite 模板：已存在且非空则跳过。
     * 使用独立连接名，可在非 GUI 线程调用；与单例 OrmManager 当前连接无关。
     */
    static bool ensureEmptyProjectTemplateFile(const QString& filePath);

    // 关闭当前连接并释放 Qt 连接资源。
    void close();

    // 当前是否处于打开状态
    bool isOpen() const;
    // 返回当前数据库连接（可能为无效连接）。
    QSqlDatabase database() const;

    // 返回最近一次错误（若无，则从连接中取当前错误）。
    QSqlError lastError() const;
    // 以字符串形式返回最近一次错误信息。
    QString lastErrorText() const;

    // 通用保存接口：将 QObject 映射为一行数据并写入指定表。
    // tableName：目标表名；primaryKey：主键字段名（默认 id）
    // 返回 true 表示保存成功；false 表示失败。
    bool save(const QObject* obj,
              const QString& tableName,
              const QString& primaryKey = QStringLiteral("id"));

    // 按主键查询一条记录并返回字段名/值映射。
    // tableName：表名；primaryKey：主键字段名；id：主键值
    // 查询失败或未找到时返回空映射。
    QVariantMap findById(const QString& tableName,
                         const QString& primaryKey,
                         const QVariant& id) const;

    // 按主键删除一条记录。
    // 返回 true 表示删除成功；false 表示失败。
    bool removeById(const QString& tableName,
                    const QString& primaryKey,
                    const QVariant& id);

    // 列表查询：可带 where 与 orderBy。
    // 返回若干记录，每条记录为字段名/值映射。
    QList<QVariantMap> list(const QString& tableName,
                            const QString& where = QString(),
                            const QString& orderBy = QString()) const;

    // 事务控制：开始事务 / 提交 / 回滚。
    // 若当前不在事务内调用 commit/rollback，会记录警告但返回 true。
    bool beginTransaction();
    bool commit();
    bool rollback();
    /** 是否已由本 OrmManager 开启事务（嵌套调用 saveGraphDocument* 时不应再 commit）。 */
    bool isInTransaction() const { return m_inTransaction; }

    // 执行原始非查询 SQL（如 CREATE/INSERT/UPDATE/DELETE）。
    // 返回受影响的行数，失败时返回 -1。
    int executeNonQuery(const QString& sql);

    // 示例聚合保存接口：保存 FaultMode 及相关聚合对象（按需扩展）。
   // bool saveFaultModeAggregate(QSqlDatabase db,const ReliabilityModule& module,
   //     const FaultMode& faultMode);

    bool deleteAllReliabilityModules();
    bool deleteAllGraphDocument();

   // bool insertReliabilityModule(const ReliabilityModuleEntity& entity);

    /** 更新 project_info.project_name（按 project_uuid）；无行时插入最小记录 */
    bool setProjectInfoName(const QString& projectUuid, const QString& name);
    /** 读取 project_info.project_name；无行或名为空则返回 false 且 nameOut 清空 */
    bool getProjectInfoName(const QString& projectUuid, QString& nameOut) const;

    // 读取/修改 project_info.showid_hierarchy_rule（用于保存 showId 层级规则）
    bool setProjectHierarchyRule(const QString& projectUuid, int rule);
    // 返回 pair(ok, value) —— 如果不存在返回 ok=false
    QPair<bool, int> getProjectHierarchyRule(const QString& projectUuid) const;
    // 当库已打开时，从 project_info 取第一条 project_uuid（单项目库用）
    QString getFirstProjectUuid() const;

private:
    explicit OrmManager(QObject* parent = nullptr);
    OrmManager(const OrmManager&) = delete;
    OrmManager& operator=(const OrmManager&) = delete;

    // 记录最近一次错误（可变，支持在 const 方法中更新）
    mutable QSqlError m_lastError;
    // 当前数据库连接
    QSqlDatabase m_db;
    // 当前数据库文件路径（绝对路径）
    QString m_dbFilePath;      
    // 当前 Qt 连接名
    QString m_connName;        
    // 是否处于事务中
    bool m_inTransaction = false;
};

