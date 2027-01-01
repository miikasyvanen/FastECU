#ifndef FILE_ACTIONS_H
#define FILE_ACTIONS_H

#include <QApplication>
#include <QWidget>
#include <QScreen>
#include <QWidget>
#include <QFileDialog>
#include <QDomDocument>
#include <QXmlStreamReader>
#include <QMessageBox>
#include <QDebug>
#include <QSignalMapper>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>
#include <QElapsedTimer>
#include <QDateTime>
#include <QDirIterator>
#include <QPushButton>
#include <QVBoxLayout>
#include <QLabel>
#include <QRadioButton>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QTextEdit>

#include <string.h>
#include <iostream>
#include <math.h>

#include "modules/checksum/checksum_ecu_subaru_denso_sh705x_diesel.h"
#include "modules/checksum/checksum_ecu_subaru_denso_sh7xxx.h"
#include "modules/checksum/checksum_ecu_subaru_hitachi_m32r_kline.h"
#include "modules/checksum/checksum_ecu_subaru_hitachi_m32r_can.h"
#include "modules/checksum/checksum_ecu_subaru_hitachi_sh7058.h"
#include "modules/checksum/checksum_ecu_subaru_hitachi_sh72543r.h"
#include "modules/checksum/checksum_ecu_subaru_hitachi_rh850.h"

#include "modules/checksum/checksum_tcu_subaru_denso_sh7054.h"
#include "modules/checksum/checksum_tcu_subaru_denso_sh7055.h"
#include "modules/checksum/checksum_tcu_subaru_hitachi_m32r_can.h"
#include "modules/checksum/checksum_tcu_subaru_hitachi_m32r_kline.h"
#include "modules/checksum/checksum_tcu_mitsu_mh8104_can.h"

#include <kernelmemorymodels.h>
#include "rom_document_history.h"
#include "definition_normalized.h"
#include "user_paths.h"

#ifdef WIN32
    #include <windows.h>
#else
    #include <unistd.h>
#endif // win32

using namespace std;

class FileActions : public QWidget
{
    Q_OBJECT

public:
    FileActions(QWidget *parent = nullptr);

    uint8_t float_precision = 15;
    int def_map_index = 0;
    //QString ecu_protocol;

    struct ConfigValuesStructure {
        QString software_name = "FastECU";
        QString software_title = "FastECU";
        QString software_version = "0.1.0-beta.9";

        QString serial_port = "ttyUSB0";
        QString baudrate = "4800";
        QString window_size = "default";
        QString window_width = "default";
        QString window_height = "default";
        QString toolbar_iconsize = "32";
        QString theme = "system";
        QString table_palette = "default";

        QString app_base_config_directory = user_paths::defaultRoot();
        QString base_config_directory = app_base_config_directory;
        QString calibration_files_base_directory = base_config_directory + "calibrations/";
        QString config_files_base_directory = base_config_directory + "config/";
        QString definition_files_base_directory = base_config_directory + "definitions/";
        QString kernel_files_base_directory = base_config_directory + "kernels/";
        QString datalog_files_base_directory = base_config_directory + "datalogs/";
        QString syslog_files_base_directory = base_config_directory + "syslogs/";

        QString calibration_files_directory;
        QString config_files_directory;
        QString definition_files_directory;
        QString kernel_files_directory;
        QString datalog_files_directory;
        QString syslog_files_directory;

        QString config_source_file;
        QString config_moved_from;
        bool portable_profile = false;
        bool external_resources = false;
        bool config_initial_setup = false;
        bool config_write_allowed = true;
        QString config_file = "fastecu.cfg";
        QString menu_file = "menu.cfg";
        QString logger_file = "logger.cfg";
        QString protocols_file = "protocols.cfg";

        QStringList calibration_files;
        QStringList romraider_definition_files;
        QString ecuflash_definition_files_directory;
        QString romraider_logger_definition_file; // First XML, also used by the legacy logger.
        QStringList additional_logger_definition_files;
        QStringList subuds_logger_definition_files;
        int subuds_poll_interval_ms = 10;
        QString log_custom_tables_file;
        QString kernel_files;

        QString use_romraider_definitions = "disabled";
        QString use_ecuflash_definitions = "disabled";
        QString primary_definition_base = "ecuflash";

