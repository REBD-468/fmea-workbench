#include "ProjectStore.h"
#include "ExcelFmeaImporter.h"
#include "FmeaMilitaryRisk.h"

#include "QtSharedOrm/BaseDbContext.h"
#include "QtSharedOrm/FmeaTemplateRuleRepositoryOrm.h"
#include "QtSharedOrm/FmeaKpiSnapshotRepositoryOrm.h"
#include "QtSharedOrm/OrmManager.h"
#include "QtSharedOrm/ProjectMetaRepository.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QFile>
#include <QJsonArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

void ProjectStore::fail(const QString& text)
{
    m_error = text;
}

bool ProjectStore::create(const QString& path, const QString& name, bool military)
{
    close();
    m_scale = military ? FmeaSeverityScale::gjbZ1391() : FmeaSeverityScale::aiagVda();
    if (!OrmManager::instance().openSQLite(path)) {
        fail(OrmManager::instance().lastErrorText());
        return false;
    }

    m_uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_name = name;
    m_path = path;

    BaseDbContext ctx;
    if (!ctx.openSQLite(path, QStringLiteral("rel_db"))) {
        fail(QStringLiteral("无法打开项目库"));
        close();
        return false;
    }
    ProjectMetaRepository repo(&ctx);
    if (!repo.insertProjectInfo(name, m_uuid, path, 0, 0, false)) {
        fail(QStringLiteral("写入项目信息失败"));
        close();
        return false;
    }
    if (!writeScaleMemo()) {
        close();
        return false;
    }
    const QString root = insertModule(QString(), name, QStringLiteral("1"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (root.isEmpty()) {
        close();
        return false;
    }
    ensureAnalysisColumns();
    m_open = true;
    m_error.clear();
    return true;
}

bool ProjectStore::open(const QString& path)
{
    close();
    if (!OrmManager::instance().openSQLite(path)) {
        fail(OrmManager::instance().lastErrorText());
        return false;
    }
    BaseDbContext ctx;
    if (!ctx.openSQLite(path, QStringLiteral("rel_db"))) {
        fail(QStringLiteral("无法打开项目库"));
        OrmManager::instance().close();
        return false;
    }
    ProjectMetaRepository repo(&ctx);
    int hierarchy = 0;
    int fmeca = 0;
    bool multi = false;
    if (!repo.loadSingleProjectInfo(m_name, m_uuid, hierarchy, fmeca, multi)) {
        fail(QStringLiteral("项目库中没有 project_info"));
        OrmManager::instance().close();
        return false;
    }
    m_path = path;
    m_open = true;
    ensureAnalysisColumns();
    if (!loadScaleMemo())
        m_scale = FmeaSeverityScale::gjbZ1391();
    m_error.clear();
    return true;
}

void ProjectStore::close()
{
    if (OrmManager::instance().isOpen())
        OrmManager::instance().close();
    m_open = false;
    m_path.clear();
    m_uuid.clear();
    m_name.clear();
    m_scale = FmeaSeverityScale::gjbZ1391();
}

bool ProjectStore::writeScaleMemo()
{
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QStringLiteral("kind"), QString::fromStdString(m_scale.kindToken()));
    o.insert(QStringLiteral("min"), m_scale.minValue);
    o.insert(QStringLiteral("max"), m_scale.maxValue);
    o.insert(QStringLiteral("higherIsMoreSevere"), m_scale.higherIsMoreSevere);
    o.insert(QStringLiteral("highSeverityBound"), m_scale.highSeverityBound);
    o.insert(QStringLiteral("defaultCriticalThreshold"), m_scale.defaultCriticalThreshold);
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);

    BaseDbContext ctx;
    if (!ctx.openSQLite(m_path, QStringLiteral("rel_db"))) {
        fail(QStringLiteral("无法写入评分体系"));
        return false;
    }
    ProjectMetaRepository repo(&ctx);
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if (!repo.upsertMemo(m_uuid, QStringLiteral("fmea_severity_scale"), QString::fromUtf8(json), now)) {
        fail(QStringLiteral("写入评分体系失败"));
        return false;
    }
    const QString track = m_scale.kind == FmeaSeverityScale::Kind::AiagVda
        ? QStringLiteral("sod")
        : QStringLiteral("military");
    repo.upsertMemo(m_uuid, QStringLiteral("fmea_analysis_track"), track, now);
    return true;
}

bool ProjectStore::loadScaleMemo()
{
    BaseDbContext ctx;
    if (!ctx.openSQLite(m_path, QStringLiteral("rel_db")))
        return false;
    ProjectMetaRepository repo(&ctx);
    const QString raw = repo.loadMemoMap(m_uuid).value(QStringLiteral("fmea_severity_scale"));
    if (raw.trimmed().isEmpty())
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
    if (!doc.isObject())
        return false;
    const QString kind = doc.object().value(QStringLiteral("kind")).toString();
    const auto k = FmeaSeverityScale::kindFromToken(kind.toStdString());
    if (k == FmeaSeverityScale::Kind::AiagVda)
        m_scale = FmeaSeverityScale::aiagVda();
    else
        m_scale = FmeaSeverityScale::gjbZ1391();
    return true;
}

bool ProjectStore::saveExcelLayoutJson(const QString& json)
{
    BaseDbContext ctx;
    if (!ctx.openSQLite(m_path, QStringLiteral("rel_db")))
        return false;
    ProjectMetaRepository repo(&ctx);
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    return repo.upsertMemo(m_uuid, QStringLiteral("fmea_excel_layout"), json, now);
}

bool ProjectStore::clearExcelLayout()
{
    return saveExcelLayoutJson(QString());
}

ExcelImportLayout ProjectStore::excelImportLayout() const
{
    ExcelImportLayout layout;
    BaseDbContext ctx;
    if (!ctx.openSQLite(m_path, QStringLiteral("rel_db")))
        return layout;
    ProjectMetaRepository repo(&ctx);
    const QString raw = repo.loadMemoMap(m_uuid).value(QStringLiteral("fmea_excel_layout"));
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
    if (!doc.isObject())
        return layout;
    const QJsonArray columns = doc.object().value(QStringLiteral("columns")).toArray();
    for (const QJsonValue& value : columns) {
        const QJsonObject item = value.toObject();
        const QString key = item.value(QStringLiteral("key")).toString();
        const QString header = item.value(QStringLiteral("header")).toString();
        if (key.isEmpty() || header.isEmpty())
            continue;
        layout.columns.push_back(ExcelExportColumn{key, header});
    }
    layout.occurrenceIsLetter = doc.object().value(QStringLiteral("occurrenceIsLetter")).toBool();
    layout.present = !layout.columns.isEmpty();
    return layout;
}

QString ProjectStore::insertModule(const QString& parentUuid, const QString& name, const QString& showId, const QString& uuid,
    const QString& description)
{
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "INSERT INTO ReliabilityModule(uuid,name,showId,description,moduleType,parentUuid,childrenUuids,project_uuid) "
        "VALUES(?,?,?,?,?,?,?,?)"));
    q.addBindValue(uuid);
    q.addBindValue(name);
    q.addBindValue(showId);
    q.addBindValue(description);
    q.addBindValue(parentUuid.isEmpty() ? QStringLiteral("system") : QStringLiteral("subsystem"));
    q.addBindValue(parentUuid);
    q.addBindValue(QString());
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        fail(q.lastError().text());
        return {};
    }
    return uuid;
}

