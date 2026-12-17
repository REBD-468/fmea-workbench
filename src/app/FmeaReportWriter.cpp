#include "FmeaReportWriter.h"

#include "core/Domain/FmeaMilitaryRisk.h"
#include "xlsxdocument.h"

#include <QHash>

namespace {

char probabilityOf(const FailureModeRow& mode, bool military)
{
    const char letter = FmeaMilitaryRisk::normalizeProbLevel(mode.probLevel.toStdString());
    if (letter != '\0')
        return letter;
    if (!military)
        return '\0';
    if (mode.occurrence <= 2)
        return 'A';
    if (mode.occurrence <= 4)
        return 'B';
    if (mode.occurrence <= 6)
        return 'C';
    if (mode.occurrence <= 8)
        return 'D';
    return 'E';
}

bool included(const FmeaReportRow& row, FmeaReportFilter filter)
{
    switch (filter) {
    case FmeaReportFilter::HighRisk:
        return row.highRisk;
    case FmeaReportFilter::ClassI:
        return row.severity == 1;
    case FmeaReportFilter::ClassII:
        return row.severity == 2;
    case FmeaReportFilter::ClassIAndII:
        return row.severity == 1 || row.severity == 2;
    case FmeaReportFilter::All:
        return true;
    }
    return true;
}

bool writeSheet(const QString& path, const QString& title, const QStringList& headers,
    const QVector<QStringList>& body, bool importFormat, QString* error)
{
    QXlsx::Document doc;
    const int headerRow = importFormat ? 1 : 2;
    if (!importFormat)
        doc.write(1, 1, title);
    for (int col = 0; col < headers.size(); ++col)
        doc.write(headerRow, col + 1, headers.at(col));
    for (int row = 0; row < body.size(); ++row) {
        const QStringList& cells = body.at(row);
        for (int col = 0; col < cells.size(); ++col)
            doc.write(row + headerRow + 1, col + 1, cells.at(col));
    }
    if (!doc.saveAs(path)) {
        if (error)
            *error = QStringLiteral("无法写入 Excel");
        return false;
    }
    return true;
}

} // namespace

QVector<FmeaReportRow> buildFmeaReportRows(const ProjectStore& store, FmeaReportFilter filter, int phaseNumber)
{
    QHash<QString, ModuleRow> modules;
    for (const ModuleRow& module : store.modules())
        modules.insert(module.uuid, module);
    QHash<QString, QString> phaseNames;
    for (const PhaseRow& phase : store.phases())
        phaseNames.insert(phase.moduleUuid + QLatin1Char('|') + QString::number(phase.phase), phase.name);

    const bool military = store.scale().kind == FmeaSeverityScale::Kind::GjbZ1391;
    QVector<FmeaReportRow> rows;
    for (const FailureModeRow& mode : store.failureModes()) {
        if (phaseNumber >= 0 && mode.phaseNumber != phaseNumber)
            continue;
        FmeaReportRow row;
        const ModuleRow module = modules.value(mode.owner);
        row.ownerName = module.name.isEmpty() ? mode.owner : module.name;
        row.ownerCode = module.showId;
        row.function = module.description;
        row.phase = phaseNames.value(mode.owner + QLatin1Char('|') + QString::number(mode.phaseNumber));
        if (row.phase.isEmpty() && mode.phaseNumber >= 0)
            row.phase = QString::number(mode.phaseNumber);
        row.modeCode = mode.code;
        row.description = mode.description;
        QStringList causes;
        for (const CauseRow& cause : mode.causes) {
            if (!cause.description.trimmed().isEmpty())
                causes.append(cause.description.trimmed());
        }
        if (causes.isEmpty() && !mode.cause.trimmed().isEmpty())
            causes.append(mode.cause.trimmed());
        row.causes = causes.join(QStringLiteral("；"));
        const QVector<EffectRow> effects = mode.effects.isEmpty()
            ? QVector<EffectRow>{EffectRow{QString(), mode.localEffect, mode.higherEffect, mode.finalEffect, mode.severityRationale}}
            : mode.effects;
        QStringList local, higher, finalEffect;
        for (const EffectRow& effect : effects) {
            if (!effect.localEffect.trimmed().isEmpty())
                local.append(effect.localEffect.trimmed());
            if (!effect.higherEffect.trimmed().isEmpty())
                higher.append(effect.higherEffect.trimmed());
            if (!effect.finalEffect.trimmed().isEmpty())
                finalEffect.append(effect.finalEffect.trimmed());
        }
        row.localEffect = local.join(QStringLiteral("；"));
        row.higherEffect = higher.join(QStringLiteral("；"));
        row.finalEffect = finalEffect.join(QStringLiteral("；"));
        row.severity = mode.severity;
        row.occurrence = mode.occurrence;
        row.detection = mode.detection;
        row.ap = mode.ap;
        const char letter = probabilityOf(mode, military);
        row.probLevel = letter == '\0' ? QString() : QString(QChar(QLatin1Char(letter)));
        row.riskIndex = military ? FmeaMilitaryRisk::defaultRiskIndex(letter, mode.severity) : 0;
        row.criteria = QString::fromUtf8(FmeaMilitaryRisk::defaultCriteriaDescribe(row.riskIndex).c_str());
        row.highRisk = military ? (row.riskIndex >= 1 && row.riskIndex <= 5) : mode.ap == QLatin1String("H");
        row.detectionMethod = mode.notes.detectionMethod;
        row.designMeasure = mode.notes.designMeasure;
        row.compensation = mode.notes.compensation;
        row.remark = mode.notes.remark;
        if (included(row, filter))
            rows.push_back(row);
    }
    return rows;
}

