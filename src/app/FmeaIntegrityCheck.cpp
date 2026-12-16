#include "FmeaIntegrityCheck.h"

#include "core/Domain/FMEA.h"
#include "core/Domain/FmeaMilitaryRisk.h"

#include <QString>
#include <QHash>

namespace {

const char kAttrBindingRole[] = "bindingRole";
const char kBindingAutoLinked[] = "autoLinked";
const char kBindingHierarchyDerived[] = "hierarchyDerived";
const char kAttrLinkedFmId[] = "linkedFmId";
const char kAttrFmeaSodSource[] = "fmea_sod_source";
const char kSodSourceIncomplete[] = "incomplete";

QString bindingRoleOf(const FailureEvent* e)
{
    if (!e)
        return {};
    const auto it = e->attributes.find(kAttrBindingRole);
    if (it == e->attributes.end())
        return {};
    return QString::fromStdString(it->second);
}

bool isAutoLinkedBindingEvent(const FailureEvent* e)
{
    return bindingRoleOf(e).compare(QLatin1String(kBindingAutoLinked), Qt::CaseInsensitive) == 0;
}

bool isLegacyHierarchyFm(const FailureEvent* e)
{
    if (!e)
        return false;
    const QString id = QString::fromStdString(e->id);
    if (id.startsWith(QStringLiteral("auto_hfm_")))
        return true;
    return bindingRoleOf(e).compare(QLatin1String(kBindingHierarchyDerived), Qt::CaseInsensitive) == 0;
}

bool shouldSkipIntegrityNode(const FailureEvent* e)
{
    if (!e)
        return true;
    if (isAutoLinkedBindingEvent(e))
        return true;
    const QString id = QString::fromStdString(e->id);
    if (id.startsWith(QStringLiteral("auto_cause_")))
        return true;
    return false;
}

bool isUserAnalyzableRootFm(const FailureEvent* e)
{
    if (!e || e->parentEvent != nullptr)
        return false;
    if (shouldSkipIntegrityNode(e))
        return false;
    if (isLegacyHierarchyFm(e))
        return false;
    return true;
}

bool sodSourceIsIncomplete(const FailureEvent* e)
{
    if (!e)
        return false;
    const auto it = e->attributes.find(kAttrFmeaSodSource);
    if (it == e->attributes.end())
        return false;
    return QString::fromStdString(it->second).compare(QLatin1String(kSodSourceIncomplete), Qt::CaseInsensitive) == 0;
}

bool hasProbabilityInputs(const FailureEvent* e)
{
    if (!e)
        return false;
    if (e->probability > 0.0 && e->probability < 1.0)
        return true;
    if (e->lambda > 0.0)
        return true;
    // 手工发生度 O（1–10）也可作为 OR/完整性输入；界面 FC 卡片写的是 sod.occurrence
    if (e->sod.occurrence >= 1 && e->sod.occurrence <= 10)
        return true;
    return false;
}

QString trimmedDesc(const FailureEvent* e)
{
    if (!e)
        return {};
    return QString::fromStdString(e->description).trimmed();
}

QString effectDisplayText(const FailureEffect& effect)
{
    QString t = QString::fromStdString(effect.finalEffect).trimmed();
    if (t.isEmpty())
        t = QString::fromStdString(effect.localEffect).trimmed();
    if (t.isEmpty())
        t = QString::fromStdString(effect.cascadingEffect).trimmed();
    if (t.isEmpty())
        t = QString::fromStdString(effect.description).trimmed();
    if (t.isEmpty())
        t = QStringLiteral("（未命名）");
    return t;
}

/** UI 列：故障模式 / 故障原因（不展示内部 id）。 */
QString integritySubjectOf(const FailureEvent* e)
{
    if (!e)
        return QStringLiteral("—");
    const QString desc = trimmedDesc(e);
    const QString name = desc.isEmpty() ? QStringLiteral("（未命名）") : desc;
    if (e->parentEvent == nullptr)
        return QStringLiteral("故障模式：%1").arg(name);
    const QString fmDesc = trimmedDesc(e->parentEvent);
    const QString fmName = fmDesc.isEmpty() ? QStringLiteral("（未命名）") : fmDesc;
    return QStringLiteral("故障模式：%1 / 故障原因：%2").arg(fmName, name);
}

QString integritySubjectForEffect(const FailureEvent* fm, const FailureEffect& effect)
{
    const QString fmDesc = trimmedDesc(fm);
    const QString fmName = fmDesc.isEmpty() ? QStringLiteral("（未命名）") : fmDesc;
    return QStringLiteral("故障模式：%1 / 失效影响：%2").arg(fmName, effectDisplayText(effect));
}

QString rootFmIdOf(const FailureEvent* e)
{
    const FailureEvent* cur = e;
    while (cur && cur->parentEvent)
        cur = cur->parentEvent;
    return cur ? QString::fromStdString(cur->id) : QString();
}

/** 检查表「编号」列：取根故障模式的 failure_mode_code，否则用 id（跳过自动层级占位）。 */
QString integrityDisplayCodeOf(const FailureEvent* e)
{
    const FailureEvent* root = e;
    while (root && root->parentEvent)
        root = root->parentEvent;
    if (!root)
        return {};
    const auto it = root->attributes.find(std::string("failure_mode_code"));
    if (it != root->attributes.end()) {
        const QString code = QString::fromStdString(it->second).trimmed();
        if (!code.isEmpty())
            return code;
    }
    const QString id = QString::fromStdString(root->id).trimmed();
    if (id.startsWith(QStringLiteral("auto_hfm_")))
        return {};
    return id;
}

FmeaIntegrityTargetKind defaultTargetKind(const FailureEvent* e, const QString& category)
{
    if (category.compare(QStringLiteral("FE"), Qt::CaseInsensitive) == 0)
        return FmeaIntegrityTargetKind::Fe;
    if (category.compare(QStringLiteral("occurrence"), Qt::CaseInsensitive) == 0)
        return (e && e->parentEvent) ? FmeaIntegrityTargetKind::Fc : FmeaIntegrityTargetKind::Fm;
    if (category.compare(QStringLiteral("lambda"), Qt::CaseInsensitive) == 0)
        return (e && e->parentEvent) ? FmeaIntegrityTargetKind::Fc : FmeaIntegrityTargetKind::Fm;
    if (e && e->parentEvent)
        return FmeaIntegrityTargetKind::Fc;
    return FmeaIntegrityTargetKind::Fm;
}

/** SOD/phase_sod 文案 → 卡片落点：S→FE，O/D→FC，其余→按事件层级。 */
FmeaIntegrityTargetKind targetKindFromSodMessage(const FailureEvent* e, const QString& message)
{
    const QString m = message;
    // 混合提示：仅树定位，不强行点 FE/FC
    if (m.contains(QStringLiteral("高风险")))
        return FmeaIntegrityTargetKind::Fm;
    // 探测度 D → FC（控制措施/原因卡）
    if (m.contains(QStringLiteral("探测度")) || m.contains(QStringLiteral("D=1"))
        || m.contains(QStringLiteral("无任何控制措施"))
        || (m.contains(QStringLiteral("D=")) && !m.contains(QStringLiteral("O/D"))))
        return FmeaIntegrityTargetKind::Fc;
    // 频度/发生度 O → FC
    if (m.contains(QStringLiteral("频度")) || m.contains(QStringLiteral("发生度"))
        || (m.contains(QStringLiteral("O=")) && !m.contains(QStringLiteral("O/D"))))
        return FmeaIntegrityTargetKind::Fc;
    // 严酷度 S / 与 FE 汇总 → FE（兼容旧文案「严重度」）
    if (m.contains(QStringLiteral("严酷度")) || m.contains(QStringLiteral("严重度"))
        || m.contains(QStringLiteral("S="))
        || m.contains(QStringLiteral("失效影响")) || m.contains(QStringLiteral("从 FE")))
        return FmeaIntegrityTargetKind::Fe;
    if (e && e->parentEvent)
        return FmeaIntegrityTargetKind::Fc;
    return FmeaIntegrityTargetKind::Fm;
}

void pushItem(FmeaIntegrityResult& out,
    FmeaIntegrityLevel level,
    const QString& category,
    const FailureEvent* e,
    const QString& message,
    const QString& subjectOverride = QString(),
    const QString& effectKey = QString(),
    FmeaIntegrityTargetKind* kindOverride = nullptr)
{
    FmeaIntegrityItem it;
    it.level = level;
    it.category = category;
    it.eventId = e ? QString::fromStdString(e->id) : QString();
    it.rootFmId = rootFmIdOf(e);
    if (it.rootFmId.isEmpty())
        it.rootFmId = it.eventId;
    it.effectKey = effectKey;
    it.targetKind = kindOverride ? *kindOverride : defaultTargetKind(e, category);
    // effectKey 仅用于真正的 FE 项；勿因空 key 覆盖已分类的 O/D→FC
    if (!effectKey.isEmpty())
        it.targetKind = FmeaIntegrityTargetKind::Fe;
    it.code = integrityDisplayCodeOf(e);
    it.subject = subjectOverride.isEmpty() ? integritySubjectOf(e) : subjectOverride;
    it.message = message;
    out.items.append(it);
    if (level == FmeaIntegrityLevel::Error)
        ++out.blockingErrorCount;
    else
        ++out.warningCount;
}

void appendValidationMessages(FmeaIntegrityResult& out,
    const FailureEvent* e,
    const QString& category,
    const FailureEvent::ValidationResult& vr)
{
    const bool sodLike = category.compare(QStringLiteral("SOD"), Qt::CaseInsensitive) == 0
        || category.compare(QStringLiteral("phase_sod"), Qt::CaseInsensitive) == 0;
    auto pushClassified = [&](FmeaIntegrityLevel level, const QString& msg) {
        if (sodLike) {
            FmeaIntegrityTargetKind kind = targetKindFromSodMessage(e, msg);
            // 根 FM 上的 O/D 来自聚合 sod，不是某张原因卡；标 Fm 避免误染/误定位 FC
            if (e && !e->parentEvent && kind == FmeaIntegrityTargetKind::Fc)
                kind = FmeaIntegrityTargetKind::Fm;
            pushItem(out, level, category, e, msg, QString(), QString(), &kind);
        } else {
            pushItem(out, level, category, e, msg);
        }
    };
    for (const std::string& err : vr.errors)
        pushClassified(FmeaIntegrityLevel::Error, QString::fromStdString(err));
    for (const std::string& w : vr.warnings)
        pushClassified(FmeaIntegrityLevel::Warning, QString::fromStdString(w));
}

/** 叶子故障原因：军工验危险可能性 A–E；SOD 验 O/D。CA 强制 λ 落在根 FM。 */
void appendCauseOdIntegrityItems(FmeaIntegrityResult& out,
    const FailureEvent* cause,
    bool /*requireValidLambda*/,
    bool militaryTrack)
{
    if (!cause || !cause->parentEvent || shouldSkipIntegrityNode(cause))
        return;
    FmeaIntegrityTargetKind fcKind = FmeaIntegrityTargetKind::Fc;
    if (militaryTrack) {
        const char pl = FmeaMilitaryRisk::normalizeProbLevel(cause->sod.probLevel);
        if (pl == '\0') {
            // 兼容未回填：若仅有 O=1…5 可提示，但仍要求落地 probLevel
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("probLevel"), cause,
                QStringLiteral("故障原因未设置危险可能性等级（A–E）。"),
                QString(), QString(), &fcKind);
        } else if (cause->sod.severity >= 1 && cause->sod.severity <= 4
            && cause->sod.riskIndex <= 0) {
            pushItem(out, FmeaIntegrityLevel::Warning, QStringLiteral("riskIndex"), cause,
                QStringLiteral("已评定危险可能性与严酷度，但风险指数未计算。"),
                QString(), QString(), &fcKind);
        }
        return;
    }
    if (cause->sod.occurrence < 1 || cause->sod.occurrence > 10) {
        if (!hasProbabilityInputs(cause)) {
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("occurrence"), cause,
                QStringLiteral("故障原因未设置 λ 或有效发生度 O。"),
                QString(), QString(), &fcKind);
        }
    }
    if (cause->sod.detection < 1 || cause->sod.detection > 10) {
        pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("SOD"), cause,
            QStringLiteral("探测度 %1 超出范围 (1-10)").arg(cause->sod.detection),
            QString(), QString(), &fcKind);
    }
    if (cause->sod.detection == 1 && cause->controls.empty()) {
        pushItem(out, FmeaIntegrityLevel::Warning, QStringLiteral("SOD"), cause,
            QStringLiteral("D=1 但无任何控制措施"),
            QString(), QString(), &fcKind);
    }
}

