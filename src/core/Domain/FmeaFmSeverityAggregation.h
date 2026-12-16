#pragma once

#include "core_global.h"
#include <functional>
#include <string>
#include <vector>

class FailureEvent;

/**
 * 父 FM 严酷度 S 聚合规则（全局；AppSettings 仅存 rule/custom 整数，由 Workbench 插件解析；互斥）。
 *
 * 每个 FM 的 sod.severity 由当前规则计算得到唯一值；底栏手工改 S 后该 FM 标记为手工锁定，
 * 不再被聚合覆盖，直至用户清除锁定（后续可做）。
 *
 * MaxFromUserEffects：仅用户建模 FE（effectProvenance=user）取 max。
 * MaxFromHierarchyEffects：仅 Mission 层级递推 FE（effectProvenance=missionHierarchy）取 max。
 * MaxFromLinkedChildFm：关联子 FM（linkedChildFmIds）的 sod.severity 取 max。
 * CustomGlobal：全局自定义标量（AppSettings，非单 FM 字段）。
 */
enum class FmSeverityAggregationRule {
    MaxFromUserEffects = 0,
    MaxFromHierarchyEffects = 1,
    MaxFromLinkedChildFm = 2,
    CustomGlobal = 3,
};

struct CORE_EXPORT FmSeverityAggregationPolicy {
    FmSeverityAggregationRule rule = FmSeverityAggregationRule::MaxFromUserEffects;
    int customSeverity = 1;

    FmSeverityAggregationPolicy() = default;
};

struct CORE_EXPORT FmAggregatedSeverityPreview {
    int severity = 0;
    bool hasValue = false;
    bool usedCustomRule = false;
};

using ResolveChildFmFn = std::function<const FailureEvent*(const std::string& fmId)>;

CORE_EXPORT bool isFmSeverityManualLocked(const FailureEvent& fm);
CORE_EXPORT void setFmSeverityManualLocked(FailureEvent& fm, bool locked);

CORE_EXPORT FmAggregatedSeverityPreview previewFmAggregatedSeverity(
    const FailureEvent& fm,
    const FmSeverityAggregationPolicy& policy,
    const std::vector<std::string>& linkedChildFmIds,
    ResolveChildFmFn resolveChildFm,
    const std::string& phaseId = std::string());

CORE_EXPORT void applyFmAggregatedSeverity(
    FailureEvent& fm,
    const FmSeverityAggregationPolicy& policy,
    const std::vector<std::string>& linkedChildFmIds,
    ResolveChildFmFn resolveChildFm,
    const std::vector<std::string>& phaseIds = {});

CORE_EXPORT std::string describeFmSeverityAggregationRule(FmSeverityAggregationRule rule, int customSeverity = 1);

CORE_EXPORT FmSeverityAggregationPolicy policyFromLegacySettings(int legacyMode,
    int legacyCustom,
    bool legacyIncludeHierarchy,
    bool legacyIncludeChildFm);
