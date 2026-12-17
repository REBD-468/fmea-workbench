#include "MainWindow.h"

#include <QApplication>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("FMEA Workbench"));
    QApplication::setOrganizationName(QStringLiteral("fmea-workbench"));

    MainWindow window;
    window.show();
    return app.exec();
}
