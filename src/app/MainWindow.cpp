#include "MainWindow.h"

#include "CCGRepository.h"
#include "NewProjectDialog.h"
#include "QtSharedOrm/FmeaKpiSnapshotRepositoryOrm.h"
#include "qcustomplot.h"

#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTableWidget>
#include <QTreeWidget>
#include <QUuid>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    m_ccg = new CCGRepository(this);
    buildUi();
    setProjectActionsEnabled(false);
    statusBar()->showMessage(tr("未打开项目"));
}

void MainWindow::buildUi()
{
    setWindowTitle(tr("FMEA Workbench"));

    auto* fileMenu = menuBar()->addMenu(tr("文件"));
    fileMenu->addAction(tr("新建项目"), this, &MainWindow::onNewProject);
    fileMenu->addAction(tr("打开项目"), this, &MainWindow::onOpenProject);
    fileMenu->addAction(tr("关闭项目"), this, &MainWindow::onCloseProject);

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
    fmMenu->addAction(tr("删除"), this, &MainWindow::onDeleteFailureMode);
    fmMenu->addAction(tr("记录 KPI 快照"), this, &MainWindow::onRecordKpi);

    auto* ccgMenu = menuBar()->addMenu(tr("共因失效"));
    ccgMenu->addAction(tr("添加组"), this, &MainWindow::onAddCcg);
    ccgMenu->addAction(tr("删除组"), this, &MainWindow::onDeleteCcg);

    m_modules = new QTreeWidget;
    m_modules->setHeaderLabels({tr("标识"), tr("名称")});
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

    m_modes = new QTableWidget(0, 5);
    m_modes->setHorizontalHeaderLabels({tr("描述"), tr("S"), tr("O"), tr("D"), tr("AP")});
    m_modes->horizontalHeader()->setStretchLastSection(true);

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

    auto* charts = new QSplitter(Qt::Vertical);
    charts->addWidget(m_hTrend);
    charts->addWidget(m_soPlot);
    auto* center = new QSplitter(Qt::Horizontal);
    center->addWidget(m_modes);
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
    if (!item)
        return -1;
    return item->text(0).toInt();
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
    setWindowTitle(tr("FMEA Workbench — %1").arg(m_store.name()));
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
    for (const PhaseRow& row : m_store.phases()) {
        auto* item = new QTreeWidgetItem({
            QString::number(row.phase),
            row.name,
            QString::number(row.hours)
        });
        item->setData(0, Qt::UserRole, row.taskId);
        item->setToolTip(1, names.value(row.moduleUuid));
        m_phases->addTopLevelItem(item);
    }
}

void MainWindow::refreshFailureModes()
{
    const auto rows = m_store.failureModes();
    m_modes->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const FailureModeRow& row = rows.at(i);
        auto* desc = new QTableWidgetItem(row.description);
        desc->setData(Qt::UserRole, row.id);
        m_modes->setItem(i, 0, desc);
        m_modes->setItem(i, 1, new QTableWidgetItem(QString::number(row.severity)));
        m_modes->setItem(i, 2, new QTableWidgetItem(QString::number(row.occurrence)));
        m_modes->setItem(i, 3, new QTableWidgetItem(QString::number(row.detection)));
        m_modes->setItem(i, 4, new QTableWidgetItem(row.ap));
    }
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
    QVector<double> xs, ys, ox, sy;
    if (m_store.isOpen()) {
        FmeaKpiSnapshotRepositoryOrm repo;
        const auto rows = repo.listByProject(m_store.uuid());
        int i = 1;
        for (const auto& row : rows) {
            xs.append(i++);
            ys.append(row.countH);
        }
        if (!rows.isEmpty()) {
            for (const QPointF& p : rows.last().soPoints) {
                ox.append(p.x());
                sy.append(p.y());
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
}

void MainWindow::onNewProject()
{
    NewProjectDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (!m_store.create(dlg.projectPath(), dlg.projectName(), dlg.militaryScale())) {
        QMessageBox::warning(this, tr("新建项目"), m_store.lastError());
        return;
    }
    setProjectActionsEnabled(true);
    refreshAll();
}

void MainWindow::onOpenProject()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("打开项目"), QString(),
        tr("FMEA 项目 (*.proj)"));
    if (path.isEmpty())
        return;
    if (!m_store.open(path)) {
        QMessageBox::warning(this, tr("打开项目"), m_store.lastError());
        return;
    }
    setProjectActionsEnabled(true);
    refreshAll();
}

void MainWindow::onCloseProject()
{
    m_store.close();
    m_modules->clear();
    m_phases->clear();
    m_modes->setRowCount(0);
    m_ccgTable->setRowCount(0);
    refreshKpi();
    setProjectActionsEnabled(false);
    setWindowTitle(tr("FMEA Workbench"));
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
    const QString path = QFileDialog::getSaveFileName(this, tr("导出结构快照"), QString(), tr("JSON (*.json)"));
    if (path.isEmpty())
        return;
    if (!m_store.exportModules(path))
        QMessageBox::warning(this, tr("导出结构快照"), tr("写入失败"));
}

void MainWindow::onImportModules()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("导入结构快照"), QString(), tr("JSON (*.json)"));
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
    const QString path = QFileDialog::getSaveFileName(this, tr("导出任务快照"), QString(), tr("JSON (*.json)"));
    if (!path.isEmpty() && !m_store.exportPhases(path))
        QMessageBox::warning(this, tr("导出任务快照"), tr("写入失败"));
}

void MainWindow::onImportPhases()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("导入任务快照"), QString(), tr("JSON (*.json)"));
    if (path.isEmpty())
        return;
    if (!m_store.importPhases(path))
        QMessageBox::warning(this, tr("导入任务快照"), m_store.lastError());
    refreshPhases();
}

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
    form->addRow(tr("描述"), desc);
    form->addRow(tr("严酷度 S"), s);
    form->addRow(tr("发生度 O"), o);
    form->addRow(tr("探测度 D"), d);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted || desc->text().trimmed().isEmpty())
        return;
    if (m_store.addFailureMode(owner, selectedPhaseNumber(), desc->text().trimmed(), s->value(), o->value(), d->value()).isEmpty())
        QMessageBox::warning(this, tr("添加故障模式"), m_store.lastError());
    refreshFailureModes();
}

void MainWindow::onDeleteFailureMode()
{
    const int row = m_modes->currentRow();
    if (row < 0 || !m_modes->item(row, 0))
        return;
    m_store.deleteFailureMode(m_modes->item(row, 0)->data(Qt::UserRole).toString());
    refreshFailureModes();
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

void MainWindow::onDeleteCcg()
{
    const int row = m_ccgTable->currentRow();
    if (row < 0 || !m_ccgTable->item(row, 0))
        return;
    m_ccg->deleteGroup(m_ccgTable->item(row, 0)->data(Qt::UserRole).toString());
    refreshCcg();
}
