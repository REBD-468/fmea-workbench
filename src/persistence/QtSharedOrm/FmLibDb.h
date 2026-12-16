#pragma once

#include "QtSharedOrmGlobal.h"
#include <QString>
#include <QStringList>
#include <QList>
#include <QHash>
#include <QVariantMap>
#include <QSqlDatabase>
#include <QSqlError>

// 故障模式库（failure_modes.db）统一访问接口
// 由 QtSharedOrm 管理连接与表结构，调用方通过 open(dbPath) 后使用各查询/写入接口
class QTSHAREDORM_EXPORT FmLibDb
{
public:
    static FmLibDb& instance();

    /**
     * 故障模式库默认路径：优先 {应用程序目录}/failure_modes.db；
     * 不存在时写日志并退回 samplePath/system/failure_modes.db。
     */
    static QString defaultDatabasePath();

    FmLibDb(const FmLibDb&) = delete;
    FmLibDb& operator=(const FmLibDb&) = delete;

    // 使用指定路径打开故障模式库（独立于 OrmManager 的项目库连接）
    bool open(const QString& dbPath);
    void close();
    bool isOpen() const;
    QSqlDatabase database() const;
    QString lastErrorText() const;

    // 确保 failure_modes / failure_mode_causes / failure_mode_effects / measure_library 及
    // fm_lib_*（基础库：元器件/严酷度/概率等级/术语/简故障目录/风险矩阵与准则）表存在；
    // 严酷度/概率/风险相关表为空时按 GJB/CA 参考表（docs 四份 xlsx）灌入默认行。
    bool ensureTables() const;

    /** 若严酷度/概率等级/风险矩阵/风险准则表为空，按 docs 四份 xlsx 写入默认数据 */
    bool seedCaRiskLibraryIfEmpty() const;

    // ---- 故障模式主表 ----
    // 按 code 查 fm id
    QString findFmIdByCode(const QString& code) const;
    // 故障模式描述列表（用于自动完成），可选按 target_node/mission_phase 过滤（通过 failure_mode_effects）
    QStringList loadFailureModeDescriptions(QHash<QString, QString>& descToCode,
        const QString& subsystemFilter,
        const QString& phaseFilter,
        bool enableSubsystemFilter,
        bool enablePhaseFilter,
        const QStringList& sourceScopes = QStringList()) const;
    // 列表全部 failure_modes 行（FMLibView 等用），每行 QVariantMap 字段名->值
    QList<QVariantMap> listAllFailureModes() const;
    QStringList listAllSources() const;

    // ---- 原因 ----
    // 按 fm_id 或 code/description 模糊匹配得到原因列表（用于 FC 卡片建议）
    QList<QString> listCausesForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription) const;
    QList<QString> listCausesForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription, const QStringList& sourceScopes) const;
    // 按 fm_id 或 code/description 模糊匹配得到影响描述（局部/递推/最终），用于 FE 智能关联
    enum class EffectSuggestionKind { Local, Cascading, Final };
    QList<QString> listEffectDescriptionsForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription,
        const QStringList& sourceScopes, EffectSuggestionKind kind) const;
    /** @deprecated 请使用 listEffectDescriptionsForFm */
    enum class NonLocalEffectSuggestionKind { Cascading, Final };
    QList<QString> listNonLocalEffectDescriptionsForFm(const QString& fmId, const QString& fmCode, const QString& fmDescription,
        const QStringList& sourceScopes, NonLocalEffectSuggestionKind kind) const;
    // 按 fm_id 查原因列表
    QList<QString> getCausesForFmId(const QString& fmId) const;
    // 推荐原因：可选按 target_node/mission_phase 过滤
    QStringList getCauseSuggestionsFiltered(const QString& fmId,
        const QString& subsystemFilter,
        const QString& phaseFilter,
        bool enableSubsystemFilter,
        bool enablePhaseFilter,
        const QStringList& sourceScopes = QStringList()) const;

    // ---- 影响 ----
    struct EffectRow {
        EffectRow() = default;
        QString effect_type;
        QString description;
        QString target_node;
        QString mission_phase;
        int severity = 0;
    };
    QList<EffectRow> getEffectsForFmId(const QString& fmId) const;
    // 推荐影响（用于弹窗选择）
    QList<EffectRow> getEffectSuggestionsFiltered(const QString& fmId,
        const QString& subsystemFilter,
        const QString& phaseFilter,
        bool enableSubsystemFilter,
        bool enablePhaseFilter,
        const QStringList& sourceScopes = QStringList()) const;

    // ---- 写入（仅当 fm 不存在时插入；原因/影响可重复插入或 REPLACE） ----
    // 插入一条 failure_modes，若 code/id 已存在，或描述规范化后相同，则不插入；返回是否插入了新行
    bool insertFmIfNotExists(const QString& id, const QString& code, const QString& description,
        int severity, int occurrence, int detection, int rpn,
        const QString& source = QStringLiteral("用户编辑"));
    /**
     * 查重：按 id/code 精确匹配，或按描述规范化后精确匹配。
     * @return 已存在记录的 id；无则空串
     */
    QString findExistingFmId(const QString& id, const QString& code, const QString& description) const;
    void insertCause(const QString& fmId, const QString& cause);
    void insertOrReplaceEffect(const QString& fmId, const QString& effectType,
        const QString& description, const QString& targetNode, const QString& missionPhase, int severity);

    // ---- 措施库 measure_library ----
    struct MeasureRow {
        MeasureRow() = default;
        QString id;
        QString description;
        int type = 0;
        int detection = 10;
    };
    QList<MeasureRow> listMeasures() const;
    bool insertMeasure(const QString& id, const QString& description, int type, int detection);

    /** 删除一条故障模式及其原因/影响子表记录 */
    bool deleteFailureModeById(const QString& fmId);
    /** 删除库中占位/自动链类故障模式（空描述、未命名、auto_hfm_* 等），返回删除条数 */
    int deletePlaceholderFailureModes();
    /**
     * 清空故障模式内容表（failure_modes / causes / effects），保留措施库与 fm_lib_* 基础表。
     * 用于「从项目导出独立故障模式库」时保证目标库仅含本次写入内容。
     */
    bool clearFailureModeContentTables();

private:
    FmLibDb() = default;
    static constexpr const char* kConnName = "fmlib_db";
    static constexpr const char* kTableFailureModes = "failure_modes";
    static constexpr const char* kTableCauses = "failure_mode_causes";
    static constexpr const char* kTableEffects = "failure_mode_effects";
    static constexpr const char* kTableMeasureLibrary = "measure_library";

    mutable QSqlError m_lastError;
    QSqlDatabase m_db;
    QString m_dbFilePath;
};

