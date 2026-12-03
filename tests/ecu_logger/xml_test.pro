QT += core xml
QT -= gui
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = ecu_logger_xml_test
INCLUDEPATH += ../..
SOURCES += xml_test.cpp
