#pragma once

#include "ProjectStore.h"

#include <QMainWindow>

class QComboBox;
class QDockWidget;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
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
    void onSaveEditor();
    void onProbChanged(const QString& text);
    void fillEditor(int row);
    void onDeleteFailureMode();
    void onImportExcel();
    void onImportSnapshotDirectory();
    void onImportExcelViaPython();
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
    QDockWidget* m_editorDock = nullptr;
    QLineEdit* m_editDesc = nullptr;
    QListWidget* m_causeList = nullptr;
    QLineEdit* m_causeInput = nullptr;
    QLineEdit* m_editLocal = nullptr;
    QLineEdit* m_editHigher = nullptr;
    QLineEdit* m_editFinal = nullptr;
    QLineEdit* m_editDetectionMethod = nullptr;
    QLineEdit* m_editDesign = nullptr;
    QLineEdit* m_editCompensation = nullptr;
    QLineEdit* m_editRemark = nullptr;
    QPlainTextEdit* m_editRationale = nullptr;
    QSpinBox* m_editS = nullptr;
    QSpinBox* m_editO = nullptr;
    QSpinBox* m_editD = nullptr;
    QComboBox* m_editProb = nullptr;
    QLabel* m_probLabel = nullptr;
    QString m_editorId;
    bool m_fillingEditor = false;
    QCustomPlot* m_hTrend = nullptr;
    QCustomPlot* m_soPlot = nullptr;
    QCustomPlot* m_hazard = nullptr;
    QCPGraph* m_hGraph = nullptr;
    QCPGraph* m_soGraph = nullptr;
    QCPGraph* m_hazardGraph = nullptr;
};
