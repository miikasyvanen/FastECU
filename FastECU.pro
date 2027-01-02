QT += core gui xml serialport remoteobjects websockets

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets
QT += charts

CONFIG += c++17

# A small generated translation unit keeps incremental builds tied to HEAD.
# Only this object needs recompiling when the revision changes.
exists($$PWD/.git) {
    LOGGER_GIT_ROOT = $$shell_quote($$shell_path($$PWD))
    # Native Windows qmake may run with a restricted MSYS2 PATH.
    equals(QMAKE_HOST.os, Windows) {
        LOGGER_PATH = $$getenv(PATH)
        LOGGER_DIRS = $$split(LOGGER_PATH, ";")
        LOGGER_DIRS += "$$getenv(ProgramFiles)/Git/cmd" "$$getenv(LOCALAPPDATA)/Programs/Git/cmd"
        for(dir, LOGGER_DIRS) {
            isEmpty(dir): next()
            candidate = $$clean_path($$dir/git.exe)
            exists($$candidate) {
                LOGGER_GIT = $$candidate
                break()
            }
        }
    } else {
        LOGGER_GIT = $$system(command -v git, lines)
    }
    !isEmpty(LOGGER_GIT) {
        LOGGER_GIT = $$shell_quote($$shell_path($$LOGGER_GIT))
        DEFINES += FASTECU_BUILD_REVISION
        LOGGER_REVISION_INPUT = $$PWD/FastECU.pro
        LOGGER_FORMAT = "--format=extern const char fastEcuBuildRevision[] = \"%H\";"
        logger_rev.input = LOGGER_REVISION_INPUT
        logger_rev.output = fastecu_build_revision.cpp
        logger_rev.depends = FORCE
        logger_rev.commands = $$LOGGER_GIT -C $$LOGGER_GIT_ROOT log -1 --no-show-signature --no-color --no-notes $$shell_quote($$LOGGER_FORMAT) HEAD > ${QMAKE_FILE_OUT}
        logger_rev.variable_out = SOURCES
        QMAKE_EXTRA_COMPILERS += logger_rev
    }
}

# The following define makes your compiler emit warnings if you use
# any Qt feature that has been marked deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS #QT_SSL

# You can also make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

#Windows common
win32 {
    LIBS += -lshell32
    SOURCES += serial_port/J2534_win.cpp \
               serial_port/obdx_dvi_j2534_win.cpp \
               serial_port/j2534_bridge/j2534_bridge_client.cpp \
               serial_port/j2534_bridge/j2534_bridge_protocol.cpp \
               serial_port/j2534_bridge/pe_bitness.cpp
    HEADERS += serial_port/J2534_win.h \
               serial_port/J2534_tactrix_win.h \
               serial_port/obdx_dvi_j2534_win.h \
               serial_port/j2534_bridge/j2534_bridge_client.h \
               serial_port/j2534_bridge/j2534_bridge_protocol.h \
               serial_port/j2534_bridge/pe_bitness.h
}

#Windows x32 specific
win32:contains(QT_ARCH, i386):{
    #LIBS += -LC:\Qt\5.9.9\mingw53_32\lib\libQt5OpenGL.a -lopengl32 -lsetupapi
    message(Building x32)
    contains(QMAKE_HOST.os, Windows) {
        #OpenSSL library must be stated first because in case
        #of static build it cannot be linked static, dynamic only
        QMAKE_LFLAGS += -L$$shell_quote(C:\Program Files (x86)\OpenSSL-Win32\bin) \
                        -L$$shell_quote(C:\Program Files\OpenSSL-Win32\bin) \
                        -lcrypto-3
        INCLUDEPATH += $$quote(C:\Program Files (x86)\OpenSSL-Win32\include) \
                       $$quote(C:\Program Files\OpenSSL-Win32\include)
    } else {
        # Cross-compiling on Linux (MXE): OpenSSL comes from the toolchain
        # sysroot and links statically into the .exe
        LIBS += -lcrypto -lws2_32 -lcrypt32 -luser32 -ladvapi32
    }
    LIBS += -lopengl32 -lsetupapi
}

