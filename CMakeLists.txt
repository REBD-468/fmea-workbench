cmake_minimum_required(VERSION 3.21)
project(fmea-workbench VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Sql PrintSupport Xml)

file(GLOB QXLSX_SOURCES CONFIGURE_DEPENDS third_party/QXlsx/source/*.cpp)

if(MSVC)
    add_compile_options(/utf-8)
endif()

set(DOMAIN_SOURCES
    src/core/Domain/FMEA.cpp
    src/core/Domain/FmeaSeverityScale.cpp
    src/core/Domain/FmeaMilitaryRisk.cpp
    src/core/Domain/FmeaFmSeverityAggregation.cpp
    src/core/Domain/FmeaTemplateRule.cpp
)

set(ORM_SOURCES
    src/persistence/QtSharedOrm/orm_moc.cpp
    src/persistence/QtSharedOrm/FMEAEntities.h
    src/persistence/QtSharedOrm/FmeaTemplateRuleEntity.h
    src/persistence/QtSharedOrm/AutoOrm.cpp
    src/persistence/QtSharedOrm/OrmRepository.cpp
    src/persistence/QtSharedOrm/OrmManager.cpp
    src/persistence/QtSharedOrm/BaseDbContext.cpp
    src/persistence/QtSharedOrm/FMEARepositoryOrm.cpp
    src/persistence/QtSharedOrm/FmeaKpiSnapshotRepositoryOrm.cpp
    src/persistence/QtSharedOrm/FmeaTemplateRuleRepositoryOrm.cpp
    src/persistence/QtSharedOrm/FmLibDb.cpp
    src/persistence/QtSharedOrm/ProjectMetaRepository.cpp
)

add_executable(fmea-workbench WIN32
    src/app/main.cpp
    src/app/AppSettings.cpp
    src/app/NewProjectDialog.cpp
    src/app/ProjectStore.cpp
    src/app/ExcelFmeaImporter.cpp
    src/app/qxlsx_moc.cpp
    src/app/FmeaIntegrityCheck.cpp
    src/app/FailureEventLoader.cpp
    src/app/TemplateRuleDialog.cpp
    src/app/FmLibrarySuggest.cpp
    src/app/FmeaReportWriter.cpp
    src/app/CoverageChecklistDialog.cpp
    third_party/QXlsx/header/xlsxdocument.h
    src/app/MainWindow.cpp
    ${QXLSX_SOURCES}
    src/ccg/CCGRepository.cpp
    third_party/qcustomplot/qcustomplot.cpp
    ${DOMAIN_SOURCES}
    ${ORM_SOURCES}
)

target_include_directories(fmea-workbench PRIVATE
    src
    src/core
    src/core/Domain
    src/persistence
    src/compat
    src/app
    src/ccg
    third_party/qcustomplot
    third_party
    third_party/QXlsx/header
)

target_compile_definitions(fmea-workbench PRIVATE
    CORE_STATIC
    QTSHAREDORM_STATIC
)

target_link_libraries(fmea-workbench PRIVATE
    Qt6::Widgets
    Qt6::Sql
    Qt6::PrintSupport
    Qt6::CorePrivate
    Qt6::Xml
)

add_custom_command(TARGET fmea-workbench POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/data/failure_modes.db
        $<TARGET_FILE_DIR:fmea-workbench>/failure_modes.db
)
