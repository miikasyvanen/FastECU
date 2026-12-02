#!/usr/bin/env python3
"""Exercise the production profile/path decisions with filesystem/Qt doubles.
The deployment backup is tested separately by deployment/test_profile_backup.py.
Native Qt path semantics, redirected Documents and GUI persistence need the
separate user_paths_test.pro and Windows/Linux acceptance tests.
"""
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'file_actions.cpp').read_text()
header = (ROOT / 'file_actions.h').read_text()
main = (ROOT / 'mainwindow.cpp').read_text()
settings = (ROOT / 'settings.cpp').read_text()
paths = (ROOT / 'user_paths.h').read_text()

def function(src, prefix):
    start = src.index(prefix)
    return src[start:src.index('\n}', start) + 2]

assert 'version_config_directory' not in source + header
assert 'software_version + "/' not in header
assert 'QDir::currentPath()' not in function(source, 'FileActions::ConfigValuesStructure *FileActions::set_base_dirs(')
assert 'build.txt' not in function(source, 'FileActions::ConfigValuesStructure *FileActions::set_base_dirs(')
reader = function(source, 'FileActions::ConfigValuesStructure *FileActions::read_config_file(')
writer = function(source, 'FileActions::ConfigValuesStructure *FileActions::save_config_file(')
assert 'QDomDocument' in reader and 'config_write_allowed = false' in reader
assert 'reader.attributes().value("name") == QStringLiteral("logfiles_directory")' in reader
assert 'canonical || !canonicalDatalog' in reader
setup = function(source, 'void FileActions::configure_ecuflash_on_first_run(')
assert 'config_initial_setup && configValues->ecuflash_definition_files_directory.isEmpty()' in setup
assert 'installedEcuFlash()' in setup
assert reader.index('reader.hasError()') < reader.index('configure_ecuflash_on_first_run(configValues)') < reader.index('install_logger_config(configValues)') < reader.index('save_config_file(configValues)')
assert 'if (!configValues)\n        exit(1);' in main
logger = function(source, 'FileActions::LogValuesStructure *FileActions::read_logger_conf(')
assert 'QSaveFile output(filename)' in logger and '!output.commit()' in logger
assert 'file.resize(' not in logger and 'QFile::ReadOnly' in logger
assert logger.index('!xmlBOM.setContent(&file)') < logger.index('QSaveFile output(filename)')
assert 'QSaveFile file(configValues->config_file)' in writer and '!file.commit()' in writer
assert '!configValues->config_write_allowed' in writer
assert 'stream.writeAttribute("name", "datalog_files_directory");' in writer
assert 'stream.writeAttribute("name", "logfiles_directory");' not in writer
assert 'connect(this, &QDialog::finished, this, &Settings::save_config_file)' in settings
for field, widget in (('ecuflash_definition_files_directory', 'ecuflash_def_dir_lineedit'),
                      ('romraider_logger_definition_file', 'romraider_logger_file_lineedit'),
                      ('calibration_files_directory', 'ecu_cal_dir_lineedit'),
                      ('datalog_files_directory', 'log_files_dir_lineedit')):
    assert f'configValues->{field} = {widget}->text();' in settings
assert main.index('check_config_dirs(configValues)') < main.index('emit enable_log_write_to_file(true)')
assert main.count('user_paths::kernelFile(') == 2
assert 'configValues->external_resources).startsWith(":/")' in function(main, 'bool MainWindow::flash_protocol_test_write_allowed(')
assert 'QFile::ReadOnly | QFile::Text' in function(source, 'FileActions::ConfigValuesStructure *FileActions::read_protocols_file(')
assert 'config.qrc' in (ROOT / 'FastECU.pro').read_text() and 'kernels.qrc' in (ROOT / 'FastECU.pro').read_text()
for qrc in ('config.qrc', 'kernels.qrc'):
    for elem in ET.parse(ROOT / qrc).iter('file'):
        assert (ROOT / elem.text).is_file(), elem.text
