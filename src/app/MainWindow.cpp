#include "MainWindow.h"

#include "AppSettings.h"
#include "CCGRepository.h"
#include "CoverageChecklistDialog.h"
#include "FmLibrarySuggest.h"
#include "FmeaReportWriter.h"
#include "FailureEventLoader.h"
#include "FmeaIntegrityCheck.h"
#include "FmeaMilitaryRisk.h"
#include "NewProjectDialog.h"
#include "TemplateRuleDialog.h"
#include "QtSharedOrm/FmeaKpiSnapshotRepositoryOrm.h"
#include "qcustomplot.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHash>
#include <QSet>
#include <QHeaderView>
#include <QInputDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QMenu>
#include <QMenuBar>
#include <QProcess>
#include <QTemporaryDir>
#include <QMessageBox>
#include <QSpinBox>
#include <QSplitter>
#include <functional>
#include <utility>
#include <QDropEvent>
#include <QFileInfo>
#include <QStatusBar>
#include <QTimer>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUuid>
#include <QVBoxLayout>

class ModuleTree : public QTreeWidget
{
public:
    explicit ModuleTree(QWidget* parent = nullptr)
        : QTreeWidget(parent)
    {
        setDragEnabled(true);
        setAcceptDrops(true);
        setDragDropMode(QAbstractItemView::InternalMove);
        setDefaultDropAction(Qt::MoveAction);
        setSelectionMode(QAbstractItemView::SingleSelection);
    }

    std::function<void(const QString&, const QString&)> reparented;

protected:
    void dropEvent(QDropEvent* event) override
    {
        QTreeWidgetItem* moving = currentItem();
        const QString uuid = moving ? moving->data(0, Qt::UserRole).toString() : QString();
        QTreeWidget::dropEvent(event);
        if (uuid.isEmpty() || !reparented)
            return;
        QTreeWidgetItem* item = findUuid(invisibleRootItem(), uuid);
        const QString parent = item && item->parent()
            ? item->parent()->data(0, Qt::UserRole).toString()
            : QString();
        reparented(uuid, parent);
    }

private:
    static QTreeWidgetItem* findUuid(QTreeWidgetItem* node, const QString& uuid)
    {
        for (int i = 0; i < node->childCount(); ++i) {
            QTreeWidgetItem* child = node->child(i);
            if (child->data(0, Qt::UserRole).toString() == uuid)
                return child;
            if (QTreeWidgetItem* nested = findUuid(child, uuid))
                return nested;
        }
        return nullptr;
    }
};

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    m_ccg = new CCGRepository(this);
    buildUi();
    setProjectActionsEnabled(false);
    const QByteArray geometry = AppSettings::instance()->mainGeometry();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    else
        resize(1280, 800);
    const QByteArray state = AppSettings::instance()->mainState();
    if (!state.isEmpty())
        restoreState(state);
    applyWindowTitle();
    statusBar()->showMessage(tr("未打开项目"));
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    AppSettings::instance()->setMainWindow(saveGeometry(), saveState());
    QMainWindow::closeEvent(event);
}

