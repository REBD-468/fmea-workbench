#pragma once

#include "ProjectStore.h"

#include <QString>
#include <QVector>

enum class FmeaReportFilter {
    All,
    HighRisk,
    ClassI,
    ClassII,
    ClassIAndII
};

struct FmeaReportRow {
    QString ownerName;
    QString ownerCode;
    QString function;
    QString phase;
    QString modeCode;
    QString description;
    QString causes;
    QString localEffect;
    QString higherEffect;
    QString finalEffect;
    int severity = 1;
    int occurrence = 1;
    int detection = 10;
    QString ap;
    QString probLevel;
    int riskIndex = 0;
    QString criteria;
    QString detectionMethod;
    QString designMeasure;
    QString compensation;
    QString remark;
    bool highRisk = false;
};

QVector<FmeaReportRow> buildFmeaReportRows(const ProjectStore& store, FmeaReportFilter filter, int phaseNumber);
bool writeFmeaReport(const QString& path, const QString& title, const QVector<FmeaReportRow>& rows,
    const ExcelImportLayout& layout, QString* error);
bool writeCoverageList(const QString& path, const QString& title, const QVector<FmeaReportRow>& rows, QString* error);