QString ProjectStore::nextShowId(const QString& parentUuid) const
{
    const auto rows = modules();
    QString parentShow;
    int siblings = 0;
    for (const ModuleRow& row : rows) {
        if (row.uuid == parentUuid)
            parentShow = row.showId;
        if (row.parentUuid == parentUuid)
            ++siblings;
    }
    if (parentUuid.isEmpty())
        return QString::number(siblings + 1);
    return parentShow + QLatin1Char('.') + QString::number(siblings + 1);
}

QVector<ModuleRow> ProjectStore::modules() const
{
    QVector<ModuleRow> rows;
    if (!m_open)
        return rows;
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "SELECT uuid,name,showId,parentUuid,IFNULL(description,'') FROM ReliabilityModule WHERE project_uuid=? ORDER BY showId"));
    q.addBindValue(m_uuid);
    if (!q.exec())
        return rows;
    while (q.next()) {
        ModuleRow row;
        row.uuid = q.value(0).toString();
        row.name = q.value(1).toString();
        row.showId = q.value(2).toString();
        row.parentUuid = q.value(3).toString();
        row.description = q.value(4).toString();
        rows.push_back(row);
    }
    return rows;
}

QString ProjectStore::addModule(const QString& parentUuid, const QString& name)
{
    if (!m_open)
        return {};
    return insertModule(parentUuid, name, nextShowId(parentUuid),
        QUuid::createUuid().toString(QUuid::WithoutBraces));
}

bool ProjectStore::renameModule(const QString& uuid, const QString& name)
{
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral("UPDATE ReliabilityModule SET name=? WHERE uuid=? AND project_uuid=?"));
    q.addBindValue(name);
    q.addBindValue(uuid);
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        fail(q.lastError().text());
        return false;
    }
    return true;
}

QStringList ProjectStore::subtree(const QString& uuid) const
{
    QStringList ids;
    ids << uuid;
    const auto rows = modules();
    bool grew = true;
    while (grew) {
        grew = false;
        for (const ModuleRow& row : rows) {
            if (ids.contains(row.uuid))
                continue;
            if (ids.contains(row.parentUuid)) {
                ids << row.uuid;
                grew = true;
            }
        }
    }
    return ids;
}

bool ProjectStore::deleteModule(const QString& uuid)
{
    const QStringList ids = subtree(uuid);
    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    for (const QString& id : ids) {
        q.prepare(QStringLiteral("DELETE FROM fmea_failure_event WHERE owner=?"));
        q.addBindValue(id);
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
        q.prepare(QStringLiteral("DELETE FROM RBDPhaseTask WHERE module_uuid=?"));
        q.addBindValue(id);
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
    }
    for (int i = ids.size() - 1; i >= 0; --i) {
        q.prepare(QStringLiteral("DELETE FROM ReliabilityModule WHERE uuid=? AND project_uuid=?"));
        q.addBindValue(ids.at(i));
        q.addBindValue(m_uuid);
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
    }
    if (!db.commit()) {
        fail(db.lastError().text());
        return false;
    }
    return true;
}

bool ProjectStore::exportModules(const QString& filePath) const
{
    QJsonArray arr;
    for (const ModuleRow& row : modules()) {
        QJsonObject o;
        o.insert(QStringLiteral("uuid"), row.uuid);
        o.insert(QStringLiteral("name"), row.name);
        o.insert(QStringLiteral("showId"), row.showId);
        o.insert(QStringLiteral("parentUuid"), row.parentUuid);
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("modules"), arr);
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

bool ProjectStore::importModules(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(QStringLiteral("无法读取结构快照"));
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject() || !doc.object().value(QStringLiteral("modules")).isArray()) {
        fail(QStringLiteral("结构快照不是 {modules:[...]} "));
        return false;
    }
    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "DELETE FROM RBDPhaseTask WHERE module_uuid IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    q.prepare(QStringLiteral("DELETE FROM ReliabilityModule WHERE project_uuid=?"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    const QJsonArray arr = doc.object().value(QStringLiteral("modules")).toArray();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        if (insertModule(o.value(QStringLiteral("parentUuid")).toString(),
                o.value(QStringLiteral("name")).toString(),
                o.value(QStringLiteral("showId")).toString(QStringLiteral("1")),
                o.value(QStringLiteral("uuid")).toString(QUuid::createUuid().toString(QUuid::WithoutBraces))).isEmpty()) {
            db.rollback();
            return false;
        }
    }
    return db.commit();
}

QVector<PhaseRow> ProjectStore::phases() const
{
    QVector<PhaseRow> rows;
    if (!m_open)
        return rows;
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "SELECT task_id,module_uuid,task_phase,task_name,task_describe,task_time "
        "FROM RBDPhaseTask WHERE module_uuid IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?) "
        "ORDER BY task_phase"));
    q.addBindValue(m_uuid);
    if (!q.exec())
        return rows;
    while (q.next()) {
        PhaseRow row;
        row.taskId = q.value(0).toString();
        row.moduleUuid = q.value(1).toString();
        row.phase = q.value(2).toInt();
        row.name = q.value(3).toString();
        row.describe = q.value(4).toString();
        row.hours = q.value(5).toDouble();
        rows.push_back(row);
    }
    return rows;
}

QString ProjectStore::addPhase(const QString& moduleUuid, const QString& name, double hours, const QString& describe)
{
    int next = 1;
    for (const PhaseRow& row : phases())
        next = qMax(next, row.phase + 1);
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "INSERT INTO RBDPhaseTask(task_id,module_uuid,enable,task_phase,task_name,task_describe,task_time) "
        "VALUES(?,?,1,?,?,?,?)"));
    q.addBindValue(id);
    q.addBindValue(moduleUuid);
    q.addBindValue(next);
    q.addBindValue(name);
    q.addBindValue(describe);
    q.addBindValue(hours);
    if (!q.exec()) {
        fail(q.lastError().text());
        return {};
    }
    return id;
}

bool ProjectStore::updatePhase(const QString& taskId, const QString& name, double hours, const QString& describe)
{
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "UPDATE RBDPhaseTask SET task_name=?, task_describe=?, task_time=? WHERE task_id=?"));
    q.addBindValue(name);
    q.addBindValue(describe);
    q.addBindValue(hours);
    q.addBindValue(taskId);
    if (!q.exec()) {
        fail(q.lastError().text());
        return false;
    }
    return true;
}

bool ProjectStore::deletePhase(const QString& taskId)
{
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral("DELETE FROM RBDPhaseTask WHERE task_id=?"));
    q.addBindValue(taskId);
    if (!q.exec()) {
        fail(q.lastError().text());
        return false;
    }
    return true;
}

