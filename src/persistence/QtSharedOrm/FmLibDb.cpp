#include "FmLibDb.h"
#include "CLog/clog.h"
#include <QCoreApplication>
#include <QDir>
#include <QObject>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QFileInfo>
#include <QSet>
#include <QRegularExpression>

#ifndef ORM_LOG_WARN
#define ORM_LOG_WARN(msg) Tools::CLog::getInstance().printOut((msg), "warn")
#endif

namespace {
bool useAllSources(const QStringList& sourceScopes)
{
    if (sourceScopes.isEmpty())
        return true;
    for (const QString& s : sourceScopes) {
        if (s.trimmed() == QObject::tr("全部"))
            return true;
    }
    return false;
}

QStringList normalizedSources(const QStringList& sourceScopes)
{
    QStringList out;
    for (const QString& s : sourceScopes) {
        const QString t = s.trimmed();
        if (!t.isEmpty() && t != QObject::tr("全部") && !out.contains(t, Qt::CaseInsensitive))
            out.append(t);
    }
    return out;
}
}
#ifndef ORM_LOG_ERROR
#define ORM_LOG_ERROR(msg) (void)0
#endif

static const char* ddlFailureModes =
    "CREATE TABLE IF NOT EXISTS failure_modes("
    "id TEXT PRIMARY KEY, code TEXT, description TEXT, "
    "severity INTEGER, occurrence INTEGER, detection INTEGER, "
    "rpn INTEGER, risk_level TEXT, "
    "local_effect TEXT, mission_effect TEXT, detection_method TEXT, "
    "compensating_actions TEXT, component_type TEXT, "
    "created_time TEXT, last_modified_time TEXT, source TEXT)";
static const char* ddlCauses =
    "CREATE TABLE IF NOT EXISTS failure_mode_causes(fm_id TEXT, cause TEXT)";
static const char* ddlEffects =
    "CREATE TABLE IF NOT EXISTS failure_mode_effects("
    "fm_id TEXT, effect_type TEXT, description TEXT, target_node TEXT, "
    "mission_phase TEXT, severity INTEGER, PRIMARY KEY(fm_id, effect_type))";
static const char* ddlMeasureLibrary =
    "CREATE TABLE IF NOT EXISTS measure_library("
    "id TEXT PRIMARY KEY, description TEXT NOT NULL, type INTEGER DEFAULT 0, "
    "detection INTEGER DEFAULT 10, created_at TEXT)";
// 基础库（原 basicLib.db）迁入 failure_modes.db，表名调整前缀 fm_lib_
static const char* ddlFmLibComponent =
    "CREATE TABLE IF NOT EXISTS fm_lib_component("
    "ID varchar(128) PRIMARY KEY,PARENT_ID varchar(128),NAME_TYPE varchar(128) UNIQUE,DESCRIBE varchar(128))";
static const char* ddlFmLibFaultCatalog =
    "CREATE TABLE IF NOT EXISTS fm_lib_fault_catalog(ID varchar(128) PRIMARY KEY,NAME varchar(128))";
static const char* ddlFmLibSevereDegree =
    "CREATE TABLE IF NOT EXISTS fm_lib_severe_degree(TYPE varchar(128),NAME varchar(128),SCORE varchar(128))";
static const char* ddlFmLibProbabilityLevel =
    "CREATE TABLE IF NOT EXISTS fm_lib_probability_level("
    "SCORE varchar(128),DESCRIBE varchar(128) PRIMARY KEY,LOWVALUE double,HIGHVALUE double)";
static const char* ddlFmLibRiskIndexMatrix =
    "CREATE TABLE IF NOT EXISTS fm_lib_risk_index_matrix("
    "PROB_LEVEL varchar(32) NOT NULL,SEVERE_TYPE varchar(128) NOT NULL,"
    "RISK_INDEX integer NOT NULL,"
    "PRIMARY KEY(PROB_LEVEL,SEVERE_TYPE))";
static const char* ddlFmLibRiskAcceptCriteria =
    "CREATE TABLE IF NOT EXISTS fm_lib_risk_accept_criteria("
    "INDEX_LOW integer NOT NULL,INDEX_HIGH integer NOT NULL,"
    "DESCRIBE varchar(512) NOT NULL,"
    "PRIMARY KEY(INDEX_LOW,INDEX_HIGH))";
static const char* ddlFmLibTerm =
    "CREATE TABLE IF NOT EXISTS fm_lib_term(DESCRIBE varchar(128) PRIMARY KEY)";

static int tableRowCount(const QSqlDatabase& db, const QString& table, QSqlError* err)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table))) {
        if (err)
            *err = q.lastError();
        return -1;
    }
    if (!q.next())
        return 0;
    return q.value(0).toInt();
}

FmLibDb& FmLibDb::instance()
{
    static FmLibDb s;
    return s;
}

