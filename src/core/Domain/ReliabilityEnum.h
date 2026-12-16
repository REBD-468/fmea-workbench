#pragma once

#include <string>
#include <algorithm>
#include <cctype>
#include <optional>

using ReliabilityValue = double;

enum class FaultDistributionType {
    EXPONENTIAL,
    WEIBULL,
    NORMAL,
    LOGNORMAL,
    UNIFORM,
    DETERMINISTIC
};

inline const char* ToString(FaultDistributionType t) noexcept
{
    switch (t)
    {
    case FaultDistributionType::EXPONENTIAL: return "EXPONENTIAL";
    case FaultDistributionType::WEIBULL:     return "WEIBULL";
    case FaultDistributionType::NORMAL:      return "NORMAL";
    case FaultDistributionType::LOGNORMAL:   return "LOGNORMAL";
    case FaultDistributionType::UNIFORM:     return "UNIFORM";
    case FaultDistributionType::DETERMINISTIC: return "DETERMINISTIC";
    }
    return "EXPONENTIAL";
}

inline std::optional<FaultDistributionType> FaultDistributionTypeFromString(const std::string& s) noexcept
{
    std::string u;
    u.resize(s.size());
    std::transform(s.begin(), s.end(), u.begin(), [](unsigned char c) { return std::toupper(c); });

    if (u == "EXPONENTIAL") return FaultDistributionType::EXPONENTIAL;
    if (u == "WEIBULL")     return FaultDistributionType::WEIBULL;
    if (u == "NORMAL")      return FaultDistributionType::NORMAL;
    if (u == "LOGNORMAL")   return FaultDistributionType::LOGNORMAL;
    if (u == "UNIFORM")     return FaultDistributionType::UNIFORM;
    if (u == "DETERMINISTIC") return FaultDistributionType::DETERMINISTIC;
    return std::nullopt;
}


enum class LogicType {
    SERIES,
    PARALLEL,
    K_OUT_OF_N,
    BRIDGE,
    SUBSYSTEM,
    COLD_STANDBY,
    WARM_STANDBY,
    LOAD_SHARING
};

// 逻辑门类型
enum class GateType {
    None,           // 无逻辑门（仅用于叶子节点）
    AND,            // 所有子事件同时发生
    OR,             // 任一子事件发生
    K_OUT_OF_N,     // K/N 表决
    PRIORITY_AND,   // 顺序与（按特定顺序发生）
    NOT             // 非门
};

inline const char* ToString(GateType g) noexcept
{
    switch (g)
    {
    case GateType::None:         return "NONE";
    case GateType::AND:          return "AND";
    case GateType::OR:           return "OR";
    case GateType::K_OUT_OF_N:   return "K_OUT_OF_N";
    case GateType::PRIORITY_AND: return "PRIORITY_AND";
    case GateType::NOT:          return "NOT";
    }
    return "NONE";
}

inline std::optional<GateType> GateTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "NONE")           return GateType::None;
    if (u == "AND")            return GateType::AND;
    if (u == "OR")             return GateType::OR;
    if (u == "K_OUT_OF_N" || u == "KOFN") return GateType::K_OUT_OF_N;
    if (u == "PRIORITY_AND")   return GateType::PRIORITY_AND;
    if (u == "NOT")            return GateType::NOT;
    return std::nullopt;
}

inline const char* ToString(LogicType t) noexcept
{
    switch (t)
    {
    case LogicType::SERIES:       return "SERIES";
    case LogicType::PARALLEL:     return "PARALLEL";
    case LogicType::K_OUT_OF_N:   return "K_OUT_OF_N";
    case LogicType::BRIDGE:       return "BRIDGE";
    case LogicType::SUBSYSTEM:    return "SUBSYSTEM";
    case LogicType::COLD_STANDBY: return "COLD_STANDBY";
    case LogicType::WARM_STANDBY: return "WARM_STANDBY";
    case LogicType::LOAD_SHARING: return "LOAD_SHARING";
    }
    return "SERIES";
}

