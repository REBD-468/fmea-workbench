#include "CCGRepository.h"
#include "QtSharedOrm/OrmManager.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>

static const char* kTableGroup = "ccg_group";
static const char* kTableMember = "ccg_group_member";

CCGRepository::CCGRepository(QObject* parent)
    : QObject(parent)
{}

bool CCGRepository::ensureTables() const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen())
        return false;

    QSqlDatabase db = orm.database();
    QSqlQuery q(db);

    const QString ddlGroup =
        QStringLiteral("CREATE TABLE IF NOT EXISTS %1("
                       "id TEXT PRIMARY KEY, name TEXT, cause_type TEXT, description TEXT, "
                       "beta REAL, color TEXT, max_severity INTEGER DEFAULT 0, warning_level TEXT DEFAULT '')").arg(QLatin1String(kTableGroup));
    if (!q.exec(ddlGroup)) {
        return false;
    }
    q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN max_severity INTEGER DEFAULT 0").arg(QLatin1String(kTableGroup)));
    q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN warning_level TEXT DEFAULT ''").arg(QLatin1String(kTableGroup)));

    const QString ddlMember =
        QStringLiteral("CREATE TABLE IF NOT EXISTS %1("
                       "group_id TEXT NOT NULL, cause_id TEXT NOT NULL, "
                       "PRIMARY KEY(group_id, cause_id))").arg(QLatin1String(kTableMember));
    if (!q.exec(ddlMember)) {
        return false;
    }

    return true;
}

QList<CCGGroup> CCGRepository::loadAll() const
{
    QList<CCGGroup> result;
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return result;

    QSqlDatabase db = orm.database();
    QSqlQuery qGroup(db);
    qGroup.setForwardOnly(true);
    if (!qGroup.exec(QStringLiteral("SELECT id, name, cause_type, description, beta, color, max_severity, warning_level FROM %1 ORDER BY id")
                         .arg(QLatin1String(kTableGroup)))) {
        return result;
    }

    while (qGroup.next()) {
        CCGGroup g;
        g.id            = qGroup.value(0).toString();
        g.name          = qGroup.value(1).toString();
        g.causeType     = qGroup.value(2).toString();
        g.description   = qGroup.value(3).toString();
        g.beta          = qGroup.value(4).toDouble();
        g.color         = qGroup.value(5).toString();
        g.maxSeverity   = qGroup.value(6).toInt();
        g.warningLevel  = qGroup.value(7).toString();

        QSqlQuery qMem(db);
        qMem.setForwardOnly(true);
        qMem.prepare(QStringLiteral("SELECT cause_id FROM %1 WHERE group_id = ? ORDER BY cause_id")
                         .arg(QLatin1String(kTableMember)));
        qMem.addBindValue(g.id);
        if (qMem.exec()) {
            while (qMem.next())
                g.causeIds.append(qMem.value(0).toString());
        }
        result.append(g);
    }
    return result;
}

bool CCGRepository::saveGroup(const CCGGroup& group) const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return false;

    QSqlDatabase db = orm.database();
    QSqlQuery q(db);

    q.prepare(QStringLiteral("INSERT OR REPLACE INTO %1(id, name, cause_type, description, beta, color, max_severity, warning_level) "
                            "VALUES(?, ?, ?, ?, ?, ?, ?, ?)").arg(QLatin1String(kTableGroup)));
    q.addBindValue(group.id);
    q.addBindValue(group.name);
    q.addBindValue(group.causeType);
    q.addBindValue(group.description);
    q.addBindValue(group.beta);
    q.addBindValue(group.color);
    q.addBindValue(group.maxSeverity);
    q.addBindValue(group.warningLevel);
    if (!q.exec())
        return false;

    q.prepare(QStringLiteral("DELETE FROM %1 WHERE group_id = ?").arg(QLatin1String(kTableMember)));
    q.addBindValue(group.id);
    if (!q.exec())
        return false;

    for (const QString& cid : group.causeIds) {
        q.prepare(QStringLiteral("INSERT INTO %1(group_id, cause_id) VALUES(?, ?)")
                      .arg(QLatin1String(kTableMember)));
        q.addBindValue(group.id);
        q.addBindValue(cid);
        if (!q.exec())
            return false;
    }
    return true;
}