QString FmLibDb::defaultDatabasePath()
{
    return QDir::toNativeSeparators(QDir(QCoreApplication::applicationDirPath()).filePath(
        QStringLiteral("failure_modes.db")));
}

bool FmLibDb::open(const QString& dbPath)
{
    if (dbPath.isEmpty()) {
        m_lastError = QSqlError(QStringLiteral("FmLibDb"), QStringLiteral("dbPath is empty"), QSqlError::UnknownError);
        return false;
    }
    if (m_db.isValid() && m_db.isOpen()) {
        if (QFileInfo(m_dbFilePath).absoluteFilePath() == QFileInfo(dbPath).absoluteFilePath())
            return true;
        close();
    }

    if (QSqlDatabase::contains(kConnName))
        QSqlDatabase::removeDatabase(kConnName);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), kConnName);
    db.setDatabaseName(dbPath);
    if (!db.open()) {
        m_lastError = db.lastError();
        ORM_LOG_ERROR(QStringLiteral("FmLibDb::open failed: ") + m_lastError.text());
        return false;
    }
    m_db = db;
    m_dbFilePath = dbPath;
    m_lastError = QSqlError();
    return true;
}

void FmLibDb::close()
{
    if (m_db.isValid()) {
        m_db.close();
        if (QSqlDatabase::contains(kConnName))
            QSqlDatabase::removeDatabase(kConnName);
        m_db = QSqlDatabase();
        m_dbFilePath.clear();
    }
}

bool FmLibDb::isOpen() const
{
    return m_db.isValid() && m_db.isOpen();
}

QSqlDatabase FmLibDb::database() const
{
    return m_db;
}

QString FmLibDb::lastErrorText() const
{
    return m_lastError.isValid() ? m_lastError.text() : (m_db.isValid() ? m_db.lastError().text() : QString());
}

QString FmLibDb::findFmIdByCode(const QString& code) const
{
    QString out;
    if (!isOpen() || code.isEmpty()) return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id FROM failure_modes WHERE code=? LIMIT 1;"));
    q.addBindValue(code);
    if (q.exec() && q.next())
        out = q.value(0).toString().trimmed();
    return out;
}

QStringList FmLibDb::loadFailureModeDescriptions(QHash<QString, QString>& descToCode,
    const QString& subsystemFilter,
    const QString& phaseFilter,
    bool enableSubsystemFilter,
    bool enablePhaseFilter,
    const QStringList& sourceScopes) const
{
    QStringList result;
    if (!isOpen()) return result;
    descToCode.clear();

    const bool needJoin = (enableSubsystemFilter && !subsystemFilter.isEmpty()) || (enablePhaseFilter && !phaseFilter.isEmpty());
    QString sql = QStringLiteral("SELECT DISTINCT fm.code, fm.description FROM failure_modes fm ");
    if (needJoin)
        sql += QStringLiteral("INNER JOIN failure_mode_effects e ON e.fm_id = fm.id ");
    sql += QStringLiteral("WHERE 1=1 ");
    if (enableSubsystemFilter && !subsystemFilter.isEmpty())
        sql += QStringLiteral("AND e.target_node = :subsys ");
    if (enablePhaseFilter && !phaseFilter.isEmpty())
        sql += QStringLiteral("AND e.mission_phase = :phase ");
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        if (!scopes.isEmpty()) {
            QStringList placeholders;
            for (int i = 0; i < scopes.size(); ++i)
                placeholders << QStringLiteral(":src%1").arg(i);
            sql += QStringLiteral("AND lower(trim(ifnull(fm.source,''))) IN (%1) ").arg(placeholders.join(","));
        }
    }

    QSqlQuery q(m_db);
    q.prepare(sql);
    if (enableSubsystemFilter && !subsystemFilter.isEmpty())
        q.bindValue(QStringLiteral(":subsys"), subsystemFilter);
    if (enablePhaseFilter && !phaseFilter.isEmpty())
        q.bindValue(QStringLiteral(":phase"), phaseFilter);
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        for (int i = 0; i < scopes.size(); ++i)
            q.bindValue(QStringLiteral(":src%1").arg(i), scopes.at(i).trimmed().toLower());
    }
    if (!q.exec()) {
        m_lastError = q.lastError();
        return result;
    }
    while (q.next()) {
        const QString code = q.value(0).toString().trimmed();
        const QString desc = q.value(1).toString().trimmed();
        if (desc.isEmpty()) continue;
        if (!result.contains(desc))
            result << desc;
        if (!code.isEmpty() && !descToCode.contains(desc))
            descToCode.insert(desc, code);
    }
    return result;
}

QStringList FmLibDb::listAllSources() const
{
    QStringList out;
    if (!isOpen())
        return out;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT DISTINCT source FROM failure_modes ORDER BY source;"))) {
        m_lastError = q.lastError();
        return out;
    }
    while (q.next()) {
        const QString src = q.value(0).toString().trimmed();
        if (!src.isEmpty() && !out.contains(src))
            out.append(src);
    }
    return out;
}