        QStringList ecuflash_def_cal_id;
        QStringList ecuflash_def_cal_id_addr;
        QStringList ecuflash_def_internal_id;
        QStringList ecuflash_def_ecu_id;
        QStringList ecuflash_def_filename;
        QStringList romraider_def_cal_id;
        QStringList romraider_def_cal_id_addr;
        QStringList romraider_def_internal_id;
        QStringList romraider_def_ecu_id;
        QStringList romraider_def_filename;

        QStringList flash_protocol_id;
        QStringList flash_protocol_alias;
        // Preserve the legacy alias lookup independently of checksum inspection.
        QStringList flash_protocol_original_alias;
        QStringList flash_protocol_make;
        QStringList flash_protocol_model;
        QStringList flash_protocol_version;
        QStringList flash_protocol_type;
        QStringList flash_protocol_kw;
        QStringList flash_protocol_hp;
        QStringList flash_protocol_fuel;
        QStringList flash_protocol_year;
        QStringList flash_protocol_ecu;
        QStringList flash_protocol_mcu;
        QStringList flash_protocol_mode;
        QStringList flash_protocol_checksum;
        QStringList flash_protocol_read;
        QStringList flash_protocol_test_write;
        QStringList flash_protocol_write;
        QStringList flash_protocol_flash_transport;
        QStringList flash_protocol_log_transport;
        QStringList flash_protocol_log_protocol;
        QStringList flash_protocol_ecu_id_ascii;
        QStringList flash_protocol_ecu_id_addr;
        QStringList flash_protocol_ecu_id_length;
        QStringList flash_protocol_cal_id_ascii;
        QStringList flash_protocol_cal_id_addr;
        QStringList flash_protocol_cal_id_length;
        QStringList flash_protocol_kernel;
        QStringList flash_protocol_kernel_addr;
        QStringList flash_protocol_description;
        QStringList flash_protocol_protocol_name;

        QString flash_protocol_selected_id;
        QString flash_protocol_selected_make;
        QString flash_protocol_selected_model;
        QString flash_protocol_selected_version;
        QString flash_protocol_selected_mcu;
        QString flash_protocol_selected_checksum;
        QString flash_protocol_selected_flash_transport;
        QString flash_protocol_selected_log_transport;
        QString flash_protocol_selected_log_protocol;
        QString flash_protocol_selected_protocol_name;
        QString flash_protocol_selected_description;

    } ConfigValuesStruct;

    struct protocolsStructure {
        QStringList protocols;
        QStringList baudrate;
        QStringList databits;
        QStringList stopbits;
        QStringList parity;
        QStringList connect_timeout;
        QStringList send_timeout;
    } protocolsStruct;

    struct LogValuesStructure {
        QString ecu_id;
        QStringList log_value_protocol;
        QStringList log_value_id;
        QStringList log_value_name;
        QStringList log_value_description;
        QStringList log_value_ecu_byte_index;
        QStringList log_value_ecu_bit;
        QStringList log_value_target;
        QStringList log_value_address;
        QStringList log_value_units;
        QStringList log_value_from_byte;
        QStringList log_value_format;
        QStringList log_value_gauge_min;
        QStringList log_value_gauge_max;
        QStringList log_value_gauge_step;

        QStringList log_value_ecu_id;
        QStringList log_value_length;
        QStringList log_value_type;
        QStringList log_value;

        QStringList log_value_enabled;

        QStringList log_values_names_sorted;
        QStringList log_values_by_protocol;

        QStringList dashboard_log_value_id;
        QStringList lower_panel_log_value_id;
        QString logging_values_protocol;

        // Switch values
        QStringList log_switch_protocol;
        QStringList log_switch_id;
        QStringList log_switch_name;
        QStringList log_switch_description;
        QStringList log_switch_address;
        QStringList log_switch_ecu_byte_index;
        QStringList log_switch_ecu_bit;
        QStringList log_switch_target;
        QStringList log_switch_enabled;
        QStringList log_switch_state;

        QStringList log_switches_names_sorted;

        QStringList lower_panel_switch_id;
    } LogValuesStruct;

    struct dt_codes_structure {
        QStringList dt_code_id;
        QStringList dt_code_name;
        QStringList dt_code_description;
        QStringList dt_code_temp_address;
        QStringList dt_code_mem_address;
        QStringList dt_code_ecu_bit;
    } dt_codes_struct;