inline std::optional<LogicType> LogicTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "SERIES")        return LogicType::SERIES;
    if (u == "PARALLEL")      return LogicType::PARALLEL;
    if (u == "K_OUT_OF_N" ||
        u == "KOFN")         return LogicType::K_OUT_OF_N;
    if (u == "BRIDGE")        return LogicType::BRIDGE;
    if (u == "SUBSYSTEM")     return LogicType::SUBSYSTEM;
    if (u == "COLD_STANDBY")  return LogicType::COLD_STANDBY;
    if (u == "WARM_STANDBY")  return LogicType::WARM_STANDBY;
    if (u == "LOAD_SHARING")  return LogicType::LOAD_SHARING;
    return std::nullopt;
}

enum class RBDLogicType {
    COMPONENT,
    MODULE,
    SUBSYSTEM,
    SYSTEM
};
inline const char* ToString(RBDLogicType t) noexcept
{
    switch (t)
    {
    case RBDLogicType::COMPONENT: return "COMPONENT";
    case RBDLogicType::MODULE:    return "MODULE";
    case RBDLogicType::SUBSYSTEM: return "SUBSYSTEM";
    case RBDLogicType::SYSTEM:    return "SYSTEM";
    }
    return "COMPONENT";
}

inline std::optional<RBDLogicType> RBDLogicTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "COMPONENT") return RBDLogicType::COMPONENT;
    if (u == "MODULE")    return RBDLogicType::MODULE;
    if (u == "SUBSYSTEM") return RBDLogicType::SUBSYSTEM;
    if (u == "SYSTEM")    return RBDLogicType::SYSTEM;
    return std::nullopt;
}

enum class ComponentState {
    OPERATIONAL,
    DEGRADED,
    PARTIAL_FAILURE,
    COMPLETE_FAILURE,
    UNDER_MAINTENANCE
};
inline const char* ToString(ComponentState s) noexcept
{
    switch (s)
    {
    case ComponentState::OPERATIONAL:      return "OPERATIONAL";
    case ComponentState::DEGRADED:         return "DEGRADED";
    case ComponentState::PARTIAL_FAILURE:  return "PARTIAL_FAILURE";
    case ComponentState::COMPLETE_FAILURE: return "COMPLETE_FAILURE";
    case ComponentState::UNDER_MAINTENANCE:return "UNDER_MAINTENANCE";
    }
    return "OPERATIONAL";
}

inline std::optional<ComponentState> ComponentStateFromString(const std::string& v) noexcept
{
    std::string u(v.size(), '\0');
    std::transform(v.begin(), v.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "OPERATIONAL")       return ComponentState::OPERATIONAL;
    if (u == "DEGRADED")          return ComponentState::DEGRADED;
    if (u == "PARTIAL_FAILURE")   return ComponentState::PARTIAL_FAILURE;
    if (u == "COMPLETE_FAILURE")  return ComponentState::COMPLETE_FAILURE;
    if (u == "UNDER_MAINTENANCE") return ComponentState::UNDER_MAINTENANCE;
    return std::nullopt;
}

enum class faultDistributeType {
    EXPONENTIAL,
    WEIBULL,
    NORMAL,
    LOGNORMAL,
    UNIFORM,
    GAMMA,
    DETERMINISTIC
};
inline const char* ToString(faultDistributeType t) noexcept
{
    switch (t)
    {
    case faultDistributeType::EXPONENTIAL:  return "EXPONENTIAL";
    case faultDistributeType::WEIBULL:      return "WEIBULL";
    case faultDistributeType::NORMAL:       return "NORMAL";
    case faultDistributeType::LOGNORMAL:    return "LOGNORMAL";
    case faultDistributeType::UNIFORM:      return "UNIFORM";
    case faultDistributeType::GAMMA:        return "GAMMA";
    case faultDistributeType::DETERMINISTIC:return "DETERMINISTIC";
    }
    return "EXPONENTIAL";
}