QList<QVariantMap> FmLibDb::listAllFailureModes() const
{
    QList<QVariantMap> out;
    if (!isOpen()) return out;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT * FROM failure_modes;"))) {
        m_lastError = q.lastError();
        return out;
    }
    const QSqlRecord rec = q.record();
    while (q.next()) {
        QVariantMap row;
        for (int i = 0, n = rec.count(); i < n; ++i)
            row.insert(rec.fieldName(i), q.value(i));
        out.append(row);
    }
    return out;
}

QList<QString> FmLibDb::listCausesForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription) const
{
    return listCausesForFm(fmId, fmCode, fmDescription, QStringList());
}

QList<QString> FmLibDb::listCausesForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription, const QStringList& sourceScopes) const
{
    QList<QString> out;
    if (!isOpen()) return out;
    QSqlQuery q(m_db);
    QString sql = QStringLiteral(
        "SELECT DISTINCT c.cause FROM failure_mode_causes c "
        "JOIN failure_modes fm ON fm.id = c.fm_id "
        "WHERE c.fm_id=:fmid OR c.fm_id IN (SELECT id FROM failure_modes WHERE code=:fmcode OR description LIKE :fmdesc) ");
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        if (!scopes.isEmpty()) {
            QStringList placeholders;
            for (int i = 0; i < scopes.size(); ++i)
                placeholders << QStringLiteral(":src%1").arg(i);
            sql += QStringLiteral("AND lower(trim(ifnull(fm.source,''))) IN (%1) ").arg(placeholders.join(","));
        }
    }
    sql += QStringLiteral("ORDER BY c.cause");
    q.prepare(sql);
    q.bindValue(QStringLiteral(":fmid"), fmId);
    q.bindValue(QStringLiteral(":fmcode"), fmCode.isEmpty() ? fmId : fmCode);
    q.bindValue(QStringLiteral(":fmdesc"), QStringLiteral("%") + fmDescription + QStringLiteral("%"));
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        for (int i = 0; i < scopes.size(); ++i)
            q.bindValue(QStringLiteral(":src%1").arg(i), scopes.at(i).trimmed().toLower());
    }
    if (!q.exec()) {
        m_lastError = q.lastError();
        return out;
    }
    QSet<QString> seen;
    while (q.next()) {
        QString cause = q.value(0).toString().trimmed();
        if (!cause.isEmpty() && !seen.contains(cause)) {
            seen.insert(cause);
            out.append(cause);
        }
    }
    return out;
}

QList<QString> FmLibDb::listEffectDescriptionsForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription,
    const QStringList& sourceScopes, EffectSuggestionKind kind) const
{
    auto queryDescriptions = [&](bool strictSubkind) -> QList<QString> {
        QList<QString> out;
        if (!isOpen()) return out;
        QSqlQuery q(m_db);
        QString sql = QStringLiteral(
            "SELECT DISTINCT e.description FROM failure_mode_effects e "
            "JOIN failure_modes fm ON fm.id = e.fm_id "
            "WHERE (e.fm_id=:fmid OR e.fm_id IN (SELECT id FROM failure_modes WHERE code=:fmcode OR description LIKE :fmdesc)) "
            "AND trim(ifnull(e.description,'')) != '' ");
        if (strictSubkind) {
            if (kind == EffectSuggestionKind::Local) {
                sql += QStringLiteral(
                    "AND (lower(trim(ifnull(e.effect_type,''))) IN ('local','局部影响','局部') "
                    "OR lower(e.effect_type) LIKE '%局部%') ");
            }
            else if (kind == EffectSuggestionKind::Cascading) {
                sql += QStringLiteral(
                    "AND (lower(e.effect_type) LIKE '%递推%' OR lower(e.effect_type) IN ('cascading') "
                    "OR lower(e.effect_type) LIKE '%高层%' OR lower(e.effect_type) LIKE '%高一层次%') ");
            }
            else {
                sql += QStringLiteral(
                    "AND (lower(e.effect_type) LIKE '%最终%' OR lower(e.effect_type) IN ('final','mission_effect','mission') "
                    "OR lower(e.effect_type) LIKE '%任务%') ");
            }
        }
        else if (kind == EffectSuggestionKind::Local) {
            sql += QStringLiteral(
                "AND lower(trim(ifnull(e.effect_type,''))) NOT IN ('cascading','final','mission_effect','mission') "
                "AND lower(e.effect_type) NOT LIKE '%递推%' AND lower(e.effect_type) NOT LIKE '%最终%' "
                "AND lower(e.effect_type) NOT LIKE '%任务%' ");
        }
        else {
            sql += QStringLiteral(
                "AND lower(trim(ifnull(e.effect_type,''))) NOT IN ('local','局部影响','局部') ");
        }
        if (!useAllSources(sourceScopes)) {
            const QStringList scopes = normalizedSources(sourceScopes);
            if (!scopes.isEmpty()) {
                QStringList placeholders;
                for (int i = 0; i < scopes.size(); ++i)
                    placeholders << QStringLiteral(":src%1").arg(i);
                sql += QStringLiteral("AND lower(trim(ifnull(fm.source,''))) IN (%1) ").arg(placeholders.join(","));
            }
        }
        sql += QStringLiteral("ORDER BY e.description");
        q.prepare(sql);
        q.bindValue(QStringLiteral(":fmid"), fmId);
        q.bindValue(QStringLiteral(":fmcode"), fmCode.isEmpty() ? fmId : fmCode);
        q.bindValue(QStringLiteral(":fmdesc"), QStringLiteral("%") + fmDescription + QStringLiteral("%"));
        if (!useAllSources(sourceScopes)) {
            const QStringList scopes = normalizedSources(sourceScopes);
            for (int i = 0; i < scopes.size(); ++i)
                q.bindValue(QStringLiteral(":src%1").arg(i), scopes.at(i).trimmed().toLower());
        }
        if (!q.exec()) {
            m_lastError = q.lastError();
            return out;
        }
        QSet<QString> seen;
        while (q.next()) {
            QString desc = q.value(0).toString().trimmed();
            if (!desc.isEmpty() && !seen.contains(desc)) {
                seen.insert(desc);
                out.append(desc);
            }
        }
        return out;
    };

    QList<QString> strict = queryDescriptions(true);
    if (!strict.isEmpty())
        return strict;
    return queryDescriptions(false);
}