    struct EcuCalDefStructure {
        QString FileName;
        QString DefinitionFileName;
        QString FullFileName;
        QString FileSize;
        QStringList IdList;
        QStringList TypeList;
        QStringList NameList;
        QStringList AddressList;
        QStringList CategoryList;
        QStringList CategoryExpandedList;
        QStringList XSizeList;
        QStringList YSizeList;
        QStringList StartPosList;
        QStringList IntervalList;
        QStringList MinValueList;
        QStringList MaxValueList;
        QStringList UnitsList;
        QStringList FormatList;
        QStringList FineIncList;
        QStringList CoarseIncList;
        QStringList VisibleList;
        QStringList SelectionsNameList;
        QStringList SelectionsValueList;
        QStringList DescriptionList;
        QStringList StateList;
        QStringList MapScalingNameList;
        QStringList MapData;
        QStringList MapCellColorMin;
        QStringList MapCellColorMax;

        QStringList XScaleTypeList;
        QStringList XScaleNameList;
        QStringList XScaleAddressList;
        QStringList XScaleStartPosList;
        QStringList XScaleIntervalList;
        QStringList XScaleMinValueList;
        QStringList XScaleMaxValueList;
        QStringList XScaleUnitsList;
        QStringList XScaleFormatList;
        QStringList XScaleFineIncList;
        QStringList XScaleCoarseIncList;
        QStringList XScaleStorageTypeList;
        QStringList XScaleEndianList;
        QStringList XScaleLogParamList;
        QStringList XScaleFromByteList;
        QStringList XScaleToByteList;
        QStringList XScaleStaticDataList;
        QStringList XScaleScalingNameList;
        QStringList XScaleData;

        QStringList YScaleTypeList;
        QStringList YScaleNameList;
        QStringList YScaleAddressList;
        QStringList YScaleStartPosList;
        QStringList YScaleIntervalList;
        QStringList YScaleMinValueList;
        QStringList YScaleMaxValueList;
        QStringList YScaleUnitsList;
        QStringList YScaleFormatList;
        QStringList YScaleFineIncList;
        QStringList YScaleCoarseIncList;
        QStringList YScaleStorageTypeList;
        QStringList YScaleEndianList;
        QStringList YScaleLogParamList;
        QStringList YScaleFromByteList;
        QStringList YScaleToByteList;
        QStringList YScaleScalingNameList;
        QStringList YScaleData;

        QStringList ScalingNameList;
        QStringList ScalingUnitsList;
        QStringList ScalingFromByteList;
        QStringList ScalingToByteList;
        QStringList ScalingFormatList;
        QStringList ScalingMinValueList;
        QStringList ScalingMaxValueList;
        QStringList ScalingCoarseIncList;
        QStringList ScalingFineIncList;
        QStringList ScalingStorageTypeList;
        QStringList ScalingEndianList;
        QStringList ScalingSelectionsNameList;
        QStringList ScalingSelectionsValueList;

        QStringList RomInfo;
        QString RomInfoExpanded;
        QString RomBase;
        QString RomId;
        QString Kernel;
        QString KernelStartAddr;
        QString FlashMethod;
        QString McuType;

        // The raw XML method/module and checksum status of the current ROM bytes.
        QString checksumDocumentMethod; // raw linked method, independent of transport selection
        QString definitionFlashMethod;
        QString definitionChecksumModule;
        QString checksumProfileProtocol;
        QString checksumProfileAlgorithm;
        QString checksumProfileStatus;
        // Inspector maps come from the same inherited definition as the main editor.
        // Rich layouts are not inserted into the legacy parallel QStringLists.
        std::vector<definition_resolver::Table> inspectorTables;
        qint64 definitionIdentityAddress = -1;
        QByteArray definitionIdentityBytes;
        QString inspectorXmlMethod, inspectorXmlModule;
        int inspectorRejected = 0;
        QStringList inspectorDiagnostics;
        quint64 definitionRevision = 0;
        bool inspectorIdentityValid(const QByteArray &bytes) const {
            return definitionIdentityAddress >= 0 && !definitionIdentityBytes.isEmpty() &&
                bytes.mid(definitionIdentityAddress, definitionIdentityBytes.size()) == definitionIdentityBytes;
        }

        QStringList StorageTypeList;
        QStringList EndianList;
        QStringList LogParamList;
        QStringList FromByteList;
        QStringList ToByteList;
        QStringList MapDefined;

        QByteArray FullRomData;
        quint64 documentId = 0;
        RomDocumentHistory documentHistory;
        bool OemEcuFile;
        bool SyncedWithEcu;
        bool use_romraider_definition;
        bool use_ecuflash_definition;

