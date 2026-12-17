#include "CoverageChecklistDialog.h"

#include "FmeaReportWriter.h"
#include "ProjectStore.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

CoverageChecklistDialog::CoverageChecklistDialog(const ProjectStore& store, QWidget* parent)
    : QDialog(parent)
    , m_store(store)
{
    setWindowTitle(tr("覆盖检查"));
    resize(980, 520);
    m_phase = new QComboBox(this);
    m_phase->addItem(tr("全部阶段"), -1);
    for (const PhaseRow& phase : m_store.phases()) {
        const QString label = phase.name.isEmpty() ? QString::number(phase.phase) : phase.name;
        if (m_phase->findData(phase.phase) < 0)
            m_phase->addItem(label, phase.phase);
    }
    m_rule = new QComboBox(this);
    const bool military = m_store.scale().kind == FmeaSeverityScale::Kind::GjbZ1391;
    m_rule->addItem(military ? tr("高风险（风险指数 ≤ 5）") : tr("高风险（AP = H）"), 0);
    m_rule->addItem(tr("严酷度 I"), 1);
    m_rule->addItem(tr("严酷度 II"), 2);
    m_rule->addItem(tr("严酷度 I 和 II"), 3);
    m_rule->addItem(tr("全部故障模式"), 4);
    auto* refresh = new QPushButton(tr("刷新"), this);
    auto* save = new QPushButton(tr("导出 Excel"), this);
    connect(refresh, &QPushButton::clicked, this, &CoverageChecklistDialog::refreshTable);
    connect(save, &QPushButton::clicked, this, &CoverageChecklistDialog::exportList);
    connect(m_phase, &QComboBox::currentIndexChanged, this, &CoverageChecklistDialog::refreshTable);
    connect(m_rule, &QComboBox::currentIndexChanged, this, &CoverageChecklistDialog::refreshTable);
    auto* filters = new QHBoxLayout;
    filters->addWidget(new QLabel(tr("阶段"), this));
    filters->addWidget(m_phase);
    filters->addWidget(new QLabel(tr("入选规则"), this));
    filters->addWidget(m_rule, 1);
    filters->addWidget(refresh);
    filters->addWidget(save);
    m_table = new QTableWidget(0, 8, this);
    m_table->setHorizontalHeaderLabels({
        tr("产品"), tr("编码"), tr("阶段"), tr("故障模式"), tr("严酷度"), tr("AP"), tr("风险指数"), tr("原因")
    });
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_status = new QLabel(this);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(filters);
    lay->addWidget(m_table, 1);
    lay->addWidget(m_status);
    refreshTable();
}

void CoverageChecklistDialog::refreshTable()
{
    const int rule = m_rule->currentData().toInt();
    const FmeaReportFilter filter = rule == 1 ? FmeaReportFilter::ClassI
        : rule == 2 ? FmeaReportFilter::ClassII
        : rule == 3 ? FmeaReportFilter::ClassIAndII
        : rule == 4 ? FmeaReportFilter::All
        : FmeaReportFilter::HighRisk;
    const QVector<FmeaReportRow> rows = buildFmeaReportRows(m_store, filter, m_phase->currentData().toInt());
    m_table->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const FmeaReportRow& row = rows.at(i);
        const QStringList cells = {
            row.ownerName, row.ownerCode, row.phase, row.description, QString::number(row.severity),
            row.ap, row.riskIndex > 0 ? QString::number(row.riskIndex) : QString(), row.causes
        };
        for (int col = 0; col < cells.size(); ++col)
            m_table->setItem(i, col, new QTableWidgetItem(cells.at(col)));
    }
    m_status->setText(tr("共 %1 条").arg(rows.size()));
    setWindowTitle(tr("覆盖检查（%1 条）").arg(rows.size()));
}

void CoverageChecklistDialog::exportList()
{
    QString path = QFileDialog::getSaveFileName(this, tr("导出覆盖检查"), QString(), tr("Excel (*.xlsx)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".xlsx"), Qt::CaseInsensitive))
        path += QStringLiteral(".xlsx");
    const int rule = m_rule->currentData().toInt();
    const FmeaReportFilter filter = rule == 1 ? FmeaReportFilter::ClassI
        : rule == 2 ? FmeaReportFilter::ClassII
        : rule == 3 ? FmeaReportFilter::ClassIAndII
        : rule == 4 ? FmeaReportFilter::All
        : FmeaReportFilter::HighRisk;
    const QVector<FmeaReportRow> rows = buildFmeaReportRows(m_store, filter, m_phase->currentData().toInt());
    QString error;
    if (!writeCoverageList(path, windowTitle(), rows, &error))
        QMessageBox::warning(this, tr("覆盖检查"), error);
    else
        QMessageBox::information(this, tr("覆盖检查"), tr("已导出 %1 条").arg(rows.size()));
}
