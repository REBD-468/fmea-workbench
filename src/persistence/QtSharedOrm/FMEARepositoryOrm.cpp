#include "FMEARepositoryOrm.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariantMap>
#include <vector>

#include "AutoOrm.h"
#include "OrmRepository.h"
#include "CLog/clog.h"

#define ORM_LOG_ERROR(msg) Tools::CLog::getInstance().printOut((msg), "error")

using namespace OrmFMEA;

namespace {

bool tableHasColumn(QSqlDatabase& db, const QString& table, const QString& column)
{
    QSqlQuery info(db);
    if (!info.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
        return false;
    while (info.next()) {
        if (info.value(1).toString().compare(column, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

/** 将 QObject 元属性列补齐到已有表（OrmManager 旧版 DDL 与 FailureEventEntity 不一致时） */
bool syncTableColumnsFromMeta(QSqlDatabase& db, const QObject* proto, const QString& table)
{
    if (!proto || table.isEmpty())
        return false;
    const QMetaObject* meta = proto->metaObject();
    bool ok = true;
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty p = meta->property(i);
        const QString col = QString::fromLatin1(p.name());
        if (col.isEmpty() || tableHasColumn(db, table, col))
            continue;
        const QString typeDecl = AutoOrm::sqlTypeForProperty(p);
        if (typeDecl.isEmpty())
            continue;
        QSqlQuery alter(db);
        const QString sql = QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(table, col, typeDecl);
        if (!alter.exec(sql)) {
            ORM_LOG_ERROR(QObject::tr("FMEA 表 %1 补列 %2 失败: %3").arg(table, col, alter.lastError().text()));
            ok = false;
        }
    }
    return ok;
}

} // namespace

FMEARepositoryOrm::FMEARepositoryOrm(QObject* parent)
    : QObject(parent)
{
    ensureTables();
}

bool FMEARepositoryOrm::ensureTables() const
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;

    QSqlDatabase db = ormMgr.database();
    AutoOrm autoOrm(db);

    FailureEventEntity evDummy;
    FailureEffectEntity effDummy;
    ControlEntity ctrlDummy;

    bool ok = true;
    ok = ok && autoOrm.ensureTable(&evDummy,   QStringLiteral("fmea_failure_event"),  QStringLiteral("id"));
    ok = ok && autoOrm.ensureTable(&effDummy,  QStringLiteral("fmea_failure_effect"), QStringLiteral("id"));
    ok = ok && autoOrm.ensureTable(&ctrlDummy, QStringLiteral("fmea_control"),        QStringLiteral("id"));
    ok = ok && syncTableColumnsFromMeta(db, &evDummy, QStringLiteral("fmea_failure_event"));
    ok = ok && syncTableColumnsFromMeta(db, &effDummy, QStringLiteral("fmea_failure_effect"));
    ok = ok && syncTableColumnsFromMeta(db, &ctrlDummy, QStringLiteral("fmea_control"));
    return ok;
}

bool FMEARepositoryOrm::saveEventRecursive(const FailureEvent& ev,
                                           const std::string& parentId,
                                           QSqlDatabase& db) const
{
    AutoOrm autoOrm(db);

    // 1) 保存事件本身
    std::unique_ptr<FailureEventEntity> evEntity(
        FailureEventEntity::fromDomain(ev, parentId));
    if (!autoOrm.upsert(evEntity.get(), QStringLiteral("fmea_failure_event"), QStringLiteral("id"))) {
        ORM_LOG_ERROR(QObject::tr("保存 fmea_failure_event 失败 id=%1: 见上条 SQL 错误")
                          .arg(QString::fromUtf8(ev.id)));
        return false;
    }

    // 2) 保存 effects（先删除旧的，再插入新的，避免残留）
    {
        QSqlQuery delEff(db);
        delEff.prepare(QStringLiteral("DELETE FROM fmea_failure_effect WHERE eventId = ?"));
        delEff.addBindValue(QString::fromUtf8(ev.id));
        if (!delEff.exec())
            return false;
    }
    for (const auto& effPtr : ev.effects)
    {
        if (!effPtr)
            continue;
        std::unique_ptr<FailureEffectEntity> effEntity(
            FailureEffectEntity::fromDomain(*effPtr, ev.id));
        if (!autoOrm.upsert(effEntity.get(), QStringLiteral("fmea_failure_effect"), QStringLiteral("id")))
            return false;
    }

    // 3) 保存 controls（同样先删除旧的）
    {
        QSqlQuery delCtrl(db);
        delCtrl.prepare(QStringLiteral("DELETE FROM fmea_control WHERE eventId = ?"));
        delCtrl.addBindValue(QString::fromUtf8(ev.id));
        if (!delCtrl.exec())
            return false;
    }
    for (auto* c : ev.controls)
    {
        if (!c)
            continue;
        std::unique_ptr<ControlEntity> ctrlEntity(
            ControlEntity::fromDomain(*c, ev.id));
        if (!autoOrm.upsert(ctrlEntity.get(), QStringLiteral("fmea_control"), QStringLiteral("id")))
            return false;
    }

    // 4) 递归保存子事件
    for (auto* child : ev.childEvents)
    {
        if (!child)
            continue;
        if (!saveEventRecursive(*child, ev.id, db))
            return false;
    }

    return true;
}

bool FMEARepositoryOrm::saveFailureEventForest(const std::vector<const FailureEvent*>& roots,
                                               const std::string& rootParentId)
{
    if (!ensureTables())
        return false;

    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;

    QSqlDatabase db = ormMgr.database();

    if (!ormMgr.beginTransaction())
        return false;

    bool ok = true;
    // saveFailureEventForest 表示“当前 FMEA 森林快照”。先清空旧聚合，避免 JSON 导入/删除后旧 FM 残留，
    // 也便于打开项目时确认项目库中的 fmea_failure_event 与当前内存树一致。
    {
        QSqlQuery delCtrl(db);
        ok = delCtrl.exec(QStringLiteral("DELETE FROM fmea_control"));
    }
    if (ok) {
        QSqlQuery delEff(db);
        ok = delEff.exec(QStringLiteral("DELETE FROM fmea_failure_effect"));
    }
    if (ok) {
        QSqlQuery delEvent(db);
        ok = delEvent.exec(QStringLiteral("DELETE FROM fmea_failure_event"));
    }

    for (const FailureEvent* root : roots) {
        if (!ok)
            break;
        if (!root)
            continue;
        ok = saveEventRecursive(*root, rootParentId, db);
        if (!ok)
            break;
    }

    if (ok)
        ok = ormMgr.commit();
    else
        ormMgr.rollback();

    return ok;
}

bool FMEARepositoryOrm::saveFailureEventTree(const FailureEvent& root,
                                             const std::string& rootParentId)
{
    std::vector<const FailureEvent*> one;
    one.push_back(&root);
    return saveFailureEventForest(one, rootParentId);
}

std::optional<FailureEvent> FMEARepositoryOrm::findEventById(const QString& id) const
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return std::nullopt;

    if (!ensureTables())
        return std::nullopt;

    QVariantMap row = ormMgr.findById(QStringLiteral("fmea_failure_event"),
                                      QStringLiteral("id"),
                                      id);
    if (row.isEmpty())
        return std::nullopt;

    FailureEventEntity entity;
    const QMetaObject* mo = entity.metaObject();
    for (auto it = row.constBegin(); it != row.constEnd(); ++it)
    {
        int idx = mo->indexOfProperty(it.key().toUtf8().constData());
        if (idx >= 0)
            entity.setProperty(it.key().toUtf8().constData(), it.value());
    }

    return entity.toDomain();
}

QList<FailureEvent> FMEARepositoryOrm::listEventsByParentId(const QString& parentId) const
{
    QList<FailureEvent> result;

    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return result;

    if (!ensureTables())
        return result;

    QString where;
    if (parentId.isEmpty()) {
        where = QStringLiteral("parentId = '' OR parentId IS NULL");
    } else {
        QString safe = parentId;
        safe.replace(QLatin1Char('\''), QLatin1String("''"));
        where = QStringLiteral("parentId = '%1'").arg(safe);
    }

    QList<QVariantMap> rows = ormMgr.list(QStringLiteral("fmea_failure_event"), where, QStringLiteral("id"));

    for (const QVariantMap& row : rows)
    {
        FailureEventEntity entity;
        const QMetaObject* mo = entity.metaObject();
        for (auto it = row.constBegin(); it != row.constEnd(); ++it)
        {
            int idx = mo->indexOfProperty(it.key().toUtf8().constData());
            if (idx >= 0)
                entity.setProperty(it.key().toUtf8().constData(), it.value());
        }
        result.append(entity.toDomain());
    }

    return result;
}

QList<FailureEffect> FMEARepositoryOrm::listEffectsByEventId(const QString& eventId) const
{
    QList<FailureEffect> result;

    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return result;

    if (!ensureTables())
        return result;

    QString ei = eventId;
    QString where = QStringLiteral("eventId = '%1'").arg(ei.replace('\'', "''"));
    QList<QVariantMap> rows = ormMgr.list(QStringLiteral("fmea_failure_effect"), where);

    for (const QVariantMap& row : rows)
    {
        FailureEffectEntity entity;
        const QMetaObject* mo = entity.metaObject();
        for (auto it = row.constBegin(); it != row.constEnd(); ++it)
        {
            int idx = mo->indexOfProperty(it.key().toUtf8().constData());
            if (idx >= 0)
                entity.setProperty(it.key().toUtf8().constData(), it.value());
        }
        result.append(entity.toDomain());
    }

    return result;
}

QList<Control> FMEARepositoryOrm::listControlsByEventId(const QString& eventId) const
{
    QList<Control> result;

    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return result;

    if (!ensureTables())
        return result;
    QString ei = eventId;
    QString where = QStringLiteral("eventId = '%1'").arg(ei.replace('\'', "''"));
    QList<QVariantMap> rows = ormMgr.list(QStringLiteral("fmea_control"), where);
    // 原代码：eventId.replace('\'', "''") 不能用于 const QString&，需要创建副本
    //const QString safeEventId = eventId;
    //where = QStringLiteral("eventId = '%1'").arg(QString(safeEventId).replace('\'', "''"));   
    //const QString where = QStringLiteral("eventId = '%1'").arg(QString(eventId).replace('\'', "''"));
    for (const QVariantMap& row : rows)
    {
        ControlEntity entity;
        const QMetaObject* mo = entity.metaObject();
        for (auto it = row.constBegin(); it != row.constEnd(); ++it)
        {
            int idx = mo->indexOfProperty(it.key().toUtf8().constData());
            if (idx >= 0)
                entity.setProperty(it.key().toUtf8().constData(), it.value());
        }
        result.append(entity.toDomain());
    }

    return result;
}

bool FMEARepositoryOrm::removeEventAggregateById(const QString& id)
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;

    if (!ensureTables())
        return false;

    QSqlDatabase db = ormMgr.database();

    if (!ormMgr.beginTransaction())
        return false;

    bool ok = true;

    // 删除 effects / controls
    {
        QSqlQuery q1(db);
        q1.prepare(QStringLiteral("DELETE FROM fmea_failure_effect WHERE eventId = ?"));
        q1.addBindValue(id);
        if (!q1.exec())
            ok = false;
    }
    {
        QSqlQuery q2(db);
        q2.prepare(QStringLiteral("DELETE FROM fmea_control WHERE eventId = ?"));
        q2.addBindValue(id);
        if (!q2.exec())
            ok = false;
    }

    // 删除事件本身
    ok = ok && ormMgr.removeById(QStringLiteral("fmea_failure_event"),
                                 QStringLiteral("id"),
                                 id);

    if (ok)
        ok = ormMgr.commit();
    else
        ormMgr.rollback();

    return ok;
}