bool ProjectStore::exportPhases(const QString& filePath) const
{
    QJsonArray arr;
    for (const PhaseRow& row : phases()) {
        QJsonObject o;
        o.insert(QStringLiteral("taskId"), row.taskId);
        o.insert(QStringLiteral("moduleUuid"), row.moduleUuid);
        o.insert(QStringLiteral("phase"), row.phase);
        o.insert(QStringLiteral("name"), row.name);
        o.insert(QStringLiteral("describe"), row.describe);
        o.insert(QStringLiteral("hours"), row.hours);
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("phases"), arr);
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

bool ProjectStore::importPhases(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(QStringLiteral("无法读取任务快照"));
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject() || !doc.object().value(QStringLiteral("phases")).isArray()) {
        fail(QStringLiteral("任务快照不是 {phases:[...]} "));
        return false;
    }
    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "DELETE FROM RBDPhaseTask WHERE module_uuid IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    const QJsonArray arr = doc.object().value(QStringLiteral("phases")).toArray();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        q.prepare(QStringLiteral(
            "INSERT INTO RBDPhaseTask(task_id,module_uuid,enable,task_phase,task_name,task_describe,task_time) "
            "VALUES(?,?,1,?,?,?,?)"));
        q.addBindValue(o.value(QStringLiteral("taskId")).toString(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        q.addBindValue(o.value(QStringLiteral("moduleUuid")).toString());
        q.addBindValue(o.value(QStringLiteral("phase")).toInt());
        q.addBindValue(o.value(QStringLiteral("name")).toString());
        q.addBindValue(o.value(QStringLiteral("describe")).toString());
        q.addBindValue(o.value(QStringLiteral("hours")).toDouble());
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
    }
    return db.commit();
}

QString ProjectStore::apFor(int severity, int occurrence, int detection) const
{
    if (m_scale.kind == FmeaSeverityScale::Kind::GjbZ1391) {
        if (m_scale.isHighSeverity(severity))
            return QStringLiteral("H");
        if (severity >= m_scale.maxValue)
            return QStringLiteral("L");
        return QStringLiteral("M");
    }
    const int rpn = severity * occurrence * detection;
    if (m_scale.isHighSeverity(severity) || rpn >= 200)
        return QStringLiteral("H");
    if (rpn >= 80)
        return QStringLiteral("M");
    return QStringLiteral("L");
}

QVector<FailureModeRow> ProjectStore::failureModes() const
{
    QVector<FailureModeRow> rows;
    if (!m_open)
        return rows;
    ensureAnalysisColumns();
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "SELECT e.id,e.description,e.owner,e.phaseNumber,e.severity,e.occurrence,e.detection,e.ap,"
        "e.failureModeCode,IFNULL(e.probLevel,''),"
        "IFNULL(e.detectionMethod,''),IFNULL(e.designMeasure,''),"
        "IFNULL((SELECT c.designMeasure FROM fmea_failure_event c WHERE c.parentId=e.id LIMIT 1),''),"
        "IFNULL(e.compensation,''),IFNULL(e.remark,'') "
        "FROM fmea_failure_event e "
        "WHERE (e.parentId IS NULL OR e.parentId='') "
        "AND e.owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?) "
        "ORDER BY e.description"));
    q.addBindValue(m_uuid);
    if (!q.exec())
        return rows;
    QSet<QString> seen;
    while (q.next()) {
        FailureModeRow row;
        row.id = q.value(0).toString();
        row.description = q.value(1).toString();
        row.owner = q.value(2).toString();
        row.phaseNumber = q.value(3).toInt();
        row.severity = q.value(4).toInt();
        row.occurrence = q.value(5).toInt();
        row.detection = q.value(6).toInt();
        row.ap = q.value(7).toString();
        row.code = q.value(8).toString();
        row.probLevel = q.value(9).toString();
        row.notes.detectionMethod = q.value(10).toString();
        row.notes.designMeasure = q.value(11).toString();
        if (row.notes.designMeasure.isEmpty())
            row.notes.designMeasure = q.value(12).toString();
        row.notes.compensation = q.value(13).toString();
        row.notes.remark = q.value(14).toString();
        if (seen.contains(row.id))
            continue;
        seen.insert(row.id);
        rows.push_back(row);
    }
    q.prepare(QStringLiteral(
        "SELECT id, parentId, description FROM fmea_failure_event "
        "WHERE parentId IN (SELECT id FROM fmea_failure_event WHERE (parentId IS NULL OR parentId='') "
        "AND owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)) "
        "ORDER BY description"));
    q.addBindValue(m_uuid);
    if (!q.exec())
        return rows;
    QHash<QString, int> indexById;
    for (int i = 0; i < rows.size(); ++i)
        indexById.insert(rows.at(i).id, i);
    while (q.next()) {
        const int index = indexById.value(q.value(1).toString(), -1);
        if (index < 0)
            continue;
        CauseRow cause;
        cause.id = q.value(0).toString();
        cause.description = q.value(2).toString();
        FailureModeRow& mode = rows[index];
        mode.causes.push_back(cause);
        if (mode.causeId.isEmpty()) {
            mode.causeId = cause.id;
            mode.cause = cause.description;
        }
    }
    q.prepare(QStringLiteral(
        "SELECT ef.id, ef.eventId, IFNULL(ef.localEffect,''), IFNULL(ef.cascadingEffect,''), "
        "IFNULL(ef.finalEffect,''), IFNULL(ef.severityRationale,'') "
        "FROM fmea_failure_effect ef "
        "JOIN fmea_failure_event e ON e.id = ef.eventId "
        "WHERE (e.parentId IS NULL OR e.parentId='') "
        "AND e.owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?) "
        "ORDER BY ef.rowid"));
    q.addBindValue(m_uuid);
    if (!q.exec())
        return rows;
    while (q.next()) {
        const int index = indexById.value(q.value(1).toString(), -1);
        if (index < 0)
            continue;
        EffectRow effect;
        effect.id = q.value(0).toString();
        effect.localEffect = q.value(2).toString();
        effect.higherEffect = q.value(3).toString();
        effect.finalEffect = q.value(4).toString();
        effect.severityRationale = q.value(5).toString();
        FailureModeRow& mode = rows[index];
        mode.effects.push_back(effect);
        if (mode.effects.size() == 1) {
            mode.localEffect = effect.localEffect;
            mode.higherEffect = effect.higherEffect;
            mode.finalEffect = effect.finalEffect;
            mode.severityRationale = effect.severityRationale;
        }
    }
    return rows;
}

void ProjectStore::ensureAnalysisColumns() const
{
    if (!OrmManager::instance().isOpen())
        return;
    QSqlQuery query(OrmManager::instance().database());
    if (!query.exec(QStringLiteral("PRAGMA table_info(fmea_failure_event)")))
        return;
    QSet<QString> columns;
    while (query.next())
        columns.insert(query.value(1).toString());
    const QStringList names = {
        QStringLiteral("detectionMethod"), QStringLiteral("designMeasure"),
        QStringLiteral("compensation"), QStringLiteral("remark")
    };
    for (const QString& name : names) {
        if (!columns.contains(name))
            query.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN %1 TEXT").arg(name));
    }
}

