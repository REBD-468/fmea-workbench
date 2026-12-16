#include "ProjectMetaRepository.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QDebug>
#include "BaseDbContext.h"

ProjectMetaRepository::ProjectMetaRepository(BaseDbContext* context)
{
    m_db = (context ? context->database() : QSqlDatabase());
}

bool ProjectMetaRepository::isValid() const
{
    return m_db.isValid() && m_db.isOpen();
}

bool ProjectMetaRepository::insertProjectInfo(const QString& name,
    const QString& uuid,
    const QString& /*path*/,
    int hierarchyRule,
    int fmecaTemplate,
    bool multiMissionProfile,
    const QString& fmSourceScopesJson,
    int fmeaType) const
{
    if (!isValid())
        return false;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO project_info "
        "(project_name, project_uuid, showid_hierarchy_rule, fmeca_template, multi_mission_profile, fm_source_scopes, fmea_type) "
        "VALUES (?, ?, ?, ?, ?, ?, ?);"));
    q.addBindValue(name);
    q.addBindValue(uuid);
    q.addBindValue(hierarchyRule);
    q.addBindValue(fmecaTemplate);
    q.addBindValue(multiMissionProfile ? 1 : 0);
    q.addBindValue(fmSourceScopesJson);
    q.addBindValue(fmeaType);

    if (!q.exec()) {
        qWarning() << "[ProjectMetaRepository] insertProjectInfo failed:" << q.lastError().text();
        return false;
    }
    return true;
}

bool ProjectMetaRepository::loadSingleProjectInfo(QString& name,
    QString& uuid,
    int& hierarchyRule,
    int& fmecaTemplate,
    bool& multiMissionProfile,
    QString* fmSourceScopesJson,
    int* fmeaType) const
{
    if (!isValid())
        return false;

    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral(
        "SELECT project_name, project_uuid, showid_hierarchy_rule, fmeca_template, multi_mission_profile "
        ", fm_source_scopes, fmea_type FROM project_info LIMIT 1;"))) {
        qWarning() << "[ProjectMetaRepository] loadSingleProjectInfo failed:" << q.lastError().text();
        return false;
    }

    if (!q.next())
        return false;

    name = q.value(0).toString();
    uuid = q.value(1).toString();
    hierarchyRule = q.value(2).toInt();
    fmecaTemplate = q.value(3).toInt();
    multiMissionProfile = q.value(4).toInt() == 1;
    if (fmSourceScopesJson)
        *fmSourceScopesJson = q.value(5).toString();
    if (fmeaType)
        *fmeaType = q.value(6).toInt();
    return true;
}

bool ProjectMetaRepository::findFirstProjectUuid(QString& uuidOut) const
{
    uuidOut.clear();
    if (!isValid())
        return false;

    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT project_uuid FROM project_info LIMIT 1;"))) {
        qWarning() << "[ProjectMetaRepository] findFirstProjectUuid failed:" << q.lastError().text();
        return false;
    }
    if (!q.next())
        return false;

    uuidOut = q.value(0).toString();
    return !uuidOut.isEmpty();
}

bool ProjectMetaRepository::ensureProjectMemoSchema() const
{
    return true;
}

bool ProjectMetaRepository::upsertMemo(const QString& projectUuid,
    const QString& memoKey,
    const QString& memoValue,
    const QString& updatedAt) const
{
    if (!isValid())
        return false;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO project_memo "
        "(project_uuid, memo_key, memo_value, updated_at) "
        "VALUES (?, ?, ?, ?);"));
    q.addBindValue(projectUuid);
    q.addBindValue(memoKey);
    q.addBindValue(memoValue);
    q.addBindValue(updatedAt);

    if (!q.exec()) {
        qWarning() << "[ProjectMetaRepository] upsertMemo failed:" << q.lastError().text();
        return false;
    }
    return true;
}

QMap<QString, QString> ProjectMetaRepository::loadMemoMap(const QString& projectUuid) const
{
    QMap<QString, QString> memo;
    if (!isValid())
        return memo;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT memo_key, memo_value FROM project_memo WHERE project_uuid = ?;"));
    q.addBindValue(projectUuid);
    if (!q.exec()) {
        qWarning() << "[ProjectMetaRepository] loadMemoMap failed:" << q.lastError().text();
        return memo;
    }

    while (q.next()) {
        memo.insert(q.value(0).toString(), q.value(1).toString());
    }
    return memo;
}