inline std::optional<faultDistributeType> FaultDistributeTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "EXPONENTIAL")  return faultDistributeType::EXPONENTIAL;
    if (u == "WEIBULL")      return faultDistributeType::WEIBULL;
    if (u == "NORMAL")       return faultDistributeType::NORMAL;
    if (u == "LOGNORMAL")    return faultDistributeType::LOGNORMAL;
    if (u == "UNIFORM")      return faultDistributeType::UNIFORM;
    if (u == "GAMMA")        return faultDistributeType::GAMMA;
    if (u == "DETERMINISTIC")return faultDistributeType::DETERMINISTIC;
    return std::nullopt;
}

enum class FMECAType {
    FUNCTION,
    HARDWARE,
    SOFTWARE,
    UNDEFINED
};

inline const char* ToString(FMECAType t) noexcept
{
    switch (t)
    {
    case FMECAType::FUNCTION:  return "FUNCTION";
    case FMECAType::HARDWARE:  return "HARDWARE";
    case FMECAType::SOFTWARE:  return "SOFTWARE";
    case FMECAType::UNDEFINED: return "UNDEFINED";
    }
    return "UNDEFINED";
}

inline std::optional<FMECAType> FMECATypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "FUNCTION")  return FMECAType::FUNCTION;
    if (u == "HARDWARE")  return FMECAType::HARDWARE;
    if (u == "SOFTWARE")  return FMECAType::SOFTWARE;
    if (u == "UNDEFINED") return FMECAType::UNDEFINED;
    return std::nullopt;
}

enum class FaultModeType {
    FUNCTIONAL_LOSS,
    FUNCTIONAL_DEGRADATION,
    INTERMITTENT,
    PARAMETRIC_DRIFT,
    CATASTROPHIC,
    LATCHED,
    TRANSIENT,
    UNDEFINED
};
inline const char* ToString(FaultModeType t) noexcept
{
    switch (t)
    {
    case FaultModeType::FUNCTIONAL_LOSS:        return "FUNCTIONAL_LOSS";
    case FaultModeType::FUNCTIONAL_DEGRADATION: return "FUNCTIONAL_DEGRADATION";
    case FaultModeType::INTERMITTENT:           return "INTERMITTENT";
    case FaultModeType::PARAMETRIC_DRIFT:       return "PARAMETRIC_DRIFT";
    case FaultModeType::CATASTROPHIC:           return "CATASTROPHIC";
    case FaultModeType::LATCHED:                return "LATCHED";
    case FaultModeType::TRANSIENT:              return "TRANSIENT";
    case FaultModeType::UNDEFINED:              return "UNDEFINED";
    }
    return "UNDEFINED";
}

inline std::optional<FaultModeType> FaultModeTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "FUNCTIONAL_LOSS")        return FaultModeType::FUNCTIONAL_LOSS;
    if (u == "FUNCTIONAL_DEGRADATION") return FaultModeType::FUNCTIONAL_DEGRADATION;
    if (u == "INTERMITTENT")           return FaultModeType::INTERMITTENT;
    if (u == "PARAMETRIC_DRIFT")       return FaultModeType::PARAMETRIC_DRIFT;
    if (u == "CATASTROPHIC")           return FaultModeType::CATASTROPHIC;
    if (u == "LATCHED")                return FaultModeType::LATCHED;
    if (u == "TRANSIENT")              return FaultModeType::TRANSIENT;
    if (u == "UNDEFINED")              return FaultModeType::UNDEFINED;
    return std::nullopt;
}

enum class RiskPriority {
    VERY_LOW,
    LOW,
    MEDIUM,
    HIGH,
    VERY_HIGH,
    CRITICAL
};

inline const char* ToString(RiskPriority v) noexcept
{
    switch (v)
    {
    case RiskPriority::VERY_LOW:  return "VERY_LOW";
    case RiskPriority::LOW:       return "LOW";
    case RiskPriority::MEDIUM:    return "MEDIUM";
    case RiskPriority::HIGH:      return "HIGH";
    case RiskPriority::VERY_HIGH: return "VERY_HIGH";
    case RiskPriority::CRITICAL:  return "CRITICAL";
    }
    return "VERY_LOW";
}

