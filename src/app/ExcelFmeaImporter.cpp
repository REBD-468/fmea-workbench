#include "ExcelFmeaImporter.h"

#include "xlsxdocument.h"
#include "xlsxcellrange.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace {

struct Cols {
    int code = 1;
    int name = 2;
    int function = 3;
    int modeCode = 4;
    int mode = 5;
    int cause = 6;
    int phase = 7;
    int localEffect = 8;
    int higherEffect = 9;
    int finalEffect = 11;
    int severity = 12;
    int occurrence = 13;
    int detection = 0;
};

QString cellText(QXlsx::Document& doc, int row, int col)
{
    if (col <= 0)
        return {};
    return doc.read(row, col).toString().trimmed();
}

int headerScore(const QString& text)
{
    static const QStringList keys = {
        QStringLiteral("编码"), QStringLiteral("产品"), QStringLiteral("功能"),
        QStringLiteral("故障模式"), QStringLiteral("故障原因"), QStringLiteral("任务阶段"),
        QStringLiteral("严酷"), QStringLiteral("发生"), QStringLiteral("局部"),
        QStringLiteral("最终"), QStringLiteral("探测")
    };
    int score = 0;
    for (const QString& key : keys) {
        if (text.contains(key))
            ++score;
    }
    return score;
}

int findHeaderRow(QXlsx::Document& doc, int lastRow, int lastCol)
{
    int bestRow = 1;
    int best = 0;
    const int limit = qMin(lastRow, 8);
    for (int row = 1; row <= limit; ++row) {
        int score = 0;
        for (int col = 1; col <= lastCol; ++col)
            score += headerScore(cellText(doc, row, col));
        if (score > best) {
            best = score;
            bestRow = row;
        }
    }
    return best >= 2 ? bestRow : 4;
}

int columnByHeader(QXlsx::Document& doc, int headerRow, int lastCol, const QStringList& keys, int fallback)
{
    for (int col = 1; col <= lastCol; ++col) {
        const QString text = cellText(doc, headerRow, col);
        for (const QString& key : keys) {
            if (text.contains(key))
                return col;
        }
    }
    return fallback;
}

QStringList keysFor(const QVector<ExcelColumnRule>& rules, const QString& key, const QStringList& fallback)
{
    for (const ExcelColumnRule& rule : rules) {
        if (rule.enabled && rule.key == key && !rule.header.trimmed().isEmpty())
            return {rule.header.trimmed()};
    }
    return fallback;
}

Cols detectColumns(QXlsx::Document& doc, int headerRow, int lastCol, const QVector<ExcelColumnRule>& rules)
{
    Cols cols;
    cols.code = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("code"), {QStringLiteral("编码")}), cols.code);
    cols.name = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("name"), {QStringLiteral("产品"), QStringLiteral("名称")}), cols.name);
    cols.function = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("function"), {QStringLiteral("功能")}), cols.function);
    cols.modeCode = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("modeCode"), {QStringLiteral("模式编码"), QStringLiteral("故障模式编码")}), cols.modeCode);
    cols.mode = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("mode"), {QStringLiteral("故障模式")}), cols.mode);
    cols.cause = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("cause"), {QStringLiteral("故障原因"), QStringLiteral("原因")}), cols.cause);
    cols.phase = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("phase"), {QStringLiteral("任务阶段"), QStringLiteral("阶段")}), cols.phase);
    cols.localEffect = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("local"), {QStringLiteral("局部")}), cols.localEffect);
    cols.higherEffect = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("higher"), {QStringLiteral("高一"), QStringLiteral("上一")}), cols.higherEffect);
    cols.finalEffect = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("final"), {QStringLiteral("最终")}), cols.finalEffect);
    cols.severity = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("severity"), {QStringLiteral("严酷")}), cols.severity);
    cols.occurrence = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("occurrence"), {QStringLiteral("发生")}), cols.occurrence);
    cols.detection = columnByHeader(doc, headerRow, lastCol, keysFor(rules, QStringLiteral("detection"), {QStringLiteral("探测度")}), 0);
    if (cols.mode == cols.modeCode)
        cols.mode = cols.modeCode + 1;
    return cols;
}

