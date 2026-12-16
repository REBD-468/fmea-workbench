#pragma once

#include "ProjectStore.h"

#include <QMainWindow>

class QDockWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QTableWidget;
class QListWidget;
class QCustomPlot;
class QCPGraph;
class CCGRepository;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void buildUi();
    void refreshAll();
    void refreshModules();
    void refreshPhases();
    void refreshFailureModes();
    void refreshCcg();
    void refreshKpi();
    void setProjectActionsEnabled(bool on);
    QString selectedModuleUuid() const;
    QString selectedPhaseTaskId() const;
    int selectedPhaseNumber() const;

    void onNewProject();
    void onOpenProject();
    void onCloseProject();
    void onAddModule();
    void onRenameModule();
    void onDeleteModule();
    void onExportModules();
    void onImportModules();
    void onAddPhase();
    void onEditPhase();
    void onDeletePhase();
    void onExportPhases();
    void onImportPhases();
    void onAddFailureMode();
    void onEditFailureMode();
    void onDeleteFailureMode();
    void onImportExcel();
    void onEditTemplateRules();
    void onCheckIntegrity();
    void showModeCard(int row);
    void onRecordKpi();
    void onAddCcg();
    void onEditCcgMembers();
    void onDeleteCcg();

    ProjectStore m_store;
    CCGRepository* m_ccg = nullptr;
    QTreeWidget* m_modules = nullptr;
    QTreeWidget* m_phases = nullptr;
    QListWidget* m_modeCards = nullptr;
    QListWidget* m_causeCards = nullptr;
    QListWidget* m_effectCards = nullptr;
    QTableWidget* m_ccgTable = nullptr;
    QTableWidget* m_integrity = nullptr;
    QDockWidget* m_integrityDock = nullptr;
    QCustomPlot* m_hTrend = nullptr;
    QCustomPlot* m_soPlot = nullptr;
    QCustomPlot* m_hazard = nullptr;
    QCPGraph* m_hGraph = nullptr;
    QCPGraph* m_soGraph = nullptr;
    QCPGraph* m_hazardGraph = nullptr;
};