        QStringList RomInfoStrings = {
            "XML ID",
            "Internal ID Address",
            "Internal ID String",
            "ECU ID",
            "Make",
            "Market",
            "Model",
            "Submodel",
            "Transmission",
            "Year",
            "Flash Method",
            "Memory Model",
            "Checksum Module",
            "Rom Base",
            "File Size",
            "Def File",
        };

        QStringList RomInfoNames = {
            "xmlid",
            "internalidaddress",
            "internalidstring",
            "ecuid",
            "make",
            "market",
            "model",
            "submodel",
            "transmission",
            "year",
            "flashmethod",
            "memmodel",
            "checksummodule",
            "rombase",
            "filesize",
            "deffile",
        };

        QStringList DefHeaderStrings = {
            "XML ID",
            "Internal ID Address",
            "Internal ID String",
            "ECU ID",
            "Make",
            "Market",
            "Model",
            "Submodel",
            "Transmission",
            "Year",
            "Flash Method",
            "Memory Model",
            "Checksum Module",
            "Include",
            "Notes",
        };

        QStringList DefHeaderNames = {
            "xmlid",
            "internalidaddress",
            "internalidstring",
            "ecuid",
            "make",
            "market",
            "model",
            "submodel",
            "transmission",
            "year",
            "flashmethod",
            "memmodel",
            "checksummodule",
            "include",
            "notes",
        };

    } EcuCalDefStruct;

    //EcuCalDefStructure *ecuCalDefTemp;

    enum RomInfoEnum {
        XmlId,
        InternalIdAddress,
        InternalIdString,
        EcuId,
        Make,
        Market,
        Model,
        SubModel,
        Transmission,
        Year,
        FlashMethod,
        MemModel,
        ChecksumModule,
        RomBase,
        FileSize,
        DefFile,
    };

    /***********************************
     * Negative response codes (NRC)
     * ********************************/
    static const QHash<int, QString> neg_rsp_codes; //Inited at error_codes.h
    static const QHash<int, QString> dtc_Pxxxx_codes; //Inited at error_codes.h
    static const QHash<int, QString> dtc_Bxxxx_codes; //Inited at error_codes.h
    static const QHash<int, QString> dtc_Cxxxx_codes; //Inited at error_codes.h
    static const QHash<int, QString> dtc_Uxxxx_codes; //Inited at error_codes.h
    static const QHash<int, QString> kernel_rsp_codes; //Inited at error_codes.h: refusal codes of FastECU's own SH705x kernels (7F cmd code), not UDS

    /****************************************************
     * Check if FastECU dir exists in users home folder
     * If not, create one with appropriate files
     ***************************************************/
    ConfigValuesStructure *set_base_dirs(ConfigValuesStructure *configValues);
    ConfigValuesStructure *check_config_dirs(ConfigValuesStructure *configValues);
    bool install_logger_config(ConfigValuesStructure *configValues);
    void configure_ecuflash_on_first_run(ConfigValuesStructure *configValues);
    bool copy_directory_files(const QString &source_dir, const QString &target_dir, bool cover_file_if_exist);

    /****************************
     * Read FastECU config file
     ***************************/
    ConfigValuesStructure *read_config_file(ConfigValuesStructure *configValues);

    /****************************
     * Save FastECU config file
     ***************************/
    ConfigValuesStructure *save_config_file(FileActions::ConfigValuesStructure *configValues);

    /*************************************
     * Read FastECU flash protocols file
     ************************************/
    ConfigValuesStructure *read_protocols_file(FileActions::ConfigValuesStructure *configValues);

    /************************
     * Read logger def file
     ***********************/
    LogValuesStructure *read_logger_definition_file();

    /*************************
     * Read logger conf file
     ************************/
    LogValuesStructure *read_logger_conf(FileActions::LogValuesStructure *logValues, QString ecu_id, bool modify);

    /************************
     * Save logger conf file
     ************************/
    void *save_logger_conf(FileActions::LogValuesStructure *logValues, QString ecu_id);

    /*****************************************************
     * Search and read RomRaider ECU definition from file
     *****************************************************/
    ConfigValuesStructure *create_romraider_def_id_list(ConfigValuesStructure *configValues);
    EcuCalDefStructure *read_romraider_ecu_def(FileActions::EcuCalDefStructure *ecuCalDef, QString ecuId);

    /*****************************************************
     * Search and read RomRaider ECU definition from file
     *****************************************************/
    QString convert_value_format(QString value_format);
    ConfigValuesStructure *create_ecuflash_def_id_list(ConfigValuesStructure *configValues);
    EcuCalDefStructure *read_ecuflash_ecu_def(FileActions::EcuCalDefStructure *ecuCalDef, QString cal_id);
    EcuCalDefStructure *add_ecuflash_def_list_item(EcuCalDefStructure *ecuCalDef);