bool ProjectStore::writeAnalysisNotes(QSqlQuery& query, const QString& eventId, const QString& causeId,
    const AnalysisNotes& notes, int detection)
{
    query.prepare(QStringLiteral(
        "UPDATE fmea_failure_event SET detectionMethod=?, designMeasure=?, compensation=?, remark=? WHERE id=?"));
    query.addBindValue(notes.detectionMethod.trimmed());
    query.addBindValue(notes.designMeasure.trimmed());
    query.addBindValue(notes.compensation.trimmed());
    query.addBindValue(notes.remark.trimmed());
    query.addBindValue(eventId);
    if (!query.exec()) {
        fail(query.lastError().text());
        return false;
    }
    if (!causeId.isEmpty()) {
        query.prepare(QStringLiteral("UPDATE fmea_failure_event SET designMeasure=? WHERE id=?"));
        query.addBindValue(notes.designMeasure.trimmed());
        query.addBindValue(causeId);
        if (!query.exec()) {
            fail(query.lastError().text());
            return false;
        }
    }
    const QStringList owners = causeId.isEmpty() ? QStringList{eventId} : QStringList{eventId, causeId};
    for (const QString& owner : owners) {
        query.prepare(QStringLiteral("DELETE FROM fmea_control WHERE eventId=? AND type IN (0,1)"));
        query.addBindValue(owner);
        if (!query.exec()) {
            fail(query.lastError().text());
            return false;
        }
    }
    const QString host = causeId.isEmpty() ? eventId : causeId;
    const QList<QPair<int, QString>> controls = {
        {0, notes.designMeasure.trimmed()},
        {1, notes.detectionMethod.trimmed()},
        {1, notes.compensation.trimmed()}
    };
    for (const auto& control : controls) {
        if (control.second.isEmpty())
            continue;
        query.prepare(QStringLiteral(
            "INSERT INTO fmea_control(id,eventId,description,type,detection) VALUES(?,?,?,?,?)"));
        query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
        query.addBindValue(host);
        query.addBindValue(control.second);
        query.addBindValue(control.first);
        query.addBindValue(detection);
        if (!query.exec()) {
            fail(query.lastError().text());
            return false;
        }
    }
    return true;
}

bool ProjectStore::syncCauses(QSqlQuery& query, const QString& parentId, const QString& owner, int phaseNumber,
    int severity, int occurrence, int detection, const QString& ap, const QString& probLevel,
    const QVector<CauseRow>& causes, QString* firstCauseId)
{
    query.prepare(QStringLiteral("SELECT id FROM fmea_failure_event WHERE parentId=?"));
    query.addBindValue(parentId);
    if (!query.exec()) {
        fail(query.lastError().text());
        return false;
    }
    QSet<QString> existing;
    while (query.next())
        existing.insert(query.value(0).toString());
    QSet<QString> keep;
    QString firstId;
    for (const CauseRow& cause : causes) {
        const QString text = cause.description.trimmed();
        if (text.isEmpty())
            continue;
        QString id = cause.id;
        if (!id.isEmpty() && existing.contains(id)) {
            query.prepare(QStringLiteral(
                "UPDATE fmea_failure_event SET description=?, severity=?, occurrence=?, detection=?, ap=? WHERE id=?"));
            query.addBindValue(text);
            query.addBindValue(severity);
            query.addBindValue(occurrence);
            query.addBindValue(detection);
            query.addBindValue(ap);
            query.addBindValue(id);
            if (!query.exec() || !stampMilitaryRisk(query, id, severity, occurrence, probLevel))
                return false;
        } else {
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            query.prepare(QStringLiteral(
                "INSERT INTO fmea_failure_event(id,description,owner,type,parentId,phaseNumber,severity,occurrence,detection,ap) "
                "VALUES(?,?,?,1,?,?,?,?,?,?)"));
            query.addBindValue(id);
            query.addBindValue(text);
            query.addBindValue(owner);
            query.addBindValue(parentId);
            query.addBindValue(phaseNumber);
            query.addBindValue(severity);
            query.addBindValue(occurrence);
            query.addBindValue(detection);
            query.addBindValue(ap);
            if (!query.exec() || !stampMilitaryRisk(query, id, severity, occurrence, probLevel))
                return false;
        }
        keep.insert(id);
        if (firstId.isEmpty())
            firstId = id;
    }
    for (const QString& id : existing) {
        if (keep.contains(id))
            continue;
        query.prepare(QStringLiteral("DELETE FROM fmea_failure_event WHERE id=?"));
        query.addBindValue(id);
        if (!query.exec()) {
            fail(query.lastError().text());
            return false;
        }
    }
    if (firstCauseId)
        *firstCauseId = firstId;
    return true;
}

bool ProjectStore::syncEffects(QSqlQuery& query, const QString& eventId, int severity, const QVector<EffectRow>& effects)
{
    query.prepare(QStringLiteral("SELECT id FROM fmea_failure_effect WHERE eventId=?"));
    query.addBindValue(eventId);
    if (!query.exec()) {
        fail(query.lastError().text());
        return false;
    }
    QSet<QString> existing;
    while (query.next())
        existing.insert(query.value(0).toString());
    QSet<QString> keep;
    for (const EffectRow& effect : effects) {
        const QString local = effect.localEffect.trimmed();
        const QString higher = effect.higherEffect.trimmed();
        const QString finalEffect = effect.finalEffect.trimmed();
        const QString rationale = effect.severityRationale.trimmed();
        if (local.isEmpty() && higher.isEmpty() && finalEffect.isEmpty() && rationale.isEmpty())
            continue;
        QString id = effect.id;
        if (!id.isEmpty() && existing.contains(id)) {
            query.prepare(QStringLiteral(
                "UPDATE fmea_failure_effect SET description=?, localEffect=?, cascadingEffect=?, finalEffect=?, severity=?, "
                "localSeverity=?, cascadingSeverity=?, severityRationale=? WHERE id=?"));
            query.addBindValue(local);
            query.addBindValue(local);
            query.addBindValue(higher);
            query.addBindValue(finalEffect);
            query.addBindValue(severity);
            query.addBindValue(severity);
            query.addBindValue(severity);
            query.addBindValue(rationale);
            query.addBindValue(id);
            if (!query.exec()) {
                fail(query.lastError().text());
                return false;
            }
        } else {
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            query.prepare(QStringLiteral(
                "INSERT INTO fmea_failure_effect(id,eventId,description,localEffect,cascadingEffect,finalEffect,severity,localSeverity,cascadingSeverity,severityRationale) "
                "VALUES(?,?,?,?,?,?,?,?,?,?)"));
            query.addBindValue(id);
            query.addBindValue(eventId);
            query.addBindValue(local);
            query.addBindValue(local);
            query.addBindValue(higher);
            query.addBindValue(finalEffect);
            query.addBindValue(severity);
            query.addBindValue(severity);
            query.addBindValue(severity);
            query.addBindValue(rationale);
            if (!query.exec()) {
                fail(query.lastError().text());
                return false;
            }
        }
        keep.insert(id);
    }
    for (const QString& id : existing) {
        if (keep.contains(id))
            continue;
        query.prepare(QStringLiteral("DELETE FROM fmea_failure_effect WHERE id=?"));
        query.addBindValue(id);
        if (!query.exec()) {
            fail(query.lastError().text());
            return false;
        }
    }
    return true;
}

