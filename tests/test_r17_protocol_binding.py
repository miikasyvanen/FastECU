#!/usr/bin/env python3
"""Exercise production protocol-selection and transport-list logic with Qt doubles.
No adapter calls, native Qt event loop, or ECU operations are executed.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
main = (root / 'mainwindow.cpp').read_text()
menu = (root / 'menu_actions.cpp').read_text()

def function(source, signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]

program = r'''
#include "rom_checksum_profile.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
using quint64=std::uint64_t;
struct QStringList;
struct QString : std::string {
    using std::string::string;
    QString()=default;
    QString(const std::string &s):std::string(s){}
    std::string toStdString() const { return *this; }
    int toInt(bool *ok=nullptr) const { try {size_t n=0;int x=std::stoi(*this,&n);if(n==size()){if(ok)*ok=true;return x;}}catch(...){}if(ok)*ok=false;return 0; }
    QString arg(const QString &a) const { auto s=*this;auto p=s.find("%1");if(p!=npos)s.replace(p,2,a);return s; }
    QString arg(const QString &a,const QString &b) const { auto s=arg(a);auto p=s.find("%2");if(p!=npos)s.replace(p,2,b);return s; }
    QStringList split(const char *sep) const;
};
struct QStringList : std::vector<QString> {
    using std::vector<QString>::vector;
    int size() const { return int(std::vector<QString>::size()); }
    int length() const { return size(); }
    QString value(int i) const { return i>=0&&i<size()?at(i):QString(); }
    void append(const QStringList &v){insert(end(),v.begin(),v.end());}
};
QStringList QString::split(const char *sep) const {QStringList r;size_t p=0;while(true){auto n=find(sep,p);r.push_back(substr(p,n-p));if(n==npos)return r;p=n+1;}}
struct Combo {QStringList rows;int selected=-1,blocked=0;void clear(){assert(blocked);rows.clear();selected=-1;}void addItem(const QString&s){assert(blocked);rows.push_back(s);if(selected<0)selected=0;}void setCurrentIndex(int i){assert(blocked);selected=i;}QString currentText()const{return rows.value(selected);}};
struct QSignalBlocker{Combo*c;explicit QSignalBlocker(Combo*c):c(c){++c->blocked;}~QSignalBlocker(){--c->blocked;}};
struct Label{QString text;void setText(const QString&s){text=s;}};
struct Config {
    QStringList flash_protocol_id={"0","1","2"},flash_protocol_make={"Subaru","Subaru","Subaru"},flash_protocol_model={"A","B","C"},flash_protocol_version={"a","b","c"},
        flash_protocol_protocol_name={"sub_ecu_hitachi_sh72543r_can","sub_ecu_hitachi_sh72544r_can_2_5mb","legacy"},flash_protocol_description={"2 MB","2.5 MB","Legacy"},
        flash_protocol_log_protocol={"SSM","UDS","SSM"},flash_protocol_mcu={"SH72543R","SH72544R","SH7058"},flash_protocol_checksum={"yes","yes","yes"},
        flash_protocol_flash_transport={"CAN,iso15765","iso15765","K-Line"},flash_protocol_log_transport={"CAN,iso15765","CAN","K-Line"};
    QString flash_protocol_selected_id="0",flash_protocol_selected_make="Subaru",flash_protocol_selected_model="A",flash_protocol_selected_version="a",flash_protocol_selected_protocol_name=flash_protocol_protocol_name.at(0),flash_protocol_selected_description="2 MB",flash_protocol_selected_log_protocol="SSM",flash_protocol_selected_mcu="SH72543R",flash_protocol_selected_checksum="yes",flash_protocol_selected_flash_transport="CAN",flash_protocol_selected_log_transport="iso15765";
};
struct Cal {quint64 documentId;int expected;bool manual;};
struct FileActions{int document_protocol_index(const Cal&c)const{return c.expected;}bool document_manual_protocol_allowed(const Cal&c,int i)const{return c.manual&&i==2;}};
struct MainWindow{
    Config cfg;Config *configValues=&cfg;FileActions fa;FileActions*fileActions=&fa;
    Combo flash,log;Combo*flash_transport_list=&flash,*log_transport_list=&log;QStringList flash_transports,log_transports;
    Label label;Label*status_bar_ecu_label=&label;
    Cal a{11,0,false},b{12,1,false},raw{13,-1,true},bad{14,-1,false};Cal*ecuCalDef[4]={&a,&b,&raw,&bad};int ecuCalDefIndex=4,selection=0;
    bool terminal_active=false,terminal_requested=false,ecu_operation_active=false,interface_operation_active=false,ecu_connection_active=false,logging_state=false,log_send_active=false,logparams_read_active=false,logging_request_active=false,logger_control_active=false;
    quint64 manualProtocolDocumentId=0;int resets=0;bool writeEnabled=false;
    int selected_document()const{return selection;}
    QString tr(const char*s){return s;}
    bool newLoggerOwned=false;bool logger_owns_transport()const{return newLoggerOwned;}
    bool protocol_change_blocked()const;bool document_write_protocol_allowed()const;
    void refresh_protocol_status();void refresh_protocol_controls();void update_protocol_info(int);void apply_protocol_row(int,bool);
    QStringList create_flash_transports_list();QStringList create_log_transports_list();
    void log_transport_changed(){assert(!flash.blocked&&!log.blocked);assert(cfg.flash_protocol_selected_flash_transport==flash.currentText());cfg.flash_protocol_selected_log_transport=log.currentText();++resets;}
    void set_flash_arrow_state(){writeEnabled=document_write_protocol_allowed();}
    void select(int i){selection=i;update_protocol_info(i);}
};
'''
for signature in ('QStringList MainWindow::create_flash_transports_list(', 'QStringList MainWindow::create_log_transports_list(', 'bool MainWindow::protocol_change_blocked(', 'bool MainWindow::document_write_protocol_allowed(', 'void MainWindow::refresh_protocol_status(', 'void MainWindow::refresh_protocol_controls(', 'void MainWindow::update_protocol_info(', 'void MainWindow::apply_protocol_row('):
    program += '\n'+function(main,signature)+'\n'
program += r'''
int main(){MainWindow w;int n=0;auto check=[&](bool b){++n;if(!b){std::cerr<<"Check "<<n<<" failed\n";std::abort();}};
    w.apply_protocol_row(0,false);check(w.writeEnabled);check(w.resets==1);check(w.log.currentText()=="iso15765");check(w.flash.currentText()=="CAN");
    w.select(0);check(w.resets==1);w.select(1);check(w.resets==2);check(w.cfg.flash_protocol_selected_mcu=="SH72544R");check(w.cfg.flash_protocol_selected_protocol_name==w.cfg.flash_protocol_protocol_name[1]);check(w.cfg.flash_protocol_selected_model=="B"&&w.cfg.flash_protocol_selected_version=="b");check(w.cfg.flash_protocol_selected_log_protocol=="UDS"&&w.cfg.flash_protocol_selected_checksum=="yes");check(w.flash.currentText()=="iso15765"&&w.log.currentText()=="CAN");check(w.writeEnabled);
    w.logging_state=true;w.select(0);check(w.resets==2);check(w.cfg.flash_protocol_selected_mcu=="SH72544R");check(!w.writeEnabled);check(w.label.text.find("ROM expects")!=QString::npos);w.apply_protocol_row(2,true);check(w.resets==2&&w.manualProtocolDocumentId==0);w.logging_state=false;w.select(0);check(w.resets==3&&w.writeEnabled);
    w.newLoggerOwned=true;w.select(1);check(w.resets==3&&!w.writeEnabled);w.newLoggerOwned=false;
    w.terminal_active=true;w.select(1);check(w.resets==3&&!w.writeEnabled);w.terminal_active=false;w.select(1);check(w.resets==4&&w.writeEnabled);
    w.select(2);check(w.resets==4&&!w.writeEnabled);check(w.label.text.find("unresolved")!=QString::npos);w.apply_protocol_row(2,true);check(w.resets==5&&w.writeEnabled);check(w.manualProtocolDocumentId==13);check(w.label.text.find("Manual ROM protocol")!=QString::npos);w.select(2);check(w.resets==5&&w.writeEnabled);
    w.select(3);check(w.resets==5&&!w.writeEnabled&&w.manualProtocolDocumentId==0);w.apply_protocol_row(2,true);check(!w.writeEnabled);w.select(2);check(!w.writeEnabled);w.apply_protocol_row(0,true);check(!w.writeEnabled);
    w.select(0);check(w.writeEnabled);w.apply_protocol_row(1,true);check(!w.writeEnabled);w.select(0);check(!w.writeEnabled);w.select(1);check(w.writeEnabled&&w.manualProtocolDocumentId==0);
    w.cfg.flash_protocol_selected_mcu="WRONG";check(!w.document_write_protocol_allowed());w.select(1);check(w.writeEnabled);w.cfg.flash_protocol_selected_id="bad";check(!w.document_write_protocol_allowed());w.select(1);check(w.writeEnabled);w.selection=-1;check(!w.document_write_protocol_allowed());w.apply_protocol_row(2,true);check(w.manualProtocolDocumentId==0&&!w.writeEnabled);
    std::cout<<"PASS "<<n<<" protocol binding assertions (Qt/transport doubles)\n";
}
'''
assert 'update_protocol_info(index);' in function(main,'void MainWindow::select_document(')
assert '&QTreeWidget::currentItemChanged' in main
assert 'checksum_document(output)' in function(main,'bool MainWindow::save_document(')
assert 'update_protocol_info(' not in function(main,'bool MainWindow::save_document(')
assert 'document_write_protocol_allowed()' in function(main,'int MainWindow::start_ecu_operations(')
assert 'document_write_protocol_allowed()' in function(main,'void MainWindow::set_flash_arrow_state(')
assert 'QTimer::singleShot(0, this, [this]' in menu
with tempfile.TemporaryDirectory() as d:
    d=Path(d); (d/'test.cpp').write_text(program)
    exe=d/'test'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root),str(d/'test.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