void MainWindow::buildUi()
{
    applyWindowTitle();

    auto* fileMenu = menuBar()->addMenu(tr("文件"));
    fileMenu->addAction(tr("新建项目"), this, &MainWindow::onNewProject);
    fileMenu->addAction(tr("打开项目"), this, &MainWindow::onOpenProject);
    m_recentMenu = fileMenu->addMenu(tr("最近项目"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::refreshRecentMenu);
    fileMenu->addAction(tr("关闭项目"), this, &MainWindow::onCloseProject);
    fileMenu->addSeparator();
    fileMenu->addAction(tr("选项"), this, &MainWindow::onEditSettings);

    auto* structMenu = menuBar()->addMenu(tr("组成结构"));
    structMenu->addAction(tr("添加"), this, &MainWindow::onAddModule);
    structMenu->addAction(tr("重命名"), this, &MainWindow::onRenameModule);
    structMenu->addAction(tr("删除"), this, &MainWindow::onDeleteModule);
    structMenu->addSeparator();
    structMenu->addAction(tr("导出结构快照"), this, &MainWindow::onExportModules);
    structMenu->addAction(tr("导入结构快照"), this, &MainWindow::onImportModules);

    auto* phaseMenu = menuBar()->addMenu(tr("任务阶段"));
    phaseMenu->addAction(tr("添加阶段"), this, &MainWindow::onAddPhase);
    phaseMenu->addAction(tr("编辑阶段"), this, &MainWindow::onEditPhase);
    phaseMenu->addAction(tr("删除阶段"), this, &MainWindow::onDeletePhase);
    phaseMenu->addSeparator();
    phaseMenu->addAction(tr("导出任务快照"), this, &MainWindow::onExportPhases);
    phaseMenu->addAction(tr("导入任务快照"), this, &MainWindow::onImportPhases);

    auto* fmMenu = menuBar()->addMenu(tr("故障模式"));
    fmMenu->addAction(tr("添加"), this, &MainWindow::onAddFailureMode);
    fmMenu->addAction(tr("编辑"), this, &MainWindow::onEditFailureMode);
    fmMenu->addAction(tr("删除"), this, &MainWindow::onDeleteFailureMode);
    fmMenu->addAction(tr("从 Excel 导入"), this, &MainWindow::onImportExcel);
    fmMenu->addAction(tr("导入 Python 快照目录"), this, &MainWindow::onImportSnapshotDirectory);
    fmMenu->addAction(tr("Excel 经 Python 导入"), this, &MainWindow::onImportExcelViaPython);
    fmMenu->addAction(tr("Excel 列规则"), this, &MainWindow::onEditTemplateRules);
    fmMenu->addAction(tr("检查完整性"), this, &MainWindow::onCheckIntegrity);
    fmMenu->addAction(tr("覆盖检查"), this, &MainWindow::onCoverageChecklist);
    auto* reportMenu = fmMenu->addMenu(tr("导出 FMECA 报告"));
    reportMenu->addAction(tr("全部"), this, [this] { onExportReport(0); });
    reportMenu->addAction(tr("高风险"), this, [this] { onExportReport(1); });
    reportMenu->addAction(tr("严酷度 I"), this, [this] { onExportReport(2); });
    reportMenu->addAction(tr("严酷度 II"), this, [this] { onExportReport(3); });
    reportMenu->addAction(tr("严酷度 I 和 II"), this, [this] { onExportReport(4); });
    fmMenu->addAction(tr("记录 KPI 快照"), this, &MainWindow::onRecordKpi);

    auto* ccgMenu = menuBar()->addMenu(tr("共因失效"));
    ccgMenu->addAction(tr("添加组"), this, &MainWindow::onAddCcg);
    ccgMenu->addAction(tr("编辑成员"), this, &MainWindow::onEditCcgMembers);
    ccgMenu->addAction(tr("删除组"), this, &MainWindow::onDeleteCcg);

    auto* moduleTree = new ModuleTree;
    moduleTree->reparented = [this](const QString& uuid, const QString& parent) {
        if (!m_store.reparentModule(uuid, parent))
            QMessageBox::warning(this, tr("组成结构"), m_store.lastError());
        refreshModules();
    };
    m_modules = moduleTree;
    m_modules->setHeaderLabels({tr("标识"), tr("名称")});
    m_modules->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_modules, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTreeWidgetItem* item = m_modules->itemAt(pos);
        if (item)
            m_modules->setCurrentItem(item);
        QMenu menu(this);
        menu.addAction(tr("添加子节点"), this, &MainWindow::onAddModule);
        menu.addAction(tr("重命名"), this, &MainWindow::onRenameModule);
        if (item && item->parent()) {
            const QString uuid = item->data(0, Qt::UserRole).toString();
            const QString grand = item->parent()->parent()
                ? item->parent()->parent()->data(0, Qt::UserRole).toString()
                : QString();
            menu.addAction(tr("上移一层"), this, [this, uuid, grand] {
                QTimer::singleShot(0, this, [this, uuid, grand] {
                    if (!m_store.reparentModule(uuid, grand))
                        QMessageBox::warning(this, tr("组成结构"), m_store.lastError());
                    refreshModules();
                });
            });
        }
        menu.addAction(tr("删除"), this, &MainWindow::onDeleteModule);
        menu.exec(m_modules->viewport()->mapToGlobal(pos));
    });
    m_modules->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    auto* moduleDock = new QDockWidget(tr("组成结构"), this);
    moduleDock->setWidget(m_modules);
    addDockWidget(Qt::LeftDockWidgetArea, moduleDock);

    m_phases = new QTreeWidget;
    m_phases->setHeaderLabels({tr("阶段"), tr("名称"), tr("时长(h)")});
    auto* phaseDock = new QDockWidget(tr("任务阶段"), this);
    phaseDock->setWidget(m_phases);
    addDockWidget(Qt::LeftDockWidgetArea, phaseDock);

    m_ccgTable = new QTableWidget(0, 4);
    m_ccgTable->setHorizontalHeaderLabels({tr("名称"), tr("类型"), tr("Beta"), tr("成员数")});
    m_ccgTable->horizontalHeader()->setStretchLastSection(true);
    auto* ccgDock = new QDockWidget(tr("共因失效组"), this);
    ccgDock->setWidget(m_ccgTable);
    addDockWidget(Qt::RightDockWidgetArea, ccgDock);

    m_editDesc = new QLineEdit;
    m_causeList = new QListWidget;
    m_causeList->setMaximumHeight(120);
    m_causeInput = new QLineEdit;
    m_causeInput->setPlaceholderText(tr("输入原因后点添加"));
    auto* addCause = new QPushButton(tr("添加"));
    auto* removeCause = new QPushButton(tr("删除"));
    auto* suggestCause = new QPushButton(tr("标准库推荐"));
    connect(addCause, &QPushButton::clicked, this, [this] {
        const QString text = m_causeInput->text().trimmed();
        if (text.isEmpty())
            return;
        auto* item = new QListWidgetItem(text);
        m_causeList->addItem(item);
        m_causeInput->clear();
    });
    connect(removeCause, &QPushButton::clicked, this, [this] {
        delete m_causeList->takeItem(m_causeList->currentRow());
    });
    connect(suggestCause, &QPushButton::clicked, this, &MainWindow::onSuggestCauses);
    auto* causeButtons = new QHBoxLayout;
    causeButtons->addWidget(m_causeInput, 1);
    causeButtons->addWidget(addCause);
    causeButtons->addWidget(suggestCause);
    causeButtons->addWidget(removeCause);
    auto* causeBox = new QWidget;
    auto* causeLay = new QVBoxLayout(causeBox);
    causeLay->setContentsMargins(0, 0, 0, 0);
    causeLay->addWidget(m_causeList);
    causeLay->addLayout(causeButtons);
    m_effectList = new QListWidget;
    m_effectList->setMaximumHeight(120);
    auto* addEffect = new QPushButton(tr("添加影响"));
    auto* removeEffect = new QPushButton(tr("删除影响"));
    auto* suggestEffect = new QPushButton(tr("标准库推荐"));
    connect(m_effectList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_fillingEditor)
            commitEffectEditor();
        m_effectEditingRow = row;
        if (m_fillingEditor || row < 0 || !m_effectList->item(row))
            return;
        m_fillingEditor = true;
        const EffectRow effect = readEffectItem(m_effectList->item(row));
        m_editLocal->setText(effect.localEffect);
        m_editHigher->setText(effect.higherEffect);
        m_editFinal->setText(effect.finalEffect);
        m_editRationale->setPlainText(effect.severityRationale);
        m_fillingEditor = false;
    });
    connect(addEffect, &QPushButton::clicked, this, [this] {
        commitEffectEditor();
        auto* item = new QListWidgetItem;
        writeEffectItem(item, EffectRow{});
        m_effectList->addItem(item);
        m_effectList->setCurrentItem(item);
    });
    connect(removeEffect, &QPushButton::clicked, this, [this] {
        const int row = m_effectList->currentRow();
        if (row < 0)
            return;
        m_effectEditingRow = -1;
        delete m_effectList->takeItem(row);
    });
    connect(suggestEffect, &QPushButton::clicked, this, &MainWindow::onSuggestEffects);
    auto* effectButtons = new QHBoxLayout;
    effectButtons->addWidget(addEffect);
    effectButtons->addWidget(suggestEffect);
    effectButtons->addWidget(removeEffect);
    effectButtons->addStretch(1);
    auto* effectBox = new QWidget;
    auto* effectLay = new QVBoxLayout(effectBox);
    effectLay->setContentsMargins(0, 0, 0, 0);
    effectLay->addWidget(m_effectList);
    effectLay->addLayout(effectButtons);
    m_editLocal = new QLineEdit;
    m_editHigher = new QLineEdit;
    m_editFinal = new QLineEdit;
    m_editDetectionMethod = new QLineEdit;
    m_editDesign = new QLineEdit;
    m_editCompensation = new QLineEdit;
    m_editRemark = new QLineEdit;
    m_editRationale = new QPlainTextEdit;
    m_editRationale->setPlaceholderText(tr("高严酷度建议填写"));
    m_editRationale->setFixedHeight(72);
    m_editS = new QSpinBox;
    m_editO = new QSpinBox;
    m_editO->setRange(1, 10);
    m_editD = new QSpinBox;
    m_editD->setRange(1, 10);
    m_editProb = new QComboBox;
    for (char letter = 'A'; letter <= 'E'; ++letter)
        m_editProb->addItem(QString(QChar(QLatin1Char(letter))));
    connect(m_editProb, &QComboBox::currentTextChanged, this, &MainWindow::onProbChanged);
    m_probLabel = new QLabel(tr("危险可能性"));
    auto* editorForm = new QFormLayout;
    auto* pickMode = new QPushButton(tr("标准库"));
    connect(pickMode, &QPushButton::clicked, this, &MainWindow::onPickLibraryMode);
    auto* descRow = new QWidget;
    auto* descLay = new QHBoxLayout(descRow);
    descLay->setContentsMargins(0, 0, 0, 0);
    descLay->addWidget(m_editDesc, 1);
    descLay->addWidget(pickMode);
    editorForm->addRow(tr("描述"), descRow);
    editorForm->addRow(tr("故障原因"), causeBox);
    editorForm->addRow(tr("故障影响"), effectBox);
    editorForm->addRow(tr("局部影响"), m_editLocal);
    editorForm->addRow(tr("高一层次影响"), m_editHigher);
    editorForm->addRow(tr("最终影响"), m_editFinal);
    editorForm->addRow(tr("故障检测方法"), m_editDetectionMethod);
    editorForm->addRow(tr("设计改进措施"), m_editDesign);
    editorForm->addRow(tr("使用补偿措施"), m_editCompensation);
    editorForm->addRow(tr("备注"), m_editRemark);
    editorForm->addRow(tr("严酷度依据"), m_editRationale);
    editorForm->addRow(tr("严酷度 S"), m_editS);
    editorForm->addRow(tr("发生度 O"), m_editO);
    editorForm->addRow(tr("探测度 D"), m_editD);
    editorForm->addRow(m_probLabel, m_editProb);
    auto* saveEditor = new QPushButton(tr("保存"));
    connect(saveEditor, &QPushButton::clicked, this, &MainWindow::onSaveEditor);
    auto* editorPage = new QWidget;
    auto* editorLay = new QVBoxLayout(editorPage);
    editorLay->addLayout(editorForm);
    editorLay->addWidget(saveEditor);
    editorLay->addStretch(1);
    auto* editorScroll = new QScrollArea;
    editorScroll->setWidgetResizable(true);
    editorScroll->setWidget(editorPage);
    m_editorDock = new QDockWidget(tr("卡片编辑"), this);
    m_editorDock->setWidget(editorScroll);
    addDockWidget(Qt::RightDockWidgetArea, m_editorDock);
    tabifyDockWidget(ccgDock, m_editorDock);
    m_editorDock->raise();

    m_integrity = new QTableWidget(0, 5);
    m_integrity->setHorizontalHeaderLabels({tr("级别"), tr("阶段"), tr("组成"), tr("对象"), tr("问题")});
    m_integrity->horizontalHeader()->setStretchLastSection(true);
    m_integrity->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_integrity->setSelectionBehavior(QAbstractItemView::SelectRows);
    connect(m_integrity, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (!m_integrity->item(row, 0))
            return;
        const QString id = m_integrity->item(row, 0)->data(Qt::UserRole).toString();
        for (int i = 0; i < m_modeCards->count(); ++i) {
            if (m_modeCards->item(i)->data(Qt::UserRole).toString() == id) {
                m_modeCards->setCurrentRow(i);
                break;
            }
        }
    });
    m_integrityDock = new QDockWidget(tr("完整性检查"), this);
    m_integrityDock->setWidget(m_integrity);
    addDockWidget(Qt::BottomDockWidgetArea, m_integrityDock);

    const QString cardStyle = QStringLiteral(
        "QListWidget::item { border: 1px solid #d0d7de; border-radius: 8px; margin: 4px; padding: 8px; background: #ffffff; }"
        "QListWidget::item:selected { border-color: #0969da; background: #ddf4ff; }");
    auto makeCards = [&](const QString& title) {
        auto* box = new QWidget;
        auto* lay = new QVBoxLayout(box);
        lay->setContentsMargins(6, 6, 6, 6);
        auto* label = new QLabel(title);
        auto* list = new QListWidget;
        list->setStyleSheet(cardStyle);
        list->setSpacing(2);
        lay->addWidget(label);
        lay->addWidget(list, 1);
        return std::pair<QWidget*, QListWidget*>(box, list);
    };
    auto modes = makeCards(tr("故障模式"));
    auto causes = makeCards(tr("故障原因"));
    auto effects = makeCards(tr("故障影响"));
    m_modeCards = modes.second;
    m_causeCards = causes.second;
    m_effectCards = effects.second;
    connect(m_modeCards, &QListWidget::currentRowChanged, this, &MainWindow::showModeCard);
    connect(m_modeCards, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        onEditFailureMode();
    });

    m_hTrend = new QCustomPlot;
    m_hGraph = m_hTrend->addGraph();
    m_hTrend->xAxis->setLabel(tr("快照序号"));
    m_hTrend->yAxis->setLabel(tr("H 级数量"));
    m_hTrend->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

    m_soPlot = new QCustomPlot;
    m_soGraph = m_soPlot->addGraph();
    m_soGraph->setLineStyle(QCPGraph::lsNone);
    m_soGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, 6));
    m_soPlot->xAxis->setLabel(tr("O"));
    m_soPlot->yAxis->setLabel(tr("S"));
    m_soPlot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

    m_hazard = new QCustomPlot;
    m_hazardGraph = m_hazard->addGraph();
    m_hazardGraph->setLineStyle(QCPGraph::lsNone);
    m_hazardGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, Qt::red, 7));
    m_hazard->xAxis->setLabel(tr("严酷度"));
    m_hazard->yAxis->setLabel(tr("危害度"));
    m_hazard->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

    auto* charts = new QSplitter(Qt::Vertical);
    charts->addWidget(m_hTrend);
    charts->addWidget(m_soPlot);
    charts->addWidget(m_hazard);
    auto* cards = new QSplitter(Qt::Horizontal);
    cards->addWidget(modes.first);
    cards->addWidget(causes.first);
    cards->addWidget(effects.first);
    auto* center = new QSplitter(Qt::Horizontal);
    center->addWidget(cards);
    center->addWidget(charts);
    center->setStretchFactor(0, 2);
    center->setStretchFactor(1, 1);
    setCentralWidget(center);
}

