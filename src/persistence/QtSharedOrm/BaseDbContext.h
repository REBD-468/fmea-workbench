#pragma once

#include "QtSharedOrmGlobal.h"
#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <memory>

#include "OrmRepository.h"

// BaseDbContext：封装与业务无关的基础数据库上下文
// 提供通用的打开/关闭数据库与 OrmRepository 访问接口
class QTSHAREDORM_EXPORT BaseDbContext : public QObject
{
    Q_OBJECT
public:
    explicit BaseDbContext(QObject* parent = nullptr);

    // 打开或复用一个 SQLite 连接，默认连接名为 "base_db"
    bool openSQLite(const QString& filePath,
        const QString& connectionName = QStringLiteral("base_db"));

    bool isOpen() const;

    void close();

    // 暴露通用的增/查/删接口，内部委托给 OrmRepository
    bool save(const QObject* obj,
        const QString& tableName,
        const QString& primaryKey);

    QVariantMap findById(const QString& tableName,
        const QString& primaryKey,
        const QVariant& id) const;

    bool removeById(const QString& tableName,
        const QString& primaryKey,
        const QVariant& id);

    QList<QVariantMap> list(const QString& tableName,
        const QString& where = QString(),
        const QString& orderBy = QString()) const;

    QSqlDatabase database() const { return m_db; }

private:
    QSqlDatabase m_db;
    std::unique_ptr<OrmRepository> m_repo;
    bool m_ownsConnection = false;
};