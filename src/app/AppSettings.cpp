#include "AppSettings.h"

#include <QCoreApplication>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

namespace {

QByteArray decodeGeometry(const QString& text)
{
    return QByteArray::fromBase64(text.toLatin1());
}

QString encodeGeometry(const QByteArray& bytes)
{
    return QString::fromLatin1(bytes.toBase64());
}

} // namespace

AppSettings* AppSettings::instance()
{
    static AppSettings settings;
    return &settings;
}

AppSettings::AppSettings(QObject* parent)
    : QObject(parent)
{
    m_filePath = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("settings.xml"));
    load();
}

QString AppSettings::filePath() const
{
    return m_filePath;
}

QString AppSettings::appTitle() const
{
    return m_title;
}

void AppSettings::setAppTitle(const QString& title)
{
    const QString text = title.trimmed();
    m_title = text.isEmpty() ? QStringLiteral("FMEA Workbench") : text;
    save();
}

QString AppSettings::pythonPath() const
{
    return m_pythonPath;
}

void AppSettings::setPythonPath(const QString& path)
{
    m_pythonPath = path.trimmed();
    save();
}

QString AppSettings::pythonProgram() const
{
    const QString path = m_pythonPath.trimmed();
    if (path.isEmpty())
        return {};
    const QFileInfo info(path);
    if (info.isDir()) {
        const QString exe = QDir(info.absoluteFilePath()).filePath(QStringLiteral("python.exe"));
        if (QFileInfo::exists(exe))
            return exe;
    }
    return info.exists() ? info.absoluteFilePath() : path;
}

bool AppSettings::lastScaleMilitary() const
{
    return m_lastScaleMilitary;
}

void AppSettings::setLastScaleMilitary(bool military)
{
    m_lastScaleMilitary = military;
    save();
}

QString AppSettings::lastPath(const QString& key) const
{
    if (key == QLatin1String("excel"))
        return m_lastExcelPath;
    if (key == QLatin1String("snapshot"))
        return m_lastSnapshotPath;
    if (key == QLatin1String("json"))
        return m_lastJsonPath;
    return m_lastProjectPath;
}

void AppSettings::setLastPath(const QString& key, const QString& path)
{
    const QFileInfo info(path);
    const QString directory = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    if (directory.isEmpty())
        return;
    if (key == QLatin1String("excel"))
        m_lastExcelPath = directory;
    else if (key == QLatin1String("snapshot"))
        m_lastSnapshotPath = directory;
    else if (key == QLatin1String("json"))
        m_lastJsonPath = directory;
    else
        m_lastProjectPath = directory;
    save();
}

QStringList AppSettings::recentProjects() const
{
    return m_recentProjects;
}

void AppSettings::rememberProject(const QString& filePath)
{
    const QString path = QFileInfo(filePath).absoluteFilePath();
    if (path.isEmpty())
        return;
    m_recentProjects.removeAll(path);
    m_recentProjects.prepend(path);
    while (m_recentProjects.size() > 8)
        m_recentProjects.removeLast();
    setLastPath(QStringLiteral("project"), path);
}

QByteArray AppSettings::mainGeometry() const
{
    return m_mainGeometry;
}

QByteArray AppSettings::mainState() const
{
    return m_mainState;
}

void AppSettings::setMainWindow(const QByteArray& geometry, const QByteArray& state)
{
    m_mainGeometry = geometry;
    m_mainState = state;
    save();
}

QByteArray AppSettings::newProjectGeometry() const
{
    return m_newProjectGeometry;
}

void AppSettings::setNewProjectGeometry(const QByteArray& geometry)
{
    m_newProjectGeometry = geometry;
    save();
}

