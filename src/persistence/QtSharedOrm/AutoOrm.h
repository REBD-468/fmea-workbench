#pragma once
#include "QtSharedOrmGlobal.h"
#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QDateTime>
#include <QString>

class QTSHAREDORM_EXPORT AutoOrm
{
public:
    explicit AutoOrm(const QSqlDatabase& db);

    bool ensureTable(const QObject* obj, const QString& tableName, const QString& primaryKeyName);
    /**
     * 对已存在表按 Q_PROPERTY 补齐缺失列（CREATE TABLE IF NOT EXISTS 不会改旧表结构）。
     * 典型：MecGraphNode / UqGraphNode 缺 internal_extended_json。
     */
    bool ensureMissingColumns(const QObject* obj, const QString& tableName);
    bool upsert(const QObject* obj, const QString& tableName, const QString& primaryKeyName);

    /** 与 ensureTable/upsert 一致的 SQL 列类型声明（供迁移补列） */
    static QString sqlTypeForProperty(const QMetaProperty& p);

private:
    QSqlDatabase m_db;

    static QVariant bindSqlVariant(const QString& colName, const QVariant& v);
    static bool isSupportedVariant(const QVariant& v);
    static QVariant toSqlVariant(const QVariant& v);
    static QString buildSetClause(const QStringList& cols);
};
