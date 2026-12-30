QT += core xml widgets
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = ecu_logger_xml_test
INCLUDEPATH += ../..
SOURCES += xml_test.cpp ../../ecu_logger_graph.cpp ../../ecu_log_viewer.cpp ../../ecu_log_grid.cpp