void MainWindow::setProjectActionsEnabled(bool on)
{
    const QList<QMenu*> menus = menuBar()->findChildren<QMenu*>(Qt::FindDirectChildrenOnly);
    for (QMenu* menu : menus) {
        if (menu->title() == tr("文件"))
            continue;
        for (QAction* action : menu->actions())
            action->setEnabled(on);
    }
}

QString MainWindow::selectedModuleUuid() const
{
    QTreeWidgetItem* item = m_modules->currentItem();
    return item ? item->data(0, Qt::UserRole).toString() : QString();
}

QString MainWindow::selectedPhaseTaskId() const
{
    QTreeWidgetItem* item = m_phases->currentItem();
    return item ? item->data(0, Qt::UserRole).toString() : QString();
}

int MainWindow::selectedPhaseNumber() const
{
    QTreeWidgetItem* item = m_phases->currentItem();
    if (!item || item->data(0, Qt::UserRole).toString().isEmpty())
        return -1;
    return item->data(0, Qt::UserRole + 1).toInt();
}

void MainWindow::refreshAll()
{
    refreshModules();
    refreshPhases();
    refreshFailureModes();
    refreshCcg();
    refreshKpi();
    const QString scale = m_store.scale().kind == FmeaSeverityScale::Kind::AiagVda
        ? tr("SOD")
        : tr("军用");
    statusBar()->showMessage(tr("%1  ·  %2  ·  %3").arg(m_store.name(), scale, m_store.path()));
    applyWindowTitle();
}

void MainWindow::applyWindowTitle()
{
    const QString base = AppSettings::instance()->appTitle();
    setWindowTitle(m_store.isOpen() ? tr("%1 — %2").arg(base, m_store.name()) : base);
}

QString MainWindow::chooseOpenFile(const QString& key, const QString& title, const QString& filter)
{
    const QString path = QFileDialog::getOpenFileName(this, title, AppSettings::instance()->lastPath(key), filter);
    if (!path.isEmpty())
        AppSettings::instance()->setLastPath(key, path);
    return path;
}

QString MainWindow::chooseSaveFile(const QString& key, const QString& title, const QString& filter)
{
    const QString path = QFileDialog::getSaveFileName(this, title, AppSettings::instance()->lastPath(key), filter);
    if (!path.isEmpty())
        AppSettings::instance()->setLastPath(key, path);
    return path;
}

QString MainWindow::chooseDirectory(const QString& key, const QString& title)
{
    const QString path = QFileDialog::getExistingDirectory(this, title, AppSettings::instance()->lastPath(key));
    if (!path.isEmpty())
        AppSettings::instance()->setLastPath(key, path);
    return path;
}

void MainWindow::rememberOpenedProject(const QString& path)
{
    AppSettings::instance()->rememberProject(path);
}

void MainWindow::refreshRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = AppSettings::instance()->recentProjects();
    if (files.isEmpty()) {
        QAction* empty = m_recentMenu->addAction(tr("没有最近项目"));
        empty->setEnabled(false);
        return;
    }
    for (const QString& path : files) {
        QAction* action = m_recentMenu->addAction(QFileInfo(path).fileName());
        action->setToolTip(path);
        connect(action, &QAction::triggered, this, [this, path] { onOpenRecentProject(path); });
    }
}

void MainWindow::onEditSettings()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("选项"));
    auto* title = new QLineEdit(AppSettings::instance()->appTitle(), &dlg);
    auto* python = new QLineEdit(AppSettings::instance()->pythonPath(), &dlg);
    auto* browse = new QPushButton(tr("浏览…"), &dlg);
    connect(browse, &QPushButton::clicked, &dlg, [this, python] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Python 程序"), python->text(),
            tr("程序 (python.exe py.exe);;所有文件 (*.*)"));
        if (!path.isEmpty())
            python->setText(path);
    });
    auto* pythonRow = new QHBoxLayout;
    pythonRow->addWidget(python, 1);
    pythonRow->addWidget(browse);
    auto* form = new QFormLayout;
    form->addRow(tr("软件标题"), title);
    form->addRow(tr("Python 路径"), pythonRow);
    auto* scale = new QLabel(AppSettings::instance()->lastScaleMilitary()
        ? tr("最近一次评分体系：军用 GJB/Z 1391")
        : tr("最近一次评分体系：SOD"), &dlg);
    auto* file = new QLabel(tr("配置文件：%1").arg(AppSettings::instance()->filePath()), &dlg);
    file->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(scale);
    lay->addWidget(file);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    AppSettings::instance()->setAppTitle(title->text());
    AppSettings::instance()->setPythonPath(python->text());
    applyWindowTitle();
}

void MainWindow::refreshModules()
{
    m_modules->clear();
    QHash<QString, QTreeWidgetItem*> items;
    const QVector<ModuleRow> rows = m_store.modules();
    QVector<ModuleRow> pending = rows;
    int guard = pending.size() + 2;
    while (!pending.isEmpty() && guard-- > 0) {
        QVector<ModuleRow> next;
        for (const ModuleRow& row : pending) {
            if (!row.parentUuid.isEmpty() && !items.contains(row.parentUuid)) {
                next.push_back(row);
                continue;
            }
            auto* item = new QTreeWidgetItem({row.showId, row.name});
            item->setData(0, Qt::UserRole, row.uuid);
            if (row.parentUuid.isEmpty())
                m_modules->addTopLevelItem(item);
            else
                items.value(row.parentUuid)->addChild(item);
            items.insert(row.uuid, item);
        }
        if (next.size() == pending.size())
            break;
        pending = next;
    }
    m_modules->expandAll();
}

