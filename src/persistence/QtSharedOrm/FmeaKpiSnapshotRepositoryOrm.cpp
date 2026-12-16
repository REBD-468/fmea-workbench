#include "FmeaKpiSnapshotRepositoryOrm.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QtGlobal>

namespace {

QString soPointsToJson(const QVector<QPointF>& pts)
{
    QJsonArray arr;
    for (const QPointF& p : pts) {
        QJsonObject o;
        o[QStringLiteral("o")] = p.x();
        o[QStringLiteral("s")] = p.y();
        arr.append(o);
    }
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QVector<QPointF> soPointsFromJson(const QString& json)
{
    QVector<QPointF> out;
    if (json.isEmpty())
        return out;
    QJsonParseError err {};
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray())
        return out;
    for (const QJsonValue& v : doc.array()) {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        const double ox = o.value(QStringLiteral("o")).toDouble();
        const double sy = o.value(QStringLiteral("s")).toDouble();
        out.append(QPointF(ox, sy));
    }
    return out;
}

} // namespace

FmeaKpiSnapshotRepositoryOrm::FmeaKpiSnapshotRow::FmeaKpiSnapshotRow()
    : missionPhaseIndex(-1)
    , countH(0)
    , countM(0)
    , countL(0)
    , countHDone(0)
    , schemaVersion(1)
{
}

FmeaKpiSnapshotRepositoryOrm::FmeaKpiSnapshotRepositoryOrm(QObject* parent)
    : QObject(parent)
{
}

bool FmeaKpiSnapshotRepositoryOrm::ensureDbOpen() const
{
    return OrmManager::instance().isOpen();
}

bool FmeaKpiSnapshotRepositoryOrm::insertSnapshot(const QString& projectUuid, const QString& analysisKind,
    int missionPhaseIndex, const QDateTime& snapshotTime, int countH, int countM, int countL, int countHDone,
    const QVector<QPointF>& soPoints, int schemaVersion)
{
    if (!ensureDbOpen() || projectUuid.trimmed().isEmpty())
        return false;

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QDateTime t = snapshotTime.isValid() ? snapshotTime.toUTC() : QDateTime::currentDateTimeUtc();
    const QString createdIso = t.toString(Qt::ISODate);
    const QString json = soPointsToJson(soPoints);

    QSqlDatabase db = OrmManager::instance().database();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO fmea_kpi_snapshot(id, project_uuid, analysis_kind, mission_phase_index, created_at,\n"
        "  count_h, count_m, count_l, count_h_done, so_points_json, schema_version)\n"
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(id);
    q.addBindValue(projectUuid.trimmed());
    q.addBindValue(analysisKind);
    q.addBindValue(missionPhaseIndex);
    q.addBindValue(createdIso);
    q.addBindValue(countH);
    q.addBindValue(countM);
    q.addBindValue(countL);
    q.addBindValue(countHDone);
    q.addBindValue(json);
    q.addBindValue(schemaVersion);
    if (!q.exec()) {
        qWarning() << "[FmeaKpiSnapshotRepositoryOrm] insert failed:" << q.lastError().text();
        return false;
    }
    return true;
}

QList<FmeaKpiSnapshotRepositoryOrm::FmeaKpiSnapshotRow> FmeaKpiSnapshotRepositoryOrm::listByProject(
    const QString& projectUuid, int maxRows) const
{
    QList<FmeaKpiSnapshotRow> out;
    if (!ensureDbOpen() || projectUuid.trimmed().isEmpty() || maxRows <= 0)
        return out;

    QSqlDatabase db = OrmManager::instance().database();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "SELECT id, project_uuid, analysis_kind, mission_phase_index, created_at,\n"
        "  count_h, count_m, count_l, count_h_done, so_points_json, importance_rows_json, schema_version\n"
        "FROM fmea_kpi_snapshot WHERE project_uuid=? ORDER BY created_at ASC, id ASC LIMIT ?"));
    q.addBindValue(projectUuid.trimmed());
    q.addBindValue(maxRows);
    if (!q.exec())
        return out;

    while (q.next()) {
        FmeaKpiSnapshotRow row;
        row.id = q.value(0).toString();
        row.projectUuid = q.value(1).toString();
        row.analysisKind = q.value(2).toString();
        row.missionPhaseIndex = q.value(3).toInt();
        row.createdAt = q.value(4).toString();
        row.countH = q.value(5).toInt();
        row.countM = q.value(6).toInt();
        row.countL = q.value(7).toInt();
        row.countHDone = q.value(8).toInt();
        row.soPointsJson = q.value(9).toString();
        row.soPoints = soPointsFromJson(row.soPointsJson);
        row.importanceRowsJson = q.value(10).toString();
        row.schemaVersion = q.value(11).toInt();
        out.append(std::move(row));
    }
    return out;
}
