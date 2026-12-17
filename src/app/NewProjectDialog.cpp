#include "NewProjectDialog.h"

#include "AppSettings.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

NewProjectDialog::NewProjectDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("新建项目"));

    m_name = new QLineEdit(this);
    m_path = new QLineEdit(this);
    m_scale = new QComboBox(this);
    m_scale->addItem(tr("军用（GJB/Z 1391，严酷度 I～IV）"), QStringLiteral("gjb"));
    m_scale->addItem(tr("SOD（AIAG-VDA，S/O/D 1～10）"), QStringLiteral("sod"));
    m_scale->setCurrentIndex(AppSettings::instance()->lastScaleMilitary() ? 0 : 1);
    const QString lastProject = AppSettings::instance()->lastPath(QStringLiteral("project"));
    if (!lastProject.isEmpty())
        m_path->setText(QDir(lastProject).filePath(QStringLiteral("未命名.proj")));

    auto* browse = new QPushButton(tr("浏览…"), this);
    connect(browse, &QPushButton::clicked, this, &NewProjectDialog::browse);
    auto* pathRow = new QHBoxLayout;
    pathRow->addWidget(m_path, 1);
    pathRow->addWidget(browse);

    auto* form = new QFormLayout;
    form->addRow(tr("项目名称"), m_name);
    form->addRow(tr("项目文件"), pathRow);
    form->addRow(tr("评分体系"), m_scale);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
    auto refreshOk = [this, buttons]() {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(
            !m_name->text().trimmed().isEmpty() && !m_path->text().trimmed().isEmpty());
    };
    connect(m_name, &QLineEdit::textChanged, this, refreshOk);
    connect(m_path, &QLineEdit::textChanged, this, refreshOk);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(buttons);
    resize(560, 180);
    const QByteArray geometry = AppSettings::instance()->newProjectGeometry();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
}

QString NewProjectDialog::projectName() const
{
    return m_name->text().trimmed();
}

QString NewProjectDialog::projectPath() const
{
    return m_path->text().trimmed();
}

bool NewProjectDialog::militaryScale() const
{
    return m_scale->currentData().toString() != QLatin1String("sod");
}

void NewProjectDialog::rememberGeometry() const
{
    AppSettings::instance()->setNewProjectGeometry(saveGeometry());
}

void NewProjectDialog::browse()
{
    QString path = QFileDialog::getSaveFileName(this, tr("新建项目"), m_path->text(),
        tr("FMEA 项目 (*.proj)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".proj"), Qt::CaseInsensitive))
        path += QStringLiteral(".proj");
    m_path->setText(path);
    if (m_name->text().trimmed().isEmpty()) {
        const QFileInfo info(path);
        m_name->setText(info.completeBaseName());
    }
}