void MainWindow::refreshPhases()
{
    m_phases->clear();
    QHash<QString, QString> names;
    for (const ModuleRow& row : m_store.modules())
        names.insert(row.uuid, row.name);
    QHash<QString, QTreeWidgetItem*> owners;
    for (const PhaseRow& row : m_store.phases()) {
        QTreeWidgetItem* owner = owners.value(row.moduleUuid);
        if (!owner) {
            owner = new QTreeWidgetItem({names.value(row.moduleUuid, row.moduleUuid)});
            m_phases->addTopLevelItem(owner);
            owners.insert(row.moduleUuid, owner);
        }
        auto* item = new QTreeWidgetItem({
            QString::number(row.phase),
            row.name,
            QString::number(row.hours)
        });
        item->setData(0, Qt::UserRole, row.taskId);
        item->setData(0, Qt::UserRole + 1, row.phase);
        owner->addChild(item);
    }
    m_phases->expandAll();
}

void MainWindow::refreshFailureModes()
{
    m_modeCards->clear();
    m_causeCards->clear();
    m_effectCards->clear();
    const auto rows = m_store.failureModes();
    for (const FailureModeRow& row : rows) {
        const QString title = row.code.isEmpty()
            ? row.description
            : QStringLiteral("%1  %2").arg(row.code, row.description);
        auto* item = new QListWidgetItem(QStringLiteral("%1\nS %2   O %3   D %4   %5")
            .arg(title)
            .arg(row.severity)
            .arg(row.occurrence)
            .arg(row.detection)
            .arg(row.ap));
        item->setData(Qt::UserRole, row.id);
        QStringList causeTexts;
        for (const CauseRow& cause : row.causes)
            causeTexts.append(cause.description);
        if (causeTexts.isEmpty() && !row.cause.isEmpty())
            causeTexts.append(row.cause);
        item->setData(Qt::UserRole + 1, causeTexts);
        item->setData(Qt::UserRole + 2, row.localEffect);
        item->setData(Qt::UserRole + 3, row.higherEffect);
        item->setData(Qt::UserRole + 4, row.finalEffect);
        QStringList effectCards;
        const QVector<EffectRow> effects = row.effects.isEmpty()
            ? QVector<EffectRow>{EffectRow{QString(), row.localEffect, row.higherEffect, row.finalEffect, row.severityRationale}}
            : row.effects;
        for (const EffectRow& effect : effects) {
            const QString text = effectItemText(effect.localEffect, effect.higherEffect, effect.finalEffect);
            if (text != tr("（空影响）"))
                effectCards.append(text);
        }
        item->setData(Qt::UserRole + 9, effectCards);
        item->setData(Qt::UserRole + 5, row.notes.detectionMethod);
        item->setData(Qt::UserRole + 6, row.notes.designMeasure);
        item->setData(Qt::UserRole + 7, row.notes.compensation);
        item->setData(Qt::UserRole + 8, row.notes.remark);
        m_modeCards->addItem(item);
    }
    if (m_modeCards->count() > 0)
        m_modeCards->setCurrentRow(0);
}

void MainWindow::showModeCard(int row)
{
    m_causeCards->clear();
    m_effectCards->clear();
    if (row < 0 || !m_modeCards->item(row)) {
        fillEditor(-1);
        return;
    }
    QListWidgetItem* item = m_modeCards->item(row);
    const QStringList causes = item->data(Qt::UserRole + 1).toStringList();
    for (const QString& cause : causes) {
        if (!cause.isEmpty())
            m_causeCards->addItem(cause);
    }
    const QString detectionMethod = item->data(Qt::UserRole + 5).toString();
    const QString design = item->data(Qt::UserRole + 6).toString();
    if (!detectionMethod.isEmpty())
        m_causeCards->addItem(tr("检测方法：%1").arg(detectionMethod));
    if (!design.isEmpty())
        m_causeCards->addItem(tr("设计改进：%1").arg(design));
    const QStringList effectCards = item->data(Qt::UserRole + 9).toStringList();
    for (const QString& effect : effectCards)
        m_effectCards->addItem(effect);
    const QString compensation = item->data(Qt::UserRole + 7).toString();
    const QString remark = item->data(Qt::UserRole + 8).toString();
    if (!compensation.isEmpty())
        m_effectCards->addItem(tr("使用补偿：%1").arg(compensation));
    if (!remark.isEmpty())
        m_effectCards->addItem(tr("备注：%1").arg(remark));
    fillEditor(row);
}

void MainWindow::refreshCcg()
{
    if (m_store.isOpen())
        m_ccg->ensureTables();
    const QList<CCGGroup> groups = m_store.isOpen() ? m_ccg->loadAll() : QList<CCGGroup>();
    m_ccgTable->setRowCount(groups.size());
    for (int i = 0; i < groups.size(); ++i) {
        const CCGGroup& g = groups.at(i);
        auto* name = new QTableWidgetItem(g.name);
        name->setData(Qt::UserRole, g.id);
        m_ccgTable->setItem(i, 0, name);
        m_ccgTable->setItem(i, 1, new QTableWidgetItem(g.causeType));
        m_ccgTable->setItem(i, 2, new QTableWidgetItem(QString::number(g.beta)));
        m_ccgTable->setItem(i, 3, new QTableWidgetItem(QString::number(g.causeIds.size())));
    }
}

void MainWindow::refreshKpi()
{
    QVector<double> xs, ys, ox, sy, hx, hy;
    const bool military = m_store.scale().kind == FmeaSeverityScale::Kind::GjbZ1391;
    if (m_store.isOpen()) {
        FmeaKpiSnapshotRepositoryOrm repo;
        const auto rows = repo.listByProject(m_store.uuid());
        int i = 1;
        for (const auto& row : rows) {
            xs.append(i++);
            ys.append(row.countH);
        }
        static const char kProb[] = {'A', 'A', 'B', 'B', 'C', 'C', 'D', 'D', 'E', 'E'};
        for (const FailureModeRow& mode : m_store.failureModes()) {
            ox.append(mode.occurrence);
            sy.append(mode.severity);
            hx.append(mode.severity);
            if (military) {
                const int o = qBound(1, mode.occurrence, 10);
                const int s = qBound(1, mode.severity, 4);
                hy.append(FmeaMilitaryRisk::defaultRiskIndex(kProb[o - 1], s));
            } else {
                hy.append(mode.severity * mode.occurrence);
            }
        }
    }
    m_hGraph->setData(xs, ys);
    m_hTrend->rescaleAxes();
    m_hTrend->replot();
    m_soGraph->setData(ox, sy);
    m_soPlot->xAxis->setRange(0.5, 10.5);
    m_soPlot->yAxis->setRange(0.5, m_store.scale().maxValue + 0.5);
    m_soPlot->replot();
    m_hazardGraph->setData(hx, hy);
    if (military) {
        m_hazard->xAxis->setRange(0.5, 4.5);
        m_hazard->yAxis->setRange(0.5, 20.5);
    } else {
        m_hazard->xAxis->setRange(0.5, m_store.scale().maxValue + 0.5);
        m_hazard->yAxis->setRange(0, m_store.scale().maxValue * 10 + 1);
    }
    m_hazard->replot();
}

void MainWindow::onNewProject()
{
    NewProjectDialog dlg(this);
    const int result = dlg.exec();
    dlg.rememberGeometry();
    if (result != QDialog::Accepted)
        return;
    if (!m_store.create(dlg.projectPath(), dlg.projectName(), dlg.militaryScale())) {
        QMessageBox::warning(this, tr("新建项目"), m_store.lastError());
        return;
    }
    AppSettings::instance()->setLastScaleMilitary(dlg.militaryScale());
    rememberOpenedProject(dlg.projectPath());
    setProjectActionsEnabled(true);
    refreshAll();
}

void MainWindow::onOpenProject()
{
    const QString path = chooseOpenFile(QStringLiteral("project"), tr("打开项目"), tr("FMEA 项目 (*.proj)"));
    if (path.isEmpty())
        return;
    onOpenRecentProject(path);
}

