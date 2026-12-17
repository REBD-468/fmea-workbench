#pragma once

#include "core/Domain/FmeaSeverityScale.h"

#include <QSqlQuery>
#include <QString>
#include <QVector>
#include <QPointF>

#include <optional>

struct ModuleRow {
    QString uuid;
    QString name;
    QString showId;
    QString parentUuid;
    QString description;
};

struct ExcelExportColumn {
    QString key;
    QString header;
};

struct ExcelImportLayout {
    QVector<ExcelExportColumn> columns;
    bool occurrenceIsLetter = false;
    bool present = false;
};

struct PhaseRow {
    QString taskId;
    QString moduleUuid;
    int phase = 0;
    QString name;
    QString describe;
    double hours = 0;
};

struct AnalysisNotes {
    QString detectionMethod;
    QString designMeasure;
    QString compensation;
    QString remark;
};

struct CauseRow {
    QString id;
    QString description;
};

struct EffectRow {
    QString id;
    QString localEffect;
    QString higherEffect;
    QString finalEffect;
    QString severityRationale;
};

struct FailureModeRow {
    QString id;
    QString description;
    QString owner;
    QString code;
    QString cause;
    QString causeId;
    QVector<CauseRow> causes;
    QString localEffect;
    QString higherEffect;
    QString finalEffect;
    QVector<EffectRow> effects;
    int phaseNumber = -1;
    int severity = 1;
    int occurrence = 1;
    int detection = 10;
    QString ap;
    QString probLevel;
    QString severityRationale;
    AnalysisNotes notes;
};

class ProjectStore
{
public:
    bool isOpen() const { return m_open; }
    QString path() const { return m_path; }
    QString uuid() const { return m_uuid; }
    QString name() const { return m_name; }
    const FmeaSeverityScale& scale() const { return m_scale; }
    QString lastError() const { return m_error; }

    bool create(const QString& path, const QString& name, bool military);
    bool open(const QString& path);
    void close();

    QVector<ModuleRow> modules() const;
    QString addModule(const QString& parentUuid, const QString& name);
    bool renameModule(const QString& uuid, const QString& name);
    bool deleteModule(const QString& uuid);
    bool exportModules(const QString& filePath) const;
    bool importModules(const QString& filePath);

    QVector<PhaseRow> phases() const;
    QString addPhase(const QString& moduleUuid, const QString& name, double hours, const QString& describe);
    bool updatePhase(const QString& taskId, const QString& name, double hours, const QString& describe);
    bool deletePhase(const QString& taskId);
    bool exportPhases(const QString& filePath) const;
    bool importPhases(const QString& filePath);

    QVector<FailureModeRow> failureModes() const;
    QString addFailureMode(const QString& owner, int phaseNumber, const QString& description,
        int severity, int occurrence, int detection, const QString& cause = QString(),
        const QString& localEffect = QString(), const QString& higherEffect = QString(),
        const QString& finalEffect = QString(), const QString& probLevel = QString(),
        const QString& severityRationale = QString(),
        const AnalysisNotes& notes = {});
    bool updateFailureMode(const QString& id, const QString& description,
        int severity, int occurrence, int detection, const QString& cause,
        const QString& localEffect, const QString& higherEffect, const QString& finalEffect,
        const QString& probLevel = QString(), const QString& severityRationale = QString(),
        const AnalysisNotes& notes = {},
        const std::optional<QVector<CauseRow>>& causes = std::nullopt,
        const std::optional<QVector<EffectRow>>& effects = std::nullopt);
    bool deleteFailureMode(const QString& id);
    bool importExcel(const QString& filePath);
    ExcelImportLayout excelImportLayout() const;
    bool importSnapshotDirectory(const QString& directory);
    bool reparentModule(const QString& uuid, const QString& newParentUuid);

    bool recordKpiSnapshot();

private:
    bool writeScaleMemo();
    bool loadScaleMemo();
    QString insertModule(const QString& parentUuid, const QString& name, const QString& showId, const QString& uuid,
        const QString& description = QString());
    bool saveExcelLayoutJson(const QString& json);
    bool clearExcelLayout();
    QString nextShowId(const QString& parentUuid) const;
    QStringList subtree(const QString& uuid) const;
    QString apFor(int severity, int occurrence, int detection) const;
    bool stampMilitaryRisk(QSqlQuery& query, const QString& id, int severity, int occurrence,
        const QString& explicitLevel);
    void ensureAnalysisColumns() const;
    bool writeAnalysisNotes(QSqlQuery& query, const QString& eventId, const QString& causeId,
        const AnalysisNotes& notes, int detection);
    bool syncCauses(QSqlQuery& query, const QString& parentId, const QString& owner, int phaseNumber,
        int severity, int occurrence, int detection, const QString& ap, const QString& probLevel,
        const QVector<CauseRow>& causes, QString* firstCauseId);
    bool syncEffects(QSqlQuery& query, const QString& eventId, int severity, const QVector<EffectRow>& effects);
    void fail(const QString& text);

    bool m_open = false;
    QString m_path;
    QString m_uuid;
    QString m_name;
    QString m_error;
    FmeaSeverityScale m_scale;
};