#Windows x64 specific
win32:contains(QT_ARCH, x86_64):{
    message(Building x64)
    contains(QMAKE_HOST.os, Windows) {
        INCLUDEPATH +=  $$[QT_INSTALL_PREFIX]/../../Tools/OpenSSLv3/Win_x64/include \
                        $$[QT_INSTALL_PREFIX]/../Tools/OpenSSLv3/Win_x64/include \
                        $$quote(C:\Program Files\OpenSSL-Win64\include)

        LIBS += -L$$[QT_INSTALL_PREFIX]/../../Tools/OpenSSLv3/Win_x64/lib \
                -L$$[QT_INSTALL_PREFIX]/../Tools/OpenSSLv3/Win_x64/lib \
                -L$$shell_quote(C:\Program Files\OpenSSL-Win64\lib)
    } else {
        # Cross-compiling on Linux (MXE): OpenSSL comes from the toolchain
        # sysroot and links statically into the .exe

    }
    LIBS += -lcrypto
}

unix {
    LIBS += -lcrypto
    SOURCES += \
    serial_port/J2534_linux.cpp
    HEADERS += \
    serial_port/J2534_linux.h
    HEADERS += \
    serial_port/J2534_tactrix_linux.h
}

# Do static build for Windows to have only on portable .exe file that
# includes everything. On Linux x86_64 and aarch64 use AppImage and/or Flatpack.
static {
    message(win32 static build)
    # For static build
    # -static enables static builg globally, for all libs
    #CONFIG += -static

    #-Wl,-Bstatic means that -Bstatic is passed to linker
    #and it affects library searching for -l options which follow it.
    QMAKE_LFLAGS += -Wl,-static -static-libgcc -static-libstdc++ -lstdc++
    win32:QMAKE_LFLAGS += \
        -Wl,--whole-archive \
        -lwinpthread \
        -Wl,--no-whole-archive

    DEFINES += STATIC
}

REPC_REPLICA = \
    serial_port/serial_port_actions.rep \
    remote_utility/remote_utility.rep

SOURCES += \
    calibration_maps.cpp \
    calibration_treewidget.cpp \
    cipher.cpp \
    dataterminal.cpp \
    definition_file_convert.cpp \
    dtc_operations.cpp \
    file_actions.cpp \
    definition_loader.cpp \
    file_defs_ecuflash.cpp \
    file_defs_romraider.cpp \
    get_key_operations_subaru.cpp \
    hexedit/hexedit.cpp \
    hexedit/rom_inspector.cpp \
    hexedit/rom_inspector_defs.cpp \
    hexedit/optionsdialog.cpp \
    hexedit/qhexedit/chunks.cpp \
    hexedit/qhexedit/commands.cpp \
    hexedit/qhexedit/qhexedit.cpp \
    hexedit/searchdialog.cpp \
    log_operations_ssm.cpp \
    logbox.cpp \
    logvalues.cpp \
    main.cpp \
    mainwindow.cpp \
    menu_actions.cpp \
    modules/bdm/flash_ecu_subaru_denso_mc68hc16y5_02_bdm.cpp \
    modules/biu/biu_operations_subaru.cpp \
    modules/biu/biu_ops_subaru_data.cpp \
    modules/biu/biu_ops_subaru_dtcs.cpp \
    modules/biu/biu_ops_subaru_input1.cpp \
    modules/biu/biu_ops_subaru_input2.cpp \
    modules/biu/biu_ops_subaru_switches.cpp \
    modules/bootmode/flash_ecu_subaru_unisia_jecs_m32r_bootmode.cpp \
    modules/checksum/checksum_ecu_subaru_denso_sh705x_diesel.cpp \
    modules/checksum/checksum_ecu_subaru_denso_sh7xxx.cpp \
    modules/checksum/checksum_ecu_subaru_hitachi_m32r_can.cpp \
    modules/checksum/checksum_ecu_subaru_hitachi_m32r_kline.cpp \
    modules/checksum/checksum_ecu_subaru_hitachi_sh7058.cpp \
    modules/checksum/checksum_ecu_subaru_hitachi_sh72543r.cpp \
    modules/checksum/checksum_ecu_subaru_hitachi_rh850.cpp \
    modules/checksum/checksum_tcu_mitsu_mh8104_can.cpp \
    modules/checksum/checksum_tcu_subaru_denso_sh7054.cpp \
    modules/checksum/checksum_tcu_subaru_denso_sh7055.cpp \
    modules/checksum/checksum_tcu_subaru_hitachi_m32r_can.cpp \
    modules/checksum/checksum_tcu_subaru_hitachi_m32r_kline.cpp \
    modules/ecu/flash_ecu_subaru_denso_1n83m_1_5m_can.cpp \
    modules/ecu/flash_ecu_subaru_denso_1n83m_4m_can.cpp \
    modules/ecu/flash_ecu_subaru_denso_mc68hc16y5_02.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh7055_02.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh7058_can.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh7058_can_diesel.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh705x_densocan.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh705x_kline.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh72531_can.cpp \
    modules/ecu/flash_ecu_subaru_denso_sh72543_can_diesel.cpp \
    modules/ecu/flash_ecu_subaru_hitachi_m32r_can.cpp \
    modules/ecu/flash_ecu_subaru_hitachi_m32r_kline.cpp \
    modules/ecu/flash_ecu_subaru_hitachi_sh7058_can.cpp \
    modules/ecu/flash_ecu_subaru_hitachi_sh72543r_can.cpp \
    modules/ecu/flash_ecu_subaru_hitachi_rh850_can.cpp \
    modules/ecu/flash_ecu_subaru_mitsu_m32r_kline.cpp \
    modules/ecu/flash_ecu_subaru_unisia_jecs.cpp \
    modules/ecu/flash_ecu_subaru_unisia_jecs_m32r.cpp \
    modules/eeprom/eeprom_ecu_subaru_denso_sh705x_can.cpp \
    modules/eeprom/eeprom_ecu_subaru_denso_sh705x_kline.cpp \
    modules/jtag/flash_ecu_subaru_hitachi_m32r_jtag.cpp \
    modules/tcu/flash_tcu_cvt_subaru_hitachi_m32r_can.cpp \
    modules/tcu/flash_tcu_cvt_subaru_mitsu_mh8104_can.cpp \
    modules/tcu/flash_tcu_cvt_subaru_mitsu_mh8111_can.cpp \
    modules/tcu/flash_tcu_subaru_denso_sh705x_can.cpp \
    modules/tcu/flash_tcu_subaru_denso_sh705x_kline.cpp \
    modules/tcu/flash_tcu_subaru_denso_sh7054_kline.cpp \
    modules/tcu/flash_tcu_subaru_hitachi_m32r_can.cpp \
    modules/tcu/flash_tcu_subaru_hitachi_m32r_kline.cpp \
    protocol_select.cpp \
    remote_utility/remote_utility.cpp \
    serial_port/serial_port_actions.cpp \
    serial_port/serial_port_actions_direct.cpp \
    serial_port/websocketiodevice.cpp \
    settings.cpp \
    ecu_log_grid.cpp \
    ecu_log_viewer.cpp \
    ecu_logger_graph.cpp \
    ecu_logger_diagnostics.cpp \
    ecu_logger_menus.cpp \
    ecu_logger_window.cpp \
    systemlogger.cpp \
    vehicle_select.cpp \
    verticallabel.cpp

