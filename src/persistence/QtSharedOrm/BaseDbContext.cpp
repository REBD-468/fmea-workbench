#include "BaseDbContext.h"

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>

BaseDbContext::BaseDbContext(QObject* parent)
    : QObject(parent)
{
}

bool BaseDbContext::openSQLite(const QString& filePath,
                               const QString& connectionName)
{
    const QString absPath = QFileInfo(filePath).absoluteFilePath();
    if (absPath.isEmpty())
        return false;

    if (m_db.isValid() && m_db.isOpen()
        && QFileInfo(m_db.databaseName()).absoluteFilePath() == absPath) {
        if (!m_repo)
            m_repo.reset(new OrmRepository(m_db, this));
        return true;
    }

    close();

    QString conn = connectionName;
    m_ownsConnection = true;
    if (QSqlDatabase::contains(conn)) {
        QSqlDatabase existing = QSqlDatabase::database(conn);
        const bool sameFile = existing.isValid()
            && QFileInfo(existing.databaseName()).absoluteFilePath() == absPath;
        if (sameFile && existing.isOpen()) {
            m_db = existing;
            m_ownsConnection = false;
            m_repo.reset(new OrmRepository(m_db, this));
            return true;
        }
        // 不与 OrmManager::rel_db 等活跃连接共用名称，避免 close() 时 removeDatabase 误伤全局连接
        conn = QStringLiteral("%1_ctx_%2")
                   .arg(connectionName)
                   .arg(reinterpret_cast<quintptr>(this), 0, 16);
    }

    if (QSqlDatabase::contains(conn)) {
        QSqlDatabase old = QSqlDatabase::database(conn);
        if (old.isOpen())
            old.close();
        QSqlDatabase::removeDatabase(conn);
    }

    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
    m_db.setDatabaseName(absPath);
    if (!m_db.open())
        return false;

    m_repo.reset(new OrmRepository(m_db, this));
    return true;
}

bool BaseDbContext::isOpen() const
{
    return m_db.isValid() && m_db.isOpen();
}

void BaseDbContext::close()
{
    if (!m_db.isValid())
        return;

    const QString connName = m_db.connectionName();
    const bool owns = m_ownsConnection;
    m_repo.reset();
    m_ownsConnection = false;

    if (owns) {
        if (m_db.isOpen())
            m_db.close();
        m_db = QSqlDatabase();
        if (!connName.isEmpty() && QSqlDatabase::contains(connName))
            QSqlDatabase::removeDatabase(connName);
    } else {
        m_db = QSqlDatabase();
    }
}

bool BaseDbContext::save(const QObject* obj,
                         const QString& tableName,
                         const QString& primaryKey)
{
    if (!m_repo)
        return false;
    return m_repo->save(obj, tableName, primaryKey);
}

QVariantMap BaseDbContext::findById(const QString& tableName,
                                    const QString& primaryKey,
                                    const QVariant& id) const
{
    if (!m_repo)
        return {};
    return m_repo->findById(tableName, primaryKey, id);
}

bool BaseDbContext::removeById(const QString& tableName,
                               const QString& primaryKey,
                               const QVariant& id)
{
    if (!m_repo)
        return false;
    return m_repo->removeById(tableName, primaryKey, id);
}

QList<QVariantMap> BaseDbContext::list(const QString& tableName,
                                       const QString& where,
                                       const QString& orderBy) const
{
    if (!m_repo)
        return {};
    return m_repo->list(tableName, where, orderBy);
}