QList<QString> FmLibDb::listNonLocalEffectDescriptionsForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription,
    const QStringList& sourceScopes, NonLocalEffectSuggestionKind kind) const
{
    const EffectSuggestionKind mapped = (kind == NonLocalEffectSuggestionKind::Cascading)
        ? EffectSuggestionKind::Cascading
        : EffectSuggestionKind::Final;
    return listEffectDescriptionsForFm(fmId, fmCode, fmDescription, sourceScopes, mapped);
}

QList<QString> FmLibDb::getCausesForFmId(const QString& fmId) const
{
    QList<QString> out;
    if (!isOpen() || fmId.isEmpty()) return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT cause FROM failure_mode_causes WHERE fm_id=?;"));
    q.addBindValue(fmId);
    if (!q.exec()) {
        m_lastError = q.lastError();
        return out;
    }
    while (q.next()) {
        QString s = q.value(0).toString().trimmed();
        if (!s.isEmpty()) out.append(s);
    }
    return out;
}

QStringList FmLibDb::getCauseSuggestionsFiltered(const QString& fmId,
    const QString& subsystemFilter,
    const QString& phaseFilter,
    bool enableSubsystemFilter,
    bool enablePhaseFilter,
    const QStringList& sourceScopes) const
{
    QStringList out;
    if (!isOpen()) return out;
    QString sql = QStringLiteral(
        "SELECT DISTINCT c.cause FROM failure_mode_causes c "
        "LEFT JOIN failure_mode_effects e ON e.fm_id = c.fm_id "
        "LEFT JOIN failure_modes fm ON fm.id = c.fm_id WHERE 1=1");
    if (!fmId.isEmpty())
        sql += QStringLiteral(" AND c.fm_id = :fmId");
    if (enableSubsystemFilter && !subsystemFilter.isEmpty())
        sql += QStringLiteral(" AND e.target_node = :subsys");
    if (enablePhaseFilter && !phaseFilter.isEmpty())
        sql += QStringLiteral(" AND e.mission_phase = :phase");
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        if (!scopes.isEmpty()) {
            QStringList placeholders;
            for (int i = 0; i < scopes.size(); ++i)
                placeholders << QStringLiteral(":src%1").arg(i);
            sql += QStringLiteral(" AND lower(trim(ifnull(fm.source,''))) IN (%1)").arg(placeholders.join(","));
        }
    }

    QSqlQuery q(m_db);
    q.prepare(sql);
    if (!fmId.isEmpty()) q.bindValue(QStringLiteral(":fmId"), fmId);
    if (enableSubsystemFilter && !subsystemFilter.isEmpty()) q.bindValue(QStringLiteral(":subsys"), subsystemFilter);
    if (enablePhaseFilter && !phaseFilter.isEmpty()) q.bindValue(QStringLiteral(":phase"), phaseFilter);
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        for (int i = 0; i < scopes.size(); ++i)
            q.bindValue(QStringLiteral(":src%1").arg(i), scopes.at(i).trimmed().toLower());
    }
    if (!q.exec()) {
        m_lastError = q.lastError();
        return out;
    }
    while (q.next()) {
        QString s = q.value(0).toString().trimmed();
        if (!s.isEmpty() && !out.contains(s)) out << s;
    }
    return out;
}