void appendFeIntegrityItems(FmeaIntegrityResult& out, const FailureEvent* e, const FmeaSeverityScale& scale)
{
    if (!e)
        return;
    FmeaIntegrityTargetKind feKind = FmeaIntegrityTargetKind::Fe;
    if (!e->hasUserAuthoredEffect()) {
        // 缺 FE：只标 FM 树，不定位到「待新增」草稿卡（草稿永不参与检查/定位）
        FmeaIntegrityTargetKind fmKind = FmeaIntegrityTargetKind::Fm;
        pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("FE"), e,
            QStringLiteral("缺少用户建模的失效影响（FE）"),
            QString(), QString(), &fmKind);
        return;
    }
    for (const std::shared_ptr<FailureEffect>& effectPtr : e->effects) {
        if (!effectPtr || !FailureEffect::isUserAuthoredEffect(*effectPtr))
            continue;
        const QString key = effectDisplayText(*effectPtr);
        const QString subject = integritySubjectForEffect(e, *effectPtr);
        if (!effectPtr->isValid(scale.minValue, scale.maxValue)) {
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("FE"), e,
                QStringLiteral("失效影响数据不完整或严酷度越界"), subject, key, &feKind);
        }
        if (scale.isHighSeverity(effectPtr->severity) && effectPtr->severityRationale.empty()) {
            pushItem(out, FmeaIntegrityLevel::Warning, QStringLiteral("FE"), e,
                QStringLiteral("高严酷度建议填写严酷度依据"), subject, key, &feKind);
        }
    }
}