void MainWindow::onOpenRecentProject(const QString& path)
{
    if (!m_store.open(path)) {
        QMessageBox::warning(this, tr("打开项目"), m_store.lastError());
        return;
    }
    rememberOpenedProject(path);
    setProjectActionsEnabled(true);
    refreshAll();
}

void MainWindow::onCloseProject()
{
    m_store.close();
    m_modules->clear();
    m_phases->clear();
    m_modeCards->clear();
    m_causeCards->clear();
    m_effectCards->clear();
    m_ccgTable->setRowCount(0);
    m_integrity->setRowCount(0);
    fillEditor(-1);
    refreshKpi();
    setProjectActionsEnabled(false);
    applyWindowTitle();
    statusBar()->showMessage(tr("未打开项目"));
}

void MainWindow::onAddModule()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("添加组成"), tr("名称"), QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;
    if (m_store.addModule(selectedModuleUuid(), name.trimmed()).isEmpty())
        QMessageBox::warning(this, tr("添加组成"), m_store.lastError());
    refreshModules();
}

void MainWindow::onRenameModule()
{
    const QString uuid = selectedModuleUuid();
    if (uuid.isEmpty())
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("重命名"), tr("名称"), QLineEdit::Normal,
        m_modules->currentItem()->text(1), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;
    m_store.renameModule(uuid, name.trimmed());
    refreshModules();
}

void MainWindow::onDeleteModule()
{
    const QString uuid = selectedModuleUuid();
    if (uuid.isEmpty())
        return;
    if (QMessageBox::question(this, tr("删除组成"), tr("删除该节点及其下级、阶段和故障模式？")) != QMessageBox::Yes)
        return;
    if (!m_store.deleteModule(uuid))
        QMessageBox::warning(this, tr("删除组成"), m_store.lastError());
    refreshAll();
}

void MainWindow::onExportModules()
{
    const QString path = chooseSaveFile(QStringLiteral("json"), tr("导出结构快照"), tr("JSON (*.json)"));
    if (path.isEmpty())
        return;
    if (!m_store.exportModules(path))
        QMessageBox::warning(this, tr("导出结构快照"), tr("写入失败"));
}

void MainWindow::onImportModules()
{
    const QString path = chooseOpenFile(QStringLiteral("json"), tr("导入结构快照"), tr("JSON (*.json)"));
    if (path.isEmpty())
        return;
    if (QMessageBox::question(this, tr("导入结构快照"), tr("将替换当前组成和任务阶段，是否继续？")) != QMessageBox::Yes)
        return;
    if (!m_store.importModules(path))
        QMessageBox::warning(this, tr("导入结构快照"), m_store.lastError());
    refreshAll();
}

void MainWindow::onAddPhase()
{
    QString moduleUuid = selectedModuleUuid();
    if (moduleUuid.isEmpty() && m_modules->topLevelItemCount() > 0)
        moduleUuid = m_modules->topLevelItem(0)->data(0, Qt::UserRole).toString();
    if (moduleUuid.isEmpty()) {
        QMessageBox::information(this, tr("添加阶段"), tr("请先选择组成节点"));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("添加阶段"));
    auto* name = new QLineEdit(&dlg);
    auto* hours = new QDoubleSpinBox(&dlg);
    hours->setRange(0, 1e9);
    hours->setValue(1);
    auto* describe = new QLineEdit(&dlg);
    auto* form = new QFormLayout;
    form->addRow(tr("名称"), name);
    form->addRow(tr("时长(h)"), hours);
    form->addRow(tr("说明"), describe);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (m_store.addPhase(moduleUuid, name->text().trimmed(), hours->value(), describe->text().trimmed()).isEmpty())
        QMessageBox::warning(this, tr("添加阶段"), m_store.lastError());
    refreshPhases();
}

void MainWindow::onEditPhase()
{
    const QString taskId = selectedPhaseTaskId();
    if (taskId.isEmpty())
        return;
    QTreeWidgetItem* item = m_phases->currentItem();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("编辑阶段"));
    auto* name = new QLineEdit(item->text(1), &dlg);
    auto* hours = new QDoubleSpinBox(&dlg);
    hours->setRange(0, 1e9);
    hours->setValue(item->text(2).toDouble());
    auto* describe = new QLineEdit(&dlg);
    auto* form = new QFormLayout;
    form->addRow(tr("名称"), name);
    form->addRow(tr("时长(h)"), hours);
    form->addRow(tr("说明"), describe);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (!m_store.updatePhase(taskId, name->text().trimmed(), hours->value(), describe->text().trimmed()))
        QMessageBox::warning(this, tr("编辑阶段"), m_store.lastError());
    refreshPhases();
}

void MainWindow::onDeletePhase()
{
    const QString taskId = selectedPhaseTaskId();
    if (taskId.isEmpty())
        return;
    if (!m_store.deletePhase(taskId))
        QMessageBox::warning(this, tr("删除阶段"), m_store.lastError());
    refreshPhases();
}

void MainWindow::onExportPhases()
{
    const QString path = chooseSaveFile(QStringLiteral("json"), tr("导出任务快照"), tr("JSON (*.json)"));
    if (!path.isEmpty() && !m_store.exportPhases(path))
        QMessageBox::warning(this, tr("导出任务快照"), tr("写入失败"));
}

void MainWindow::onImportPhases()
{
    const QString path = chooseOpenFile(QStringLiteral("json"), tr("导入任务快照"), tr("JSON (*.json)"));
    if (path.isEmpty())
        return;
    if (!m_store.importPhases(path))
        QMessageBox::warning(this, tr("导入任务快照"), m_store.lastError());
    refreshPhases();
}

namespace {

int occurrenceForProb(const QString& level, int fallback)
{
    const QString text = level.trimmed().toUpper();
    if (text.size() == 1 && text.at(0) >= QChar(u'A') && text.at(0) <= QChar(u'E')) {
        static const int kBand[] = {1, 3, 5, 7, 9};
        return kBand[text.at(0).unicode() - QChar(u'A').unicode()];
    }
    return fallback;
}

QComboBox* addMilitaryProb(QFormLayout* form, QSpinBox* occurrence, const QString& current, QWidget* parent)
{
    auto* prob = new QComboBox(parent);
    for (char letter = 'A'; letter <= 'E'; ++letter)
        prob->addItem(QString(QChar(QLatin1Char(letter))));
    const QString saved = current.trimmed().toUpper();
    const int index = prob->findText(saved.left(1));
    prob->setCurrentIndex(index >= 0 ? index : 0);
    occurrence->setValue(occurrenceForProb(prob->currentText(), occurrence->value()));
    QObject::connect(prob, &QComboBox::currentTextChanged, occurrence, [occurrence](const QString& text) {
        occurrence->setValue(occurrenceForProb(text, occurrence->value()));
    });
    form->addRow(QObject::tr("危险可能性"), prob);
    return prob;
}

} // namespace

void MainWindow::onAddFailureMode()
{
    QString owner = selectedModuleUuid();
    if (owner.isEmpty() && m_modules->topLevelItemCount() > 0)
        owner = m_modules->topLevelItem(0)->data(0, Qt::UserRole).toString();
    if (owner.isEmpty())
        return;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("添加故障模式"));
    auto* desc = new QLineEdit(&dlg);
    auto* s = new QSpinBox(&dlg);
    s->setRange(m_store.scale().minValue, m_store.scale().maxValue);
    s->setValue(m_store.scale().minValue);
    auto* o = new QSpinBox(&dlg);
    o->setRange(1, 10);
    o->setValue(1);
    auto* d = new QSpinBox(&dlg);
    d->setRange(1, 10);
    d->setValue(10);
    auto* form = new QFormLayout;
    auto* cause = new QLineEdit(&dlg);
    auto* local = new QLineEdit(&dlg);
    auto* higher = new QLineEdit(&dlg);
    auto* finalEffect = new QLineEdit(&dlg);
    form->addRow(tr("描述"), desc);
    form->addRow(tr("故障原因"), cause);
    form->addRow(tr("局部影响"), local);
    form->addRow(tr("高一层次影响"), higher);
    form->addRow(tr("最终影响"), finalEffect);
    form->addRow(tr("严酷度 S"), s);
    form->addRow(tr("发生度 O"), o);
    form->addRow(tr("探测度 D"), d);
    QComboBox* prob = nullptr;
    if (m_store.scale().kind == FmeaSeverityScale::Kind::GjbZ1391)
        prob = addMilitaryProb(form, o, QStringLiteral("A"), &dlg);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted || desc->text().trimmed().isEmpty())
        return;
    const QString level = prob ? prob->currentText() : QString();
    const int occurrence = prob ? occurrenceForProb(level, o->value()) : o->value();
    if (m_store.addFailureMode(owner, selectedPhaseNumber(), desc->text().trimmed(), s->value(), occurrence, d->value(),
            cause->text().trimmed(), local->text().trimmed(), higher->text().trimmed(), finalEffect->text().trimmed(), level).isEmpty())
        QMessageBox::warning(this, tr("添加故障模式"), m_store.lastError());
    refreshFailureModes();
    refreshKpi();
}