QList<FmLibDb::EffectRow> FmLibDb::getEffectsForFmId(const QString& fmId) const
{
    QList<EffectRow> out;
    if (!isOpen() || fmId.isEmpty()) return out;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT effect_type,description,target_node,mission_phase,severity "
        "FROM failure_mode_effects WHERE fm_id=?;"));
    q.addBindValue(fmId);
    if (!q.exec()) {
        m_lastError = q.lastError();
        return out;
    }
    while (q.next()) {
        EffectRow row;
        row.effect_type = q.value(0).toString().trimmed();
        row.description = q.value(1).toString().trimmed();
        row.target_node = q.value(2).toString().trimmed();
        row.mission_phase = q.value(3).toString().trimmed();
        row.severity = q.value(4).toInt();
        out.append(row);
    }
    return out;
}

QList<FmLibDb::EffectRow> FmLibDb::getEffectSuggestionsFiltered(const QString& fmId,
    const QString& subsystemFilter,
    const QString& phaseFilter,
    bool enableSubsystemFilter,
    bool enablePhaseFilter,
    const QStringList& sourceScopes) const
{
    QList<EffectRow> out;
    if (!isOpen()) return out;
    QString sql = QStringLiteral(
        "SELECT DISTINCT e.effect_type,e.description,e.severity FROM failure_mode_effects e "
        "JOIN failure_modes fm ON fm.id = e.fm_id WHERE 1=1");
    if (!fmId.isEmpty())
        sql += QStringLiteral(" AND fm_id = :fmId");
    if (enableSubsystemFilter && !subsystemFilter.isEmpty())
        sql += QStringLiteral(" AND e.target_node = :subsys");
    if (enablePhaseFilter && !phaseFilter.isEmpty())
        sql += QStringLiteral(" AND e.mission_phase = :phase");
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        if (!scopes.isEmpty()) {
            QStringList placeholders;
            for (int i = 0; i < scopes.size(); ++i)
                placeholders << QStringLiteral(":src%1").arg(i);
            sql += QStringLiteral(" AND lower(trim(ifnull(fm.source,''))) IN (%1)").arg(placeholders.join(","));
        }
    }

    QSqlQuery q(m_db);
    q.prepare(sql);
    if (!fmId.isEmpty()) q.bindValue(QStringLiteral(":fmId"), fmId);
    if (enableSubsystemFilter && !subsystemFilter.isEmpty()) q.bindValue(QStringLiteral(":subsys"), subsystemFilter);
    if (enablePhaseFilter && !phaseFilter.isEmpty()) q.bindValue(QStringLiteral(":phase"), phaseFilter);
    if (!useAllSources(sourceScopes)) {
        const QStringList scopes = normalizedSources(sourceScopes);
        for (int i = 0; i < scopes.size(); ++i)
            q.bindValue(QStringLiteral(":src%1").arg(i), scopes.at(i).trimmed().toLower());
    }
    if (!q.exec()) {
        m_lastError = q.lastError();
        return out;
    }
    while (q.next()) {
        EffectRow row;
        row.effect_type = q.value(0).toString().trimmed();
        row.description = q.value(1).toString().trimmed();
        row.severity = q.value(2).toInt();
        if (!row.description.isEmpty())
            out.append(row);
    }
    return out;
}

namespace {

bool isAutoDerivedFmLibKey(const QString& key)
{
    return key.startsWith(QStringLiteral("auto_hfm_"))
        || key.startsWith(QStringLiteral("auto_hfe_"))
        || key.startsWith(QStringLiteral("auto_cause_"))
        || key.startsWith(QStringLiteral("auto_fe_"));
}

bool isPlaceholderFmLibEntry(const QString& id, const QString& code, const QString& description)
{
    const QString desc = description.trimmed();
    if (desc.isEmpty() || desc == QStringLiteral("未命名"))
        return true;
    const QString idTrim = id.trimmed();
    const QString codeTrim = code.trimmed();
    if (isAutoDerivedFmLibKey(idTrim) || isAutoDerivedFmLibKey(codeTrim))
        return true;
    return false;
}

} // namespace

bool FmLibDb::deleteFailureModeById(const QString& fmId)
{
    if (!isOpen() || fmId.trimmed().isEmpty())
        return false;
    const QString id = fmId.trimmed();
    if (!m_db.transaction()) {
        m_lastError = m_db.lastError();
        return false;
    }
    auto execBind = [this, &id](const char* sql) -> bool {
        QSqlQuery q(m_db);
        q.prepare(QString::fromLatin1(sql));
        q.addBindValue(id);
        if (!q.exec()) {
            m_lastError = q.lastError();
            return false;
        }
        return true;
    };
    if (!execBind("DELETE FROM failure_mode_causes WHERE fm_id = ?;")
        || !execBind("DELETE FROM failure_mode_effects WHERE fm_id = ?;")
        || !execBind("DELETE FROM failure_modes WHERE id = ?;")) {
        m_db.rollback();
        return false;
    }
    if (!m_db.commit()) {
        m_lastError = m_db.lastError();
        return false;
    }
    return true;
}