int parseScore(const QString& text, const FmeaSeverityScale& scale, bool severity)
{
    const QString value = text.trimmed().toUpper();
    if (value.isEmpty())
        return severity ? scale.minValue : 1;
    static const QHash<QString, int> roman = {
        {QStringLiteral("I"), 1}, {QStringLiteral("II"), 2},
        {QStringLiteral("III"), 3}, {QStringLiteral("IV"), 4}, {QStringLiteral("V"), 5}
    };
    if (roman.contains(value))
        return severity ? scale.clamp(roman.value(value)) : qBound(1, roman.value(value), 10);
    bool ok = false;
    const int number = value.toInt(&ok);
    if (ok)
        return severity ? scale.clamp(number) : qBound(1, number, 10);
    if (!severity && value.size() == 1 && value.at(0).isLetter())
        return qBound(1, value.at(0).unicode() - QChar(u'A').unicode() + 1, 10);
    return severity ? scale.minValue : 1;
}

QStringList splitPhases(const QString& text)
{
    QStringList parts = text.split(QRegularExpression(QStringLiteral("[/／、,，;；+＋|&]")), Qt::SkipEmptyParts);
    QStringList out;
    for (QString part : parts) {
        part = part.trimmed();
        if (part.endsWith(QStringLiteral("阶段")) && part.size() > 2)
            part.chop(2);
        part = part.trimmed();
        if (!part.isEmpty() && !out.contains(part))
            out.push_back(part);
    }
    return out;
}

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace

