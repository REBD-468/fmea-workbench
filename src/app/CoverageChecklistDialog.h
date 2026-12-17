#pragma once

#include <QDialog>

class ProjectStore;

class CoverageChecklistDialog : public QDialog
{
    Q_OBJECT
public:
    explicit CoverageChecklistDialog(const ProjectStore& store, QWidget* parent = nullptr);

private:
    void refreshTable();
    void exportList();

    const ProjectStore& m_store;
    class QComboBox* m_phase = nullptr;
    class QComboBox* m_rule = nullptr;
    class QTableWidget* m_table = nullptr;
    class QLabel* m_status = nullptr;
};