void MainWindow::onProbChanged(const QString& text)
{
    if (m_fillingEditor || !m_editO)
        return;
    m_editO->setValue(occurrenceForProb(text, m_editO->value()));
}

QString MainWindow::effectItemText(const QString& local, const QString& higher, const QString& final) const
{
    QStringList parts;
    if (!local.trimmed().isEmpty())
        parts.append(tr("局部：%1").arg(local.trimmed()));
    if (!higher.trimmed().isEmpty())
        parts.append(tr("高一层次：%1").arg(higher.trimmed()));
    if (!final.trimmed().isEmpty())
        parts.append(tr("最终：%1").arg(final.trimmed()));
    return parts.isEmpty() ? tr("（空影响）") : parts.join(QStringLiteral("  "));
}

void MainWindow::writeEffectItem(QListWidgetItem* item, const EffectRow& effect)
{
    item->setText(effectItemText(effect.localEffect, effect.higherEffect, effect.finalEffect));
    item->setData(Qt::UserRole, effect.id);
    item->setData(Qt::UserRole + 1, effect.localEffect);
    item->setData(Qt::UserRole + 2, effect.higherEffect);
    item->setData(Qt::UserRole + 3, effect.finalEffect);
    item->setData(Qt::UserRole + 4, effect.severityRationale);
}

EffectRow MainWindow::readEffectItem(const QListWidgetItem* item) const
{
    EffectRow effect;
    if (!item)
        return effect;
    effect.id = item->data(Qt::UserRole).toString();
    effect.localEffect = item->data(Qt::UserRole + 1).toString();
    effect.higherEffect = item->data(Qt::UserRole + 2).toString();
    effect.finalEffect = item->data(Qt::UserRole + 3).toString();
    effect.severityRationale = item->data(Qt::UserRole + 4).toString();
    return effect;
}

void MainWindow::commitEffectEditor()
{
    if (m_fillingEditor || !m_effectList || m_effectEditingRow < 0 || m_effectEditingRow >= m_effectList->count())
        return;
    EffectRow effect = readEffectItem(m_effectList->item(m_effectEditingRow));
    effect.localEffect = m_editLocal->text().trimmed();
    effect.higherEffect = m_editHigher->text().trimmed();
    effect.finalEffect = m_editFinal->text().trimmed();
    effect.severityRationale = m_editRationale->toPlainText().trimmed();
    writeEffectItem(m_effectList->item(m_effectEditingRow), effect);
}

void MainWindow::fillEditor(int row)
{
    m_fillingEditor = true;
    const bool open = m_store.isOpen() && row >= 0 && m_modeCards->item(row);
    const bool military = open && m_store.scale().kind == FmeaSeverityScale::Kind::GjbZ1391;
    m_editS->setRange(open ? m_store.scale().minValue : 1, open ? m_store.scale().maxValue : 10);
    m_editProb->setVisible(military);
    m_probLabel->setVisible(military);
    if (!open) {
        m_editorId.clear();
        m_editDesc->clear();
        m_causeList->clear();
        m_causeInput->clear();
        m_effectList->clear();
        m_effectEditingRow = -1;
        m_editLocal->clear();
        m_editHigher->clear();
        m_editFinal->clear();
        m_editDetectionMethod->clear();
        m_editDesign->clear();
        m_editCompensation->clear();
        m_editRemark->clear();
        m_editRationale->clear();
        m_fillingEditor = false;
        return;
    }
    const QString id = m_modeCards->item(row)->data(Qt::UserRole).toString();
    FailureModeRow current;
    for (const FailureModeRow& mode : m_store.failureModes()) {
        if (mode.id == id) {
            current = mode;
            break;
        }
    }
    m_editorId = current.id;
    m_editDesc->setText(current.description);
    m_causeList->clear();
    m_causeInput->clear();
    const QVector<CauseRow> causeRows = current.causes;
    for (const CauseRow& cause : causeRows) {
        auto* causeItem = new QListWidgetItem(cause.description);
        causeItem->setData(Qt::UserRole, cause.id);
        m_causeList->addItem(causeItem);
    }
    m_effectList->clear();
    m_effectEditingRow = -1;
    QVector<EffectRow> effects = current.effects;
    if (effects.isEmpty() && (!current.localEffect.isEmpty() || !current.higherEffect.isEmpty()
            || !current.finalEffect.isEmpty() || !current.severityRationale.isEmpty())) {
        EffectRow effect;
        effect.localEffect = current.localEffect;
        effect.higherEffect = current.higherEffect;
        effect.finalEffect = current.finalEffect;
        effect.severityRationale = current.severityRationale;
        effects.push_back(effect);
    }
    for (const EffectRow& effect : effects) {
        auto* effectItem = new QListWidgetItem;
        writeEffectItem(effectItem, effect);
        m_effectList->addItem(effectItem);
    }
    if (m_effectList->count() > 0)
        m_effectList->setCurrentRow(0);
    const EffectRow shown = m_effectList->count() > 0 ? readEffectItem(m_effectList->item(0)) : EffectRow{};
    m_editLocal->setText(shown.localEffect);
    m_editHigher->setText(shown.higherEffect);
    m_editFinal->setText(shown.finalEffect);
    m_editRationale->setPlainText(shown.severityRationale);
    m_editDetectionMethod->setText(current.notes.detectionMethod);
    m_editDesign->setText(current.notes.designMeasure);
    m_editCompensation->setText(current.notes.compensation);
    m_editRemark->setText(current.notes.remark);
    m_editS->setValue(m_store.scale().clamp(current.severity));
    m_editO->setValue(qBound(1, current.occurrence, 10));
    m_editD->setValue(qBound(1, current.detection, 10));
    const int probIndex = m_editProb->findText(current.probLevel.trimmed().toUpper().left(1));
    m_editProb->setCurrentIndex(probIndex >= 0 ? probIndex : 0);
    m_fillingEditor = false;
}

void MainWindow::onEditFailureMode()
{
    if (!m_modeCards->currentItem())
        return;
    m_editorDock->show();
    m_editorDock->raise();
    m_editDesc->setFocus();
}

void MainWindow::onSaveEditor()
{
    if (m_editorId.isEmpty() || !m_store.isOpen())
        return;
    if (m_editDesc->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, tr("卡片编辑"), tr("描述不能为空"));
        return;
    }
    const bool military = m_editProb->isVisible();
    const QString level = military ? m_editProb->currentText() : QString();
    const int occurrence = military ? occurrenceForProb(level, m_editO->value()) : m_editO->value();
    const QString id = m_editorId;
    AnalysisNotes notes;
    notes.detectionMethod = m_editDetectionMethod->text();
    notes.designMeasure = m_editDesign->text();
    notes.compensation = m_editCompensation->text();
    notes.remark = m_editRemark->text();
    QVector<CauseRow> causes;
    for (int i = 0; i < m_causeList->count(); ++i) {
        CauseRow cause;
        cause.id = m_causeList->item(i)->data(Qt::UserRole).toString();
        cause.description = m_causeList->item(i)->text();
        causes.push_back(cause);
    }
    const QString pendingCause = m_causeInput->text().trimmed();
    if (!pendingCause.isEmpty())
        causes.push_back(CauseRow{QString(), pendingCause});
    commitEffectEditor();
    QVector<EffectRow> effects;
    for (int i = 0; i < m_effectList->count(); ++i)
        effects.push_back(readEffectItem(m_effectList->item(i)));
    if (effects.isEmpty()) {
        EffectRow effect;
        effect.localEffect = m_editLocal->text().trimmed();
        effect.higherEffect = m_editHigher->text().trimmed();
        effect.finalEffect = m_editFinal->text().trimmed();
        effect.severityRationale = m_editRationale->toPlainText().trimmed();
        effects.push_back(effect);
    }
    if (!m_store.updateFailureMode(id, m_editDesc->text().trimmed(), m_editS->value(), occurrence, m_editD->value(),
            QString(), QString(), QString(), QString(), level, QString(), notes, causes, effects)) {
        QMessageBox::warning(this, tr("卡片编辑"), m_store.lastError());
        return;
    }
    refreshFailureModes();
    for (int i = 0; i < m_modeCards->count(); ++i) {
        if (m_modeCards->item(i)->data(Qt::UserRole).toString() == id) {
            m_modeCards->setCurrentRow(i);
            break;
        }
    }
    refreshKpi();
    statusBar()->showMessage(tr("已保存故障模式"));
}