ExcelFmeaBook readFmeaWorkbook(const QString& path, const FmeaSeverityScale& scale,
    const QVector<ExcelColumnRule>& rules)
{
    ExcelFmeaBook book;
    QXlsx::Document doc(path);
    if (!doc.load()) {
        book.error = QStringLiteral("无法读取 Excel");
        return book;
    }
    const QStringList sheets = doc.sheetNames();
    if (sheets.isEmpty()) {
        book.error = QStringLiteral("工作簿没有工作表");
        return book;
    }

    const QString rootId = newId();
    ExcelModule root;
    root.uuid = rootId;
    root.name = sheets.first();
    root.showId = QStringLiteral("1");
    book.modules.push_back(root);

    QHash<QString, int> phaseIndex;
    int nextPhase = 1;

    for (int sheetIndex = 0; sheetIndex < sheets.size(); ++sheetIndex) {
        doc.selectSheet(sheets.at(sheetIndex));
        const QXlsx::CellRange range = doc.dimension();
        int lastRow = range.isValid() ? range.lastRow() : 200;
        int lastCol = range.isValid() ? range.lastColumn() : 20;
        lastRow = qBound(1, lastRow, 5000);
        lastCol = qBound(1, lastCol, 40);
        const int headerRow = findHeaderRow(doc, lastRow, lastCol);
        const Cols cols = detectColumns(doc, headerRow, lastCol, rules);
        if (sheetIndex == 0 && book.columns.isEmpty()) {
            QVector<ExcelImportColumn> found;
            auto add = [&](const QString& key, int column) {
                if (column <= 0)
                    return;
                ExcelImportColumn item;
                item.key = key;
                item.column = column;
                item.header = cellText(doc, headerRow, column);
                if (item.header.isEmpty())
                    item.header = key;
                found.push_back(item);
            };
            add(QStringLiteral("code"), cols.code);
            add(QStringLiteral("name"), cols.name);
            add(QStringLiteral("function"), cols.function);
            add(QStringLiteral("modeCode"), cols.modeCode);
            add(QStringLiteral("mode"), cols.mode);
            add(QStringLiteral("cause"), cols.cause);
            add(QStringLiteral("phase"), cols.phase);
            add(QStringLiteral("local"), cols.localEffect);
            add(QStringLiteral("higher"), cols.higherEffect);
            add(QStringLiteral("final"), cols.finalEffect);
            add(QStringLiteral("severity"), cols.severity);
            add(QStringLiteral("occurrence"), cols.occurrence);
            add(QStringLiteral("detection"), cols.detection);
            std::sort(found.begin(), found.end(), [](const ExcelImportColumn& a, const ExcelImportColumn& b) {
                return a.column < b.column;
            });
            QSet<int> used;
            for (const ExcelImportColumn& item : found) {
                if (used.contains(item.column))
                    continue;
                used.insert(item.column);
                book.columns.push_back(item);
            }
        }

        QString sheetParent = rootId;
        if (sheetIndex > 0) {
            ExcelModule sheetNode;
            sheetNode.uuid = newId();
            sheetNode.parentUuid = rootId;
            sheetNode.name = sheets.at(sheetIndex);
            sheetNode.showId = QStringLiteral("1.%1").arg(sheetIndex);
            book.modules.push_back(sheetNode);
            sheetParent = sheetNode.uuid;
        }

        QHash<QString, QString> productIds;
        int rowNodes = 0;
        for (int row = headerRow + 1; row <= lastRow; ++row) {
            const QString code = cellText(doc, row, cols.code);
            const QString name = cellText(doc, row, cols.name);
            const QString mode = cellText(doc, row, cols.mode);
            const QString cause = cellText(doc, row, cols.cause);
            const QString phaseText = cellText(doc, row, cols.phase);
            if (code.isEmpty() && name.isEmpty() && mode.isEmpty() && cause.isEmpty() && phaseText.isEmpty())
                continue;

            QString owner = sheetParent;
            const QString productKey = code + QLatin1Char('|') + name;
            if (!name.isEmpty() || !code.isEmpty()) {
                if (!productIds.contains(productKey)) {
                    ExcelModule node;
                    node.uuid = newId();
                    node.parentUuid = sheetParent;
                    node.name = name.isEmpty() ? code : name;
                    node.function = cellText(doc, row, cols.function);
                    const int n = ++rowNodes;
                    node.showId = code.isEmpty()
                        ? QStringLiteral("%1.%2").arg(sheetIndex == 0 ? QStringLiteral("1") : QStringLiteral("1.%1").arg(sheetIndex)).arg(n)
                        : code;
                    productIds.insert(productKey, node.uuid);
                    book.modules.push_back(node);
                }
                owner = productIds.value(productKey);
            }
            if (mode.isEmpty())
                continue;

            const QStringList phases = splitPhases(phaseText);
            QStringList usePhases = phases;
            if (usePhases.isEmpty())
                usePhases.push_back(QString());
            for (const QString& phaseName : usePhases) {
                int phaseNumber = -1;
                if (!phaseName.isEmpty()) {
                    const QString phaseKey = owner + QLatin1Char('|') + phaseName;
                    if (!phaseIndex.contains(phaseKey)) {
                        ExcelPhase phase;
                        phase.taskId = newId();
                        phase.moduleUuid = owner;
                        phase.phase = nextPhase++;
                        phase.name = phaseName;
                        phaseIndex.insert(phaseKey, phase.phase);
                        book.phases.push_back(phase);
                    }
                    phaseNumber = phaseIndex.value(phaseKey);
                }
                ExcelFailureMode fm;
                fm.id = newId();
                fm.owner = owner;
                fm.code = cellText(doc, row, cols.modeCode);
                fm.description = mode;
                fm.cause = cause;
                fm.localEffect = cellText(doc, row, cols.localEffect);
                fm.higherEffect = cellText(doc, row, cols.higherEffect);
                fm.finalEffect = cellText(doc, row, cols.finalEffect);
                fm.phaseNumber = phaseNumber;
                fm.severity = parseScore(cellText(doc, row, cols.severity), scale, true);
                const QString occurrenceText = cellText(doc, row, cols.occurrence).trimmed().toUpper();
                if (scale.kind == FmeaSeverityScale::Kind::GjbZ1391
                    && occurrenceText.size() == 1
                    && occurrenceText.at(0) >= QChar(u'A') && occurrenceText.at(0) <= QChar(u'E')) {
                    book.occurrenceIsLetter = true;
                    fm.probLevel = occurrenceText;
                    static const int kBandOccurrence[] = {1, 3, 5, 7, 9};
                    fm.occurrence = kBandOccurrence[occurrenceText.at(0).unicode() - QChar(u'A').unicode()];
                } else {
                    fm.occurrence = parseScore(occurrenceText, scale, false);
                }
                fm.detection = cols.detection > 0
                    ? parseScore(cellText(doc, row, cols.detection), scale, false)
                    : 10;
                book.modes.push_back(fm);
            }
        }
    }

    if (book.modules.size() <= 1 && book.modes.isEmpty()) {
        book.error = QStringLiteral("没有读到组成节点或故障模式");
        return book;
    }
    book.ok = true;
    return book;
}