inline std::optional<RiskPriority> RiskPriorityFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "VERY_LOW")  return RiskPriority::VERY_LOW;
    if (u == "LOW")       return RiskPriority::LOW;
    if (u == "MEDIUM")    return RiskPriority::MEDIUM;
    if (u == "HIGH")      return RiskPriority::HIGH;
    if (u == "VERY_HIGH") return RiskPriority::VERY_HIGH;
    if (u == "CRITICAL")  return RiskPriority::CRITICAL;
    return std::nullopt;
}

enum class CAStatus {
    NOT_STARTED,
    PLANNED,
    IN_PROGRESS,
    COMPLETED,
    VERIFIED,
    CLOSED,
    DEFERRED
};

inline const char* ToString(CAStatus s) noexcept
{
    switch (s)
    {
    case CAStatus::NOT_STARTED: return "NOT_STARTED";
    case CAStatus::PLANNED:     return "PLANNED";
    case CAStatus::IN_PROGRESS: return "IN_PROGRESS";
    case CAStatus::COMPLETED:   return "COMPLETED";
    case CAStatus::VERIFIED:    return "VERIFIED";
    case CAStatus::CLOSED:      return "CLOSED";
    case CAStatus::DEFERRED:    return "DEFERRED";
    }
    return "NOT_STARTED";
}

inline std::optional<CAStatus> CAStatusFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "NOT_STARTED") return CAStatus::NOT_STARTED;
    if (u == "PLANNED")     return CAStatus::PLANNED;
    if (u == "IN_PROGRESS") return CAStatus::IN_PROGRESS;
    if (u == "COMPLETED")   return CAStatus::COMPLETED;
    if (u == "VERIFIED")    return CAStatus::VERIFIED;
    if (u == "CLOSED")      return CAStatus::CLOSED;
    if (u == "DEFERRED")    return CAStatus::DEFERRED;
    return std::nullopt;
}
enum class CAType {
    DESIGN_CHANGE,
    PROCESS_CHANGE,
    INSPECTION_ENHANCEMENT,
    MAINTENANCE_PROCEDURE,
    OPERATIONAL_CHANGE,
    REDUNDANCY_ADDED,
    DERATING,
    WARNING_ADDED
};
inline const char* ToString(CAType t) noexcept
{
    switch (t)
    {
    case CAType::DESIGN_CHANGE:          return "DESIGN_CHANGE";
    case CAType::PROCESS_CHANGE:         return "PROCESS_CHANGE";
    case CAType::INSPECTION_ENHANCEMENT: return "INSPECTION_ENHANCEMENT";
    case CAType::MAINTENANCE_PROCEDURE:  return "MAINTENANCE_PROCEDURE";
    case CAType::OPERATIONAL_CHANGE:     return "OPERATIONAL_CHANGE";
    case CAType::REDUNDANCY_ADDED:       return "REDUNDANCY_ADDED";
    case CAType::DERATING:               return "DERATING";
    case CAType::WARNING_ADDED:          return "WARNING_ADDED";
    }
    return "DESIGN_CHANGE";
}

inline std::optional<CAType> CATypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "DESIGN_CHANGE")          return CAType::DESIGN_CHANGE;
    if (u == "PROCESS_CHANGE")         return CAType::PROCESS_CHANGE;
    if (u == "INSPECTION_ENHANCEMENT") return CAType::INSPECTION_ENHANCEMENT;
    if (u == "MAINTENANCE_PROCEDURE")  return CAType::MAINTENANCE_PROCEDURE;
    if (u == "OPERATIONAL_CHANGE")     return CAType::OPERATIONAL_CHANGE;
    if (u == "REDUNDANCY_ADDED")       return CAType::REDUNDANCY_ADDED;
    if (u == "DERATING")               return CAType::DERATING;
    if (u == "WARNING_ADDED")          return CAType::WARNING_ADDED;
    return std::nullopt;
}

