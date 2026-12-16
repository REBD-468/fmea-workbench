#include "FmeaFmSeverityAggregation.h"
#include "FMEA.h"

#include <algorithm>
#include <sstream>

namespace {

int clampSeverity(int s)
{
    if (s < 1)
        return 0;
    if (s > 10)
        return 10;
    return s;
}

bool isLockedAttrTruthy(const std::string& v)
{
    return v == "1" || v == "true" || v == "TRUE";
}

void considerSeverity(int s, int& best)
{
    s = clampSeverity(s);
    if (s > 0)
        best = std::max(best, s);
}

int maxFromUserEffects(const FailureEvent& fm, const std::string& phaseId)
{
    int best = 0;
    for (const std::shared_ptr<FailureEffect>& effectPtr : fm.effects) {
        if (!effectPtr || FailureEffect::isMissionSyncedEffect(*effectPtr))
            continue;
        considerSeverity(effectPtr->effectiveSeverity(phaseId), best);
    }
    return best;
}

int maxFromHierarchyEffects(const FailureEvent& fm, const std::string& phaseId)
{
    int best = 0;
    for (const std::shared_ptr<FailureEffect>& effectPtr : fm.effects) {
        if (!effectPtr || !FailureEffect::isMissionHierarchyEffect(*effectPtr))
            continue;
        considerSeverity(effectPtr->effectiveSeverity(phaseId), best);
    }
    return best;
}

int maxFromLinkedChildFms(const std::vector<std::string>& linkedChildFmIds,
    ResolveChildFmFn resolveChildFm,
    const std::string& phaseId)
{
    if (!resolveChildFm)
        return 0;
    int best = 0;
    for (const std::string& childId : linkedChildFmIds) {
        if (childId.empty())
            continue;
        const FailureEvent* child = resolveChildFm(childId);
        if (!child)
            continue;
        if (!phaseId.empty()) {
            const auto it = child->sod.phaseSeverity.find(phaseId);
            if (it != child->sod.phaseSeverity.end())
                considerSeverity(it->second, best);
        }
        considerSeverity(child->sod.severity, best);
    }
    return best;
}

int aggregateForPhase(const FailureEvent& fm,
    const FmSeverityAggregationPolicy& policy,
    const std::vector<std::string>& linkedChildFmIds,
    ResolveChildFmFn resolveChildFm,
    const std::string& phaseId)
{
    switch (policy.rule) {
    case FmSeverityAggregationRule::CustomGlobal:
        return clampSeverity(policy.customSeverity);
    case FmSeverityAggregationRule::MaxFromHierarchyEffects:
        return maxFromHierarchyEffects(fm, phaseId);
    case FmSeverityAggregationRule::MaxFromLinkedChildFm:
        return maxFromLinkedChildFms(linkedChildFmIds, resolveChildFm, phaseId);
    case FmSeverityAggregationRule::MaxFromUserEffects:
    default:
        return maxFromUserEffects(fm, phaseId);
    }
}

std::string buildApplyRationale(const FmSeverityAggregationPolicy& policy, int value)
{
    std::ostringstream oss;
    oss << describeFmSeverityAggregationRule(policy.rule, policy.customSeverity) << "，S=" << value;
    return oss.str();
}

} // namespace

bool isFmSeverityManualLocked(const FailureEvent& fm)
{
    const auto it = fm.attributes.find(FailureEventAttributeKeys::kFmeaSeverityManualLocked);
    return it != fm.attributes.end() && isLockedAttrTruthy(it->second);
}

void setFmSeverityManualLocked(FailureEvent& fm, bool locked)
{
    if (locked)
        fm.attributes[FailureEventAttributeKeys::kFmeaSeverityManualLocked] = "1";
    else
        fm.attributes.erase(FailureEventAttributeKeys::kFmeaSeverityManualLocked);
}

FmAggregatedSeverityPreview previewFmAggregatedSeverity(
    const FailureEvent& fm,
    const FmSeverityAggregationPolicy& policy,
    const std::vector<std::string>& linkedChildFmIds,
    ResolveChildFmFn resolveChildFm,
    const std::string& phaseId)
{
    FmAggregatedSeverityPreview out;
    out.usedCustomRule = (policy.rule == FmSeverityAggregationRule::CustomGlobal);
    out.severity = aggregateForPhase(fm, policy, linkedChildFmIds, resolveChildFm, phaseId);
    out.hasValue = out.severity > 0;
    return out;
}

void applyFmAggregatedSeverity(
    FailureEvent& fm,
    const FmSeverityAggregationPolicy& policy,
    const std::vector<std::string>& linkedChildFmIds,
    ResolveChildFmFn resolveChildFm,
    const std::vector<std::string>& phaseIds)
{
    if (isFmSeverityManualLocked(fm))
        return;
    const int globalS = aggregateForPhase(fm, policy, linkedChildFmIds, resolveChildFm, std::string());
    if (globalS > 0)
        fm.setSeverity(globalS, buildApplyRationale(policy, globalS));
    for (const std::string& phaseId : phaseIds) {
        if (phaseId.empty())
            continue;
        const int phaseS = aggregateForPhase(fm, policy, linkedChildFmIds, resolveChildFm, phaseId);
        if (phaseS > 0)
            fm.setPhaseSeverity(phaseId, phaseS, buildApplyRationale(policy, phaseS));
    }
}

std::string describeFmSeverityAggregationRule(FmSeverityAggregationRule rule, int customSeverity)
{
    switch (rule) {
    case FmSeverityAggregationRule::MaxFromHierarchyEffects:
        return "max(Mission 层级递推 FE)";
    case FmSeverityAggregationRule::MaxFromLinkedChildFm:
        return "max(关联子 FM 的 S)";
    case FmSeverityAggregationRule::CustomGlobal:
        return std::string("自定义 S（全局）=") + std::to_string(clampSeverity(customSeverity));
    case FmSeverityAggregationRule::MaxFromUserEffects:
    default:
        return "max(用户建模 FE)";
    }
}

FmSeverityAggregationPolicy policyFromLegacySettings(int legacyMode,
    int legacyCustom,
    bool legacyIncludeHierarchy,
    bool legacyIncludeChildFm)
{
    FmSeverityAggregationPolicy policy;
    policy.customSeverity = clampSeverity(legacyCustom);
    if (legacyMode == 1)
        policy.rule = FmSeverityAggregationRule::CustomGlobal;
    else if (legacyIncludeHierarchy)
        policy.rule = FmSeverityAggregationRule::MaxFromHierarchyEffects;
    else if (legacyIncludeChildFm)
        policy.rule = FmSeverityAggregationRule::MaxFromLinkedChildFm;
    else
        policy.rule = FmSeverityAggregationRule::MaxFromUserEffects;
    return policy;
}
