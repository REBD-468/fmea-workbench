#include "AutoOrm.h"
#include <QMetaObject>
#include <QMetaProperty>
#include <QDebug>
#include "CLog/clog.h"

#define ORM_LOG_INFO(msg)  Tools::CLog::getInstance().printOut((msg), "info")
#define ORM_LOG_WARN(msg)  Tools::CLog::getInstance().printOut((msg), "warn")
#define ORM_LOG_ERROR(msg) Tools::CLog::getInstance().printOut((msg), "error")

AutoOrm::AutoOrm(const QSqlDatabase& db) : m_db(db) {}

bool AutoOrm::ensureTable(const QObject* obj, const QString& tableName, const QString& primaryKeyName)
{
    if (!m_db.isValid() || !m_db.isOpen()) return false;
    const QMetaObject* meta = obj->metaObject();
    QStringList columns;
    QString pkDecl;
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        QMetaProperty p = meta->property(i);
        QString colName = QString::fromLatin1(p.name());
        QString typeDecl = sqlTypeForProperty(p);
        if (typeDecl.isEmpty()) continue;
        QString decl = colName + " " + typeDecl;
        if (colName == primaryKeyName) {
            pkDecl = QString("PRIMARY KEY(%1)").arg(colName);
        }
        columns << decl;
    }
    if (columns.isEmpty()) return false;
    if (!pkDecl.isEmpty()) columns << pkDecl;
    QString sql = QString("CREATE TABLE IF NOT EXISTS %1 (%2)")
        .arg(tableName)
        .arg(columns.join(", "));
    QSqlQuery q(m_db);
    if (!q.exec(sql))
    {
        ORM_LOG_ERROR(QObject::tr("'%1' error:%2").arg(sql).arg(q.lastError().text())); 
        return false;
    }
    // 旧库：表已存在时 CREATE IF NOT EXISTS 不会加新列，紧接补齐
    return ensureMissingColumns(obj, tableName);
}

bool AutoOrm::ensureMissingColumns(const QObject* obj, const QString& tableName)
{
    if (!obj || tableName.trimmed().isEmpty() || !m_db.isValid() || !m_db.isOpen())
        return false;

    QSqlQuery info(m_db);
    if (!info.exec(QStringLiteral("PRAGMA table_info(%1)").arg(tableName))) {
        ORM_LOG_WARN(QObject::tr("PRAGMA table_info(%1) 失败: %2")
                         .arg(tableName, info.lastError().text()));
        return false;
    }
    QStringList existing;
    while (info.next())
        existing.append(info.value(1).toString());

    const QMetaObject* meta = obj->metaObject();
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        QMetaProperty p = meta->property(i);
        const QString colName = QString::fromLatin1(p.name());
        if (existing.contains(colName))
            continue;
        const QString typeDecl = sqlTypeForProperty(p);
        if (typeDecl.isEmpty())
            continue;
        QSqlQuery alter(m_db);
        const QString sql = QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                                .arg(tableName, colName, typeDecl);
        if (!alter.exec(sql)) {
            ORM_LOG_WARN(QObject::tr("%1 失败: %2").arg(sql, alter.lastError().text()));
            return false;
        }
        ORM_LOG_INFO(QObject::tr("已补列: %1.%2 %3").arg(tableName, colName, typeDecl));
        existing.append(colName);
    }
    return true;
}