bool eventInIntegrityPhaseScope(const FailureEvent* e, int scopePhaseNumber)
{
    if (scopePhaseNumber < 0)
        return true;
    if (!e)
        return false;
    if (e->phaseNumber == scopePhaseNumber)
        return true;
    if (e->phaseNumber >= 0)
        return false;
    for (const FailureEvent* p = e->parentEvent; p; p = p->parentEvent) {
        if (p->phaseNumber == scopePhaseNumber)
            return true;
        if (p->phaseNumber >= 0)
            return false;
    }
    return false;
}

void appendSingleFeIntegrityItems(FmeaIntegrityResult& out,
    const FailureEvent* e,
    const QString& effectKey,
    const FmeaSeverityScale& scale)
{
    if (!e || effectKey.trimmed().isEmpty())
        return;
    FmeaIntegrityTargetKind feKind = FmeaIntegrityTargetKind::Fe;
    for (const std::shared_ptr<FailureEffect>& effectPtr : e->effects) {
        if (!effectPtr || !FailureEffect::isUserAuthoredEffect(*effectPtr))
            continue;
        const QString key = effectDisplayText(*effectPtr);
        if (key != effectKey.trimmed())
            continue;
        const QString subject = integritySubjectForEffect(e, *effectPtr);
        if (!effectPtr->isValid(scale.minValue, scale.maxValue)) {
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("FE"), e,
                QStringLiteral("失效影响数据不完整或严酷度越界"), subject, key, &feKind);
        }
        if (scale.isHighSeverity(effectPtr->severity) && effectPtr->severityRationale.empty()) {
            pushItem(out, FmeaIntegrityLevel::Warning, QStringLiteral("FE"), e,
                QStringLiteral("高严酷度建议填写严酷度依据"), subject, key, &feKind);
        }
        return;
    }
    // 定位的 FE 已不存在：记一条错误，便于单项复查摘要提示
    FmeaIntegrityTargetKind feKindMissing = FmeaIntegrityTargetKind::Fe;
    pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("FE"), e,
        QStringLiteral("定位的失效影响已不存在或不再是用户建模 FE"),
        integritySubjectOf(e), effectKey.trimmed(), &feKindMissing);
}