HEADERS += \
    appearance.h \
    app_settings.h \
    user_paths.h \
    window_geometry_core.h \
    window_fit.h \
    calibration_maps.h \
    calibration_treewidget.h \
    cipher.h \
    dataterminal.h \
    serial_port/terminal_protocol.h \
    serial_port/terminal_reply.h \
    serial_port/terminal_wait.h \
    definition_file_convert.h \
    definition_resolver.h \
    definition_normalized.h \
    resource_catalog.h \
    dtc_operations.h \
    error_codes.h \
    file_actions.h \
    rom_checksum_profile.h \
    get_key_operations_subaru.h \
    hexedit/hexedit.h \
    hexedit/rom_inspector.h \
    hexedit/rom_inspector_defs.h \
    hexedit/rom_inspector_core.h \
    hexedit/table_inspector_export.h \
    hexedit/hex_colors.h \
    hexedit/rom_definition_signature.h \
    rom_compare.h \
    wrx02_layout.h \
    hexedit/optionsdialog.h \
    hexedit/qhexedit/chunks.h \
    hexedit/qhexedit/commands.h \
    hexedit/qhexedit/qhexedit.h \
    hexedit/searchdialog.h \
    kernelcomms.h \
    boot_block_guard.h \
    kernelmemorymodels.h \
    logbox.h \
    mainwindow.h \
    rom_document_history.h \
    modules/bdm/flash_ecu_subaru_denso_mc68hc16y5_02_bdm.h \
    modules/biu/biu_operations_subaru.h \
    modules/biu/biu_ops_subaru_data.h \
    modules/biu/biu_ops_subaru_dtcs.h \
    modules/biu/biu_ops_subaru_input1.h \
    modules/biu/biu_ops_subaru_input2.h \
    modules/biu/biu_ops_subaru_switches.h \
    modules/bootmode/flash_ecu_subaru_unisia_jecs_m32r_bootmode.h \
    modules/checksum/checksum_ecu_subaru_denso_sh705x_diesel.h \
    modules/checksum/checksum_ecu_subaru_denso_sh7xxx.h \
    modules/checksum/checksum_ecu_subaru_hitachi_m32r_can.h \
    modules/checksum/checksum_ecu_subaru_hitachi_m32r_kline.h \
    modules/checksum/checksum_ecu_subaru_hitachi_sh7058.h \
    modules/checksum/checksum_ecu_subaru_hitachi_sh72543r.h \
    modules/checksum/checksum_ecu_subaru_hitachi_rh850.h \
    modules/checksum/checksum_tcu_mitsu_mh8104_can.h \
    modules/checksum/checksum_tcu_subaru_denso_sh7054.h \
    modules/checksum/checksum_tcu_subaru_denso_sh7055.h \
    modules/checksum/checksum_tcu_subaru_hitachi_m32r_can.h \
    modules/checksum/checksum_tcu_subaru_hitachi_m32r_kline.h \
    modules/ecu/flash_ecu_subaru_denso_1n83m_1_5m_can.h \
    modules/ecu/flash_ecu_subaru_denso_1n83m_4m_can.h \
    modules/ecu/flash_ecu_subaru_denso_mc68hc16y5_02.h \
    modules/ecu/flash_ecu_subaru_denso_sh7055_02.h \
    modules/ecu/flash_ecu_subaru_denso_sh7058_can.h \
    modules/ecu/flash_ecu_subaru_denso_sh7058_can_diesel.h \
    modules/ecu/flash_ecu_subaru_denso_sh705x_densocan.h \
    modules/ecu/flash_ecu_subaru_denso_sh705x_kline.h \
    modules/ecu/flash_ecu_subaru_denso_sh72531_can.h \
    modules/ecu/flash_ecu_subaru_denso_sh72543_can_diesel.h \
    modules/ecu/flash_ecu_subaru_hitachi_m32r_can.h \
    modules/ecu/flash_ecu_subaru_hitachi_m32r_kline.h \
    modules/ecu/flash_ecu_subaru_hitachi_sh7058_can.h \
    modules/ecu/flash_ecu_subaru_hitachi_sh72543r_can.h \
    modules/ecu/hitachi_sh7254r_reply.h \
    modules/page_write_retry.h \
    modules/read_page_check.h \
    modules/ecu/flash_ecu_subaru_hitachi_rh850_can.h \
    modules/ecu/flash_ecu_subaru_mitsu_m32r_kline.h \
    modules/ecu/flash_ecu_subaru_unisia_jecs.h \
    modules/ecu/flash_ecu_subaru_unisia_jecs_m32r.h \
    modules/eeprom/eeprom_ecu_subaru_denso_sh705x_can.h \
    modules/eeprom/eeprom_ecu_subaru_denso_sh705x_kline.h \
    modules/jtag/flash_ecu_subaru_hitachi_m32r_jtag.h \
    modules/tcu/flash_tcu_cvt_subaru_hitachi_m32r_can.h \
    modules/tcu/flash_tcu_cvt_subaru_mitsu_mh8104_can.h \
    modules/tcu/flash_tcu_cvt_subaru_mitsu_mh8111_can.h \
    modules/tcu/flash_tcu_subaru_denso_sh705x_can.h \
    modules/tcu/flash_tcu_subaru_denso_sh705x_kline.h \
    modules/tcu/flash_tcu_subaru_denso_sh7054_kline.h \
    modules/tcu/flash_tcu_subaru_hitachi_m32r_can.h \
    modules/tcu/flash_tcu_subaru_hitachi_m32r_kline.h \
    protocol_select.h \
    remote_utility/remote_utility.h \
    serial_port/obdx_dvi_core.h \
    serial_port/qtrohelper.hpp \
    serial_port/serial_port_actions.h \
    serial_port/serial_port_actions_direct.h \
    serial_port/websocketiodevice.h \
    settings.h \
    ecu_logger_subuds.h \
    ecu_logger_core.h \
    ecu_logger_definitions.h \
    ecu_log_templates.h \
    ecu_log_grid.h \
    ecu_log_viewer.h \
    ecu_logger_csv.h \
    ecu_logger_graph.h \
    ecu_logger_history.h \
    ecu_logger_session.h \
    ecu_dtc.h \
    ecu_logger_diagnostics.h \
    ecu_logger_scheme.h \
    ecu_logger_window.h \
    systemlogger.h \
    vehicle_select.h \
    verticallabel.h