enum class FaultCauseType {
    DESIGN_DEFECT,
    MANUFACTURING_DEFECT,
    MATERIAL_DEFECT,
    ASSEMBLY_ERROR,
    WEAR_OUT,
    OVERSTRESS,
    ENVIRONMENTAL,
    HUMAN_ERROR,
    SOFTWARE_ERROR,
    SUPPLY_CHAIN
};
inline const char* ToString(FaultCauseType t) noexcept
{
    switch (t)
    {
    case FaultCauseType::DESIGN_DEFECT:        return "DESIGN_DEFECT";
    case FaultCauseType::MANUFACTURING_DEFECT: return "MANUFACTURING_DEFECT";
    case FaultCauseType::MATERIAL_DEFECT:      return "MATERIAL_DEFECT";
    case FaultCauseType::ASSEMBLY_ERROR:       return "ASSEMBLY_ERROR";
    case FaultCauseType::WEAR_OUT:             return "WEAR_OUT";
    case FaultCauseType::OVERSTRESS:           return "OVERSTRESS";
    case FaultCauseType::ENVIRONMENTAL:        return "ENVIRONMENTAL";
    case FaultCauseType::HUMAN_ERROR:          return "HUMAN_ERROR";
    case FaultCauseType::SOFTWARE_ERROR:       return "SOFTWARE_ERROR";
    case FaultCauseType::SUPPLY_CHAIN:         return "SUPPLY_CHAIN";
    }
    return "DESIGN_DEFECT";
}

inline std::optional<FaultCauseType> FaultCauseTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "DESIGN_DEFECT")        return FaultCauseType::DESIGN_DEFECT;
    if (u == "MANUFACTURING_DEFECT") return FaultCauseType::MANUFACTURING_DEFECT;
    if (u == "MATERIAL_DEFECT")      return FaultCauseType::MATERIAL_DEFECT;
    if (u == "ASSEMBLY_ERROR")       return FaultCauseType::ASSEMBLY_ERROR;
    if (u == "WEAR_OUT")             return FaultCauseType::WEAR_OUT;
    if (u == "OVERSTRESS")           return FaultCauseType::OVERSTRESS;
    if (u == "ENVIRONMENTAL")        return FaultCauseType::ENVIRONMENTAL;
    if (u == "HUMAN_ERROR")          return FaultCauseType::HUMAN_ERROR;
    if (u == "SOFTWARE_ERROR")       return FaultCauseType::SOFTWARE_ERROR;
    if (u == "SUPPLY_CHAIN")         return FaultCauseType::SUPPLY_CHAIN;
    return std::nullopt;
}

enum class AssociationType {
    ONE_TO_ONE,
    AGGREGATION,
    DECOMPOSITION,
    FUNCTIONAL_SIDE,
    WEIGHTED
};
inline const char* ToString(AssociationType t) noexcept
{
    switch (t)
    {
    case AssociationType::ONE_TO_ONE:      return "ONE_TO_ONE";
    case AssociationType::AGGREGATION:     return "AGGREGATION";
    case AssociationType::DECOMPOSITION:   return "DECOMPOSITION";
    case AssociationType::FUNCTIONAL_SIDE: return "FUNCTIONAL_SIDE";
    case AssociationType::WEIGHTED:        return "WEIGHTED";
    }
    return "ONE_TO_ONE";
}

inline std::optional<AssociationType> AssociationTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "ONE_TO_ONE")      return AssociationType::ONE_TO_ONE;
    if (u == "AGGREGATION")     return AssociationType::AGGREGATION;
    if (u == "DECOMPOSITION")   return AssociationType::DECOMPOSITION;
    if (u == "FUNCTIONAL_SIDE") return AssociationType::FUNCTIONAL_SIDE;
    if (u == "WEIGHTED")        return AssociationType::WEIGHTED;
    return std::nullopt;
}

enum class FailureType {
    TOTAL_FAILURE,
    PARTIAL_FAILURE,
    DEGRADED_MODE,
    INTERMITTENT
};

inline const char* ToString(FailureType m) noexcept
{
    switch (m)
    {
    case FailureType::TOTAL_FAILURE:    return "TOTAL_FAILURE";
    case FailureType::PARTIAL_FAILURE:  return "PARTIAL_FAILURE";
    case FailureType::DEGRADED_MODE:    return "DEGRADED_MODE";
    case FailureType::INTERMITTENT:     return "INTERMITTENT";
    }
    return "TOTAL_FAILURE";
}

