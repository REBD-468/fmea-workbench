#pragma once

#include <QDialog>

class QTableWidget;

class TemplateRuleDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TemplateRuleDialog(QWidget* parent = nullptr);

private:
    void loadRules();
    void saveRules();

    QTableWidget* m_table = nullptr;
};