void MainWindow::onDeleteFailureMode()
{
    QListWidgetItem* item = m_modeCards->currentItem();
    if (!item)
        return;
    m_store.deleteFailureMode(item->data(Qt::UserRole).toString());
    refreshFailureModes();
    refreshKpi();
}

void MainWindow::onEditTemplateRules()
{
    if (!m_store.isOpen())
        return;
    TemplateRuleDialog dlg(this);
    dlg.exec();
}

void MainWindow::onCheckIntegrity()
{
    if (!m_store.isOpen())
        return;
    const FailureEventBundle bundle = loadProjectFailureEvents(m_store.uuid());
    QSet<int> phaseNumbers;
    QStringList phaseKeys;
    QHash<int, QString> phaseNames;
    for (const PhaseRow& phase : m_store.phases()) {
        phaseNumbers.insert(phase.phase);
        phaseKeys.append(phase.name);
        phaseNames.insert(phase.phase, phase.name);
    }
    QHash<QString, QString> ownerNames;
    for (const ModuleRow& module : m_store.modules())
        ownerNames.insert(module.uuid, module.name);
    QHash<QString, const FailureEvent*> byId;
    for (const FailureEvent* event : bundle.all())
        byId.insert(QString::fromStdString(event->id), event);

    const bool military = m_store.scale().kind == FmeaSeverityScale::Kind::GjbZ1391;
    const FmeaIntegrityResult result = evaluateFmeaIntegrity(
        bundle.all(), !phaseNumbers.isEmpty(), phaseNumbers, phaseKeys, -1,
        m_store.scale(), false, military);
    m_integrity->setRowCount(result.items.size());
    for (int i = 0; i < result.items.size(); ++i) {
        const FmeaIntegrityItem& item = result.items.at(i);
        const FailureEvent* event = byId.value(item.rootFmId.isEmpty() ? item.eventId : item.rootFmId);
        auto* level = new QTableWidgetItem(item.level == FmeaIntegrityLevel::Error ? tr("错误") : tr("提示"));
        level->setData(Qt::UserRole, item.rootFmId.isEmpty() ? item.eventId : item.rootFmId);
        m_integrity->setItem(i, 0, level);
        const int phaseNumber = event ? event->phaseNumber : item.phaseNumber;
        m_integrity->setItem(i, 1, new QTableWidgetItem(phaseNames.value(phaseNumber)));
        const QString owner = event ? QString::fromStdString(event->owner) : QString();
        m_integrity->setItem(i, 2, new QTableWidgetItem(ownerNames.value(owner)));
        m_integrity->setItem(i, 3, new QTableWidgetItem(item.subject));
        m_integrity->setItem(i, 4, new QTableWidgetItem(item.message));
    }
    m_integrityDock->show();
    m_integrityDock->raise();
    statusBar()->showMessage(result.passed()
        ? tr("完整性检查通过，%1 条提示").arg(result.warningCount)
        : tr("完整性检查：%1 个错误，%2 条提示").arg(result.blockingErrorCount).arg(result.warningCount));
}

void MainWindow::onImportSnapshotDirectory()
{
    if (!m_store.isOpen())
        return;
    const QString directory = chooseDirectory(QStringLiteral("snapshot"), tr("导入 Python 快照目录"));
    if (directory.isEmpty())
        return;
    if (QMessageBox::question(this, tr("导入 Python 快照"),
            tr("将用该目录中的组成树、任务阶段和故障模式替换当前项目。阶段 RBD 文件不导入。是否继续？"))
        != QMessageBox::Yes)
        return;
    if (!m_store.importSnapshotDirectory(directory)) {
        QMessageBox::warning(this, tr("导入 Python 快照"), m_store.lastError());
        return;
    }
    refreshAll();
}

void MainWindow::onImportExcelViaPython()
{
    if (!m_store.isOpen())
        return;
    const QString workbook = chooseOpenFile(QStringLiteral("excel"), tr("Excel 经 Python 导入"),
        tr("Excel (*.xlsx *.xlsm)"));
    if (workbook.isEmpty())
        return;
    QString script;
    const QString besideExe = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("excel_fmea_to_snapshots.py"));
    const QString inSource = QDir(QCoreApplication::applicationDirPath()).filePath(
        QStringLiteral("../../tools/excel_fmea_to_snapshots.py"));
    if (QFileInfo::exists(besideExe))
        script = besideExe;
    else if (QFileInfo::exists(inSource))
        script = QFileInfo(inSource).absoluteFilePath();
    if (script.isEmpty()) {
        QMessageBox::warning(this, tr("Excel 经 Python 导入"), tr("找不到 excel_fmea_to_snapshots.py"));
        return;
    }
    QTemporaryDir temp;
    if (!temp.isValid())
        return;
    QString program = AppSettings::instance()->pythonProgram();
    QStringList args{script, workbook, QStringLiteral("-o"), temp.path(),
        QStringLiteral("--phase-count"), QStringLiteral("99"),
        QStringLiteral("--canonical-phases"), QString()};
    if (program.isEmpty()) {
        program = QStringLiteral("python");
        QProcess probe;
        probe.start(QStringLiteral("py"), {QStringLiteral("-3"), QStringLiteral("-c"), QStringLiteral("import sys")});
        if (probe.waitForStarted(3000) && probe.waitForFinished(8000) && probe.exitCode() == 0) {
            program = QStringLiteral("py");
            args.prepend(QStringLiteral("-3"));
        }
    } else if (QFileInfo(program).fileName().compare(QStringLiteral("py.exe"), Qt::CaseInsensitive) == 0) {
        args.prepend(QStringLiteral("-3"));
    }
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(5000) || !process.waitForFinished(120000) || process.exitCode() != 0) {
        const QString detail = QString::fromUtf8(process.readAllStandardError());
        QMessageBox::warning(this, tr("Excel 经 Python 导入"),
            detail.isEmpty() ? tr("Python 转换失败。需要已安装 Python 和 openpyxl。") : detail);
        return;
    }
    if (!m_store.importSnapshotDirectory(temp.path())) {
        QMessageBox::warning(this, tr("Excel 经 Python 导入"), m_store.lastError());
        return;
    }
    refreshAll();
}

namespace {

QStringList pickLibraryTexts(QWidget* parent, const QString& title, const QStringList& items, bool single)
{
    if (items.isEmpty())
        return {};
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.resize(560, 420);
    auto* list = new QListWidget(&dlg);
    for (const QString& text : items) {
        auto* item = new QListWidgetItem(text, list);
        if (!single)
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        if (!single)
            item->setCheckState(Qt::Unchecked);
    }
    list->setSelectionMode(single ? QAbstractItemView::SingleSelection : QAbstractItemView::NoSelection);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(list, 1);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return {};
    QStringList chosen;
    if (single) {
        if (list->currentItem())
            chosen.append(list->currentItem()->text());
        return chosen;
    }
    for (int i = 0; i < list->count(); ++i) {
        if (list->item(i)->checkState() == Qt::Checked)
            chosen.append(list->item(i)->text());
    }
    return chosen;
}

FmeaReportFilter reportFilterFrom(int filter)
{
    switch (filter) {
    case 1: return FmeaReportFilter::HighRisk;
    case 2: return FmeaReportFilter::ClassI;
    case 3: return FmeaReportFilter::ClassII;
    case 4: return FmeaReportFilter::ClassIAndII;
    default: return FmeaReportFilter::All;
    }
}

} // namespace