int FmLibDb::deletePlaceholderFailureModes()
{
    if (!isOpen())
        return 0;
    const QList<QVariantMap> rows = listAllFailureModes();
    QStringList toRemove;
    toRemove.reserve(rows.size());
    for (const QVariantMap& row : rows) {
        const QString id = row.value(QStringLiteral("id")).toString();
        const QString code = row.value(QStringLiteral("code")).toString();
        const QString desc = row.value(QStringLiteral("description")).toString();
        if (isPlaceholderFmLibEntry(id, code, desc))
            toRemove.append(id.trimmed());
    }
    int removed = 0;
    for (const QString& id : toRemove) {
        if (!id.isEmpty() && deleteFailureModeById(id))
            ++removed;
    }
    return removed;
}

bool FmLibDb::clearFailureModeContentTables()
{
    if (!isOpen())
        return false;
    if (!m_db.transaction()) {
        m_lastError = m_db.lastError();
        return false;
    }
    auto execSql = [this](const char* sql) -> bool {
        QSqlQuery q(m_db);
        if (!q.exec(QString::fromLatin1(sql))) {
            m_lastError = q.lastError();
            return false;
        }
        return true;
    };
    // 先子表后主表；不碰 measure_library / fm_lib_*
    if (!execSql("DELETE FROM failure_mode_causes;")
        || !execSql("DELETE FROM failure_mode_effects;")
        || !execSql("DELETE FROM failure_modes;")) {
        m_db.rollback();
        return false;
    }
    if (!m_db.commit()) {
        m_lastError = m_db.lastError();
        return false;
    }
    return true;
}

bool FmLibDb::insertFmIfNotExists(const QString& id, const QString& code, const QString& description,
    int severity, int occurrence, int detection, int rpn,
    const QString& source)
{
    if (!isOpen() || id.isEmpty()) return false;
    if (!findExistingFmId(id, code, description).isEmpty())
        return false; // 已存在（id/code 或描述相同），未插入

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO failure_modes(id,code,description,severity,occurrence,detection,rpn,risk_level,"
        "local_effect,mission_effect,detection_method,compensating_actions,component_type,created_time,last_modified_time,source)"
        " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,datetime('now'),datetime('now'),?);"));
    q.addBindValue(id);
    q.addBindValue(code.isEmpty() ? id : code);
    q.addBindValue(description);
    q.addBindValue(severity);
    q.addBindValue(occurrence);
    q.addBindValue(detection);
    q.addBindValue(rpn);
    q.addBindValue(QString());
    q.addBindValue(QString());
    q.addBindValue(QString());
    q.addBindValue(QString());
    q.addBindValue(QString());
    q.addBindValue(QString());
    q.addBindValue(source);
    if (!q.exec()) {
        m_lastError = q.lastError();
        return false;
    }
    return true;
}

QString FmLibDb::findExistingFmId(const QString& id, const QString& code, const QString& description) const
{
    if (!isOpen())
        return {};

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id FROM failure_modes WHERE code=? OR id=? LIMIT 1;"));
    q.addBindValue(code.isEmpty() ? id : code);
    q.addBindValue(id);
    if (q.exec() && q.next())
        return q.value(0).toString();

    const QString descNorm = description.trimmed().simplified();
    if (descNorm.isEmpty())
        return {};

    // 描述规范化精确查重（大小写不敏感）
    QSqlQuery q2(m_db);
    q2.prepare(QStringLiteral(
        "SELECT id FROM failure_modes "
        "WHERE LOWER(TRIM(REPLACE(REPLACE(description, char(9), ' '), char(10), ' '))) "
        "= LOWER(?) LIMIT 1;"));
    q2.addBindValue(descNorm.toLower());
    if (q2.exec() && q2.next())
        return q2.value(0).toString();

    // 再扫一遍做空白折叠后的相等（SQLite REPLACE 对多空格有限）
    QSqlQuery q3(m_db);
    if (q3.exec(QStringLiteral("SELECT id, description FROM failure_modes WHERE description IS NOT NULL"))) {
        while (q3.next()) {
            const QString ex = q3.value(1).toString().trimmed().simplified();
            if (!ex.isEmpty() && ex.compare(descNorm, Qt::CaseInsensitive) == 0)
                return q3.value(0).toString();
        }
    }
    return {};
}

