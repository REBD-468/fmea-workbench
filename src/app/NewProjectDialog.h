#pragma once

#include <QDialog>

class QLineEdit;
class QComboBox;

class NewProjectDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NewProjectDialog(QWidget* parent = nullptr);

    QString projectName() const;
    QString projectPath() const;
    bool militaryScale() const;
    void rememberGeometry() const;

private:
    void browse();

    QLineEdit* m_name = nullptr;
    QLineEdit* m_path = nullptr;
    QComboBox* m_scale = nullptr;
};
