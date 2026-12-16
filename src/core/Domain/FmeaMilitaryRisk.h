#pragma once

#include "core_global.h"
#include <string>
#include <utility>
#include <vector>

/**
 * 军工 FMECA 风险指数轨（与 SOD/RPN/AP 平行，不桥接）。
 * 危险可能性等级 A–E × 严酷度 I–IV → 风险指数 1–20，再套评价准则。
 */
struct CORE_EXPORT FmeaMilitaryRisk {
    enum class Track {
        MilitaryRiskIndex = 0, /**< 默认：风险指数矩阵 */
        SodRpnAp = 1           /**< 兼容：SOD → RPN/AP（及 CA） */
    };

    /** 默认矩阵（与 docs/风险评价指数矩阵.xlsx、FmLibDb 种子一致）：行 A–E，列 I–IV */
    static int defaultRiskIndex(char probLevel, int severityGjb1to4);

    /** 评价准则区间 → 描述；找不到返回空 */
    static std::string defaultCriteriaDescribe(int riskIndex);

    /** 规范化可能性等级：接受 A–E / a–e / 全角等，非法返回 '\\0' */
    static char normalizeProbLevel(const std::string& raw);

    /** 严酷度是否为一类（GJB：I → 1） */
    static bool isClassISeverity(int severityGjb1to4);
    /** 严酷度是否为二类（GJB：II → 2）；含一类时请分别过滤 */
    static bool isClassIISeverity(int severityGjb1to4);

    static const char* trackToken(Track t);
    static Track trackFromToken(const std::string& token);

    /** 解析 Excel/表头是否像军工体系（含 I–IV 严酷度或 A–E 可能性列线索） */
    struct CORE_EXPORT ExcelMilitaryHints {
        bool hasGjbSeverityLabels = false;   /**< 表头/样例含 I/II/Ⅲ/IV 等 */
        bool hasProbLevelColumn = false;     /**< 含危险可能性/概率等级/发生度等级(A-E) */
        bool hasSodOccurrenceColumn = false; /**< 含发生度 O 数值列 */
        bool hasAiagSeverityRangeHint = false; /**< 出现 >4 的严酷度样例 */
        ExcelMilitaryHints() = default;
        bool looksMilitary() const {
            return hasGjbSeverityLabels || hasProbLevelColumn;
        }
        bool looksSodOnly() const {
            return hasSodOccurrenceColumn && !looksMilitary();
        }
    };
};