bool ProjectStore::stampMilitaryRisk(QSqlQuery& query, const QString& id, int severity, int occurrence,
    const QString& explicitLevel)
{
    if (m_scale.kind != FmeaSeverityScale::Kind::GjbZ1391)
        return true;
    QString level = explicitLevel.trimmed().toUpper();
    if (level.size() != 1 || level.at(0) < QChar(u'A') || level.at(0) > QChar(u'E')) {
        static const char kBand[] = {'A', 'A', 'B', 'B', 'C', 'C', 'D', 'D', 'E', 'E'};
        level = QChar(QLatin1Char(kBand[qBound(1, occurrence, 10) - 1]));
    }
    const int risk = FmeaMilitaryRisk::defaultRiskIndex(level.at(0).toLatin1(), qBound(1, severity, 4));
    query.prepare(QStringLiteral("UPDATE fmea_failure_event SET probLevel=?, riskIndex=? WHERE id=?"));
    query.addBindValue(level);
    query.addBindValue(risk);
    query.addBindValue(id);
    if (!query.exec()) {
        fail(query.lastError().text());
        return false;
    }
    return true;
}

QString ProjectStore::addFailureMode(const QString& owner, int phaseNumber, const QString& description,
    int severity, int occurrence, int detection, const QString& cause, const QString& localEffect,
    const QString& higherEffect, const QString& finalEffect, const QString& probLevel,
    const QString& severityRationale, const AnalysisNotes& notes)
{
    ensureAnalysisColumns();
    const int s = m_scale.clamp(severity);
    const int o = qBound(1, occurrence, 10);
    const int d = qBound(1, detection, 10);
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString ap = apFor(s, o, d);
    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return {};
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO fmea_failure_event(id,description,owner,type,phaseNumber,severity,occurrence,detection,ap) "
        "VALUES(?,?,?,0,?,?,?,?,?)"));
    q.addBindValue(id);
    q.addBindValue(description);
    q.addBindValue(owner);
    q.addBindValue(phaseNumber);
    q.addBindValue(s);
    q.addBindValue(o);
    q.addBindValue(d);
    q.addBindValue(ap);
    if (!q.exec() || !stampMilitaryRisk(q, id, s, o, probLevel)) {
        db.rollback();
        if (m_error.isEmpty())
            fail(q.lastError().text());
        return {};
    }
    QString savedCauseId;
    if (!cause.trimmed().isEmpty()) {
        q.prepare(QStringLiteral(
            "INSERT INTO fmea_failure_event(id,description,owner,type,parentId,phaseNumber,severity,occurrence,detection,ap) "
            "VALUES(?,?,?,1,?,?,?,?,?,?)"));
        const QString causeId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        savedCauseId = causeId;
        q.addBindValue(causeId);
        q.addBindValue(cause.trimmed());
        q.addBindValue(owner);
        q.addBindValue(id);
        q.addBindValue(phaseNumber);
        q.addBindValue(s);
        q.addBindValue(o);
        q.addBindValue(d);
        q.addBindValue(ap);
        if (!q.exec() || !stampMilitaryRisk(q, causeId, s, o, probLevel)) {
            db.rollback();
            if (m_error.isEmpty())
                fail(q.lastError().text());
            return {};
        }
    }
    if (!localEffect.isEmpty() || !higherEffect.isEmpty() || !finalEffect.isEmpty() || !severityRationale.trimmed().isEmpty()) {
        q.prepare(QStringLiteral(
            "INSERT INTO fmea_failure_effect(id,eventId,description,localEffect,cascadingEffect,finalEffect,severity,localSeverity,cascadingSeverity,severityRationale) "
            "VALUES(?,?,?,?,?,?,?,?,?,?)"));
        q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
        q.addBindValue(id);
        q.addBindValue(localEffect);
        q.addBindValue(localEffect);
        q.addBindValue(higherEffect);
        q.addBindValue(finalEffect);
        q.addBindValue(s);
        q.addBindValue(s);
        q.addBindValue(s);
        q.addBindValue(severityRationale.trimmed());
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return {};
        }
    }
    if (!writeAnalysisNotes(q, id, savedCauseId, notes, d)) {
        db.rollback();
        return {};
    }
    if (!db.commit()) {
        fail(db.lastError().text());
        return {};
    }
    return id;
}

bool ProjectStore::importExcel(const QString& filePath)
{
    QVector<ExcelColumnRule> columnRules;
    FmeaTemplateRuleRepositoryOrm rules;
    for (const FmeaTemplateRule& rule : rules.listByTemplate(QStringLiteral("ExcelFMEA"))) {
        ExcelColumnRule column;
        column.key = QString::fromStdString(rule.semanticLabel);
        column.header = QString::fromStdString(rule.sourceField);
        column.enabled = rule.enabled;
        columnRules.push_back(column);
    }
    const ExcelFmeaBook book = readFmeaWorkbook(filePath, m_scale, columnRules);
    if (!book.ok) {
        fail(book.error);
        return false;
    }
    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "DELETE FROM fmea_failure_event WHERE owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    q.prepare(QStringLiteral(
        "DELETE FROM RBDPhaseTask WHERE module_uuid IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    q.prepare(QStringLiteral("DELETE FROM ReliabilityModule WHERE project_uuid=?"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    for (const ExcelModule& node : book.modules) {
        if (insertModule(node.parentUuid, node.name, node.showId, node.uuid, node.function).isEmpty()) {
            db.rollback();
            return false;
        }
    }
    for (const ExcelPhase& phase : book.phases) {
        q.prepare(QStringLiteral(
            "INSERT INTO RBDPhaseTask(task_id,module_uuid,enable,task_phase,task_name,task_describe,task_time) "
            "VALUES(?,?,1,?,?,?,1)"));
        q.addBindValue(phase.taskId);
        q.addBindValue(phase.moduleUuid);
        q.addBindValue(phase.phase);
        q.addBindValue(phase.name);
        q.addBindValue(QString());
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
    }
    for (const ExcelFailureMode& fm : book.modes) {
        const QString ap = apFor(fm.severity, fm.occurrence, fm.detection);
        q.prepare(QStringLiteral(
            "INSERT INTO fmea_failure_event(id,description,owner,type,phaseNumber,severity,occurrence,detection,ap,failureModeCode) "
            "VALUES(?,?,?,0,?,?,?,?,?,?)"));
        q.addBindValue(fm.id);
        q.addBindValue(fm.description);
        q.addBindValue(fm.owner);
        q.addBindValue(fm.phaseNumber);
        q.addBindValue(fm.severity);
        q.addBindValue(fm.occurrence);
        q.addBindValue(fm.detection);
        q.addBindValue(ap);
        q.addBindValue(fm.code);
        if (!q.exec() || !stampMilitaryRisk(q, fm.id, fm.severity, fm.occurrence, fm.probLevel)) {
            db.rollback();
            if (m_error.isEmpty())
                fail(q.lastError().text());
            return false;
        }
        if (!fm.cause.trimmed().isEmpty()) {
            q.prepare(QStringLiteral(
                "INSERT INTO fmea_failure_event(id,description,owner,type,parentId,phaseNumber,severity,occurrence,detection,ap) "
                "VALUES(?,?,?,1,?,?,?,?,?,?)"));
            const QString causeId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            q.addBindValue(causeId);
            q.addBindValue(fm.cause.trimmed());
            q.addBindValue(fm.owner);
            q.addBindValue(fm.id);
            q.addBindValue(fm.phaseNumber);
            q.addBindValue(fm.severity);
            q.addBindValue(fm.occurrence);
            q.addBindValue(fm.detection);
            q.addBindValue(ap);
            if (!q.exec() || !stampMilitaryRisk(q, causeId, fm.severity, fm.occurrence, fm.probLevel)) {
                db.rollback();
                if (m_error.isEmpty())
                    fail(q.lastError().text());
                return false;
            }
        }
        if (!fm.localEffect.isEmpty() || !fm.higherEffect.isEmpty() || !fm.finalEffect.isEmpty()) {
            q.prepare(QStringLiteral(
                "INSERT INTO fmea_failure_effect(id,eventId,localEffect,cascadingEffect,finalEffect,severity) "
                "VALUES(?,?,?,?,?,?)"));
            q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
            q.addBindValue(fm.id);
            q.addBindValue(fm.localEffect);
            q.addBindValue(fm.higherEffect);
            q.addBindValue(fm.finalEffect);
            q.addBindValue(fm.severity);
            if (!q.exec()) {
                db.rollback();
                fail(q.lastError().text());
                return false;
            }
        }
    }
    if (!db.commit()) {
        fail(db.lastError().text());
        return false;
    }
    QJsonArray columns;
    for (const ExcelImportColumn& column : book.columns) {
        QJsonObject item;
        item.insert(QStringLiteral("key"), column.key);
        item.insert(QStringLiteral("header"), column.header);
        columns.append(item);
    }
    QJsonObject layout;
    layout.insert(QStringLiteral("columns"), columns);
    layout.insert(QStringLiteral("occurrenceIsLetter"), book.occurrenceIsLetter);
    saveExcelLayoutJson(QString::fromUtf8(QJsonDocument(layout).toJson(QJsonDocument::Compact)));
    return true;
}