void MainWindow::onPickLibraryMode()
{
    QString error;
    if (!FmLibrarySuggest::open(&error)) {
        QMessageBox::warning(this, tr("标准库"), error);
        return;
    }
    const QVector<FmLibraryMatch> found = FmLibrarySuggest::matches(m_editDesc->text());
    if (found.isEmpty()) {
        QMessageBox::information(this, tr("标准库"), tr("标准库里没有和当前描述相近的故障模式。"));
        return;
    }
    QStringList labels;
    for (const FmLibraryMatch& row : found) {
        labels.append(QStringLiteral("%1  %2").arg(row.code, row.description));
        if (labels.size() >= 80)
            break;
    }
    const QStringList chosen = pickLibraryTexts(this, tr("从标准库选用故障模式"), labels, true);
    if (chosen.isEmpty())
        return;
    const int index = labels.indexOf(chosen.first());
    if (index >= 0)
        m_editDesc->setText(found.at(index).description);
}

void MainWindow::onSuggestCauses()
{
    QString error;
    if (!FmLibrarySuggest::open(&error)) {
        QMessageBox::warning(this, tr("标准库推荐"), error);
        return;
    }
    const QStringList suggestions = FmLibrarySuggest::causeSuggestions(m_editDesc->text());
    if (suggestions.isEmpty()) {
        QMessageBox::information(this, tr("标准库推荐"),
            tr("没有匹配到原因。先把故障模式写成标准库中的说法，例如“卡滞”“泄漏”或“电源故障”。"));
        return;
    }
    const QStringList chosen = pickLibraryTexts(this, tr("推荐故障原因"), suggestions, false);
    for (const QString& text : chosen) {
        bool exists = false;
        for (int i = 0; i < m_causeList->count(); ++i)
            exists = exists || m_causeList->item(i)->text() == text;
        if (!exists)
            m_causeList->addItem(text);
    }
}

void MainWindow::onSuggestEffects()
{
    QString error;
    if (!FmLibrarySuggest::open(&error)) {
        QMessageBox::warning(this, tr("标准库推荐"), error);
        return;
    }
    const QString description = m_editDesc->text();
    const QStringList local = FmLibrarySuggest::effectSuggestions(description, 0);
    const QStringList higher = FmLibrarySuggest::effectSuggestions(description, 1);
    const QStringList finalEffect = FmLibrarySuggest::effectSuggestions(description, 2);
    if (local.isEmpty() && higher.isEmpty() && finalEffect.isEmpty()) {
        QMessageBox::information(this, tr("标准库推荐"),
            tr("这三个标准库只收录了故障原因，没有局部、高一层次或最终影响。"));
        return;
    }
    if (!local.isEmpty()) {
        const QStringList chosen = pickLibraryTexts(this, tr("推荐局部影响"), local, true);
        if (!chosen.isEmpty())
            m_editLocal->setText(chosen.first());
    }
    if (!higher.isEmpty()) {
        const QStringList chosen = pickLibraryTexts(this, tr("推荐高一层次影响"), higher, true);
        if (!chosen.isEmpty())
            m_editHigher->setText(chosen.first());
    }
    if (!finalEffect.isEmpty()) {
        const QStringList chosen = pickLibraryTexts(this, tr("推荐最终影响"), finalEffect, true);
        if (!chosen.isEmpty())
            m_editFinal->setText(chosen.first());
    }
}

void MainWindow::onExportReport(int filter)
{
    if (!m_store.isOpen())
        return;
    QString path = chooseSaveFile(QStringLiteral("excel"), tr("导出 FMECA 报告"), tr("Excel (*.xlsx)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".xlsx"), Qt::CaseInsensitive))
        path += QStringLiteral(".xlsx");
    const QVector<FmeaReportRow> rows = buildFmeaReportRows(m_store, reportFilterFrom(filter), -1);
    const QString title = tr("%1 FMECA表").arg(m_store.name());
    QString error;
    if (!writeFmeaReport(path, title, rows, m_store.excelImportLayout(), &error))
        QMessageBox::warning(this, tr("导出 FMECA 报告"), error);
    else
        statusBar()->showMessage(tr("已导出 %1 条").arg(rows.size()));
}

void MainWindow::onCoverageChecklist()
{
    if (!m_store.isOpen())
        return;
    CoverageChecklistDialog dlg(m_store, this);
    dlg.exec();
}

void MainWindow::onImportExcel()
{
    if (!m_store.isOpen())
        return;
    const QString path = chooseOpenFile(QStringLiteral("excel"), tr("从 Excel 导入"), tr("Excel (*.xlsx)"));
    if (path.isEmpty())
        return;
    if (QMessageBox::question(this, tr("从 Excel 导入"),
            tr("将用工作簿重建当前项目的组成结构、任务阶段和故障模式。是否继续？")) != QMessageBox::Yes)
        return;
    if (!m_store.importExcel(path)) {
        QMessageBox::warning(this, tr("从 Excel 导入"), m_store.lastError());
        return;
    }
    refreshAll();
}

void MainWindow::onRecordKpi()
{
    if (!m_store.recordKpiSnapshot())
        QMessageBox::warning(this, tr("KPI"), m_store.lastError());
    refreshKpi();
}

void MainWindow::onAddCcg()
{
    if (!m_store.isOpen())
        return;
    m_ccg->ensureTables();
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("共因失效组"), tr("组名"), QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty())
        return;
    CCGGroup group(QUuid::createUuid().toString(QUuid::WithoutBraces), name.trimmed(),
        QStringLiteral("设计缺陷"), QString(), 0.1, QStringLiteral("#d62728"));
    if (!m_ccg->saveGroup(group))
        QMessageBox::warning(this, tr("共因失效组"), tr("保存失败"));
    refreshCcg();
}

void MainWindow::onEditCcgMembers()
{
    if (!m_store.isOpen())
        return;
    const int row = m_ccgTable->currentRow();
    if (row < 0 || !m_ccgTable->item(row, 0))
        return;
    m_ccg->ensureTables();
    const QString groupId = m_ccgTable->item(row, 0)->data(Qt::UserRole).toString();
    CCGGroup group;
    if (!m_ccg->findGroupById(groupId, &group))
        return;
    group.causeIds = m_ccg->memberIdsForGroup(groupId);
    QDialog dlg(this);
    dlg.setWindowTitle(tr("编辑共因成员 — %1").arg(group.name));
    auto* list = new QListWidget(&dlg);
    list->setMinimumSize(420, 320);
    for (const FailureModeRow& mode : m_store.failureModes()) {
        const QVector<CauseRow> causeRows = mode.causes.isEmpty() && !mode.causeId.isEmpty()
            ? QVector<CauseRow>{{mode.causeId, mode.cause}}
            : mode.causes;
        if (causeRows.isEmpty()) {
            auto* item = new QListWidgetItem(mode.description, list);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(group.causeIds.contains(mode.id) ? Qt::Checked : Qt::Unchecked);
            item->setData(Qt::UserRole, mode.id);
            continue;
        }
        for (const CauseRow& cause : causeRows) {
            auto* item = new QListWidgetItem(QStringLiteral("%1 — %2").arg(mode.description, cause.description), list);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(group.causeIds.contains(cause.id) ? Qt::Checked : Qt::Unchecked);
            item->setData(Qt::UserRole, cause.id);
        }
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(tr("勾选纳入本组的故障原因。没有单独原因时使用故障模式本身。"), &dlg));
    lay->addWidget(list, 1);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    group.causeIds.clear();
    for (int i = 0; i < list->count(); ++i) {
        if (list->item(i)->checkState() == Qt::Checked)
            group.causeIds.append(list->item(i)->data(Qt::UserRole).toString());
    }
    if (!m_ccg->saveGroup(group))
        QMessageBox::warning(this, tr("共因失效组"), tr("保存成员失败"));
    refreshCcg();
}

void MainWindow::onDeleteCcg()
{
    const int row = m_ccgTable->currentRow();
    if (row < 0 || !m_ccgTable->item(row, 0))
        return;
    m_ccg->deleteGroup(m_ccgTable->item(row, 0)->data(Qt::UserRole).toString());
    refreshCcg();
}