void FmLibDb::insertCause(const QString& fmId, const QString& cause)
{
    if (!isOpen() || fmId.isEmpty() || cause.trimmed().isEmpty()) return;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT INTO failure_mode_causes(fm_id,cause) VALUES(?,?);"));
    q.addBindValue(fmId);
    q.addBindValue(cause.trimmed());
    if (!q.exec())
        m_lastError = q.lastError();
}

void FmLibDb::insertOrReplaceEffect(const QString& fmId, const QString& effectType,
    const QString& description, const QString& targetNode, const QString& missionPhase, int severity)
{
    if (!isOpen() || fmId.isEmpty()) return;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO failure_mode_effects(fm_id,effect_type,description,target_node,mission_phase,severity)"
        " VALUES(?,?,?,?,?,?);"));
    q.addBindValue(fmId);
    q.addBindValue(effectType);
    q.addBindValue(description);
    q.addBindValue(targetNode);
    q.addBindValue(missionPhase);
    q.addBindValue(severity);
    if (!q.exec())
        m_lastError = q.lastError();
}

bool FmLibDb::ensureTables() const
{
    if (!isOpen()) return false;
    const char* ddl[] = {
        ddlFailureModes,
        ddlCauses,
        ddlEffects,
        ddlMeasureLibrary,
        ddlFmLibComponent,
        ddlFmLibFaultCatalog,
        ddlFmLibSevereDegree,
        ddlFmLibProbabilityLevel,
        ddlFmLibRiskIndexMatrix,
        ddlFmLibRiskAcceptCriteria,
        ddlFmLibTerm
    };
    for (const char* sql : ddl) {
        QSqlQuery q(m_db);
        if (!q.exec(QString::fromLatin1(sql))) {
            m_lastError = q.lastError();
            return false;
        }
    }
    return seedCaRiskLibraryIfEmpty();
}