/** 对单个事件执行与全表检查相同的规则（供全表/单根 FM 复用）。 */
void evaluateIntegrityForOneEvent(FmeaIntegrityResult& out,
    const FailureEvent* e,
    bool missionHasPhases,
    const QSet<int>& knownPhaseNumbers,
    const std::vector<std::string>& phaseIds,
    int scopePhaseNumber,
    const QHash<QString, const FailureEvent*>& byId,
    const FmeaSeverityScale& severityScale,
    bool requireValidLambda,
    bool militaryTrack)
{
    if (!e)
        return;
    if (!eventInIntegrityPhaseScope(e, scopePhaseNumber))
        return;

    if (isLegacyHierarchyFm(e)) {
        pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("legacy"), e,
            QStringLiteral("遗留层级节点 auto_hfm_* 须已清除，请重新加载或保存工程。"));
        return;
    }

    if (shouldSkipIntegrityNode(e))
        return;

    if (missionHasPhases) {
        if (e->phaseNumber < 0) {
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("phase"), e,
                QStringLiteral("已关联任务剖面，但失效事件未设置有效阶段号（phaseNumber < 0）。"));
        } else if (!knownPhaseNumbers.isEmpty() && !knownPhaseNumbers.contains(e->phaseNumber)) {
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("phase"), e,
                QStringLiteral("阶段号 %1 不在当前任务剖面阶段集合中。").arg(e->phaseNumber));
        }
    }

    // 子原因 O/D 只在「访问该原因自身」时写入；禁止在父节点循环里再写一遍，
    // 否则 collectAllFailureEventsPreorder 会让同一条因果链在 Dock 中出现两次。
    if (!e->childEvents.empty()) {
        bool missingLambdaForOr = false;
        for (FailureEvent* c : e->childEvents) {
            if (!c || shouldSkipIntegrityNode(c))
                continue;
            if (!eventInIntegrityPhaseScope(c, scopePhaseNumber))
                continue;
            const FailureEvent* probSrc = c;
            if (isAutoLinkedBindingEvent(c)) {
                const auto lit = c->attributes.find(kAttrLinkedFmId);
                if (lit != c->attributes.end()) {
                    if (const FailureEvent* linked = byId.value(QString::fromStdString(lit->second)))
                        probSrc = linked;
                }
            }
            if (!hasProbabilityInputs(probSrc))
                missingLambdaForOr = true;
        }
        if (!militaryTrack && missingLambdaForOr
            && (isLegacyHierarchyFm(e) || sodSourceIsIncomplete(e)
                || e->sod.occurrence < 1 || e->sod.occurrence > 10)) {
            FmeaIntegrityTargetKind fmKind = FmeaIntegrityTargetKind::Fm;
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("occurrence"), e,
                QStringLiteral("存在无 λ（或有效发生概率）的子原因/故障模式，无法计算 OR 聚合发生度 O。"),
                QString(), QString(), &fmKind);
        }
    } else if (!shouldSkipIntegrityNode(e) && e->parentEvent != nullptr) {
        appendCauseOdIntegrityItems(out, e, requireValidLambda, militaryTrack);
    }

    if (isUserAnalyzableRootFm(e)) {
        if (requireValidLambda && !militaryTrack && !(e->lambda > 0.0)) {
            FmeaIntegrityTargetKind fmKind = FmeaIntegrityTargetKind::Fm;
            pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("lambda"), e,
                QStringLiteral("CA 模式要求有效 λ（FIT）；请填写组成失效率、由阶段 RBD 回写或编辑 λ 列。"),
                QString(), QString(), &fmKind);
        }
        appendFeIntegrityItems(out, e, severityScale);
        // 根 FM 已有子原因时：频度类问题落在 FC 卡；根 validateSOD 的 O/D 会与 FC 项语义重复
        const bool hasUserCauses = [&]() {
            for (FailureEvent* c : e->childEvents) {
                if (c && !shouldSkipIntegrityNode(c) && !isAutoLinkedBindingEvent(c))
                    return true;
            }
            return false;
        }();
        const FailureEvent::ValidationResult sodVr = e->validateSOD(severityScale);
        if (hasUserCauses || militaryTrack) {
            FailureEvent::ValidationResult filtered;
            filtered.passed = sodVr.passed;
            auto keepRootSodMsg = [militaryTrack](const QString& msg) {
                // 保留严酷度 / FE 汇总 / 高风险综合提示；丢弃已由 FC 覆盖的 O/D（兼容旧文案「严重度」）
                if (msg.contains(QStringLiteral("严酷度")) || msg.contains(QStringLiteral("严重度"))
                    || msg.contains(QStringLiteral("S="))
                    || msg.contains(QStringLiteral("失效影响")) || msg.contains(QStringLiteral("从 FE"))
                    || msg.contains(QStringLiteral("高风险")))
                    return true;
                if (militaryTrack) {
                    // 军工轨不把 SOD 的 O/D 文案当作根级错误
                    if (msg.contains(QStringLiteral("频度")) || msg.contains(QStringLiteral("发生度"))
                        || msg.contains(QStringLiteral("探测度")) || msg.contains(QStringLiteral("D=1"))
                        || msg.contains(QStringLiteral("控制措施"))
                        || msg.contains(QStringLiteral("O=")))
                        return false;
                }
                if (msg.contains(QStringLiteral("频度")) || msg.contains(QStringLiteral("发生度"))
                    || msg.contains(QStringLiteral("探测度")) || msg.contains(QStringLiteral("D=1"))
                    || msg.contains(QStringLiteral("控制措施"))
                    || (msg.contains(QStringLiteral("O=")) && !msg.contains(QStringLiteral("O/D"))))
                    return false;
                return true;
            };
            for (const std::string& err : sodVr.errors) {
                if (keepRootSodMsg(QString::fromStdString(err)))
                    filtered.errors.push_back(err);
            }
            for (const std::string& w : sodVr.warnings) {
                if (keepRootSodMsg(QString::fromStdString(w)))
                    filtered.warnings.push_back(w);
            }
            appendValidationMessages(out, e, QStringLiteral("SOD"), filtered);
        } else {
            appendValidationMessages(out, e, QStringLiteral("SOD"), sodVr);
        }
        if (!phaseIds.empty()) {
            const FailureEvent::ValidationResult phVr = e->validatePhaseSettings(phaseIds);
            appendValidationMessages(out, e, QStringLiteral("phase_sod"), phVr);
        }
    }
}

} // namespace

