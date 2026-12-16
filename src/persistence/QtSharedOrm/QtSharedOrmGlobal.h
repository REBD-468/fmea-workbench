#pragma once
#include <QtCore/qglobal.h>

#if defined(QTSHAREDORM_STATIC)
#  define QTSHAREDORM_EXPORT
#elif defined(QTSHAREDORM_LIBRARY)
#  define QTSHAREDORM_EXPORT Q_DECL_EXPORT
#else
#  define QTSHAREDORM_EXPORT Q_DECL_IMPORT
#endif