bool FmLibDb::seedCaRiskLibraryIfEmpty() const
{
    if (!isOpen()) return false;

    auto insertSevere = [this](const QString& type, const QString& name, const QString& score) -> bool {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO fm_lib_severe_degree(TYPE,NAME,SCORE) VALUES(?,?,?)"));
        q.addBindValue(type);
        q.addBindValue(name);
        q.addBindValue(score);
        if (!q.exec()) {
            m_lastError = q.lastError();
            return false;
        }
        return true;
    };
    auto insertProb = [this](const QString& score, const QString& describe, double low, double high) -> bool {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO fm_lib_probability_level(SCORE,DESCRIBE,LOWVALUE,HIGHVALUE) VALUES(?,?,?,?)"));
        q.addBindValue(score);
        q.addBindValue(describe);
        q.addBindValue(low);
        q.addBindValue(high);
        if (!q.exec()) {
            m_lastError = q.lastError();
            return false;
        }
        return true;
    };
    auto insertMatrix = [this](const QString& prob, const QString& severe, int index) -> bool {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO fm_lib_risk_index_matrix(PROB_LEVEL,SEVERE_TYPE,RISK_INDEX) VALUES(?,?,?)"));
        q.addBindValue(prob);
        q.addBindValue(severe);
        q.addBindValue(index);
        if (!q.exec()) {
            m_lastError = q.lastError();
            return false;
        }
        return true;
    };
    auto insertCriteria = [this](int low, int high, const QString& describe) -> bool {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO fm_lib_risk_accept_criteria(INDEX_LOW,INDEX_HIGH,DESCRIBE) VALUES(?,?,?)"));
        q.addBindValue(low);
        q.addBindValue(high);
        q.addBindValue(describe);
        if (!q.exec()) {
            m_lastError = q.lastError();
            return false;
        }
        return true;
    };

    // 严酷度等级.xlsx → TYPE / NAME / SCORE(1–4)
    {
        const int n = tableRowCount(m_db, QStringLiteral("fm_lib_severe_degree"), &m_lastError);
        if (n < 0)
            return false;
        if (n == 0) {
            if (!insertSevere(QString::fromUtf8("I(灾难的)"),
                    QString::fromUtf8(
                        "a)机毁人亡；\n"
                        "b)非预期的严重、不可逆的环境损害，不包括因炸弹毁伤导致的环境破坏。"),
                    QStringLiteral("1")))
                return false;
            if (!insertSevere(QString::fromUtf8("Ⅱ(致命的)"),
                    QString::fromUtf8(
                        "a)引起人员的严重伤害，指飞行员、地面使用保障人员重大伤残的情况；\n"
                        "b)任务失败，包括炸弹的毁伤效能未达到、主要作战性能(如命中精度)未达到、挂飞期间带弹返回等情况；\n"
                        "c)重大经济损失、设备设施严重损坏，包括载机损坏、地面配套设备设施因炸弹损毁等情况；\n"
                        "d)非预期的较严重的环境损害，不包括因炸弹毁伤导致的环境破坏。"),
                    QStringLiteral("2")))
                return false;
            if (!insertSevere(QString::fromUtf8("Ⅲ(中等的)"),
                    QString::fromUtf8(
                        "a)引起人员的轻度伤害，指飞行员、地面使用保障人员遭受轻伤，经治疗后可康复的情况；\n"
                        "b)任务延误或降级，包括因故障导致作战任务未按期执行、作战模式降级(如制导控制降级)等情况；\n"
                        "c)一定的经济损失、设备设施轻度损坏；\n"
                        "d)非预期的中等程度的环境损害，不包括因炸弹毁伤导致的环境破坏。"),
                    QStringLiteral("3")))
                return false;
            if (!insertSevere(QString::fromUtf8("IV(轻度的)"),
                    QString::fromUtf8(
                        "a)人员轻微伤，基本可忽略或不做处理的情况；\n"
                        "b)经济损失或设备设施损坏很小，对任务执行无影响。"),
                    QStringLiteral("4")))
                return false;
        }
    }

    // 危险可能性等级.xlsx：相对总故障概率阈值 → LOW < Pm <= HIGH
    {
        const int n = tableRowCount(m_db, QStringLiteral("fm_lib_probability_level"), &m_lastError);
        if (n < 0)
            return false;
        if (n == 0) {
            if (!insertProb(QStringLiteral("A"), QString::fromUtf8("经常发生"), 0.2, 1.0))
                return false;
            if (!insertProb(QStringLiteral("B"), QString::fromUtf8("有时发生"), 0.1, 0.2))
                return false;
            if (!insertProb(QStringLiteral("C"), QString::fromUtf8("偶然发生"), 0.01, 0.1))
                return false;
            if (!insertProb(QStringLiteral("D"), QString::fromUtf8("很少发生"), 0.001, 0.01))
                return false;
            if (!insertProb(QStringLiteral("E"), QString::fromUtf8("极少发生"), 0.0, 0.001))
                return false;
        }
    }

    // 风险评价指数矩阵.xlsx：A–E × I–IV → 1–20
    {
        const int n = tableRowCount(m_db, QStringLiteral("fm_lib_risk_index_matrix"), &m_lastError);
        if (n < 0)
            return false;
        if (n == 0) {
            const QString severeCols[] = {
                QString::fromUtf8("I(灾难的)"),
                QString::fromUtf8("Ⅱ(致命的)"),
                QString::fromUtf8("Ⅲ(中等的)"),
                QString::fromUtf8("IV(轻度的)")
            };
            const QString probRows[] = {
                QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"),
                QStringLiteral("D"), QStringLiteral("E")
            };
            const int indices[5][4] = {
                { 1, 3, 7, 13 },
                { 2, 5, 9, 16 },
                { 4, 6, 11, 18 },
                { 8, 10, 14, 19 },
                { 12, 15, 17, 20 },
            };
            for (int i = 0; i < 5; ++i) {
                for (int j = 0; j < 4; ++j) {
                    if (!insertMatrix(probRows[i], severeCols[j], indices[i][j]))
                        return false;
                }
            }
        }
    }

    // 风险评价准则.xlsx
    {
        const int n = tableRowCount(m_db, QStringLiteral("fm_lib_risk_accept_criteria"), &m_lastError);
        if (n < 0)
            return false;
        if (n == 0) {
            if (!insertCriteria(1, 5,
                    QString::fromUtf8("不可接受，必须采取措施予以消除或降低，使其达到可接受的程度")))
                return false;
            if (!insertCriteria(6, 9,
                    QString::fromUtf8("有条件的接受，并采取针对性的措施")))
                return false;
            if (!insertCriteria(10, 17,
                    QString::fromUtf8("经评审或审批后可接受")))
                return false;
            if (!insertCriteria(18, 20, QString::fromUtf8("可接受")))
                return false;
        }
    }

    return true;
}

QList<FmLibDb::MeasureRow> FmLibDb::listMeasures() const
{
    QList<MeasureRow> out;
    if (!isOpen()) return out;
    ensureTables();
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT id, description, type, detection FROM measure_library ORDER BY created_at DESC, description;"))) {
        m_lastError = q.lastError();
        return out;
    }
    while (q.next()) {
        MeasureRow row;
        row.id = q.value(0).toString();
        row.description = q.value(1).toString();
        row.type = q.value(2).toInt();
        row.detection = q.value(3).toInt();
        out.append(row);
    }
    return out;
}

bool FmLibDb::insertMeasure(const QString& id, const QString& description, int type, int detection)
{
    if (!isOpen() || id.isEmpty() || description.isEmpty()) return false;
    ensureTables();
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO measure_library (id, description, type, detection, created_at) VALUES (?, ?, ?, ?, datetime('now'));"));
    q.addBindValue(id);
    q.addBindValue(description);
    q.addBindValue(type);
    q.addBindValue(detection);
    if (!q.exec()) {
        m_lastError = q.lastError();
        return false;
    }
    return true;
}
