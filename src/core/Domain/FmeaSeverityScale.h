#pragma once

#include "core_global.h"
#include <map>
#include <string>
#include <vector>

/**
 * 项目级严酷度评分体系。
 * - AiagVda：AIAG-VDA FMEA，1~10，数值越大越严酷
 * - GjbZ1391：GJB/Z 1391 四级定性，1~4（I~IV），数值越小越严酷（与基础库/Excel 罗马数字一致）
 * - Custom：用户自定义区间与方向（可来自导入约定）
 */
struct CORE_EXPORT FmeaSeverityScale {
    enum class Kind {
        AiagVda = 0,
        GjbZ1391 = 1,
        Custom = 2
    };

    FmeaSeverityScale();

    Kind kind = Kind::GjbZ1391;
    int minValue = 1;
    int maxValue = 4;
    /** true：数值越大越严酷（AIAG）；false：数值越小越严酷（GJB） */
    bool higherIsMoreSevere = false;
    /** 需要填写依据的「高严酷」边界：AIAG 为 >=9；GJB 为 <=2（I/II） */
    int highSeverityBound = 2;
    /** 关键部件清单默认阈值（AIAG 常用 7；GJB 常用 2 表示 I/II） */
    int defaultCriticalThreshold = 2;
    /** 可选显示名；空则用数字或 GJB 罗马默认名 */
    std::map<int, std::string> labels;

    static FmeaSeverityScale aiagVda();
    static FmeaSeverityScale gjbZ1391();
    /**
     * 用户自定义区间与方向。
     * @param labels 各数值对应说明（自定义体系应完整提供，供界面下拉显示）
     */
    static FmeaSeverityScale custom(int minV, int maxV, bool higherWorse,
        const std::map<int, std::string>& labels = {});

    bool isValidConfig() const;
    bool isInRange(int severity) const;
    /** 是否属于需填写依据的高严酷等级 */
    bool isHighSeverity(int severity) const;
    /**
     * 是否达到关键部件清单阈值。
     * higherIsMoreSevere：severity >= threshold；否则 severity <= threshold。
     */
    bool meetsCriticalThreshold(int severity, int threshold) const;
    /** 将数值规范到当前区间 */
    int clamp(int severity) const;
    std::string displayLabel(int severity) const;

    /** 体系切换时的数值换算（无效输入返回 target.minValue） */
    static int convertValue(int value, const FmeaSeverityScale& from, const FmeaSeverityScale& to);

    std::string kindToken() const;
    static Kind kindFromToken(const std::string& token);
};
