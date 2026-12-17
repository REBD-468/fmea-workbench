#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

class AppSettings : public QObject
{
    Q_OBJECT
public:
    static AppSettings* instance();

    QString filePath() const;
    QString appTitle() const;
    void setAppTitle(const QString& title);
    QString pythonPath() const;
    void setPythonPath(const QString& path);
    QString pythonProgram() const;

    bool lastScaleMilitary() const;
    void setLastScaleMilitary(bool military);

    QString lastPath(const QString& key) const;
    void setLastPath(const QString& key, const QString& path);
    QStringList recentProjects() const;
    void rememberProject(const QString& filePath);

    QByteArray mainGeometry() const;
    QByteArray mainState() const;
    void setMainWindow(const QByteArray& geometry, const QByteArray& state);
    QByteArray newProjectGeometry() const;
    void setNewProjectGeometry(const QByteArray& geometry);

    void save();

private:
    explicit AppSettings(QObject* parent = nullptr);
    void load();

    QString m_filePath;
    QString m_title = QStringLiteral("FMEA Workbench");
    QString m_pythonPath;
    bool m_lastScaleMilitary = true;
    QString m_lastProjectPath;
    QString m_lastExcelPath;
    QString m_lastSnapshotPath;
    QString m_lastJsonPath;
    QStringList m_recentProjects;
    QByteArray m_mainGeometry;
    QByteArray m_mainState;
    QByteArray m_newProjectGeometry;
};
