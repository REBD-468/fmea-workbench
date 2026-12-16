#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QSet>
#include "core/Domain/FmeaSeverityScale.h"

class FailureEvent;

/** 完整性项严重级别：Error 阻断分析，Warning 仅提示。 */
enum class FmeaIntegrityLevel {
    Error,
    Warning
};

/** 问题落点：用于树定位与 FE/FC 卡片高亮。 */
enum class FmeaIntegrityTargetKind {
    Fm,
    Fc,
    Fe
};

/** 单条完整性检查结果。 */
struct FmeaIntegrityItem {
    FmeaIntegrityItem() = default;
    FmeaIntegrityItem(FmeaIntegrityLevel lvl,
        const QString& cat,
        const QString& id,
        const QString& subj,
        const QString& msg)
        : level(lvl)
        , category(cat)
        , eventId(id)
        , subject(subj)
        , message(msg)
    {
    }

    FmeaIntegrityLevel level = FmeaIntegrityLevel::Warning;
    FmeaIntegrityTargetKind targetKind = FmeaIntegrityTargetKind::Fm;
    QString category;
    /** 内部定位用（不在 UI 展示）：问题直接关联的 FailureEvent id。 */
    QString eventId;
    /** 左侧 FM 树定位用：所属根故障模式 id。 */
    QString rootFmId;
    /** FE 卡片匹配键（effectDisplayText）；FM/FC 为空。 */
    QString effectKey;
    /** UI 展示：所属根故障模式编号（failure_mode_code，缺省时用 id；检查表序号列不再用此字段）。 */
    QString code;
    /** UI 展示：故障模式所属组成节点名称。 */
    QString ownerName;
    /** UI 展示：所属任务阶段名称（全阶段检查时显示为「任务名称」列）。 */
    QString phaseTaskName;
    /** 所属阶段号（根 FM 的 phaseNumber；无法解析时为 -1）。 */
    int phaseNumber = -1;
    /** UI 展示：故障模式 / 故障原因 / 失效影响 文本。 */
    QString subject;
    QString message;
};

/** 完整性检查汇总（阶段 FMEA / 任务 FMEA 运行前调用）。 */
struct FmeaIntegrityResult {
    FmeaIntegrityResult() = default;

    /** 无 Error 级项时为 true。 */
    bool passed() const { return blockingErrorCount == 0; }
    int blockingErrorCount{0};
    int warningCount{0};
    QList<FmeaIntegrityItem> items;
    /** <0 表示全阶段；>=0 表示仅检查该阶段号。 */
    int scopedPhaseNumber{-1};
    /** 单阶段检查时的阶段显示名；全阶段为空。 */
    QString scopedPhaseName;
};

/**
 * 运行前完整性检查：auto_hfm 为 Error；用户根 FM 须有用户 FE 并通过 validateSOD/阶段校验；未评审不阻塞。
 * @param missionHasPhases 项目是否配置任务剖面（影响阶段号校验）
 * @param knownPhaseNumbers 任务剖面中合法阶段索引集合（范围检查时可仅含单阶段）
 * @param scopePhaseNumber >=0 时仅检查该阶段的失效事件；<0 检查全部
 * @param requireValidLambda true 时（FM 树 CA 列）强制要求有效 λ/FIT，不能仅用手工 O 代替
 */
FmeaIntegrityResult evaluateFmeaIntegrity(const QList<FailureEvent*>& events,
    bool missionHasPhases,
    const QSet<int>& knownPhaseNumbers,
    const QStringList& phaseIdKeys = QStringList(),
    int scopePhaseNumber = -1,
    const FmeaSeverityScale& severityScale = FmeaSeverityScale::gjbZ1391(),
    bool requireValidLambda = false,
    bool militaryAnalysisTrack = false);

/**
 * 单项复查：仅检查当前定位卡片对应范围（不扫全部故障模式）。
 * - Fc：军工验危险可能性 A–E；SOD 验 O/D
 * - Fe：仅该失效影响卡
 * - Fm：仅该根故障模式（含其 FE/FC/SOD，不含其它根 FM）
 */
FmeaIntegrityResult evaluateFmeaIntegrityForFocus(const QList<FailureEvent*>& events,
    bool missionHasPhases,
    const QSet<int>& knownPhaseNumbers,
    const QStringList& phaseIdKeys,
    int scopePhaseNumber,
    FmeaIntegrityTargetKind targetKind,
    const QString& rootFmId,
    const QString& eventId,
    const QString& effectKey,
    const FmeaSeverityScale& severityScale = FmeaSeverityScale::gjbZ1391(),
    bool requireValidLambda = false,
    bool militaryAnalysisTrack = false);

Q_DECLARE_METATYPE(FmeaIntegrityItem)
