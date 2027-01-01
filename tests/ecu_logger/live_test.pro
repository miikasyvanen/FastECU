QT += core xml widgets serialport
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = ecu_logger_live_test
INCLUDEPATH += fake ../..
HEADERS += ../../ecu_logger_window.h ../../ecu_log_viewer.h
SOURCES += live_test.cpp ../../ecu_logger_window.cpp ../../ecu_logger_menus.cpp ../../ecu_logger_diagnostics.cpp ../../ecu_logger_graph.cpp ../../ecu_log_viewer.cpp ../../ecu_log_grid.cpp
