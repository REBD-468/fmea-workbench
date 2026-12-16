#pragma once

#include "QtSharedOrmGlobal.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QString>
#include <QVector>

#include "OrmManager.h"

/** FMEA KPI 快照表 fmea_kpi_snapshot 的读写（经 QtSharedOrm / OrmManager 连接） */
class QTSHAREDORM_EXPORT FmeaKpiSnapshotRepositoryOrm : public QObject
{
    Q_OBJECT
public:
    explicit FmeaKpiSnapshotRepositoryOrm(QObject* parent = nullptr);

    struct FmeaKpiSnapshotRow
    {
        FmeaKpiSnapshotRow();
        QString id;
        QString projectUuid;
        QString analysisKind;
        int missionPhaseIndex = -1;
        QString createdAt;
        int countH = 0;
        int countM = 0;
        int countL = 0;
        int countHDone = 0;
        QString soPointsJson;
        QString importanceRowsJson;
        QVector<QPointF> soPoints;
        int schemaVersion = 1;
    };

    bool insertSnapshot(const QString& projectUuid, const QString& analysisKind, int missionPhaseIndex,
        const QDateTime& snapshotTime, int countH, int countM, int countL, int countHDone,
        const QVector<QPointF>& soPoints, int schemaVersion = 1);

    QList<FmeaKpiSnapshotRow> listByProject(const QString& projectUuid, int maxRows = 5000) const;

private:
    bool ensureDbOpen() const;
};
