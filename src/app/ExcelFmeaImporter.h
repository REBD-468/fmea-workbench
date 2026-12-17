#pragma once

#include "core/Domain/FmeaSeverityScale.h"

#include <QString>
#include <QVector>

struct ExcelModule {
    QString uuid;
    QString parentUuid;
    QString name;
    QString showId;
    QString function;
};

struct ExcelImportColumn {
    QString key;
    QString header;
    int column = 0;
};

struct ExcelPhase {
    QString taskId;
    QString moduleUuid;
    int phase = 0;
    QString name;
};

struct ExcelFailureMode {
    QString id;
    QString owner;
    QString code;
    QString description;
    QString cause;
    QString localEffect;
    QString higherEffect;
    QString finalEffect;
    int phaseNumber = -1;
    int severity = 1;
    int occurrence = 1;
    int detection = 10;
    QString probLevel;
};

struct ExcelColumnRule {
    QString key;
    QString header;
    bool enabled = true;
};

struct ExcelFmeaBook {
    bool ok = false;
    QString error;
    QVector<ExcelModule> modules;
    QVector<ExcelPhase> phases;
    QVector<ExcelFailureMode> modes;
    QVector<ExcelImportColumn> columns;
    bool occurrenceIsLetter = false;
};

ExcelFmeaBook readFmeaWorkbook(const QString& path, const FmeaSeverityScale& scale,
    const QVector<ExcelColumnRule>& rules = {});
