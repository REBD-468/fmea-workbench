#include "FmeaMilitaryRisk.h"
#include <algorithm>
#include <cctype>

namespace {

int severityColIndex(int severityGjb1to4)
{
    if (severityGjb1to4 < 1)
        return -1;
    if (severityGjb1to4 > 4)
        return -1;
    return severityGjb1to4 - 1;
}

int probRowIndex(char p)
{
    switch (p) {
    case 'A': return 0;
    case 'B': return 1;
    case 'C': return 2;
    case 'D': return 3;
    case 'E': return 4;
    default: return -1;
    }
}

} // namespace

int FmeaMilitaryRisk::defaultRiskIndex(char probLevel, int severityGjb1to4)
{
    static const int kIndex[5][4] = {
        { 1, 3, 7, 13 },
        { 2, 5, 9, 16 },
        { 4, 6, 11, 18 },
        { 8, 10, 14, 19 },
        { 12, 15, 17, 20 },
    };
    const int r = probRowIndex(probLevel);
    const int c = severityColIndex(severityGjb1to4);
    if (r < 0 || c < 0)
        return 0;
    return kIndex[r][c];
}

std::string FmeaMilitaryRisk::defaultCriteriaDescribe(int riskIndex)
{
    if (riskIndex < 1 || riskIndex > 20)
        return {};
    if (riskIndex <= 5)
        return u8"不可接受，必须采取措施予以消除或降低，使其达到可接受的程度";
    if (riskIndex <= 9)
        return u8"有条件的接受，并采取针对性的措施";
    if (riskIndex <= 17)
        return u8"经评审或审批后可接受";
    return u8"可接受";
}

char FmeaMilitaryRisk::normalizeProbLevel(const std::string& raw)
{
    std::string s;
    s.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;
        s.push_back(static_cast<char>(c));
    }
    if (s.empty())
        return '\0';
    // 取首个字母
    for (unsigned char c : s) {
        if (std::isalpha(c)) {
            const char u = static_cast<char>(std::toupper(c));
            if (u >= 'A' && u <= 'E')
                return u;
            return '\0';
        }
    }
    return '\0';
}

bool FmeaMilitaryRisk::isClassISeverity(int severityGjb1to4)
{
    return severityGjb1to4 == 1;
}

bool FmeaMilitaryRisk::isClassIISeverity(int severityGjb1to4)
{
    return severityGjb1to4 == 2;
}

const char* FmeaMilitaryRisk::trackToken(Track t)
{
    switch (t) {
    case Track::SodRpnAp: return "sod_rpn_ap";
    case Track::MilitaryRiskIndex:
    default: return "military_risk_index";
    }
}

FmeaMilitaryRisk::Track FmeaMilitaryRisk::trackFromToken(const std::string& token)
{
    if (token == "sod_rpn_ap" || token == "sod" || token == "aiag")
        return Track::SodRpnAp;
    return Track::MilitaryRiskIndex;
}