QString importCell(const FmeaReportRow& row, const QString& key, bool occurrenceIsLetter)
{
    if (key == QLatin1String("code"))
        return row.ownerCode;
    if (key == QLatin1String("name"))
        return row.ownerName;
    if (key == QLatin1String("function"))
        return row.function;
    if (key == QLatin1String("modeCode"))
        return row.modeCode;
    if (key == QLatin1String("mode"))
        return row.description;
    if (key == QLatin1String("cause"))
        return row.causes;
    if (key == QLatin1String("phase"))
        return row.phase;
    if (key == QLatin1String("local"))
        return row.localEffect;
    if (key == QLatin1String("higher"))
        return row.higherEffect;
    if (key == QLatin1String("final"))
        return row.finalEffect;
    if (key == QLatin1String("severity"))
        return QString::number(row.severity);
    if (key == QLatin1String("occurrence"))
        return occurrenceIsLetter && !row.probLevel.isEmpty() ? row.probLevel : QString::number(row.occurrence);
    if (key == QLatin1String("detection"))
        return QString::number(row.detection);
    return {};
}

bool writeFmeaReport(const QString& path, const QString& title, const QVector<FmeaReportRow>& rows,
    const ExcelImportLayout& layout, QString* error)
{
    if (layout.present) {
        QStringList headers;
        QVector<QStringList> body;
        for (const ExcelExportColumn& column : layout.columns)
            headers.append(column.header);
        for (const FmeaReportRow& row : rows) {
            QStringList cells;
            for (const ExcelExportColumn& column : layout.columns)
                cells.append(importCell(row, column.key, layout.occurrenceIsLetter));
            body.push_back(cells);
        }
        return writeSheet(path, title, headers, body, true, error);
    }
    const QStringList headers = {
        QStringLiteral("编码"), QStringLiteral("产品"), QStringLiteral("故障模式编码"),
        QStringLiteral("故障模式"), QStringLiteral("故障原因"), QStringLiteral("任务阶段"),
        QStringLiteral("局部影响"), QStringLiteral("高一层次影响"), QStringLiteral("最终影响"),
        QStringLiteral("严酷度"), QStringLiteral("发生度"), QStringLiteral("探测度"),
        QStringLiteral("AP"), QStringLiteral("危险可能性"), QStringLiteral("风险指数"),
        QStringLiteral("风险准则"), QStringLiteral("故障检测方法"), QStringLiteral("设计改进措施"),
        QStringLiteral("使用补偿措施"), QStringLiteral("备注")
    };
    QVector<QStringList> body;
    for (const FmeaReportRow& row : rows) {
        body.push_back({
            row.ownerCode, row.ownerName, row.modeCode, row.description, row.causes, row.phase,
            row.localEffect, row.higherEffect, row.finalEffect,
            QString::number(row.severity), QString::number(row.occurrence), QString::number(row.detection),
            row.ap, row.probLevel, row.riskIndex > 0 ? QString::number(row.riskIndex) : QString(),
            row.criteria, row.detectionMethod, row.designMeasure, row.compensation, row.remark
        });
    }
    return writeSheet(path, title, headers, body, false, error);
}

bool writeCoverageList(const QString& path, const QString& title, const QVector<FmeaReportRow>& rows, QString* error)
{
    const QStringList headers = {
        QStringLiteral("产品"), QStringLiteral("编码"), QStringLiteral("任务阶段"),
        QStringLiteral("故障模式"), QStringLiteral("严酷度"), QStringLiteral("发生度"),
        QStringLiteral("探测度"), QStringLiteral("AP"), QStringLiteral("危险可能性"),
        QStringLiteral("风险指数"), QStringLiteral("风险准则"), QStringLiteral("故障原因")
    };
    QVector<QStringList> body;
    for (const FmeaReportRow& row : rows) {
        body.push_back({
            row.ownerName, row.ownerCode, row.phase, row.description,
            QString::number(row.severity), QString::number(row.occurrence), QString::number(row.detection),
            row.ap, row.probLevel, row.riskIndex > 0 ? QString::number(row.riskIndex) : QString(),
            row.criteria, row.causes
        });
    }
    return writeSheet(path, title, headers, body, false, error);
}