bool ProjectStore::reparentModule(const QString& uuid, const QString& newParentUuid)
{
    if (!m_open || uuid.isEmpty() || uuid == newParentUuid)
        return false;
    QHash<QString, QString> parents;
    for (const ModuleRow& row : modules())
        parents.insert(row.uuid, row.parentUuid);
    if (!parents.contains(uuid)) {
        fail(QStringLiteral("找不到组成节点"));
        return false;
    }
    for (QString cursor = newParentUuid; !cursor.isEmpty(); cursor = parents.value(cursor)) {
        if (cursor == uuid) {
            fail(QStringLiteral("不能把节点移到自己的下级"));
            return false;
        }
    }
    const QString showId = nextShowId(newParentUuid);
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "UPDATE ReliabilityModule SET parentUuid=?, showId=?, moduleType=? WHERE uuid=? AND project_uuid=?"));
    q.addBindValue(newParentUuid);
    q.addBindValue(showId);
    q.addBindValue(newParentUuid.isEmpty() ? QStringLiteral("system") : QStringLiteral("subsystem"));
    q.addBindValue(uuid);
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        fail(q.lastError().text());
        return false;
    }
    return true;
}

bool ProjectStore::importSnapshotDirectory(const QString& directory)
{
    QDir dir(directory);
    if (!dir.exists()) {
        fail(QStringLiteral("快照目录不存在"));
        return false;
    }
    const QStringList treeNames = dir.entryList({QStringLiteral("*_module_tree.json")}, QDir::Files);
    const QStringList phaseNames = dir.entryList({QStringLiteral("*_phases.json")}, QDir::Files);
    const QStringList fmeaNames = dir.entryList({QStringLiteral("*_fmea.json")}, QDir::Files);
    QString stem;
    for (const QString& name : treeNames) {
        const QString candidate = name.left(name.size() - QStringLiteral("_module_tree.json").size());
        if (phaseNames.contains(candidate + QStringLiteral("_phases.json"))
            && fmeaNames.contains(candidate + QStringLiteral("_fmea.json"))) {
            stem = candidate;
            break;
        }
    }
    if (stem.isEmpty()) {
        fail(QStringLiteral("目录里需要成套的 module_tree、phases、fmea JSON"));
        return false;
    }
    auto readObject = [&](const QString& suffix, QJsonObject* out) {
        QFile file(dir.filePath(stem + suffix));
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            return false;
        *out = doc.object();
        return true;
    };
    QJsonObject tree;
    QJsonObject phasesDoc;
    QJsonObject fmeaDoc;
    if (!readObject(QStringLiteral("_module_tree.json"), &tree)
        || !readObject(QStringLiteral("_phases.json"), &phasesDoc)
        || !readObject(QStringLiteral("_fmea.json"), &fmeaDoc)) {
        fail(QStringLiteral("快照 JSON 无法读取"));
        return false;
    }
    const QJsonArray nodes = tree.value(QStringLiteral("nodes")).toArray();
    const QJsonArray phaseRows = phasesDoc.value(QStringLiteral("phases")).toArray();
    const QJsonArray events = fmeaDoc.value(QStringLiteral("failureEventRoots")).toArray();
    if (nodes.isEmpty()) {
        fail(QStringLiteral("组成树快照没有节点"));
        return false;
    }
    ensureAnalysisColumns();

    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "DELETE FROM fmea_failure_event WHERE owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    q.prepare(QStringLiteral(
        "DELETE FROM RBDPhaseTask WHERE module_uuid IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }
    q.prepare(QStringLiteral("DELETE FROM ReliabilityModule WHERE project_uuid=?"));
    q.addBindValue(m_uuid);
    if (!q.exec()) {
        db.rollback();
        fail(q.lastError().text());
        return false;
    }

    QHash<QString, QJsonObject> pendingNodes;
    QString rootUuid;
    for (const QJsonValue& value : nodes) {
        const QJsonObject node = value.toObject();
        const QString uuid = node.value(QStringLiteral("uuid")).toString();
        if (uuid.isEmpty())
            continue;
        pendingNodes.insert(uuid, node);
        if (node.value(QStringLiteral("parentUuid")).toString().isEmpty())
            rootUuid = uuid;
    }
    QSet<QString> insertedNodes;
    int guard = pendingNodes.size() + 2;
    while (insertedNodes.size() < pendingNodes.size() && guard-- > 0) {
        const auto keys = pendingNodes.keys();
        bool progressed = false;
        for (const QString& uuid : keys) {
            if (insertedNodes.contains(uuid))
                continue;
            const QJsonObject node = pendingNodes.value(uuid);
            const QString parent = node.value(QStringLiteral("parentUuid")).toString();
            if (!parent.isEmpty() && !insertedNodes.contains(parent))
                continue;
            if (insertModule(parent, node.value(QStringLiteral("name")).toString(),
                    node.value(QStringLiteral("showId")).toString(QStringLiteral("1")), uuid).isEmpty()) {
                db.rollback();
                return false;
            }
            insertedNodes.insert(uuid);
            progressed = true;
        }
        if (!progressed)
            break;
    }
    if (insertedNodes.size() != pendingNodes.size()) {
        db.rollback();
        fail(QStringLiteral("组成树父子关系无法展开"));
        return false;
    }
    if (rootUuid.isEmpty() && !insertedNodes.isEmpty())
        rootUuid = *insertedNodes.constBegin();

    int fallbackPhase = 1;
    for (const QJsonValue& value : phaseRows) {
        const QJsonObject phase = value.toObject();
        if (phase.value(QStringLiteral("taskPhase")).toInt() < 0)
            continue;
        q.prepare(QStringLiteral(
            "INSERT INTO RBDPhaseTask(task_id,module_uuid,enable,task_phase,task_name,task_describe,task_time) "
            "VALUES(?,?,1,?,?,?,?)"));
        q.addBindValue(phase.value(QStringLiteral("taskId")).toString(
            QUuid::createUuid().toString(QUuid::WithoutBraces)));
        q.addBindValue(rootUuid);
        const int phaseNumber = phase.value(QStringLiteral("taskPhase")).toInt(fallbackPhase);
        q.addBindValue(phaseNumber);
        q.addBindValue(phase.value(QStringLiteral("taskName")).toString());
        q.addBindValue(phase.value(QStringLiteral("taskDescribe")).toString());
        q.addBindValue(phase.value(QStringLiteral("taskTime")).toDouble(1));
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
        ++fallbackPhase;
    }

    QHash<QString, QJsonObject> eventById;
    QHash<QString, QString> parentOf;
    for (const QJsonValue& value : events) {
        const QJsonObject event = value.toObject();
        const QString id = event.value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        eventById.insert(id, event);
        for (const QJsonValue& child : event.value(QStringLiteral("childIds")).toArray())
            parentOf.insert(child.toString(), id);
    }
    QSet<QString> insertedEvents;
    guard = eventById.size() + 2;
    while (insertedEvents.size() < eventById.size() && guard-- > 0) {
        bool progressed = false;
        const auto ids = eventById.keys();
        for (const QString& id : ids) {
            if (insertedEvents.contains(id))
                continue;
            const QString parentId = parentOf.value(id);
            if (!parentId.isEmpty() && !insertedEvents.contains(parentId))
                continue;
            const QJsonObject event = eventById.value(id);
            const QJsonObject sod = event.value(QStringLiteral("sod")).toObject();
            const QJsonObject attributes = event.value(QStringLiteral("attributes")).toObject();
            int severity = sod.value(QStringLiteral("severity")).toInt();
            if (severity < 1)
                severity = m_scale.minValue;
            severity = m_scale.clamp(severity);
            int occurrence = sod.value(QStringLiteral("occurrence")).toInt();
            if (occurrence < 1)
                occurrence = 1;
            occurrence = qBound(1, occurrence, 10);
            int detection = sod.value(QStringLiteral("detection")).toInt();
            if (detection < 1)
                detection = 10;
            detection = qBound(1, detection, 10);
            const QString probLevel = sod.value(QStringLiteral("probLevel")).toString();
            const int phaseNumber = event.value(QStringLiteral("phaseNumber")).toInt(-1);
            const QString owner = event.value(QStringLiteral("owner")).toString();
            const QString ap = apFor(severity, occurrence, detection);
            q.prepare(QStringLiteral(
                "INSERT INTO fmea_failure_event(id,description,owner,type,parentId,phaseNumber,severity,occurrence,detection,ap,failureModeCode) "
                "VALUES(?,?,?,?,?,?,?,?,?,?,?)"));
            q.addBindValue(id);
            q.addBindValue(event.value(QStringLiteral("description")).toString());
            q.addBindValue(owner);
            q.addBindValue(parentId.isEmpty() ? 0 : 1);
            q.addBindValue(parentId);
            q.addBindValue(phaseNumber);
            q.addBindValue(severity);
            q.addBindValue(occurrence);
            q.addBindValue(detection);
            q.addBindValue(ap);
            q.addBindValue(attributes.value(QStringLiteral("failure_mode_code")).toString());
            if (!q.exec()) {
                db.rollback();
                fail(q.lastError().text());
                return false;
            }
            if (!probLevel.trimmed().isEmpty()) {
                q.prepare(QStringLiteral("UPDATE fmea_failure_event SET probLevel=?, riskIndex=? WHERE id=?"));
                q.addBindValue(probLevel.trimmed().toUpper().left(1));
                q.addBindValue(sod.value(QStringLiteral("riskIndex")).toInt());
                q.addBindValue(id);
                if (!q.exec()) {
                    db.rollback();
                    fail(q.lastError().text());
                    return false;
                }
            } else if (!stampMilitaryRisk(q, id, severity, occurrence, QString())) {
                db.rollback();
                return false;
            }
            AnalysisNotes notes;
            notes.detectionMethod = attributes.value(QStringLiteral("detection_method")).toString();
            notes.designMeasure = attributes.value(QStringLiteral("design_measure")).toString();
            notes.compensation = attributes.value(QStringLiteral("compensation")).toString();
            notes.remark = attributes.value(QStringLiteral("remark")).toString();
            if (!writeAnalysisNotes(q, id, QString(), notes, detection)) {
                db.rollback();
                return false;
            }
            const QJsonArray effects = event.value(QStringLiteral("effects")).toArray();
            if (!effects.isEmpty()) {
                const QJsonObject effect = effects.first().toObject();
                const QString local = effect.value(QStringLiteral("localEffect")).toString();
                const QString higher = effect.value(QStringLiteral("cascadingEffect")).toString();
                const QString finalEffect = effect.value(QStringLiteral("finalEffect")).toString();
                const QString rationale = effect.value(QStringLiteral("severityRationale")).toString();
                if (!local.isEmpty() || !higher.isEmpty() || !finalEffect.isEmpty() || !rationale.isEmpty()) {
                    q.prepare(QStringLiteral(
                        "INSERT INTO fmea_failure_effect(id,eventId,description,localEffect,cascadingEffect,finalEffect,severity,localSeverity,cascadingSeverity,severityRationale) "
                        "VALUES(?,?,?,?,?,?,?,?,?,?)"));
                    q.addBindValue(effect.value(QStringLiteral("id")).toString(
                        QUuid::createUuid().toString(QUuid::WithoutBraces)));
                    q.addBindValue(id);
                    q.addBindValue(local);
                    q.addBindValue(local);
                    q.addBindValue(higher);
                    q.addBindValue(finalEffect);
                    q.addBindValue(severity);
                    q.addBindValue(severity);
                    q.addBindValue(severity);
                    q.addBindValue(rationale);
                    if (!q.exec()) {
                        db.rollback();
                        fail(q.lastError().text());
                        return false;
                    }
                }
            }
            insertedEvents.insert(id);
            progressed = true;
        }
        if (!progressed)
            break;
    }
    if (insertedEvents.size() != eventById.size()) {
        db.rollback();
        fail(QStringLiteral("故障模式父子关系无法展开"));
        return false;
    }
    if (!db.commit()) {
        fail(db.lastError().text());
        return false;
    }
    clearExcelLayout();
    return true;
}

