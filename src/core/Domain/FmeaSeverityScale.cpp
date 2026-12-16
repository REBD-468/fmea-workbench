#include "FmeaSeverityScale.h"
#include <algorithm>
#include <cmath>

FmeaSeverityScale::FmeaSeverityScale() = default;

FmeaSeverityScale FmeaSeverityScale::aiagVda()
{
    FmeaSeverityScale s;
    s.kind = Kind::AiagVda;
    s.minValue = 1;
    s.maxValue = 10;
    s.higherIsMoreSevere = true;
    s.highSeverityBound = 9;
    s.defaultCriticalThreshold = 7;
    s.labels = {
        {1, "1 极轻微"}, {2, "2 轻微"}, {3, "3 很低"}, {4, "4 低"},
        {5, "5 中等"}, {6, "6 中等偏高"}, {7, "7 高"}, {8, "8 很高"},
        {9, "9 严重"}, {10, "10 灾难性"}
    };
    return s;
}

FmeaSeverityScale FmeaSeverityScale::gjbZ1391()
{
    FmeaSeverityScale s;
    s.kind = Kind::GjbZ1391;
    s.minValue = 1;
    s.maxValue = 4;
    s.higherIsMoreSevere = false;
    s.highSeverityBound = 2;
    s.defaultCriticalThreshold = 2;
    s.labels = {
        {1, "I(灾难的)"},
        {2, "II(致命的)"},
        {3, "III(中等的)"},
        {4, "IV(轻度的)"}
    };
    return s;
}

FmeaSeverityScale FmeaSeverityScale::custom(int minV, int maxV, bool higherWorse,
    const std::map<int, std::string>& labels)
{
    FmeaSeverityScale s;
    s.kind = Kind::Custom;
    s.minValue = (std::min)(minV, maxV);
    s.maxValue = (std::max)(minV, maxV);
    if (s.minValue < 1)
        s.minValue = 1;
    if (s.maxValue < s.minValue)
        s.maxValue = s.minValue;
    s.higherIsMoreSevere = higherWorse;
    s.labels = labels;
    // 若提供了说明表，按键值校正区间（忽略空键）
    if (!labels.empty()) {
        int lo = labels.begin()->first;
        int hi = labels.begin()->first;
        for (const auto& kv : labels) {
            if (kv.first < lo)
                lo = kv.first;
            if (kv.first > hi)
                hi = kv.first;
        }
        if (lo >= 1) {
            s.minValue = lo;
            s.maxValue = hi;
        }
    }
    if (higherWorse) {
        // 默认：最高两档视为高严酷
        s.highSeverityBound = (std::max)(s.minValue, s.maxValue - 1);
        s.defaultCriticalThreshold = s.minValue
            + (s.maxValue - s.minValue) * 7 / 10;
        if (s.defaultCriticalThreshold < s.minValue)
            s.defaultCriticalThreshold = s.minValue;
    } else {
        s.highSeverityBound = (std::min)(s.maxValue, s.minValue + 1);
        s.defaultCriticalThreshold = s.highSeverityBound;
    }
    return s;
}

bool FmeaSeverityScale::isValidConfig() const
{
    return minValue >= 1 && maxValue >= minValue && maxValue <= 100;
}

bool FmeaSeverityScale::isInRange(int severity) const
{
    return severity >= minValue && severity <= maxValue;
}

bool FmeaSeverityScale::isHighSeverity(int severity) const
{
    if (!isInRange(severity))
        return false;
    if (higherIsMoreSevere)
        return severity >= highSeverityBound;
    return severity <= highSeverityBound;
}

bool FmeaSeverityScale::meetsCriticalThreshold(int severity, int threshold) const
{
    if (!isInRange(severity))
        return false;
    const int t = clamp(threshold);
    if (higherIsMoreSevere)
        return severity >= t;
    return severity <= t;
}

int FmeaSeverityScale::clamp(int severity) const
{
    if (severity < minValue)
        return minValue;
    if (severity > maxValue)
        return maxValue;
    return severity;
}

std::string FmeaSeverityScale::displayLabel(int severity) const
{
    const auto it = labels.find(severity);
    if (it != labels.end() && !it->second.empty())
        return it->second;
    return std::to_string(severity);
}

int FmeaSeverityScale::convertValue(int value, const FmeaSeverityScale& from, const FmeaSeverityScale& to)
{
    if (!from.isValidConfig() || !to.isValidConfig())
        return to.minValue;

    // 标准表：AIAG ↔ GJB
    if (from.kind == Kind::AiagVda && to.kind == Kind::GjbZ1391) {
        if (value >= 9)
            return 1;
        if (value >= 7)
            return 2;
        if (value >= 4)
            return 3;
        return 4;
    }
    if (from.kind == Kind::GjbZ1391 && to.kind == Kind::AiagVda) {
        switch (from.clamp(value)) {
        case 1: return 10;
        case 2: return 8;
        case 3: return 5;
        default: return 2;
        }
    }

    // 归一化到 [0,1] 严酷度强度（0=最轻，1=最重），再映射到目标
    auto intensity = [](int v, const FmeaSeverityScale& s) -> double {
        const int c = s.clamp(v);
        if (s.maxValue == s.minValue)
            return 0.0;
        const double t = static_cast<double>(c - s.minValue)
            / static_cast<double>(s.maxValue - s.minValue);
        return s.higherIsMoreSevere ? t : (1.0 - t);
    };
    const double intens = intensity(value, from);
    double tTarget = to.higherIsMoreSevere ? intens : (1.0 - intens);
    const double mapped = to.minValue
        + tTarget * static_cast<double>(to.maxValue - to.minValue);
    return to.clamp(static_cast<int>(std::lround(mapped)));
}

std::string FmeaSeverityScale::kindToken() const
{
    switch (kind) {
    case Kind::AiagVda: return "aiag_vda";
    case Kind::GjbZ1391: return "gjb_z1391";
    case Kind::Custom: return "custom";
    }
    return "gjb_z1391";
}

FmeaSeverityScale::Kind FmeaSeverityScale::kindFromToken(const std::string& token)
{
    if (token == "aiag_vda")
        return Kind::AiagVda;
    if (token == "custom")
        return Kind::Custom;
    return Kind::GjbZ1391;
}