inline std::optional<FailureType> FailureModeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "TOTAL_FAILURE")    return FailureType::TOTAL_FAILURE;
    if (u == "PARTIAL_FAILURE")  return FailureType::PARTIAL_FAILURE;
    if (u == "DEGRADED_MODE")    return FailureType::DEGRADED_MODE;
    if (u == "INTERMITTENT")     return FailureType::INTERMITTENT;
    return std::nullopt;
}

// 失效事件类型枚举
enum class EventType {
    Basic,          // 底事件（无子事件）
    Intermediate,   // 中间事件（既有子事件又有父事件）
    Top            // 顶事件（无父事件，指向虚拟节点）
};

inline const char* ToString(EventType e) noexcept
{
    switch (e)
    {
    case EventType::Basic:        return "BASIC";
    case EventType::Intermediate: return "INTERMEDIATE";
    case EventType::Top:          return "TOP";
    }
    return "BASIC";
}

inline std::optional<EventType> EventTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "BASIC")        return EventType::Basic;
    if (u == "INTERMEDIATE") return EventType::Intermediate;
    if (u == "TOP")          return EventType::Top;
    return std::nullopt;
}

//失效影响类型
enum class EffectType {
    Local,          // 局部影响（仅影响所在节点）
    Propagate,      // 传播影响（影响父节点直到顶事件）
    End            // 最终影响（影响最终用户或系统功能）
};

inline const char* ToString(EffectType e) noexcept
{
    switch (e)
    {
    case EffectType::Local:     return "LOCAL";
    case EffectType::Propagate: return "PROPAGATE";
    case EffectType::End:       return "END";
    }
    return "LOCAL";
}

inline std::optional<EffectType> EffectTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "LOCAL")     return EffectType::Local;
    if (u == "PROPAGATE") return EffectType::Propagate;
    if (u == "END")       return EffectType::End;
    return std::nullopt;
}

// 节点类型枚举
enum class FMEANodeType {
    System,         // 虚拟系统级（用于最终影响）
    Subsystem,      // 子系统级
    Component,      // 组件级
    Part           // 零件级
};

inline const char* ToString(FMEANodeType n) noexcept
{
    switch (n)
    {
    case FMEANodeType::System:    return "SYSTEM";
    case FMEANodeType::Subsystem: return "SUBSYSTEM";
    case FMEANodeType::Component: return "COMPONENT";
    case FMEANodeType::Part:      return "PART";
    }
    return "SYSTEM";
}

inline std::optional<FMEANodeType> FMEANodeTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "SYSTEM")    return FMEANodeType::System;
    if (u == "SUBSYSTEM") return FMEANodeType::Subsystem;
    if (u == "COMPONENT") return FMEANodeType::Component;
    if (u == "PART")      return FMEANodeType::Part;
    return std::nullopt;
}

// 节点类型枚举
enum class HardwareNodeType {
    System,         // 虚拟系统级（用于最终影响）
    Subsystem,      // 子系统级
    Component,      // 组件级
    Part           // 零件级
};

inline const char* ToString(HardwareNodeType n) noexcept
{
    switch (n)
    {
    case HardwareNodeType::System:    return "SYSTEM";
    case HardwareNodeType::Subsystem: return "SUBSYSTEM";
    case HardwareNodeType::Component: return "COMPONENT";
    case HardwareNodeType::Part:      return "PART";
    }
    return "SYSTEM";
}

inline std::optional<HardwareNodeType> HardwareNodeTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "SYSTEM")    return HardwareNodeType::System;
    if (u == "SUBSYSTEM") return HardwareNodeType::Subsystem;
    if (u == "COMPONENT") return HardwareNodeType::Component;
    if (u == "PART")      return HardwareNodeType::Part;
    return std::nullopt;
}

// 节点类型枚举
enum class FunctionNodeType {
    System,         // 虚拟系统级（用于最终影响）
    Subsystem,      // 子系统级
    Fun,      // 组件级
    Module           // 零件级
};

