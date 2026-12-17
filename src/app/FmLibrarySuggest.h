#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

struct FmLibraryMatch {
    QString code;
    QString description;
    QString source;
    QStringList causes;
    QStringList localEffects;
    QStringList higherEffects;
    QStringList finalEffects;
};

class FmLibrarySuggest
{
public:
    static bool open(QString* error);
    static QString libraryPath();
    static QVector<FmLibraryMatch> matches(const QString& query);
    static QStringList causeSuggestions(const QString& description);
    static QStringList effectSuggestions(const QString& description, int kind);
};
