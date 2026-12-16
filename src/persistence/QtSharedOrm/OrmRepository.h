#pragma once
#include "QtSharedOrmGlobal.h"
#include <QObject>
#include <QSqlDatabase>
#include <QList>

// A thin repository offering CRUD for QObject models via AutoOrm
class QTSHAREDORM_EXPORT OrmRepository : public QObject
{
    Q_OBJECT
public:
    explicit OrmRepository(const QSqlDatabase& db, QObject* parent = nullptr);

    // create or update
    bool save(const QObject* obj, const QString& tableName, const QString& primaryKey);

    // read by primary key
    QVariantMap findById(const QString& tableName, const QString& primaryKey, const QVariant& id) const;

    // delete by primary key
    bool removeById(const QString& tableName, const QString& primaryKey, const QVariant& id);

    // list all (optionally with where/order)
    QList<QVariantMap> list(const QString& tableName, const QString& where = QString(), const QString& orderBy = QString()) const;

private:
    QSqlDatabase m_db;
};
