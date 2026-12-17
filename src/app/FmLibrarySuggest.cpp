#include "FmLibrarySuggest.h"

#include "QtSharedOrm/FmLibDb.h"

#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSqlQuery>
#include <QSqlRecord>

namespace {

QString headOf(const QString& description)
{
    const int cut = description.indexOf(QRegularExpression(QStringLiteral("[-—:：]")));
    const QString head = (cut > 0 ? description.left(cut) : description).trimmed();
    return head;
}

bool matchesQuery(const QString& description, const QString& query)
{
    const QString text = query.trimmed();
    if (text.isEmpty())
        return true;
    const QString head = headOf(description);
    if (head.size() >= 2 && (text.contains(head, Qt::CaseInsensitive) || head.contains(text, Qt::CaseInsensitive)))
        return true;
    return description.contains(text, Qt::CaseInsensitive) || text.contains(description, Qt::CaseInsensitive);
}

QVector<FmLibraryMatch> loadMatches()
{
    QVector<FmLibraryMatch> rows;
    QSqlQuery query(FmLibDb::instance().database());
    if (!query.exec(QStringLiteral(
            "SELECT id, IFNULL(code,''), IFNULL(description,''), IFNULL(source,'') FROM failure_modes ORDER BY source, code")))
        return rows;
    QHash<QString, int> indexById;
    while (query.next()) {
        FmLibraryMatch row;
        const QString id = query.value(0).toString();
        row.code = query.value(1).toString().trimmed();
        row.description = query.value(2).toString().trimmed();
        row.source = query.value(3).toString().trimmed();
        if (row.description.isEmpty())
            continue;
        indexById.insert(id, rows.size());
        rows.push_back(row);
    }
    if (query.exec(QStringLiteral("SELECT fm_id, IFNULL(cause,'') FROM failure_mode_causes"))) {
        while (query.next()) {
            const int index = indexById.value(query.value(0).toString(), -1);
            const QString cause = query.value(1).toString().trimmed();
            if (index >= 0 && !cause.isEmpty() && !rows[index].causes.contains(cause))
                rows[index].causes.append(cause);
        }
    }
    if (!query.exec(QStringLiteral(
            "SELECT fm_id, IFNULL(effect_type,''), IFNULL(description,'') FROM failure_mode_effects")))
        return rows;
    while (query.next()) {
        const int index = indexById.value(query.value(0).toString(), -1);
        const QString kind = query.value(1).toString().trimmed().toLower();
        const QString text = query.value(2).toString().trimmed();
        if (index < 0 || text.isEmpty())
            continue;
        QStringList* target = &rows[index].localEffects;
        if (kind.contains(QStringLiteral("递推")) || kind.contains(QStringLiteral("高一")) || kind.contains(QStringLiteral("高层"))
            || kind == QLatin1String("cascading"))
            target = &rows[index].higherEffects;
        else if (kind.contains(QStringLiteral("最终")) || kind.contains(QStringLiteral("任务"))
            || kind == QLatin1String("final") || kind == QLatin1String("mission"))
            target = &rows[index].finalEffects;
        if (!target->contains(text))
            target->append(text);
    }
    return rows;
}

} // namespace

QString FmLibrarySuggest::libraryPath()
{
    return FmLibDb::defaultDatabasePath();
}

bool FmLibrarySuggest::open(QString* error)
{
    const QString path = libraryPath();
    if (!QFileInfo::exists(path)) {
        if (error)
            *error = QStringLiteral("找不到标准故障模式库：%1").arg(path);
        return false;
    }
    auto& library = FmLibDb::instance();
    if (!library.open(path) || !library.ensureTables()) {
        if (error)
            *error = library.lastErrorText().isEmpty()
                ? QStringLiteral("无法打开标准故障模式库")
                : library.lastErrorText();
        return false;
    }
    return true;
}

QVector<FmLibraryMatch> FmLibrarySuggest::matches(const QString& query)
{
    QVector<FmLibraryMatch> out;
    for (const FmLibraryMatch& row : loadMatches()) {
        if (matchesQuery(row.description, query))
            out.push_back(row);
    }
    return out;
}

QStringList FmLibrarySuggest::causeSuggestions(const QString& description)
{
    QStringList out;
    for (const FmLibraryMatch& row : matches(description)) {
        for (const QString& cause : row.causes) {
            if (!out.contains(cause))
                out.append(cause);
        }
    }
    return out;
}

QStringList FmLibrarySuggest::effectSuggestions(const QString& description, int kind)
{
    QStringList out;
    for (const FmLibraryMatch& row : matches(description)) {
        const QStringList& source = kind == 1 ? row.higherEffects : (kind == 2 ? row.finalEffects : row.localEffects);
        for (const QString& text : source) {
            if (!out.contains(text))
                out.append(text);
        }
    }
    return out;
}
