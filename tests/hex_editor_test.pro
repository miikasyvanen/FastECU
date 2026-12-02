QT += core gui widgets xml testlib
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = hex_editor_test
INCLUDEPATH += ..
LIBS += -lcrypto
SOURCES += hex_editor_test.cpp \
    ../calibration_treewidget.cpp \
    ../calibration_maps.cpp \
    ../verticallabel.cpp \
    ../hexedit/hexedit.cpp \
    ../hexedit/rom_inspector.cpp \
    ../hexedit/optionsdialog.cpp \
    ../hexedit/searchdialog.cpp \
    ../hexedit/qhexedit/qhexedit.cpp \
    ../hexedit/qhexedit/chunks.cpp \
    ../hexedit/qhexedit/commands.cpp
HEADERS += ../appearance.h \
    ../window_geometry_core.h \
    ../window_fit.h \
    ../rom_compare.h \
    ../rom_checksum_profile.h \
    ../rom_document_history.h \
    ../wrx02_layout.h \
    ../hexedit/hex_colors.h \
    ../calibration_maps.h \
    ../calibration_treewidget.h \
    ../verticallabel.h \
    ../hexedit/hexedit.h \
    ../hexedit/rom_inspector.h \
    ../hexedit/rom_inspector_defs.h \
    ../hexedit/rom_inspector_core.h \
    ../hexedit/table_inspector_export.h \
    ../hexedit/rom_definition_signature.h \
    ../hexedit/optionsdialog.h \
    ../hexedit/searchdialog.h \
    ../hexedit/qhexedit/qhexedit.h \
    ../hexedit/qhexedit/chunks.h \
    ../hexedit/qhexedit/commands.h
FORMS += ../calibration_map_table.ui ../hexedit/optionsdialog.ui ../hexedit/searchdialog.ui
RESOURCES += ../hexedit/qhexedit.qrc
