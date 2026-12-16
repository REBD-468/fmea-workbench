#include "FmeaTemplateRuleRepositoryOrm.h"

#include <QVariantMap>
#include <QSqlDatabase>
#include <QSqlQuery>

#include "AutoOrm.h"
#include "OrmRepository.h"

FmeaTemplateRuleRepositoryOrm::FmeaTemplateRuleRepositoryOrm(QObject* parent)
    : QObject(parent)
{
    ensureTable();
}

bool FmeaTemplateRuleRepositoryOrm::ensureTable() const
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;

    QSqlDatabase db = ormMgr.database();
    AutoOrm autoOrm(db);

    FmeaTemplateRuleEntity dummy;
    // 使用 snake_case 表名，与 FMEA 实体保持一致风格
    if (!autoOrm.ensureTable(&dummy,
                             QStringLiteral("fmea_template_rule"),
                             QStringLiteral("id")))
        return false;

    // 迁移：若表已存在但缺少 group_name 列则添加
    QSqlQuery q(db);
    if (q.exec(QStringLiteral("PRAGMA table_info(fmea_template_rule)"))) {
        bool hasGroupName = false;
        while (q.next()) {
            if (q.value(1).toString() == QStringLiteral("group_name")) {
                hasGroupName = true;
                break;
            }
        }
        if (!hasGroupName && q.exec(QStringLiteral("ALTER TABLE fmea_template_rule ADD COLUMN group_name TEXT")))
            ; // 迁移成功
    }
    // 迁移：语义自定义文案（非空则参与导入）
    if (q.exec(QStringLiteral("PRAGMA table_info(fmea_template_rule)"))) {
        bool hasSemanticLabel = false;
        while (q.next()) {
            if (q.value(1).toString() == QStringLiteral("semantic_label")) {
                hasSemanticLabel = true;
                break;
            }
        }
        if (!hasSemanticLabel && q.exec(QStringLiteral("ALTER TABLE fmea_template_rule ADD COLUMN semantic_label TEXT")))
            ; // 迁移成功
    }
    return true;
}

bool FmeaTemplateRuleRepositoryOrm::save(const FmeaTemplateRule& rule)
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;
    if (!ensureTable())
        return false;

    std::unique_ptr<FmeaTemplateRuleEntity> e(
        FmeaTemplateRuleEntity::fromDomain(rule));

    return ormMgr.save(e.get(),
                       QStringLiteral("fmea_template_rule"),
                       QStringLiteral("id"));
}

bool FmeaTemplateRuleRepositoryOrm::saveAllForTemplate(const QList<FmeaTemplateRule>& rules,
                                                       const std::string& templateName)
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;
    if (!ensureTable())
        return false;

    if (!ormMgr.beginTransaction())
        return false;

    QSqlDatabase db = ormMgr.database();
    bool ok = true;

    // 先清空该模板下旧的规则
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM fmea_template_rule WHERE template_name = ?"));
        q.addBindValue(QString::fromUtf8(templateName));
        if (!q.exec())
            ok = false;
    }

    if (ok) {
        for (const FmeaTemplateRule& r : rules) {
            if (!save(r)) {
                ok = false;
                break;
            }
        }
    }

    if (ok) ok = ormMgr.commit();
    else    ormMgr.rollback();

    return ok;
}

QList<FmeaTemplateRule> FmeaTemplateRuleRepositoryOrm::listByTemplate(const QString& templateName) const
{
    QList<FmeaTemplateRule> result;

    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return result;
    if (!ensureTable())
        return result;

    QString where;
    if (!templateName.isEmpty()) {
        where = QStringLiteral("template_name = '%1'")
                    .arg(QString(templateName).replace('\'', "''"));
    }

    QList<QVariantMap> rows =
        ormMgr.list(QStringLiteral("fmea_template_rule"), where, QStringLiteral("id"));

    for (const QVariantMap& r : rows) {
        FmeaTemplateRuleEntity e;
        const QMetaObject* mo = e.metaObject();
        for (auto it = r.constBegin(); it != r.constEnd(); ++it) {
            int idx = mo->indexOfProperty(it.key().toUtf8().constData());
            if (idx >= 0)
                e.setProperty(it.key().toUtf8().constData(), it.value());
        }
        result.append(e.toDomain());
    }

    return result;
}

bool FmeaTemplateRuleRepositoryOrm::removeAllForTemplate(const QString& templateName)
{
    auto& ormMgr = OrmManager::instance();
    if (!ormMgr.isOpen())
        return false;
    if (!ensureTable())
        return false;

    if (!ormMgr.beginTransaction())
        return false;

    QSqlDatabase db = ormMgr.database();

    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM fmea_template_rule WHERE template_name = ?"));
    q.addBindValue(templateName);
    bool ok = q.exec();

    if (ok) ok = ormMgr.commit();
    else    ormMgr.rollback();

    return ok;
}