void AppSettings::load()
{
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    QDomDocument doc;
    if (!doc.setContent(&file))
        return;
    const QDomElement root = doc.documentElement();
    const QDomElement title = root.firstChildElement(QStringLiteral("AppTitle"));
    if (!title.isNull() && !title.attribute(QStringLiteral("Title")).trimmed().isEmpty())
        m_title = title.attribute(QStringLiteral("Title")).trimmed();
    m_pythonPath = root.firstChildElement(QStringLiteral("PythonPath")).attribute(QStringLiteral("Path")).trimmed();
    const QString scale = root.firstChildElement(QStringLiteral("LastScale")).attribute(QStringLiteral("Kind"));
    m_lastScaleMilitary = scale.compare(QLatin1String("sod"), Qt::CaseInsensitive) != 0;
    const QDomElement paths = root.firstChildElement(QStringLiteral("LastPaths"));
    m_lastProjectPath = paths.attribute(QStringLiteral("Project"));
    m_lastExcelPath = paths.attribute(QStringLiteral("Excel"));
    m_lastSnapshotPath = paths.attribute(QStringLiteral("Snapshot"));
    m_lastJsonPath = paths.attribute(QStringLiteral("Json"));
    m_recentProjects.clear();
    const QDomElement recent = root.firstChildElement(QStringLiteral("RecentProjects"));
    for (QDomElement fileElm = recent.firstChildElement(QStringLiteral("File")); !fileElm.isNull();
         fileElm = fileElm.nextSiblingElement(QStringLiteral("File"))) {
        const QString path = fileElm.attribute(QStringLiteral("Path")).trimmed();
        if (!path.isEmpty())
            m_recentProjects.append(path);
    }
    m_mainGeometry = decodeGeometry(root.firstChildElement(QStringLiteral("MainWindow")).attribute(QStringLiteral("Geometry")));
    m_mainState = decodeGeometry(root.firstChildElement(QStringLiteral("MainWindow")).attribute(QStringLiteral("State")));
    m_newProjectGeometry = decodeGeometry(root.firstChildElement(QStringLiteral("NewProjectDialog")).attribute(QStringLiteral("Geometry")));
}

void AppSettings::save()
{
    QDomDocument doc;
    QDomElement root = doc.createElement(QStringLiteral("Settings"));
    doc.appendChild(root);
    auto add = [&](const QString& name) {
        QDomElement elm = doc.createElement(name);
        root.appendChild(elm);
        return elm;
    };
    QDomElement title = add(QStringLiteral("AppTitle"));
    title.setAttribute(QStringLiteral("Title"), m_title);
    QDomElement python = add(QStringLiteral("PythonPath"));
    python.setAttribute(QStringLiteral("Path"), m_pythonPath);
    QDomElement scale = add(QStringLiteral("LastScale"));
    scale.setAttribute(QStringLiteral("Kind"), m_lastScaleMilitary ? QStringLiteral("gjb") : QStringLiteral("sod"));
    QDomElement paths = add(QStringLiteral("LastPaths"));
    paths.setAttribute(QStringLiteral("Project"), m_lastProjectPath);
    paths.setAttribute(QStringLiteral("Excel"), m_lastExcelPath);
    paths.setAttribute(QStringLiteral("Snapshot"), m_lastSnapshotPath);
    paths.setAttribute(QStringLiteral("Json"), m_lastJsonPath);
    QDomElement recent = add(QStringLiteral("RecentProjects"));
    for (const QString& path : m_recentProjects) {
        QDomElement fileElm = doc.createElement(QStringLiteral("File"));
        fileElm.setAttribute(QStringLiteral("Path"), path);
        recent.appendChild(fileElm);
    }
    QDomElement mainWindow = add(QStringLiteral("MainWindow"));
    mainWindow.setAttribute(QStringLiteral("Geometry"), encodeGeometry(m_mainGeometry));
    mainWindow.setAttribute(QStringLiteral("State"), encodeGeometry(m_mainState));
    QDomElement dialog = add(QStringLiteral("NewProjectDialog"));
    dialog.setAttribute(QStringLiteral("Geometry"), encodeGeometry(m_newProjectGeometry));

    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << doc.toString(2);
    file.commit();
}