FORMS += \
    calibration_map_table.ui \
    data_terminal.ui \
    definition_file_convert.ui \
    dtc_operations.ui \
    ecu_operations.ui \
    hexedit/optionsdialog.ui \
    hexedit/searchdialog.ui \
    logvalues.ui \
    mainwindow.ui \
    modules/biu/biu_operations_subaru.ui \
    modules/biu/biu_ops_subaru_data.ui \
    modules/biu/biu_ops_subaru_dtcs.ui \
    modules/biu/biu_ops_subaru_input1.ui \
    modules/biu/biu_ops_subaru_input2.ui \
    modules/biu/biu_ops_subaru_switches.ui \
    protocol_select.ui \
    settings.ui \
    vehicle_select.ui

# Default rules for deployment.
flatpak {
    target.path = /app/bin
    !isEmpty(target.path): INSTALLS += target
} else {
    qnx: target.path = /tmp/$${TARGET}/bin
    else: unix:!android: target.path = /opt/$${TARGET}/bin
    !isEmpty(target.path): INSTALLS += target
}

RESOURCES += \
    config.qrc \
    fonts.qrc \
    hexedit/qhexedit.qrc \
    icons.qrc \
    images.qrc \
    kernels.qrc

DISTFILES += \
    LICENSE \
    README.md \
    USING.txt \
    appdata/fastecu_128x128.png \
    appdata/fastecu_16x16.png \
    appdata/fastecu_256x256.png \
    appdata/fastecu_32x32.png \
    appdata/fastecu_64x64.png \
    appdata/fi.fastecu.fastecu.desktop \
    appdata/fi.fastecu.fastecu.metainfo.xml \
    config/fastecu.cfg \
    config/logger.cfg \
    config/menu.cfg \
    config/protocols.cfg \
    external/FastECU-mc68hc16-bdm.ino \
    fastecu.rc \
    deployment/build_flatpak.sh \
    deployment/build_linux_appimage.sh \
    deployment/build_windows.sh \
    serial_port/j2534_bridge/host_main.cpp \
    serial_port/j2534_bridge/README.md \
    deployment/flatpak/fi.fastecu.FastECU.yml \
    deployment/flatpak/resources/fi.fastecu.FastECU.desktop \
    deployment/flatpak/resources/fi.fastecu.FastECU.ico \
    deployment/flatpak/resources/fi.fastecu.FastECU.metainfo.xml \
    deployment/flatpak/resources/fi.fastecu.FastECU_128x128.png \
    deployment/flatpak/resources/fi.fastecu.FastECU_16x16.png \
    deployment/flatpak/resources/fi.fastecu.FastECU_256x256.png \
    deployment/flatpak/resources/fi.fastecu.FastECU_32x32.png \
    deployment/flatpak/resources/fi.fastecu.FastECU_64x64.png \
    deployment/linux/Containerfile \
    hexedit/images/find.png \
    hexedit/images/open.png \
    hexedit/images/qhexedit.ico \
    hexedit/images/qhexedit.svg \
    hexedit/images/qhexedit16.png \
    hexedit/images/qhexedit32.png \
    hexedit/images/qhexedit64.png \
    hexedit/images/redo.png \
    hexedit/images/save.png \
    hexedit/images/undo.png \
    hexedit/translations/qhexedit_cs.qm \
    hexedit/translations/qhexedit_de.qm \
    hexedit/translations/qhexedit_es.qm \
    hexedit/translations/qhexedit_fr.qm \
    hexedit/translations/qhexedit_it.qm \
    hexedit/translations/qhexedit_ru.qm \
    kernels/ssmk_can_sh7055.bin \
    kernels/ssmk_can_sh7058.bin \
    kernels/ssmk_can_sh7059d_euro5.bin \
    kernels/ssmk_can_tp_sh7058.bin \
    kernels/ssmk_can_tp_sh7058d_euro4.bin \
    kernels/ssmk_can_tp_sh7059d_euro5.bin \
    kernels/ssmk_kline_sh7055.bin \
    kernels/ssmk_kline_sh7058.bin \
    kernels/ssmk_mc68hc916y5.bin \
    kernels/ssmk_tcu_can_sh7055_35.bin \
    kernels/ssmk_tcu_can_sh7058.bin \
    kernels/ssmk_tcu_kline_sh7055.bin \
    kernels/ssmk_tcu_kline_sh7054.bin

RC_FILE = fastecu.rc

TRANSLATIONS += \
    hexedit/translations/qhexedit_cs.ts \
    hexedit/translations/qhexedit_de.ts \
    hexedit/translations/qhexedit_es.ts \
    hexedit/translations/qhexedit_fr.ts \
    hexedit/translations/qhexedit_it.ts \
    hexedit/translations/qhexedit_ru.ts