bool ProjectStore::updateFailureMode(const QString& id, const QString& description,
    int severity, int occurrence, int detection, const QString& cause,
    const QString& localEffect,     const QString& higherEffect, const QString& finalEffect,
    const QString& probLevel, const QString& severityRationale, const AnalysisNotes& notes,
    const std::optional<QVector<CauseRow>>& causes, const std::optional<QVector<EffectRow>>& effects)
{
    ensureAnalysisColumns();
    const int s = m_scale.clamp(severity);
    const int o = qBound(1, occurrence, 10);
    const int d = qBound(1, detection, 10);
    const QString ap = apFor(s, o, d);
    QSqlDatabase db = OrmManager::instance().database();
    if (!db.transaction())
        return false;
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "UPDATE fmea_failure_event SET description=?, severity=?, occurrence=?, detection=?, ap=? WHERE id=?"));
    q.addBindValue(description);
    q.addBindValue(s);
    q.addBindValue(o);
    q.addBindValue(d);
    q.addBindValue(ap);
    q.addBindValue(id);
    if (!q.exec() || !stampMilitaryRisk(q, id, s, o, probLevel)) {
        db.rollback();
        if (m_error.isEmpty())
            fail(q.lastError().text());
        return false;
    }
    q.prepare(QStringLiteral("SELECT id, owner, phaseNumber FROM fmea_failure_event WHERE id=?"));
    q.addBindValue(id);
    if (!q.exec() || !q.next()) {
        db.rollback();
        fail(QStringLiteral("找不到故障模式"));
        return false;
    }
    const QString owner = q.value(1).toString();
    const int phaseNumber = q.value(2).toInt();
    q.prepare(QStringLiteral("SELECT id FROM fmea_failure_event WHERE parentId=? LIMIT 1"));
    q.addBindValue(id);
    QString causeId;
    if (q.exec() && q.next())
        causeId = q.value(0).toString();
    if (causes.has_value()) {
        if (!syncCauses(q, id, owner, phaseNumber, s, o, d, ap, probLevel, *causes, &causeId)) {
            db.rollback();
            return false;
        }
    } else if (cause.trimmed().isEmpty()) {
        if (!causeId.isEmpty()) {
            q.prepare(QStringLiteral("DELETE FROM fmea_failure_event WHERE id=?"));
            q.addBindValue(causeId);
            if (!q.exec()) {
                db.rollback();
                fail(q.lastError().text());
                return false;
            }
            causeId.clear();
        }
    } else if (!causeId.isEmpty()) {
        q.prepare(QStringLiteral("UPDATE fmea_failure_event SET description=?, severity=?, occurrence=?, detection=?, ap=? WHERE id=?"));
        q.addBindValue(cause.trimmed());
        q.addBindValue(s);
        q.addBindValue(o);
        q.addBindValue(d);
        q.addBindValue(ap);
        q.addBindValue(causeId);
        if (!q.exec() || !stampMilitaryRisk(q, causeId, s, o, probLevel)) {
            db.rollback();
            if (m_error.isEmpty())
                fail(q.lastError().text());
            return false;
        }
    } else {
        q.prepare(QStringLiteral(
            "INSERT INTO fmea_failure_event(id,description,owner,type,parentId,phaseNumber,severity,occurrence,detection,ap) "
            "VALUES(?,?,?,1,?,?,?,?,?,?)"));
        const QString newCauseId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        q.addBindValue(newCauseId);
        q.addBindValue(cause.trimmed());
        q.addBindValue(owner);
        q.addBindValue(id);
        q.addBindValue(phaseNumber);
        q.addBindValue(s);
        q.addBindValue(o);
        q.addBindValue(d);
        q.addBindValue(ap);
        if (!q.exec() || !stampMilitaryRisk(q, newCauseId, s, o, probLevel)) {
            db.rollback();
            if (m_error.isEmpty())
                fail(q.lastError().text());
            return false;
        }
        causeId = newCauseId;
    }
    if (effects.has_value()) {
        if (!syncEffects(q, id, s, *effects)) {
            db.rollback();
            return false;
        }
    } else {
    q.prepare(QStringLiteral("SELECT id FROM fmea_failure_effect WHERE eventId=? LIMIT 1"));
    q.addBindValue(id);
    QString effectId;
    if (q.exec() && q.next())
        effectId = q.value(0).toString();
    const bool keepEffect = !localEffect.isEmpty() || !higherEffect.isEmpty() || !finalEffect.isEmpty()
        || !severityRationale.trimmed().isEmpty();
    if (!keepEffect) {
        if (!effectId.isEmpty()) {
            q.prepare(QStringLiteral("DELETE FROM fmea_failure_effect WHERE id=?"));
            q.addBindValue(effectId);
            if (!q.exec()) {
                db.rollback();
                fail(q.lastError().text());
                return false;
            }
        }
    } else if (!effectId.isEmpty()) {
        q.prepare(QStringLiteral(
            "UPDATE fmea_failure_effect SET description=?, localEffect=?, cascadingEffect=?, finalEffect=?, severity=?, "
            "localSeverity=?, cascadingSeverity=?, severityRationale=? WHERE id=?"));
        q.addBindValue(localEffect);
        q.addBindValue(localEffect);
        q.addBindValue(higherEffect);
        q.addBindValue(finalEffect);
        q.addBindValue(s);
        q.addBindValue(s);
        q.addBindValue(s);
        q.addBindValue(severityRationale.trimmed());
        q.addBindValue(effectId);
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
    } else {
        q.prepare(QStringLiteral(
            "INSERT INTO fmea_failure_effect(id,eventId,description,localEffect,cascadingEffect,finalEffect,severity,localSeverity,cascadingSeverity,severityRationale) "
            "VALUES(?,?,?,?,?,?,?,?,?,?)"));
        q.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
        q.addBindValue(id);
        q.addBindValue(localEffect);
        q.addBindValue(localEffect);
        q.addBindValue(higherEffect);
        q.addBindValue(finalEffect);
        q.addBindValue(s);
        q.addBindValue(s);
        q.addBindValue(s);
        q.addBindValue(severityRationale.trimmed());
        if (!q.exec()) {
            db.rollback();
            fail(q.lastError().text());
            return false;
        }
    }
    }
    if (!writeAnalysisNotes(q, id, causeId, notes, d)) {
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        fail(db.lastError().text());
        return false;
    }
    return true;
}

bool ProjectStore::deleteFailureMode(const QString& id)
{
    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral("DELETE FROM fmea_failure_event WHERE id=?"));
    q.addBindValue(id);
    if (!q.exec()) {
        fail(q.lastError().text());
        return false;
    }
    return true;
}

bool ProjectStore::recordKpiSnapshot()
{
    int h = 0, m = 0, l = 0;
    QVector<QPointF> points;
    for (const FailureModeRow& row : failureModes()) {
        if (row.ap == QLatin1String("H"))
            ++h;
        else if (row.ap == QLatin1String("L"))
            ++l;
        else
            ++m;
        points.append(QPointF(row.occurrence, row.severity));
    }
    FmeaKpiSnapshotRepositoryOrm repo;
    const QString kind = m_scale.kind == FmeaSeverityScale::Kind::AiagVda
        ? QStringLiteral("sod")
        : QStringLiteral("military");
    if (!repo.insertSnapshot(m_uuid, kind, -1, QDateTime::currentDateTimeUtc(), h, m, l, 0, points)) {
        fail(QStringLiteral("写入 KPI 快照失败"));
        return false;
    }
    return true;
}