FmeaIntegrityResult evaluateFmeaIntegrity(const QList<FailureEvent*>& events,
    bool missionHasPhases,
    const QSet<int>& knownPhaseNumbers,
    const QStringList& phaseIdKeys,
    int scopePhaseNumber,
    const FmeaSeverityScale& severityScale,
    bool requireValidLambda,
    bool militaryAnalysisTrack)
{
    QHash<QString, const FailureEvent*> byId;
    for (FailureEvent* raw : events) {
        if (raw)
            byId.insert(QString::fromStdString(raw->id), raw);
    }

    std::vector<std::string> phaseIds;
    phaseIds.reserve(static_cast<size_t>(phaseIdKeys.size()));
    for (const QString& k : phaseIdKeys) {
        const QString t = k.trimmed();
        if (!t.isEmpty())
            phaseIds.push_back(t.toUtf8().toStdString());
    }

    FmeaIntegrityResult out;
    out.scopedPhaseNumber = scopePhaseNumber;
    for (FailureEvent* raw : events)
        evaluateIntegrityForOneEvent(out, raw, missionHasPhases, knownPhaseNumbers, phaseIds, scopePhaseNumber, byId,
            severityScale, requireValidLambda, militaryAnalysisTrack);
    return out;
}

FmeaIntegrityResult evaluateFmeaIntegrityForFocus(const QList<FailureEvent*>& events,
    bool missionHasPhases,
    const QSet<int>& knownPhaseNumbers,
    const QStringList& phaseIdKeys,
    int scopePhaseNumber,
    FmeaIntegrityTargetKind targetKind,
    const QString& rootFmId,
    const QString& eventId,
    const QString& effectKey,
    const FmeaSeverityScale& severityScale,
    bool requireValidLambda,
    bool militaryAnalysisTrack)
{
    QHash<QString, const FailureEvent*> byId;
    for (FailureEvent* raw : events) {
        if (raw)
            byId.insert(QString::fromStdString(raw->id), raw);
    }

    std::vector<std::string> phaseIds;
    phaseIds.reserve(static_cast<size_t>(phaseIdKeys.size()));
    for (const QString& k : phaseIdKeys) {
        const QString t = k.trimmed();
        if (!t.isEmpty())
            phaseIds.push_back(t.toUtf8().toStdString());
    }

    FmeaIntegrityResult out;
    out.scopedPhaseNumber = scopePhaseNumber;

    const QString rootId = rootFmId.trimmed().isEmpty() ? eventId.trimmed() : rootFmId.trimmed();
    const FailureEvent* rootFm = rootId.isEmpty() ? nullptr : byId.value(rootId, nullptr);
    if (rootFm) {
        while (rootFm->parentEvent)
            rootFm = rootFm->parentEvent;
    }

    if (targetKind == FmeaIntegrityTargetKind::Fc) {
        const QString causeId = eventId.trimmed();
        const FailureEvent* cause = causeId.isEmpty() ? nullptr : byId.value(causeId, nullptr);
        if (!cause || !cause->parentEvent) {
            // 无有效 FC：不扫其它 FM
            return out;
        }
        if (missionHasPhases) {
            if (cause->phaseNumber < 0 && (!rootFm || rootFm->phaseNumber < 0)) {
                pushItem(out, FmeaIntegrityLevel::Error, QStringLiteral("phase"), cause,
                    QStringLiteral("已关联任务剖面，但失效事件未设置有效阶段号（phaseNumber < 0）。"));
            }
        }
        appendCauseOdIntegrityItems(out, cause, requireValidLambda, militaryAnalysisTrack);
        return out;
    }

    if (targetKind == FmeaIntegrityTargetKind::Fe) {
        if (!rootFm)
            return out;
        appendSingleFeIntegrityItems(out, rootFm, effectKey, severityScale);
        return out;
    }

    // Fm：仅该根故障模式子树（根 + 子 FC；频度在访问原因节点时写入），不扫其它根 FM
    if (!rootFm)
        return out;
    evaluateIntegrityForOneEvent(out, rootFm, missionHasPhases, knownPhaseNumbers, phaseIds, scopePhaseNumber, byId,
        severityScale, requireValidLambda, militaryAnalysisTrack);
    for (FailureEvent* c : rootFm->childEvents) {
        if (!c || shouldSkipIntegrityNode(c))
            continue;
        evaluateIntegrityForOneEvent(out, c, missionHasPhases, knownPhaseNumbers, phaseIds, scopePhaseNumber, byId,
            severityScale, requireValidLambda, militaryAnalysisTrack);
        // 嵌套原因（少见）：同样只评叶子频度项，避免漏检
        for (FailureEvent* gc : c->childEvents) {
            if (!gc || shouldSkipIntegrityNode(gc))
                continue;
            evaluateIntegrityForOneEvent(out, gc, missionHasPhases, knownPhaseNumbers, phaseIds, scopePhaseNumber, byId,
                severityScale, requireValidLambda, militaryAnalysisTrack);
        }
    }
    return out;
}
