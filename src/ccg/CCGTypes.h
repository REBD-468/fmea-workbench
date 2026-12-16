#pragma once

#include <QString>
#include <QStringList>

/** 共因失效组：单条记录（组名、共因类型、描述、Beta、颜色、故障原因 id 列表；成员数/最高严酷度/预警等级可持久化或实时计算） */
struct CCGGroup
{
    CCGGroup() = default;

    CCGGroup(QString id_, QString name_, QString causeType_, QString description_,
             double beta_, QString color_, QStringList causeIds_ = {},
             int maxSeverity_ = 0, QString warningLevel_ = QString())
        : id(std::move(id_))
        , name(std::move(name_))
        , causeType(std::move(causeType_))
        , description(std::move(description_))
        , beta(beta_)
        , color(std::move(color_))
        , causeIds(std::move(causeIds_))
        , maxSeverity(maxSeverity_)
        , warningLevel(std::move(warningLevel_))
    {}

    QString id;
    QString name;
    QString causeType;   // 设计缺陷 | 物料批次 | 环境应力 | 人为操作
    QString description;
    double beta{0.0};
    QString color;
    QStringList causeIds;
    /** 成员数量（运行时由仓储统计；表字段可选） */
    int memberCount{0};
    /** 最高严酷度 1–10（可持久化或由看板实时计算） */
    int maxSeverity{0};
    /** 预警等级：高/中/低（可持久化或由看板根据最高严酷度计算） */
    QString warningLevel;
};

/** 共因类型枚举（下拉四项） */
namespace CCGCauseType {
inline const QString DesignDefect   = QStringLiteral("设计缺陷");
inline const QString MaterialBatch  = QStringLiteral("物料批次");
inline const QString EnvStress      = QStringLiteral("环境应力");
inline const QString HumanFactor    = QStringLiteral("人为操作");

inline QStringList all()
{
    return { DesignDefect, MaterialBatch, EnvStress, HumanFactor };
}

inline bool isValid(const QString& s)
{
    return all().contains(s);
}
}