    void index_definition_file(ConfigValuesStructure *cfg,const QString &path,bool rr);
    EcuCalDefStructure *read_resolved_ecu_def(EcuCalDefStructure *cal,const QString &id,bool rr);
    EcuCalDefStructure *identify_definition(EcuCalDefStructure *cal,bool rr);
    bool load_calibration_definition(EcuCalDefStructure *cal);

    EcuCalDefStructure *parse_ecuid_ecuflash_def_files(FileActions::EcuCalDefStructure *ecuCalDef, bool is_ascii);
    EcuCalDefStructure *parse_ecuid_romraider_def_files(FileActions::EcuCalDefStructure *ecuCalDef, bool is_ascii);

    EcuCalDefStructure *create_new_definition_for_rom(FileActions::EcuCalDefStructure *ecuCalDef);
    EcuCalDefStructure *use_existing_definition_for_rom(FileActions::EcuCalDefStructure *ecuCalDef);

    /***********************************************
     * Open ECU ROM file, including possible
     * checksum calculations and value conversions
     **********************************************/
    EcuCalDefStructure *open_subaru_rom_file(FileActions::EcuCalDefStructure *ecuCalDef, QString fileName);

    /***********************************************
     * Save ECU ROM file, including possible
     * checksum calculations and value conversions
     **********************************************/
    EcuCalDefStructure *save_subaru_rom_file(FileActions::EcuCalDefStructure *ecuCalDef, QString fileName);
    void refresh_calibration_values(EcuCalDefStructure *ecuCalDef, qint64 first = 0, qint64 end = -1);

    /***************************
     * Read software menu file
     * for menu creation
     **************************/
    QSignalMapper *read_menu_file(QMenuBar *menubar, QToolBar *toolBar);

    /***************************
     * Calculate Subaru 32-bit
     * checksums
     **************************/
    EcuCalDefStructure *checksum_correction(FileActions::EcuCalDefStructure *ecuCalDef, bool abortOnCancel = false);
    // Local Save/Save As: resolve from this document, never the active transport.
    bool checksum_document(EcuCalDefStructure &output);
    void refresh_document_checksum(EcuCalDefStructure &cal);
    int document_protocol_index(const EcuCalDefStructure &cal) const;
    bool document_manual_protocol_allowed(const EcuCalDefStructure &cal, int row) const;

private:
    EcuCalDefStructure *checksum_correction_for_protocol(EcuCalDefStructure *ecuCalDef,
        const QString &flashMethod, const QString &make, const QString &policy,
        const QString &mcu, bool abortOnCancel);
public:

    /*************************************
     * Parse expression strings for used
     * in ROM map data conversion
     ************************************/
    QStringList parse_stringlist_from_expression_string(QString expression, QString x);

    /**************************************************
     * Calculate ROM map data with parsed expressions
     *************************************************/
    double calculate_value_from_expression(QStringList expression);

    /**************************************************
     * Parse negative response code message
     *************************************************/
    static QString parse_nrc_message(QByteArray nrc);
    /**************************************************
     * Parse a refusal (7F cmd code) of FastECU's SH705x kernels: their codes are not UDS NRCs
     *************************************************/
    static QString parse_kernel_nrc_message(QByteArray nrc);
    /**************************************************
     * Name the refusal in a whole received frame that answered a kernel request. frame_start: where BE EF would start (0 K-line,
     * 4 after the CAN id). A BE EF frame is the kernel's: its code is named from kernel_rsp_codes; anything else (no kernel running
     * yet, the ECU's own bootloader answered) is named as a UDS NRC from the payload at index 4.
     *************************************************/
    static QString parse_kernel_reply(QByteArray received, int frame_start);
    /**************************************************
     * Parse diagnostic trouble code message
     *************************************************/
    static QString parse_dtc_message(uint16_t dtc);


signals:
    void LOG_E(QString message, bool timestamp, bool linefeed);
    void LOG_W(QString message, bool timestamp, bool linefeed);
    void LOG_I(QString message, bool timestamp, bool linefeed);
    void LOG_D(QString message, bool timestamp, bool linefeed);


};

namespace rom_inspector {
struct Definitions;
Definitions fromCalibration(const FileActions::EcuCalDefStructure &cal);
}
#endif // FILE_ACTIONS_H
