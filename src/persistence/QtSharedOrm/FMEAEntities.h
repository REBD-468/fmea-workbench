#pragma once

#include "QtSharedOrmGlobal.h"

#include <QObject>
#include <QString>
#include <QDateTime>

#include <chrono>

#include "core/Domain/FMEA.h"

// QtSharedOrm 中的 FMEA 相关持久化实体。
// 设计目标：
// - 每个领域 struct/class（FailureEvent / FailureEffect / Control）映射为独立表
// - 使用一对多关系：FailureEvent -> FailureEffect / Control
// - 不使用任何 JSON 文档字段，全部为显式列

namespace OrmFMEA
{
    inline QDateTime toDateTime(const std::chrono::system_clock::time_point& tp)
    {
        if (tp.time_since_epoch().count() == 0)
            return {};
        auto secs = std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch()).count();
        return QDateTime::fromSecsSinceEpoch(secs, Qt::UTC);
    }

    inline std::chrono::system_clock::time_point fromDateTime(const QDateTime& dt)
    {
        if (!dt.isValid())
            return {};
        auto secs = static_cast<std::chrono::seconds::rep>(dt.toSecsSinceEpoch());
        return std::chrono::system_clock::time_point{ std::chrono::seconds{secs} };
    }

    // ====================== FailureEvent ======================
    class QTSHAREDORM_EXPORT FailureEventEntity : public QObject
    {
        Q_OBJECT

        // 基本属性
        Q_PROPERTY(QString id          MEMBER m_id)
        Q_PROPERTY(QString description MEMBER m_description)
        Q_PROPERTY(QString owner       MEMBER m_owner)
        Q_PROPERTY(int     type        MEMBER m_type)
        Q_PROPERTY(int     phaseNumber MEMBER m_phaseNumber)
        /** FMEA 占位/用户/自动链：与 FailureEvent::attributes["bindingRole"] 同步持久化 */
        Q_PROPERTY(QString  bindingRole MEMBER m_bindingRole)
        /** 自动因果「原因」节点指向的子节点根 FM 的 id，与 attributes["linkedFmId"] 同步 */
        Q_PROPERTY(QString  linkedFmId MEMBER m_linkedFmId)
        /** 故障模式编码，与 attributes["failure_mode_code"] 同步 */
        Q_PROPERTY(QString  failureModeCode MEMBER m_failureModeCode)
        /** 共因失效导入字段，用于打开项目后继续从普通 FM 窗口中过滤 */
        Q_PROPERTY(QString  ccfGroupId MEMBER m_ccfGroupId)
        Q_PROPERTY(QString  ccfParentId MEMBER m_ccfParentId)
        Q_PROPERTY(QString  ccfBeta MEMBER m_ccfBeta)
        Q_PROPERTY(QString  ccfMemberCount MEMBER m_ccfMemberCount)
        Q_PROPERTY(QString  ccgGroupId MEMBER m_ccgGroupId)
        Q_PROPERTY(QString  commonCauseGroupId MEMBER m_commonCauseGroupId)
        /** FMEA 表「前置条件」与 attributes["fmea_precondition"] 同步 */
        Q_PROPERTY(QString  fmeaPrecondition MEMBER m_fmeaPrecondition)
        /** FMEA 表「动态条件/顺序依赖」与 attributes["fmea_dynamic_dependency"] 同步 */
        Q_PROPERTY(QString  fmeaDynamicDependency MEMBER m_fmeaDynamicDependency)
        /** PFMEA 扩展（与 FailureEvent 成员一致，camelCase 列名与 AutoOrm 一致） */
        Q_PROPERTY(QString  processCharacteristic MEMBER m_processCharacteristic)
        Q_PROPERTY(QString  productCharacteristic MEMBER m_productCharacteristic)
        Q_PROPERTY(QString  specialCharacteristicClass MEMBER m_specialCharacteristicClass)

        // 逻辑关系
        Q_PROPERTY(QString parentId    MEMBER m_parentId)
        Q_PROPERTY(int     gateType    MEMBER m_gateType)
        Q_PROPERTY(int     kValue      MEMBER m_kValue)

        // 概率属性
        Q_PROPERTY(double  lambda      MEMBER m_lambda)
        Q_PROPERTY(double  alpha       MEMBER m_alpha)
        Q_PROPERTY(double  beta        MEMBER m_beta)
        Q_PROPERTY(double  missionTime MEMBER m_missionTime)
        Q_PROPERTY(double  probability MEMBER m_probability)

        // SOD 与风险
        Q_PROPERTY(int     severity     MEMBER m_severity)
        Q_PROPERTY(int     occurrence   MEMBER m_occurrence)
        Q_PROPERTY(int     detection    MEMBER m_detection)
        Q_PROPERTY(QString ap           MEMBER m_ap)
        Q_PROPERTY(QString probLevel    MEMBER m_probLevel)
        Q_PROPERTY(int     riskIndex    MEMBER m_riskIndex)
        Q_PROPERTY(int     riskPriority MEMBER m_riskPriority)

        // 元数据
        Q_PROPERTY(QString  createdBy       MEMBER m_createdBy)
        Q_PROPERTY(QDateTime createdAt      MEMBER m_createdAt)
        Q_PROPERTY(QString  lastModifiedBy  MEMBER m_lastModifiedBy)
        Q_PROPERTY(QDateTime lastModifiedAt MEMBER m_lastModifiedAt)
        Q_PROPERTY(QString  revision        MEMBER m_revision)

    public:
        explicit FailureEventEntity(QObject* parent = nullptr) : QObject(parent) {}

        QString  m_id;
        QString  m_description;
        QString  m_owner;
        int      m_type        = 0;
        int      m_phaseNumber = -1;
        QString  m_bindingRole;
        QString  m_linkedFmId;
        QString  m_failureModeCode;
        QString  m_ccfGroupId;
        QString  m_ccfParentId;
        QString  m_ccfBeta;
        QString  m_ccfMemberCount;
        QString  m_ccgGroupId;
        QString  m_commonCauseGroupId;
        QString  m_fmeaPrecondition;
        QString  m_fmeaDynamicDependency;
        QString  m_processCharacteristic;
        QString  m_productCharacteristic;
        QString  m_specialCharacteristicClass;

        QString  m_parentId;   // 对应 parentEvent->id
        int      m_gateType    = 0;
        int      m_kValue      = 0;

        double   m_lambda      = 0.0;
        double   m_alpha       = 1.0;
        double   m_beta        = 1.0;
        double   m_missionTime = 0.0;
        double   m_probability = 0.0;

        int      m_severity    = 0;
        int      m_occurrence  = 0;
        int      m_detection   = 0;
        QString  m_ap;
        QString  m_probLevel;
        int      m_riskIndex = 0;
        int      m_riskPriority = 0;

        QString   m_createdBy;
        QDateTime m_createdAt;
        QString   m_lastModifiedBy;
        QDateTime m_lastModifiedAt;
        QString   m_revision;

        // 从领域对象构造 ORM 实体
        static FailureEventEntity* fromDomain(const FailureEvent& src,
                                              const std::string& parentId,
                                              QObject* parent = nullptr)
        {
            auto* e = new FailureEventEntity(parent);
            e->m_id          = QString::fromUtf8(src.id);
            e->m_description = QString::fromUtf8(src.description);
            e->m_owner       = QString::fromUtf8(src.owner);
            e->m_type        = static_cast<int>(src.type);
            e->m_phaseNumber = src.phaseNumber;
            {
                auto br = src.attributes.find("bindingRole");
                e->m_bindingRole = (br != src.attributes.end())
                    ? QString::fromStdString(br->second) : QString();
            }
            {
                auto lf = src.attributes.find("linkedFmId");
                e->m_linkedFmId = (lf != src.attributes.end())
                    ? QString::fromStdString(lf->second) : QString();
            }
            auto attrText = [&src](const char* key) -> QString {
                const auto it = src.attributes.find(std::string(key));
                return (it != src.attributes.end()) ? QString::fromStdString(it->second) : QString();
            };
            e->m_failureModeCode = attrText("failure_mode_code");
            e->m_ccfGroupId = attrText("ccfGroupId");
            e->m_ccfParentId = attrText("ccfParentId");
            e->m_ccfBeta = attrText("ccfBeta");
            e->m_ccfMemberCount = attrText("ccfMemberCount");
            e->m_ccgGroupId = attrText("ccgGroupId");
            e->m_commonCauseGroupId = attrText("commonCauseGroupId");
            {
                const std::string kPre = std::string(FailureEventAttributeKeys::kFmeaPrecondition);
                auto itp = src.attributes.find(kPre);
                e->m_fmeaPrecondition = (itp != src.attributes.end())
                    ? QString::fromStdString(itp->second) : QString();
            }
            {
                const std::string kDyn = std::string(FailureEventAttributeKeys::kFmeaDynamicDependency);
                auto itd = src.attributes.find(kDyn);
                e->m_fmeaDynamicDependency = (itd != src.attributes.end())
                    ? QString::fromStdString(itd->second) : QString();
            }
            e->m_processCharacteristic = QString::fromUtf8(src.processCharacteristic);
            e->m_productCharacteristic = QString::fromUtf8(src.productCharacteristic);
            e->m_specialCharacteristicClass = QString::fromUtf8(src.specialCharacteristicClass);

            e->m_parentId    = parentId.empty() ? QString() : QString::fromUtf8(parentId);
            e->m_gateType    = static_cast<int>(src.gateType);
            e->m_kValue      = src.kValue;

            e->m_lambda      = src.lambda;
            e->m_alpha       = src.alpha;
            e->m_beta        = src.beta;
            e->m_missionTime = src.missionTime;
            e->m_probability = src.probability;

            e->m_severity    = src.sod.severity;
            e->m_occurrence  = src.sod.occurrence;
            e->m_detection   = src.sod.detection;
            e->m_ap          = QString::fromUtf8(src.sod.ap);
            e->m_probLevel   = QString::fromUtf8(src.sod.probLevel);
            e->m_riskIndex   = src.sod.riskIndex;
            e->m_riskPriority = static_cast<int>(src.riskPriority);

            e->m_createdBy       = QString::fromUtf8(src.createdBy);
            e->m_createdAt       = toDateTime(src.createdAt);
            e->m_lastModifiedBy  = QString::fromUtf8(src.lastModifiedBy);
            e->m_lastModifiedAt  = toDateTime(src.lastModifiedAt);
            e->m_revision        = QString::fromUtf8(src.revision);

            return e;
        }

        // 还原为领域对象（不负责重建树结构与 effect/control 关联）；字符串统一 UTF-8 与 fromDomain/UI 的 fromStdString 一致，避免中文乱码
        FailureEvent toDomain() const
        {
            FailureEvent fe;
            fe.id          = m_id.toUtf8().toStdString();
            fe.description = m_description.toUtf8().toStdString();
            fe.owner       = m_owner.toUtf8().toStdString();
            fe.type        = static_cast<EventType>(m_type);
            fe.phaseNumber = m_phaseNumber;
            if (!m_bindingRole.isEmpty())
                fe.attributes[std::string("bindingRole")] = m_bindingRole.toUtf8().toStdString();
            if (!m_linkedFmId.isEmpty())
                fe.attributes[std::string("linkedFmId")] = m_linkedFmId.toUtf8().toStdString();
            auto writeAttr = [&fe](const char* key, const QString& value) {
                if (!value.isEmpty())
                    fe.attributes[std::string(key)] = value.toUtf8().toStdString();
            };
            writeAttr("failure_mode_code", m_failureModeCode);
            writeAttr("ccfGroupId", m_ccfGroupId);
            writeAttr("ccfParentId", m_ccfParentId);
            writeAttr("ccfBeta", m_ccfBeta);
            writeAttr("ccfMemberCount", m_ccfMemberCount);
            writeAttr("ccgGroupId", m_ccgGroupId);
            writeAttr("commonCauseGroupId", m_commonCauseGroupId);
            if (!m_fmeaPrecondition.isEmpty())
                fe.attributes[std::string(FailureEventAttributeKeys::kFmeaPrecondition)] =
                    m_fmeaPrecondition.toUtf8().toStdString();
            else
                fe.attributes.erase(std::string(FailureEventAttributeKeys::kFmeaPrecondition));
            if (!m_fmeaDynamicDependency.isEmpty())
                fe.attributes[std::string(FailureEventAttributeKeys::kFmeaDynamicDependency)] =
                    m_fmeaDynamicDependency.toUtf8().toStdString();
            else
                fe.attributes.erase(std::string(FailureEventAttributeKeys::kFmeaDynamicDependency));
            fe.processCharacteristic = m_processCharacteristic.toUtf8().toStdString();
            fe.productCharacteristic = m_productCharacteristic.toUtf8().toStdString();
            fe.specialCharacteristicClass = m_specialCharacteristicClass.toUtf8().toStdString();

            fe.gateType    = static_cast<GateType>(m_gateType);
            fe.kValue      = m_kValue;
            // parentEvent 指针和 childEvents 由上层调用者根据 parentId 关系重建

            fe.lambda      = m_lambda;
            fe.alpha       = m_alpha;
            fe.beta        = m_beta;
            fe.missionTime = m_missionTime;
            fe.probability = m_probability;

            fe.sod.severity   = m_severity;
            fe.sod.occurrence = m_occurrence;
            fe.sod.detection  = m_detection;
            fe.sod.ap         = m_ap.toUtf8().toStdString();
            fe.sod.probLevel  = m_probLevel.toUtf8().toStdString();
            fe.sod.riskIndex  = m_riskIndex;
            if (fe.sod.riskIndex <= 0)
                fe.sod.refreshMilitaryRiskIndex();
            fe.riskPriority   = static_cast<RiskPriority>(m_riskPriority);

            fe.createdBy      = m_createdBy.toUtf8().toStdString();
            fe.createdAt      = fromDateTime(m_createdAt);
            fe.lastModifiedBy = m_lastModifiedBy.toUtf8().toStdString();
            fe.lastModifiedAt = fromDateTime(m_lastModifiedAt);
            fe.revision       = m_revision.toUtf8().toStdString();

            return fe;
        }
    };

    // ====================== FailureEffect ======================
    class QTSHAREDORM_EXPORT FailureEffectEntity : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QString id          MEMBER m_id)
        Q_PROPERTY(QString eventId     MEMBER m_eventId)
        Q_PROPERTY(QString description MEMBER m_description)
        Q_PROPERTY(QString targetNode  MEMBER m_targetNode)
        Q_PROPERTY(QString localEffect     MEMBER m_localEffect)
        Q_PROPERTY(QString cascadingEffect MEMBER m_cascadingEffect)
        Q_PROPERTY(QString finalEffect     MEMBER m_finalEffect)
        Q_PROPERTY(int     localSeverity     MEMBER m_localSeverity)
        Q_PROPERTY(int     cascadingSeverity MEMBER m_cascadingSeverity)
        Q_PROPERTY(int     severity    MEMBER m_severity)
        Q_PROPERTY(QString severityRationale MEMBER m_severityRationale)

        Q_PROPERTY(QString  createdBy       MEMBER m_createdBy)
        Q_PROPERTY(QDateTime createdAt      MEMBER m_createdAt)
        Q_PROPERTY(QString  lastModifiedBy  MEMBER m_lastModifiedBy)
        Q_PROPERTY(QDateTime lastModifiedAt MEMBER m_lastModifiedAt)

    public:
        explicit FailureEffectEntity(QObject* parent = nullptr) : QObject(parent) {}

        QString   m_id;
        QString   m_eventId;  // 外键：FailureEvent.id
        QString   m_description;
        QString   m_targetNode;
        QString   m_localEffect;
        QString   m_cascadingEffect;
        QString   m_finalEffect;
        int       m_localSeverity = 0;
        int       m_cascadingSeverity = 0;
        int       m_severity = 0;
        QString   m_severityRationale;

        QString   m_createdBy;
        QDateTime m_createdAt;
        QString   m_lastModifiedBy;
        QDateTime m_lastModifiedAt;

        static FailureEffectEntity* fromDomain(const FailureEffect& eff,
                                               const std::string& eventId,
                                               QObject* parent = nullptr)
        {
            auto* e = new FailureEffectEntity(parent);
            e->m_id          = QString::fromUtf8(eff.id);
            e->m_eventId     = QString::fromUtf8(eventId);
            e->m_description = !eff.finalEffect.empty() ? QString::fromUtf8(eff.finalEffect) : QString::fromUtf8(eff.description);
            e->m_targetNode  = QString::fromUtf8(eff.targetNode);
            e->m_localEffect = QString::fromUtf8(eff.localEffect);
            e->m_cascadingEffect = QString::fromUtf8(eff.cascadingEffect);
            e->m_finalEffect = QString::fromUtf8(eff.finalEffect);
            e->m_localSeverity = eff.localSeverity;
            e->m_cascadingSeverity = eff.cascadingSeverity;
            e->m_severity    = eff.severity;
            e->m_severityRationale = QString::fromUtf8(eff.severityRationale);

            e->m_createdBy       = QString::fromUtf8(eff.createdBy);
            e->m_createdAt       = toDateTime(eff.createdAt);
            e->m_lastModifiedBy  = QString::fromUtf8(eff.lastModifiedBy);
            e->m_lastModifiedAt  = toDateTime(eff.lastModifiedAt);
            return e;
        }

        FailureEffect toDomain() const
        {
            FailureEffect eff;
            eff.id          = m_id.toUtf8().toStdString();
            eff.description = m_description.toUtf8().toStdString();
            eff.targetNode  = m_targetNode.toUtf8().toStdString();
            eff.localEffect = m_localEffect.toUtf8().toStdString();
            eff.cascadingEffect = m_cascadingEffect.toUtf8().toStdString();
            eff.finalEffect = m_finalEffect.toUtf8().toStdString();
            if (m_localEffect.isEmpty() && m_cascadingEffect.isEmpty() && m_finalEffect.isEmpty() && !m_description.isEmpty())
                eff.finalEffect = m_description.toUtf8().toStdString();
            int finalS = m_severity;
            if (finalS < 1 || finalS > 10) finalS = 1;
            eff.localSeverity = (m_localSeverity >= 1 && m_localSeverity <= 10) ? m_localSeverity : finalS;
            eff.cascadingSeverity = (m_cascadingSeverity >= 1 && m_cascadingSeverity <= 10) ? m_cascadingSeverity : finalS;
            eff.severity = finalS;
            eff.severityRationale = m_severityRationale.toUtf8().toStdString();

            eff.createdBy       = m_createdBy.toUtf8().toStdString();
            eff.createdAt       = fromDateTime(m_createdAt);
            eff.lastModifiedBy  = m_lastModifiedBy.toUtf8().toStdString();
            eff.lastModifiedAt  = fromDateTime(m_lastModifiedAt);
            // sourceEvent 由上层根据 eventId 恢复后再回填
            return eff;
        }
    };

    // ====================== Control ======================
    class QTSHAREDORM_EXPORT ControlEntity : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QString id          MEMBER m_id)
        Q_PROPERTY(QString eventId     MEMBER m_eventId)
        Q_PROPERTY(QString description MEMBER m_description)
        Q_PROPERTY(int     type        MEMBER m_type)

        Q_PROPERTY(int     detection   MEMBER m_detection)
        Q_PROPERTY(QString detectionRationale MEMBER m_detectionRationale)
        Q_PROPERTY(double  coverage    MEMBER m_coverage)

        Q_PROPERTY(int     method      MEMBER m_method)
        Q_PROPERTY(QString detectionFrequency MEMBER m_detectionFrequency)
        Q_PROPERTY(bool    isAutomated MEMBER m_isAutomated)

        Q_PROPERTY(QString  owner      MEMBER m_owner)
        Q_PROPERTY(QDateTime dueDate   MEMBER m_dueDate)
        Q_PROPERTY(QString  status     MEMBER m_status)
        Q_PROPERTY(QString  effectiveness MEMBER m_effectiveness)

        Q_PROPERTY(QString  createdBy       MEMBER m_createdBy)
        Q_PROPERTY(QDateTime createdAt      MEMBER m_createdAt)
        Q_PROPERTY(QString  lastModifiedBy  MEMBER m_lastModifiedBy)
        Q_PROPERTY(QDateTime lastModifiedAt MEMBER m_lastModifiedAt)

    public:
        explicit ControlEntity(QObject* parent = nullptr) : QObject(parent) {}

        QString   m_id;
        QString   m_eventId;  // 外键：FailureEvent.id
        QString   m_description;
        int       m_type = 0; // ControlType

        int       m_detection = 0;
        QString   m_detectionRationale;
        double    m_coverage = 0.0;

        int       m_method = 0; // DetectionMethod
        QString   m_detectionFrequency;
        bool      m_isAutomated = false;

        QString   m_owner;
        QDateTime m_dueDate;
        QString   m_status;
        QString   m_effectiveness;

        QString   m_createdBy;
        QDateTime m_createdAt;
        QString   m_lastModifiedBy;
        QDateTime m_lastModifiedAt;

        static ControlEntity* fromDomain(const Control& c,
                                         const std::string& eventId,
                                         QObject* parent = nullptr)
        {
            auto* e = new ControlEntity(parent);
            e->m_id          = QString::fromUtf8(c.id);
            e->m_eventId     = QString::fromUtf8(eventId);
            e->m_description = QString::fromUtf8(c.description);
            e->m_type        = static_cast<int>(c.type);

            e->m_detection   = c.detection;
            e->m_detectionRationale = QString::fromUtf8(c.detectionRationale);
            e->m_coverage    = c.coverage;

            e->m_method      = static_cast<int>(c.method);
            e->m_detectionFrequency = QString::fromUtf8(c.detectionFrequency);
            e->m_isAutomated = c.isAutomated;

            e->m_owner       = QString::fromUtf8(c.owner);
            e->m_dueDate     = toDateTime(c.dueDate);
            e->m_status      = QString::fromUtf8(c.status);
            e->m_effectiveness = QString::fromUtf8(c.effectiveness);

            e->m_createdBy   = QString::fromUtf8(c.createdBy);
            e->m_createdAt   = toDateTime(c.createdAt);
            e->m_lastModifiedBy  = QString::fromUtf8(c.lastModifiedBy);
            e->m_lastModifiedAt  = toDateTime(c.lastModifiedAt);
            return e;
        }

        Control toDomain() const
        {
            Control c;
            c.id          = m_id.toUtf8().toStdString();
            c.description = m_description.toUtf8().toStdString();
            c.type        = static_cast<ControlType>(m_type);

            c.detection   = m_detection;
            c.detectionRationale = m_detectionRationale.toUtf8().toStdString();
            c.coverage    = m_coverage;

            c.method      = static_cast<DetectionMethod>(m_method);
            c.detectionFrequency = m_detectionFrequency.toUtf8().toStdString();
            c.isAutomated = m_isAutomated;

            c.owner       = m_owner.toUtf8().toStdString();
            c.dueDate     = fromDateTime(m_dueDate);
            c.status      = m_status.toUtf8().toStdString();
            c.effectiveness = m_effectiveness.toUtf8().toStdString();

            c.createdBy   = m_createdBy.toUtf8().toStdString();
            c.createdAt   = fromDateTime(m_createdAt);
            c.lastModifiedBy  = m_lastModifiedBy.toUtf8().toStdString();
            c.lastModifiedAt  = fromDateTime(m_lastModifiedAt);
            return c;
        }
    };
} // namespace OrmFMEA