bool AutoOrm::upsert(const QObject* obj, const QString& tableName, const QString& primaryKeyName)
{
    if (!m_db.isValid() || !m_db.isOpen()) return false;
    const QMetaObject* meta = obj->metaObject();
    QVariant pkValue;
    QStringList colNames;
    QStringList placeholders;
    QList<QVariant> values;
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        QMetaProperty p = meta->property(i);
        QString colName = QString::fromLatin1(p.name());
        QVariant v = obj->property(p.name());
        if (!isSupportedVariant(v)) continue;
        if (colName == primaryKeyName) pkValue = v;
        colNames << colName;
        placeholders << "?";
        values << bindSqlVariant(colName, v);
    }
    if (colNames.isEmpty() || !pkValue.isValid()) return false;
    if (pkValue.toString().trimmed().isEmpty()) {
        ORM_LOG_ERROR(QObject::tr("upsert %1: 主键 %2 为空").arg(tableName, primaryKeyName));
        return false;
    }

    QString updateSql = QString("UPDATE %1 SET %2 WHERE %3 = ?")
        .arg(tableName)
        .arg(buildSetClause(colNames))
        .arg(primaryKeyName);
    {
        QSqlQuery uq(m_db);
        uq.prepare(updateSql);
        for (const QVariant& v : values) uq.addBindValue(v);
        uq.addBindValue(pkValue);
        if (uq.exec()) {
            if (uq.numRowsAffected() > 0)
                return true;
            // SQLite：行存在但各列值未变时 numRowsAffected 可能为 0，勿再 INSERT（会 UNIQUE 失败）
            QSqlQuery existsQ(m_db);
            existsQ.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE %2 = ? LIMIT 1")
                              .arg(tableName, primaryKeyName));
            existsQ.addBindValue(pkValue);
            if (existsQ.exec() && existsQ.next())
                return true;
        }
    }

    QString insertSql = QString("INSERT INTO %1 (%2) VALUES (%3)")
        .arg(tableName)
        .arg(colNames.join(", "))
        .arg(placeholders.join(", "));
    QSqlQuery iq(m_db);
    iq.prepare(insertSql);
    for (const QVariant& v : values) iq.addBindValue(v);
    if (!iq.exec()) {
        const QString errText = iq.lastError().text();
        if (errText.contains(QStringLiteral("UNIQUE"), Qt::CaseInsensitive)) {
            QSqlQuery uq2(m_db);
            uq2.prepare(updateSql);
            for (const QVariant& v : values)
                uq2.addBindValue(v);
            uq2.addBindValue(pkValue);
            if (uq2.exec())
                return true;
        }
        ORM_LOG_ERROR(QObject::tr("%1 error: %2").arg(insertSql).arg(errText));
        return false;
    }
    return true;
}

QString AutoOrm::sqlTypeForProperty(const QMetaProperty& p)
{
    int typeId = p.typeId();
    switch (typeId) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Bool:
        return "INTEGER";
    case QMetaType::Double:
    case QMetaType::Float:
        return "REAL";
    case QMetaType::QString:
    case QMetaType::QByteArray:
        return "TEXT";
    case QMetaType::QDateTime:
    case QMetaType::QDate:
    case QMetaType::QTime:
        return "TEXT";
    default:
        return QString();
    }
}

bool AutoOrm::isSupportedVariant(const QVariant& v)
{
    switch (v.typeId()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Bool:
    case QMetaType::Double:
    case QMetaType::Float:
    case QMetaType::QString:
    case QMetaType::QByteArray:
    case QMetaType::QDateTime:
    case QMetaType::QDate:
    case QMetaType::QTime:
        return true;
    default:
        return false;
    }
}

QVariant AutoOrm::toSqlVariant(const QVariant& v)
{
    switch (v.typeId()) {
    case QMetaType::QDateTime:
        return v.toDateTime().toString(Qt::ISODate);
    case QMetaType::QDate:
        return v.toDate().toString(Qt::ISODate);
    case QMetaType::QTime:
        return v.toTime().toString(Qt::ISODate);
    default:
        return v;
    }
}

QVariant AutoOrm::bindSqlVariant(const QString& colName, const QVariant& v)
{
    // 根 FM 无父节点：parentId 须为 SQL NULL，空串会触发 parentId→id 外键失败
    if (colName == QLatin1String("parentId") && v.metaType().id() == QMetaType::QString && v.toString().isEmpty())
        return QVariant();
    return toSqlVariant(v);
}

QString AutoOrm::buildSetClause(const QStringList& cols)
{
    QStringList parts;
    for (const QString& c : cols) parts << (c + " = ?");
    return parts.join(", ");
}