inline const char* ToString(FunctionNodeType n) noexcept
{
    switch (n)
    {
    case FunctionNodeType::System:    return "SYSTEM";
    case FunctionNodeType::Subsystem: return "SUBSYSTEM";
    case FunctionNodeType::Fun:       return "FUN";
    case FunctionNodeType::Module:    return "MODULE";
    }
    return "SYSTEM";
}

inline std::optional<FunctionNodeType> FunctionNodeTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "SYSTEM")    return FunctionNodeType::System;
    if (u == "SUBSYSTEM") return FunctionNodeType::Subsystem;
    if (u == "FUN")       return FunctionNodeType::Fun;
    if (u == "MODULE")    return FunctionNodeType::Module;
    return std::nullopt;
}

// 节点类型枚举
enum class ProcessNodeType {
    System,         // 虚拟系统级（用于最终影响）
    Subsystem,      // 子系统级
    Proc,      // 组件级
    PartFactor           // 零件级
};

inline const char* ToString(ProcessNodeType n) noexcept
{
    switch (n)
    {
    case ProcessNodeType::System:    return "SYSTEM";
    case ProcessNodeType::Subsystem: return "SUBSYSTEM";
    case ProcessNodeType::Proc:      return "PROC";
    case ProcessNodeType::PartFactor:return "PART_FACTOR";
    }
    return "SYSTEM";
}

inline std::optional<ProcessNodeType> ProcessNodeTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "SYSTEM")       return ProcessNodeType::System;
    if (u == "SUBSYSTEM")    return ProcessNodeType::Subsystem;
    if (u == "PROC")         return ProcessNodeType::Proc;
    if (u == "PART_FACTOR" || u == "PARTFACTOR") return ProcessNodeType::PartFactor;
    return std::nullopt;
}

// 控制措施类型
enum class ControlType {
    Prevention,     // 预防控制
    Detection       // 探测控制
};

inline const char* ToString(ControlType c) noexcept
{
    switch (c)
    {
    case ControlType::Prevention: return "PREVENTION";
    case ControlType::Detection:  return "DETECTION";
    }
    return "PREVENTION";
}

inline std::optional<ControlType> ControlTypeFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "PREVENTION") return ControlType::Prevention;
    if (u == "DETECTION")  return ControlType::Detection;
    return std::nullopt;
}

// 探测方法
enum class DetectionMethod {
    AutoInline,     // 在线自动检测
    AutoOffline,    // 离线自动检测
    ManualInline,   // 在线人工检测
    ManualOffline,  // 离线人工检测
    DesignReview,   // 设计评审
    Simulation,     // 仿真分析
    Testing         // 测试验证
};

inline const char* ToString(DetectionMethod d) noexcept
{
    switch (d)
    {
    case DetectionMethod::AutoInline:   return "AUTO_INLINE";
    case DetectionMethod::AutoOffline:  return "AUTO_OFFLINE";
    case DetectionMethod::ManualInline: return "MANUAL_INLINE";
    case DetectionMethod::ManualOffline:return "MANUAL_OFFLINE";
    case DetectionMethod::DesignReview: return "DESIGN_REVIEW";
    case DetectionMethod::Simulation:   return "SIMULATION";
    case DetectionMethod::Testing:      return "TESTING";
    }
    return "AUTO_INLINE";
}

