#include "file_actions.h"

FileActions::ConfigValuesStructure *FileActions::create_romraider_def_id_list(ConfigValuesStructure *cfg)
{
    cfg->romraider_def_cal_id.clear();cfg->romraider_def_cal_id_addr.clear();cfg->romraider_def_internal_id.clear();cfg->romraider_def_ecu_id.clear();cfg->romraider_def_filename.clear();
    for(const auto &path:cfg->romraider_definition_files)index_definition_file(cfg,path,true);
    emit LOG_D(tr("%1 RomRaider definitions indexed").arg(cfg->romraider_def_cal_id.size()),true,true);return cfg;
}

FileActions::EcuCalDefStructure *FileActions::read_romraider_ecu_def(EcuCalDefStructure *ecuCalDef, QString cal_id)
{
    return read_resolved_ecu_def(ecuCalDef,cal_id,true);
}

