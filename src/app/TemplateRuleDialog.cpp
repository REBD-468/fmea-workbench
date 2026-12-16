#include "TemplateRuleDialog.h"

#include "QtSharedOrm/FmeaTemplateRuleRepositoryOrm.h"
#include "core/Domain/FmeaTemplateRule.h"

#include <QDialogButtonBox>
#include <QHash>
#include <QHeaderView>
#include <QMessageBox>
#include <QTableWidget>
#include <QUuid>
#include <QVBoxLayout>
#include <iterator>

namespace {

const char kTemplate[] = "ExcelFMEA";

struct DefaultRule {
    const char* key;
    const char* title;
    const char* header;
    FmeaTemplateRule::Role role;
};

const DefaultRule kDefaults[] = {
    {"code", "产品编码", "编码", FmeaTemplateRule::Role::NodeIdentifier},
    {"name", "产品名称", "产品", FmeaTemplateRule::Role::Remark},
    {"function", "功能", "功能", FmeaTemplateRule::Role::Remark},
    {"modeCode", "故障模式编码", "模式编码", FmeaTemplateRule::Role::FailureModeCode},
    {"mode", "故障模式", "故障模式", FmeaTemplateRule::Role::FailureModeName},
    {"cause", "故障原因", "故障原因", FmeaTemplateRule::Role::FailureCause},
    {"phase", "任务阶段", "任务阶段", FmeaTemplateRule::Role::Remark},
    {"local", "局部影响", "局部", FmeaTemplateRule::Role::FailureEffect},
    {"higher", "高一层次影响", "高一", FmeaTemplateRule::Role::FailureEffect},
    {"final", "最终影响", "最终", FmeaTemplateRule::Role::FailureEffect},
    {"severity", "严酷度", "严酷", FmeaTemplateRule::Role::Severity},
    {"occurrence", "发生度", "发生", FmeaTemplateRule::Role::Occurrence},
    {"detection", "探测度", "探测度", FmeaTemplateRule::Role::Detection},
};

} // namespace

TemplateRuleDialog::TemplateRuleDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Excel 列规则"));
    resize(560, 420);
    m_table = new QTableWidget(0, 2, this);
    m_table->setHorizontalHeaderLabels({tr("列"), tr("表头关键字")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &TemplateRuleDialog::saveRules);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(m_table);
    lay->addWidget(buttons);
    loadRules();
}

void TemplateRuleDialog::loadRules()
{
    QHash<QString, QString> saved;
    FmeaTemplateRuleRepositoryOrm repo;
    const QList<FmeaTemplateRule> rules = repo.listByTemplate(QString::fromLatin1(kTemplate));
    for (const FmeaTemplateRule& rule : rules) {
        if (!rule.enabled)
            continue;
        const QString key = QString::fromStdString(rule.semanticLabel);
        if (!key.isEmpty())
            saved.insert(key, QString::fromStdString(rule.sourceField));
    }
    m_table->setRowCount(int(std::size(kDefaults)));
    for (int i = 0; i < int(std::size(kDefaults)); ++i) {
        const DefaultRule& def = kDefaults[i];
        auto* title = new QTableWidgetItem(tr(def.title));
        title->setFlags(title->flags() & ~Qt::ItemIsEditable);
        title->setData(Qt::UserRole, QString::fromLatin1(def.key));
        title->setData(Qt::UserRole + 1, static_cast<int>(def.role));
        m_table->setItem(i, 0, title);
        const QString header = saved.value(QString::fromLatin1(def.key), QString::fromUtf8(def.header));
        m_table->setItem(i, 1, new QTableWidgetItem(header));
    }
}

void TemplateRuleDialog::saveRules()
{
    QList<FmeaTemplateRule> rules;
    for (int i = 0; i < m_table->rowCount(); ++i) {
        QTableWidgetItem* title = m_table->item(i, 0);
        QTableWidgetItem* header = m_table->item(i, 1);
        if (!title || !header)
            continue;
        FmeaTemplateRule rule;
        rule.id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        rule.templateName = kTemplate;
        rule.semanticLabel = title->data(Qt::UserRole).toString().toStdString();
        rule.sourceField = header->text().trimmed().toStdString();
        rule.role = static_cast<FmeaTemplateRule::Role>(title->data(Qt::UserRole + 1).toInt());
        rule.level = rule.role == FmeaTemplateRule::Role::FailureCause
            ? FmeaTemplateRule::Level::Cause
            : (rule.role == FmeaTemplateRule::Role::FailureEffect
                ? FmeaTemplateRule::Level::Effect
                : FmeaTemplateRule::Level::Event);
        rule.enabled = !header->text().trimmed().isEmpty();
        rules.append(rule);
    }
    FmeaTemplateRuleRepositoryOrm repo;
    if (!repo.saveAllForTemplate(rules, kTemplate)) {
        QMessageBox::warning(this, tr("Excel 列规则"), tr("保存失败"));
        return;
    }
    accept();
}