inline std::optional<DetectionMethod> DetectionMethodFromString(const std::string& s) noexcept
{
    std::string u(s.size(), '\0');
    std::transform(s.begin(), s.end(), u.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    if (u == "AUTO_INLINE" || u == "AUTOINLINE")   return DetectionMethod::AutoInline;
    if (u == "AUTO_OFFLINE" || u == "AUTOOFFLINE") return DetectionMethod::AutoOffline;
    if (u == "MANUAL_INLINE" || u == "MANUALINLINE") return DetectionMethod::ManualInline;
    if (u == "MANUAL_OFFLINE" || u == "MANUALOFFLINE") return DetectionMethod::ManualOffline;
    if (u == "DESIGN_REVIEW" || u == "DESIGNREVIEW") return DetectionMethod::DesignReview;
    if (u == "SIMULATION")   return DetectionMethod::Simulation;
    if (u == "TESTING")      return DetectionMethod::Testing;
    return std::nullopt;
}

/// 多阶段静态可靠性分析的查询目标（与 docs/任务剖面-多阶段可靠性与阶段传递图-共识与实施计划.md 第四节一致）。
/// S2 与 S4 辨析：二者共用「阶段序号 k」，但事件不同——S2 只问第 k 个正式剖面**单张阶段图**上的系统 s–t 终端可靠度 R_k；S4 问前 k 个剖面各自单图终端可靠度 R_1…R_k 的**连乘** ∏R_i（独立阶段近似）。详见 docs/S4与S2-Mission静态目标说明.md。
enum class StaticAnalysisGoal {
    MissionEndSystemReliability = 1,           ///< S1 默认：全任务末系统可靠度
    SystemReliabilityEndOfPhaseK = 2,        ///< S2：第 k 阶段单图终端可靠度 R_k（须 k≥1；非连乘）
    SystemReliabilityStartOfPhaseK = 3,      ///< S3
    CumulativeMissionSuccessThroughPhaseK = 4, ///< S4：前 k 阶段终端可靠度连乘 ∏R_i（与 S2 区分）
    ConditionalPhaseKEffectiveness = 5,      ///< S5
    InstanceReliabilityEndOfPhaseK = 6,      ///< S6
    CutSetDerivedReport = 7,                 ///< S7 派生报告（逐阶段 S7a）
    CrossPhaseCutSetReport = 8               ///< S7d：Mission 展开图跨阶段最小路集/割集（无投影）
};

inline constexpr StaticAnalysisGoal kDefaultStaticAnalysisGoal =
    StaticAnalysisGoal::MissionEndSystemReliability;

inline const char* ToString(StaticAnalysisGoal g) noexcept
{
    switch (g)
    {
    case StaticAnalysisGoal::MissionEndSystemReliability:
        return "S1_MissionEndSystemReliability";
    case StaticAnalysisGoal::SystemReliabilityEndOfPhaseK:
        return "S2_SystemReliabilityEndOfPhaseK";
    case StaticAnalysisGoal::SystemReliabilityStartOfPhaseK:
        return "S3_SystemReliabilityStartOfPhaseK";
    case StaticAnalysisGoal::CumulativeMissionSuccessThroughPhaseK:
        return "S4_CumulativeMissionSuccessThroughPhaseK";
    case StaticAnalysisGoal::ConditionalPhaseKEffectiveness:
        return "S5_ConditionalPhaseKEffectiveness";
    case StaticAnalysisGoal::InstanceReliabilityEndOfPhaseK:
        return "S6_InstanceReliabilityEndOfPhaseK";
    case StaticAnalysisGoal::CutSetDerivedReport:
        return "S7_CutSetDerivedReport";
    case StaticAnalysisGoal::CrossPhaseCutSetReport:
        return "S7d_CrossPhaseCutSetReport";
    }
    return "S1_MissionEndSystemReliability";
}

inline std::optional<StaticAnalysisGoal> StaticAnalysisGoalFromInt(int v) noexcept
{
    switch (v)
    {
    case 1: return StaticAnalysisGoal::MissionEndSystemReliability;
    case 2: return StaticAnalysisGoal::SystemReliabilityEndOfPhaseK;
    case 3: return StaticAnalysisGoal::SystemReliabilityStartOfPhaseK;
    case 4: return StaticAnalysisGoal::CumulativeMissionSuccessThroughPhaseK;
    case 5: return StaticAnalysisGoal::ConditionalPhaseKEffectiveness;
    case 6: return StaticAnalysisGoal::InstanceReliabilityEndOfPhaseK;
    case 7: return StaticAnalysisGoal::CutSetDerivedReport;
    case 8: return StaticAnalysisGoal::CrossPhaseCutSetReport;
    default: return std::nullopt;
    }
}