assert 'kernel_files_directory + configValues->flash_protocol_kernel.at' not in main
# Every catalog kernel present in the input source tree must be embedded.
referenced = {e.text for e in ET.parse(ROOT / 'config/protocols.cfg').iter('kernel') if e.text and e.text.endswith('.bin')}
embedded = {Path(e.text).name for e in ET.parse(ROOT / 'kernels.qrc').iter('file')}
missing = referenced - embedded
assert missing == {'ssmk_hc16.bin'} and not (ROOT / 'kernels/ssmk_hc16.bin').exists(), missing
print(f'PASS: {len(referenced)-len(missing)}/{len(referenced)} referenced kernel filenames are embedded; unavailable source: {sorted(missing)}', flush=True)

STUB = r'''
#include <algorithm>
#include <cassert>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <vector>
namespace fs=std::filesystem;
namespace Qt {enum CaseSensitivity {CaseSensitive, CaseInsensitive};}
static std::string lower(std::string s) {for(auto &c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
struct QString : std::string {
    using std::string::string;
    QString()=default; QString(const std::string&s):std::string(s){}
    static QString fromUtf8(const std::string&s){return s;}
    bool isEmpty()const{return empty();}
    QString trimmed()const{auto a=find_first_not_of(" \t\r\n"), b=find_last_not_of(" \t\r\n");return a==npos?QString():QString(substr(a,b-a+1));}
    QString toLower()const{return lower(*this);}
    bool startsWith(const QString &o,Qt::CaseSensitivity cs=Qt::CaseSensitive)const{return cs==Qt::CaseInsensitive?lower(*this).rfind(lower(o),0)==0:rfind(o,0)==0;}
    bool endsWith(const QString &o)const{return size()>=o.size()&&std::string::compare(size()-o.size(),o.size(),o)==0;}
    bool endsWith(char c)const{return !empty()&&back()==c;}
    bool contains(const QString&o)const{return find(o)!=npos;}
    int compare(const QString &o,Qt::CaseSensitivity cs)const{return cs==Qt::CaseInsensitive?lower(*this).compare(lower(o)):std::string::compare(o);}
    QString mid(size_t start)const{return substr(start);}
    QString &append(char c){push_back(c);return *this;}
    QString arg(const QString&o)const{auto s=*this;auto p=s.find("%1");if(p!=npos)s.replace(p,2,o);return s;}
};
#define QStringLiteral(s) QString(s)
struct QStringList:std::vector<QString>{
    using std::vector<QString>::vector;
    void append(const QString&s){push_back(s);}
    QStringList& operator<<(const QString&s){append(s);return *this;}
    void removeDuplicates(){QStringList out;for(const auto&s:*this)if(std::find(out.begin(),out.end(),s)==out.end())out.append(s);*this=out;}
    void removeAll(const QString&s){erase(std::remove(begin(),end(),s),end());}
    bool isEmpty()const{return empty();}
    int length()const{return int(size());}
};
static QString clean(const QString& path){
    if(path.isEmpty())return {};
    auto s=fs::path(std::string(path)).lexically_normal().generic_string();
    while(s.size()>1&&s.back()=='/'&&!(s.size()==3&&s[1]==':')&&s!=":/")s.pop_back();
    return s;
}
static QString key(const QString&p){
#ifdef Q_OS_WIN
    return clean(p).toLower();
#else
    return clean(p);
#endif
}
struct Entry {QString path;int kind;std::string content;int mtime;};
static std::map<QString,Entry> tree;
static int clockTick=0;
static QString parent(const QString&p){auto s=fs::path(std::string(clean(p))).parent_path().generic_string();return s.empty()?QString("/"):QString(s);}
static void addDir(const QString&p){const auto k=key(p);if(tree.count(k))return;const auto pp=parent(p);if(key(pp)!=k&&!pp.isEmpty())addDir(pp);tree[k]={clean(p),1,{},++clockTick};}
static void addFile(const QString&p,const std::string&data=""){addDir(parent(p));tree[key(p)]={clean(p),2,data,++clockTick};}
static void addBrokenLink(const QString&p){addDir(parent(p));tree[key(p)]={clean(p),3,{},++clockTick};}
static bool exists(const QString&p,int kind=0){auto i=tree.find(key(p));return i!=tree.end()&&(kind?i->second.kind==kind:i->second.kind!=3);}
static std::map<QString,QString> env;
static QString docs="/home/test/Documents",home="/home/test",generic="/home/test/.config",appDir="/app/runtime";
inline QString qEnvironmentVariable(const char *n){return env[n];}
struct QCoreApplication{static QString applicationDirPath(){return appDir;}};
struct QStandardPaths{enum StandardLocation{DocumentsLocation,GenericConfigLocation};static QString writableLocation(StandardLocation p){return p==DocumentsLocation?docs:generic;}};
struct QDateTime{int t=0;bool operator>(const QDateTime&x)const{return t>x.t;}};
struct QFileInfo {
    QString p; QFileInfo()=default;explicit QFileInfo(QString path):p(clean(path)){}
    bool exists()const{return ::exists(p);}
    static bool exists(const QString&p){return ::exists(p);}
    bool isFile()const{return ::exists(p,2);}
    bool isSymLink()const{return ::exists(p,3);}
    QString absoluteFilePath()const{return p;}
    QString absolutePath()const{return parent(p);}
    QString fileName()const{return fs::path(std::string(p)).filename().generic_string();}
    QDateTime lastModified()const{auto i=tree.find(key(p));return {i==tree.end()?0:i->second.mtime};}
};
struct QFileInfoList:std::vector<QFileInfo>{using std::vector<QFileInfo>::vector;int length()const{return int(size());}};
struct QDir {
    QString p; QDir(QString path="/"):p(clean(path)){}
    enum {Dirs=1,NoDotAndDotDot=2,Name=4,AllEntries=8,Hidden=16,System=32,Files=64,Time=128};
    static QString fromNativeSeparators(QString s){
#ifdef Q_OS_WIN
        std::replace(s.begin(),s.end(),'\\','/');
#endif
        return s;
    }
    static bool isAbsolutePath(const QString&s){return s.startsWith("/")||s.startsWith(":/")
#ifdef Q_OS_WIN
        ||(s.size()>2&&s[1]==':'&&s[2]=='/')
#endif
        ;}
    static QString cleanPath(const QString&s){return clean(s);}
    static QString homePath(){return home;}
    QString filePath(const QString&s)const{return isAbsolutePath(s)?s:QString(p+(p.endsWith('/')?"":"/")+s);}
    QString absoluteFilePath(const QString&s)const{return filePath(s);}
    bool exists()const{return ::exists(p,1);}
    bool mkpath(const QString&s)const{if(::exists(s,2))return false;addDir(s);return true;}
    QFileInfoList entryInfoList(int filters,int sort)const{
        QFileInfoList out;for(const auto &pair:tree){const auto&e=pair.second;if(key(e.path)!=key(p)&&key(parent(e.path))==key(p)&&((e.kind==1&&(filters&(Dirs|AllEntries)))||(e.kind!=1&&(filters&(Files|AllEntries)))))out.emplace_back(e.path);}
        if(sort==Time)std::sort(out.begin(),out.end(),[](const QFileInfo&a,const QFileInfo&b){return a.lastModified()>b.lastModified();});
        return out;
    }
    QFileInfoList entryInfoList(const QStringList&patterns,int filters,int sort)const{
        auto out=entryInfoList(filters,sort);assert(patterns.size()==1&&patterns.front()=="log_fastecu_*.txt");
        out.erase(std::remove_if(out.begin(),out.end(),[](const QFileInfo&i){return !i.fileName().startsWith("log_fastecu_")||!i.fileName().endsWith(".txt");}),out.end());return out;
    }
    QStringList entryList(int filters)const{QStringList out;for(const auto &i:entryInfoList(filters,Name))out.append(i.fileName());return out;}
    bool remove(const QString&name)const{return tree.erase(key(filePath(name)))!=0;}
};
struct QIODevice{enum{ReadOnly=1,Text=2};};
struct QFile {
    enum{ReadUser=1,WriteUser=2};QString p;size_t pos=0;explicit QFile(QString path):p(clean(path)){}
    bool open(int){return ::exists(p,2);}
    std::string readLine(size_t max){const auto&s=tree.at(key(p)).content;size_t end=s.find('\n',pos);if(end==std::string::npos)end=s.size();else ++end;end=std::min(end,pos+max-1);auto out=s.substr(pos,end-pos);pos=end;return out;}
    bool atEnd()const{return pos>=tree.at(key(p)).content.size();}
    static bool copy(const QString&a,const QString&b){if(!::exists(a,2)||tree.count(key(b)))return false;addFile(b,tree.at(key(a)).content);return true;}
    static bool permissionsAllowed;
    static bool setPermissions(const QString&,int){return permissionsAllowed;}
    static bool remove(const QString&path){return tree.erase(key(path))!=0;}
};
bool QFile::permissionsAllowed=true;
struct QMessageBox{static void critical(void*,const QString&,const QString&){} };
#define emit
#include "user_paths.h"
struct FileActions {
    struct ConfigValuesStructure {
        QString app_base_config_directory=user_paths::defaultRoot(), base_config_directory, software_version="beta8";
        QString calibration_files_directory,calibration_files_base_directory,config_files_directory,config_files_base_directory,definition_files_directory,definition_files_base_directory,kernel_files_directory,kernel_files_base_directory,datalog_files_directory,datalog_files_base_directory,syslog_files_directory,syslog_files_base_directory;
        QString config_file,menu_file,protocols_file,logger_file,config_source_file,config_moved_from;
        QString ecuflash_definition_files_directory,romraider_logger_definition_file;
        QStringList romraider_definition_files,calibration_files;
        QString use_ecuflash_definitions="disabled", use_romraider_definitions="disabled", primary_definition_base="romraider";
        bool config_initial_setup=false,portable_profile=false,external_resources=false;
    };
    QString tr(const char *s){return s;}void LOG_D(const QString&,bool,bool){}void LOG_I(const QString&,bool,bool){}
    ConfigValuesStructure* set_base_dirs(ConfigValuesStructure*);
    ConfigValuesStructure* check_config_dirs(ConfigValuesStructure*);
    bool install_logger_config(ConfigValuesStructure*);
    void configure_ecuflash_on_first_run(ConfigValuesStructure*);
};
'''
TEST = r'''
int main(){
    using namespace user_paths;
    unsigned checks=0;
    auto check=[&](bool ok){++checks;if(!ok){std::cerr<<"Failed check "<<checks<<"\n";std::abort();}};
    check(defaultRoot()=="/home/test/Documents/FastECU/");
    docs="/redirected/My Documents";check(defaultRoot()=="/redirected/My Documents/FastECU/");
    docs="";check(defaultRoot()=="/home/test/Documents/FastECU/");docs="/documents";
    const QString targetRoot=defaultRoot(),target=targetRoot+"config/fastecu.cfg",legacy="/old/profile";
    addFile(":/config/fastecu.cfg","template");addFile(":/config/logger.cfg","default logger");addFile(":/config/menu.cfg","menu");addFile(":/config/protocols.cfg","protocols");addFile(":/kernels/test.bin","current kernel");
    check(configSource(target,targetRoot,"beta8",{}).file==":/config/fastecu.cfg");
    const QString v1=legacy+"/beta6/config/fastecu.cfg",v2=legacy+"/beta7/config/fastecu.cfg",exact=legacy+"/beta8/config/fastecu.cfg",flat=legacy+"/config/fastecu.cfg";
    addFile(v1,"old6");addFile(v2,"old7");check(previousConfig(legacy,"beta8")==v2);
    addFile(exact,"old8");addFile(v1,"newer6");check(previousConfig(legacy,"beta8")==exact);
    addFile(flat,"flat old");check(previousConfig(legacy,"beta8")==flat);
    check(configSource(target,targetRoot,"beta8",{legacy}).file==flat);
    const QString portable="/backup/runtime",oldRuntime="/project/deployment/dist/app/runtime";
    addFile(portable+"/config/fastecu.cfg","portable");addFile(portable+"/config/logger.cfg","saved logger");
    addFile(appDir+"/legacy-profile.txt",std::string(portable)+"\n"+oldRuntime+"\n");
    const auto import=portableProfile(appDir);check(import.file==portable+"/config/fastecu.cfg");check(import.movedFrom==oldRuntime);
    check(configSource(target,targetRoot,"beta8",{legacy},import).file==import.file);
    addFile(targetRoot+"beta8/config/fastecu.cfg","previous Documents profile");
    check(configSource(target,targetRoot,"beta8",{legacy},import).file==targetRoot+"beta8/config/fastecu.cfg");
    tree.erase(key(targetRoot+"beta8/config/fastecu.cfg"));
    addFile(target,"existing settings");check(configSource(target,targetRoot,"beta8",{legacy},import).file==target);
    tree.erase(key(target));addBrokenLink(target);check(configSource(target,targetRoot,"beta8",{legacy},import).file==target);tree.erase(key(target));
    addFile(appDir+"/legacy-profile.txt","relative\n/old\n");check(portableProfile(appDir).file.isEmpty());
    addFile(appDir+"/legacy-profile.txt",std::string(portable)+"\n"+oldRuntime+"\nextra\n");check(portableProfile(appDir).file.isEmpty());
    addFile(appDir+"/build.txt");addFile(appDir+"/config/fastecu.cfg","old local");check(portableProfile(appDir).file==appDir+"/config/fastecu.cfg");tree.erase(key(appDir+"/build.txt"));tree.erase(key(appDir+"/config/fastecu.cfg"));
    addFile(appDir+"/legacy-profile.txt",std::string(portable)+"\n"+oldRuntime+"\n");
    check(sourceRoot(import.file,targetRoot)==portable+"/");check(sourceRoot(":/config/fastecu.cfg",targetRoot)==targetRoot);
    check(importedPath(oldRuntime+"/definitions/map.xml",portable,oldRuntime)==portable+"/definitions/map.xml");
    check(importedPath(oldRuntime,portable,oldRuntime)==portable);
    check(importedPath(oldRuntime+"-other/map.xml",portable,oldRuntime)==oldRuntime+"-other/map.xml");
    check(importedPath("../external/map.xml",portable,oldRuntime)=="/backup/external/map.xml");
    check(importedPath("",portable,oldRuntime).isEmpty());
    check(dataDirectory("",portable,targetRoot,"calibrations")==targetRoot+"calibrations/");
    addDir(portable+"/calibrations");check(dataDirectory("calibrations/",portable,targetRoot,"calibrations")==targetRoot+"calibrations/");
    addFile(portable+"/calibrations/rom.bin","rom");check(dataDirectory(oldRuntime+"/calibrations",portable,targetRoot,"calibrations",oldRuntime)==portable+"/calibrations/");
    check(dataDirectory("/offline/external",portable,targetRoot,"calibrations")=="/offline/external/");
    check(dataDirectory("/gone/deployment/build/app/datalogs",portable,targetRoot,"datalogs")==targetRoot+"datalogs/");
    check(dataDirectory("/custom/datalogs",portable,targetRoot,"datalogs")=="/custom/datalogs/");
    check(kernelFile(targetRoot+"kernels/","test.bin")==":/kernels/test.bin");
    addFile(targetRoot+"kernels/test.bin","stale local copy");check(kernelFile(targetRoot+"kernels/","test.bin")==":/kernels/test.bin");
    check(kernelFile(targetRoot+"kernels/","missing.bin")==targetRoot+"kernels/missing.bin");
    addFile(targetRoot+"kernels/custom.bin","custom");check(kernelFile(targetRoot+"kernels/","custom.bin")==targetRoot+"kernels/custom.bin");
    // Execute the actual set_base_dirs/check_config_dirs/normalizeConfigPaths.
    FileActions fa;FileActions::ConfigValuesStructure cfg;
    check(fa.set_base_dirs(&cfg)==&cfg);check(cfg.base_config_directory==targetRoot);check(cfg.config_file==target);check(cfg.calibration_files_directory==targetRoot+"calibrations/");check(cfg.datalog_files_directory==targetRoot+"datalogs/");
    check(cfg.menu_file==":/config/menu.cfg"&&cfg.protocols_file==":/config/protocols.cfg");
    check(fa.check_config_dirs(&cfg)==&cfg);check(cfg.config_initial_setup);check(cfg.config_source_file==import.file);
    check(!present(cfg.logger_file)); // discovery must not seed an unvalidated profile
    QFile::permissionsAllowed=false;check(!fa.install_logger_config(&cfg));check(!present(cfg.logger_file));
    QFile::permissionsAllowed=true;check(fa.install_logger_config(&cfg));check(tree.at(key(cfg.logger_file)).content=="saved logger");
    check(!present(target));check(::exists(cfg.syslog_files_directory,1));
    cfg.calibration_files_directory=oldRuntime+"/calibrations";cfg.datalog_files_directory="datalogs";
    cfg.ecuflash_definition_files_directory=oldRuntime+"/definitions";
    cfg.romraider_logger_definition_file="definitions/logger.xml";
    cfg.romraider_definition_files={oldRuntime+"/definitions/rr.xml",""};cfg.calibration_files={"calibrations/rom.bin",""};
    normalizeConfigPaths(&cfg,portable+"/",oldRuntime);
    check(cfg.calibration_files_directory==portable+"/calibrations/");check(cfg.datalog_files_directory==targetRoot+"datalogs/");
    check(cfg.ecuflash_definition_files_directory==portable+"/definitions/");check(cfg.romraider_logger_definition_file==portable+"/definitions/logger.xml");
    check(cfg.romraider_definition_files==QStringList{portable+"/definitions/rr.xml"});check(cfg.calibration_files==QStringList{portable+"/calibrations/rom.bin"});
    addFile(target,"new profile");addFile(cfg.logger_file,"new logger");cfg.software_version="future";appDir="/different/build/runtime";
    check(fa.set_base_dirs(&cfg)==&cfg);check(cfg.config_file==target);check(fa.check_config_dirs(&cfg)==&cfg);check(!cfg.config_initial_setup&&cfg.config_source_file==target);check(tree.at(key(cfg.logger_file)).content=="new logger");check(tree.at(key(target)).content=="new profile");
    check(fa.install_logger_config(&cfg));check(tree.at(key(cfg.logger_file)).content=="new logger");
    addFile(targetRoot+"config/protocols.cfg","stale catalog");addFile(targetRoot+"config/menu.cfg","stale menu");
    check(fa.set_base_dirs(&cfg)==&cfg);check(cfg.protocols_file==":/config/protocols.cfg");check(cfg.menu_file==":/config/menu.cfg");
    check(tree.at(key(targetRoot+"config/protocols.cfg")).content=="stale catalog");
    cfg.external_resources=true;
    check(fa.set_base_dirs(&cfg)==&cfg);check(cfg.protocols_file==targetRoot+"config/protocols.cfg");check(cfg.menu_file==targetRoot+"config/menu.cfg");
    check(kernelFile(targetRoot+"kernels/","test.bin",true)==targetRoot+"kernels/test.bin");
    check(kernelFile(targetRoot+"kernels/","../test.bin",true).isEmpty());
    FileActions::ConfigValuesStructure isolated;isolated.portable_profile=true;isolated.app_base_config_directory="/standalone/profile/";
    check(fa.set_base_dirs(&isolated)==&isolated);check(isolated.config_file=="/standalone/profile/config/fastecu.cfg");
    check(fa.check_config_dirs(&isolated)==&isolated);check(isolated.config_source_file==":/config/fastecu.cfg");
    check(isolated.menu_file==":/config/menu.cfg");
    FileActions::ConfigValuesStructure fresh;fresh.config_source_file=":/config/fastecu.cfg";fresh.logger_file=targetRoot+"config/fresh-logger.cfg";
    check(fa.install_logger_config(&fresh));check(tree.at(key(fresh.logger_file)).content=="default logger");
#ifdef Q_OS_WIN
    env["LOCALAPPDATA"]="C:\\Users\\Test\\AppData\\Local";
    check(legacyRoots().front()=="C:/Users/Test/AppData/Local/FastECU/");
    const QString pf86="C:/Program Files (x86)",pf64="C:/Program Files";
    addDir(pf86+"/OpenECU/EcuFlash/rommetadata");addDir(pf64+"/OpenECU/EcuFlash/rommetadata");
    env["ProgramFiles(x86)"]="C:\\Program Files (x86)";env["ProgramFiles"]="C:\\Program Files";env["ProgramW6432"]=pf64;
    check(installedEcuFlash()==pf86+"/OpenECU/EcuFlash/rommetadata/");
    isolated.config_initial_setup=true;fa.configure_ecuflash_on_first_run(&isolated);check(isolated.ecuflash_definition_files_directory.isEmpty());
    fresh.config_initial_setup=true;fa.configure_ecuflash_on_first_run(&fresh);check(fresh.ecuflash_definition_files_directory==pf86+"/OpenECU/EcuFlash/rommetadata/");check(fresh.use_ecuflash_definitions=="enabled");check(fresh.primary_definition_base=="ecuflash");
    fresh.ecuflash_definition_files_directory="/custom/path";fresh.use_ecuflash_definitions="disabled";fa.configure_ecuflash_on_first_run(&fresh);check(fresh.ecuflash_definition_files_directory=="/custom/path");check(fresh.use_ecuflash_definitions=="disabled");
    fresh.ecuflash_definition_files_directory="";fresh.config_initial_setup=false;fa.configure_ecuflash_on_first_run(&fresh);check(fresh.ecuflash_definition_files_directory.isEmpty());
    fresh.config_initial_setup=true;fresh.use_romraider_definitions="enabled";fresh.romraider_definition_files={"/rr.xml"};fresh.primary_definition_base="romraider";fa.configure_ecuflash_on_first_run(&fresh);check(fresh.use_ecuflash_definitions=="enabled");check(fresh.primary_definition_base=="romraider");
    env["ProgramFiles(x86)"]="";env["ProgramW6432"]="";check(installedEcuFlash()==pf64+"/OpenECU/EcuFlash/rommetadata/");
    env["ProgramFiles"]=pf86;env["ProgramW6432"]=pf64;check(installedEcuFlash()==pf86+"/OpenECU/EcuFlash/rommetadata/");
    env["ProgramFiles"]="";env["ProgramW6432"]="";env["SystemDrive"]="C:";check(installedEcuFlash()==pf86+"/OpenECU/EcuFlash/rommetadata/");
    env["SystemDrive"]="Z:";check(installedEcuFlash().isEmpty());
    check(absolutePath("C:\\Program Files\\OpenECU","/base")=="C:/Program Files/OpenECU");
    check(importedPath(oldRuntime.toLower()+"/x",portable,oldRuntime)==portable+"/x");
#else
    check(legacyRoots().front()=="/home/test/.config/FastECU/");check(installedEcuFlash().isEmpty());
    fresh.config_initial_setup=true;fa.configure_ecuflash_on_first_run(&fresh);check(fresh.ecuflash_definition_files_directory.isEmpty());check(fresh.use_ecuflash_definitions=="disabled");
    addDir("/mock/Program Files/OpenECU/EcuFlash/rommetadata");check(findEcuFlash({"relative","/mock/Program Files"})=="/mock/Program Files/OpenECU/EcuFlash/rommetadata/");
#endif
    std::cout<<"PASS "<<checks<<" profile/path assertions (Qt/filesystem doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    t=Path(td)
    for include in ('QCoreApplication','QDateTime','QFile','QDir','QFileInfo','QStandardPaths','QStringList'):
        (t/include).write_text('')
    p=t/'test.cpp'
    p.write_text(STUB+'\n'+function(source,'FileActions::ConfigValuesStructure *FileActions::set_base_dirs(')+'\n'+function(source,'FileActions::ConfigValuesStructure *FileActions::check_config_dirs(')+'\n'+function(source,'bool FileActions::install_logger_config(')+'\n'+function(source,'void FileActions::configure_ecuflash_on_first_run(')+'\n'+function(source,'static void normalizeConfigPaths(')+'\n'+TEST)
    for platform,flag in (('Linux',[]),('Windows',['-DQ_OS_WIN'])):
        exe=t/platform
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',*flag,'-I',str(t),'-I',str(ROOT),str(p),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

print('PASS: config validation, atomic-save, path-edit, resource and logger migration wiring (static)')
