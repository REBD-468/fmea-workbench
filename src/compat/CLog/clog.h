#pragma once

#include <QString>
#include <QDebug>

namespace Tools
{

class CLog
{
public:
    static CLog& getInstance()
    {
        static CLog instance;
        return instance;
    }

    void printOut(const QString& msg, const QString& type = QStringLiteral("info"))
    {
        qDebug().noquote() << "[" << type << "]" << msg;
    }

    static void delInstance() {}

private:
    CLog() = default;
};

} // namespace Tools
