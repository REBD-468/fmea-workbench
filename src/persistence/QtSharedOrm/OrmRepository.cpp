#include "OrmRepository.h"
#include "AutoOrm.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariantMap>
#include <QSqlRecord>
#include <QDebug>
#include "CLog/clog.h"

#define ORM_LOG_INFO(msg)  Tools::CLog::getInstance().printOut((msg), "info")
#define ORM_LOG_WARN(msg)  Tools::CLog::getInstance().printOut((msg), "warn")
#define ORM_LOG_ERROR(msg) Tools::CLog::getInstance().printOut((msg), "error")

OrmRepository::OrmRepository(const QSqlDatabase& db, QObject* parent)
    : QObject(parent), m_db(db) {}

bool OrmRepository::save(const QObject* obj, const QString& tableName, const QString& primaryKey)
{
    AutoOrm orm(m_db);
    if (!orm.ensureTable(obj, tableName, primaryKey))
        return false;
    return orm.upsert(obj, tableName, primaryKey);
}

QVariantMap OrmRepository::findById(const QString& tableName, const QString& primaryKey, const QVariant& id) const
{
    QVariantMap out;
    if (!m_db.isValid() || !m_db.isOpen())
        return out;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT * FROM %1 WHERE %2 = ?").arg(tableName, primaryKey));
    q.addBindValue(id);

    if (!q.exec())
        return out;
    if (!q.next())
        return out;

    const QSqlRecord rec = q.record();
    for (int i = 0; i < rec.count(); ++i) {
        out.insert(rec.fieldName(i), q.value(i));
    }
    return out;
}

bool OrmRepository::removeById(const QString& tableName, const QString& primaryKey, const QVariant& id)
{
    if (!m_db.isValid() || !m_db.isOpen())
        return false;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE %2 = ?").arg(tableName, primaryKey));
    q.addBindValue(id);
    return q.exec();
}

QList<QVariantMap> OrmRepository::list(const QString& tableName, const QString& where, const QString& orderBy) const
{
    QList<QVariantMap> rows;
    if (!m_db.isValid()) 
    {
        ORM_LOG_ERROR(QObject::tr("OrmRepository::list: QSqlDatabase 无效; table=%1").arg(tableName));
        return rows;
    }
    if (!m_db.isOpen()) {
        ORM_LOG_ERROR(QObject::tr("OrmRepository::list: 数据库连接未打开; table=%1, connection=%2, lastError=%3")
                          .arg(tableName, m_db.connectionName(), m_db.lastError().text()));
        return rows;
    }

    QString sql = QStringLiteral("SELECT * FROM %1").arg(tableName);
    if (!where.isEmpty())
        sql += QStringLiteral(" WHERE ") + where;
    if (!orderBy.isEmpty())
        sql += QStringLiteral(" ORDER BY ") + orderBy;

    QSqlQuery q(m_db);
    if (!q.exec(sql)) {
        const QSqlError err = q.lastError();
        ORM_LOG_ERROR(QObject::tr("OrmRepository::list: 查询执行失败; table=%1, sql=%2, errorType=%3, errorText=%4, driverText=%5, databaseText=%6")
                          .arg(tableName,
                               sql,
                               QString::number(static_cast<int>(err.type())),
                               err.text(),
                               err.driverText(),
                               err.databaseText()));
        return rows;
    }

    while (q.next()) {
        QVariantMap m;
        const QSqlRecord rec = q.record();
        for (int i = 0; i < rec.count(); ++i)
            m.insert(rec.fieldName(i), q.value(i));
        rows.push_back(m);
    }
    return rows;
}
