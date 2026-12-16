#pragma once

#include "QtSharedOrmGlobal.h"

#include <QObject>
#include <QList>

#include "core/Domain/FmeaTemplateRule.h"
#include "OrmManager.h"
#include "FmeaTemplateRuleEntity.h"

// FmeaTemplateRule 仓储：
// - 表：fmea_template_rule
// - 面向领域对象 FmeaTemplateRule，按 template_name 管理规则
class QTSHAREDORM_EXPORT FmeaTemplateRuleRepositoryOrm : public QObject
{
    Q_OBJECT
public:
    explicit FmeaTemplateRuleRepositoryOrm(QObject* parent = nullptr);

    // 保存（upsert）单条规则
    bool save(const FmeaTemplateRule& rule);

    // 保存某个模板下的所有规则（先清空后写入）
    bool saveAllForTemplate(const QList<FmeaTemplateRule>& rules,
                            const std::string& templateName);

    // 按模板名称列出所有规则
    QList<FmeaTemplateRule> listByTemplate(const QString& templateName) const;

    // 删除指定模板下的所有规则
    bool removeAllForTemplate(const QString& templateName);

private:
    bool ensureTable() const;
};