bool CCGRepository::saveAll(const QList<CCGGroup>& groups) const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return false;

    QSqlDatabase db = orm.database();
    QSqlQuery q(db);

    if (!q.exec(QStringLiteral("DELETE FROM %1").arg(QLatin1String(kTableMember))))
        return false;
    if (!q.exec(QStringLiteral("DELETE FROM %1").arg(QLatin1String(kTableGroup))))
        return false;

    for (const CCGGroup& group : groups) {
        if (!saveGroup(group))
            return false;
    }
    return true;
}

bool CCGRepository::addMember(const QString& groupId, const QString& causeId) const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return false;

    QSqlQuery q(orm.database());
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO %1(group_id, cause_id) VALUES(?, ?)")
                  .arg(QLatin1String(kTableMember)));
    q.addBindValue(groupId);
    q.addBindValue(causeId);
    return q.exec();
}

bool CCGRepository::removeMember(const QString& groupId, const QString& causeId) const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen())
        return false;

    QSqlQuery q(orm.database());
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE group_id = ? AND cause_id = ?")
                  .arg(QLatin1String(kTableMember)));
    q.addBindValue(groupId);
    q.addBindValue(causeId);
    return q.exec();
}

bool CCGRepository::deleteGroup(const QString& groupId) const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen())
        return false;

    QSqlDatabase db = orm.database();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE group_id = ?").arg(QLatin1String(kTableMember)));
    q.addBindValue(groupId);
    if (!q.exec())
        return false;
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE id = ?").arg(QLatin1String(kTableGroup)));
    q.addBindValue(groupId);
    return q.exec();
}

int CCGRepository::memberCount(const QString& groupId) const
{
    auto& orm = OrmManager::instance();
    if (!orm.isOpen())
        return 0;

    QSqlQuery q(orm.database());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE group_id = ?")
                  .arg(QLatin1String(kTableMember)));
    q.addBindValue(groupId);
    if (!q.exec() || !q.next())
        return 0;
    return q.value(0).toInt();
}

QStringList CCGRepository::memberIdsForGroup(const QString& groupId) const
{
    QStringList out;
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return out;

    QSqlQuery q(orm.database());
    q.prepare(QStringLiteral("SELECT cause_id FROM %1 WHERE group_id = ? ORDER BY cause_id")
                  .arg(QLatin1String(kTableMember)));
    q.addBindValue(groupId);
    if (!q.exec())
        return out;
    while (q.next())
        out.append(q.value(0).toString());
    return out;
}

QStringList CCGRepository::groupIdsForCause(const QString& causeId) const
{
    QStringList out;
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return out;

    QSqlQuery q(orm.database());
    q.prepare(QStringLiteral("SELECT group_id FROM %1 WHERE cause_id = ?")
                  .arg(QLatin1String(kTableMember)));
    q.addBindValue(causeId);
    if (!q.exec())
        return out;
    while (q.next())
        out.append(q.value(0).toString());
    return out;
}

bool CCGRepository::findGroupById(const QString& groupId, CCGGroup* out) const
{
    if (!out || groupId.isEmpty())
        return false;
    auto& orm = OrmManager::instance();
    if (!orm.isOpen() || !ensureTables())
        return false;

    QSqlQuery q(orm.database());
    q.prepare(QStringLiteral(
        "SELECT id, name, cause_type, description, beta, color, max_severity, warning_level "
        "FROM %1 WHERE id = ?").arg(QLatin1String(kTableGroup)));
    q.addBindValue(groupId);
    if (!q.exec() || !q.next())
        return false;

    out->id = q.value(0).toString();
    out->name = q.value(1).toString();
    out->causeType = q.value(2).toString();
    out->description = q.value(3).toString();
    out->beta = q.value(4).toDouble();
    out->color = q.value(5).toString();
    out->maxSeverity = q.value(6).toInt();
    out->warningLevel = q.value(7).toString();
    out->causeIds.clear();
    return true;
}
