#include "ecu_log_grid.h"
#include "user_paths.h"
#include <QComboBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace ecu_logger;

namespace {
enum View { First,Last,Average,Minimum,Maximum,Count };
struct Cell {
    ChannelStats stats;
    double first=0,last=0;
    void add(double v){
        if(!stats.count)first=v;
        last=v;stats.add(v);
    }
    double get(int view) const {
        switch(view){
        case First:return first;
        case Last:return last;
        case Average:return stats.mean;
        case Minimum:return stats.low;
        case Maximum:return stats.high;
        default:return double(stats.count);
        }
    }
};

using Axis=std::vector<double>;
Axis parseAxis(const QString &text){
    const auto parts=log_templates::points(text);
    if(!log_templates::validAxis(parts))return {};
    Axis result;
    for(const auto &part:parts)result.push_back(part.toDouble());
    return result;
}
std::size_t bin(const Axis &axis,double value,bool nearestPoint){
    const auto it=std::lower_bound(axis.begin(),axis.end(),value);
    const auto index=std::size_t(it-axis.begin());
    // Outside the upper bound keep the sample in the explicit overflow cell.
    if(nearestPoint&&it!=axis.begin()&&it!=axis.end()&&value-*(it-1)<=*it-value)return index-1;
    return index;
}
QStringList labels(const Axis &axis){
    QStringList names;
    for(double value:axis)names.append(QString::number(value,'g',12));
    names.append(">>");
    return names;
}
QString automatic(const History &samples,int column){
    if(column<0)return {};
    ChannelStats stats;
    for(const auto &point:samples)stats.add(point.values[column]);
    if(!stats.count)return {};
    QStringList values;
    for(int i=1;i<=16;++i){
        const auto value=i==16?stats.high:stats.low+(stats.high-stats.low)*i/16;
        const auto text=QString::number(value,'g',12);
        if(values.isEmpty()||values.last()!=text)values.append(text);
    }
    return values.join(" ");
}

}

EcuLogGrid::EcuLogGrid(const History &samples,QSettings *settings,const QString &tablesFile,QWidget *parent)
    :QWidget(parent),samples_(samples),settings_(settings),catalog_(user_paths::logCustomTablesFile(tablesFile))
{
    auto *layout=new QVBoxLayout(this);
    auto *form=new QGridLayout;
    layout->addLayout(form);
    const auto choice=[&](QString label,int col,QString id){
        auto *box=new QComboBox;
        box->setObjectName(id);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(8);
        form->addWidget(new QLabel(label),0,col);
        form->addWidget(box,0,col+1);
        form->setColumnStretch(col+1,col==6?1:2);
        connect(box,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this,box]{
            box->setToolTip(box->currentText());
            if(!changing_)updateGrid();
        });
        return box;
    };
    changing_=true;
    x_=choice(tr("X axis"),0,"gridX");
    y_=choice(tr("Y axis"),2,"gridY");
    data_=choice(tr("Data"),4,"gridData");
    view_=choice(tr("View"),6,"gridView");
    view_->addItems({tr("First"),tr("Last"),tr("Average"),tr("Minimum"),tr("Maximum"),tr("Count")});
    templates_=new QComboBox;
    templates_->setObjectName("gridTemplate");
    templates_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    templates_->setToolTip(QDir::toNativeSeparators(catalog_.path));
    form->addWidget(new QLabel(tr("Template")),1,0);
    form->addWidget(templates_,1,1);
    form->addWidget(new QLabel(tr("Bins")),1,2);
    mapping_=new QComboBox;
    mapping_->setObjectName("gridMapping");
    form->addWidget(mapping_,1,3);
    mapping_->addItems({tr("Nearest point"),tr("Upper bound")});
    save_=new QPushButton(tr("Save as…"));
    save_->setObjectName("saveGridTemplate");
    remove_=new QPushButton(tr("Delete"));
    remove_->setEnabled(false);
    auto *apply=new QPushButton(tr("Reload"));
    apply->setObjectName("reloadGridTemplates");
    apply->setToolTip(tr("Reload XML templates from %1").arg(QDir::toNativeSeparators(catalog_.path)));
    form->addWidget(apply,1,4,1,1);
    form->addWidget(save_,1,5,1,1);
    form->addWidget(remove_,1,6,1,2);
    connect(mapping_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{updateGrid();});
    columns_=new QLineEdit;rows_=new QLineEdit;
    columns_->setObjectName("columnBreaks");rows_->setObjectName("rowBreaks");
    form->addWidget(new QLabel(tr("X points")),2,0);
    form->addWidget(columns_,2,1,1,7);
    form->addWidget(new QLabel(tr("Y points")),3,0);
    form->addWidget(rows_,3,1,1,7);
    for(auto *edit:{columns_,rows_}){
        edit->setToolTip(tr("Increasing axis points separated by spaces. Use a decimal point. >> means above the last bound."));
        connect(edit,&QLineEdit::editingFinished,this,[this]{updateGrid();});
    }
    table_=new QTableWidget;
    table_->setObjectName("logGrid");
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setMinimumSectionSize(table_->fontMetrics().horizontalAdvance("00.00")+6);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->verticalHeader()->setMinimumSectionSize(18);
    table_->verticalHeader()->setDefaultSectionSize(qMax(20,table_->fontMetrics().height()+1));
    layout->addWidget(table_,1);
    catalogError_=new QLabel;
    catalogError_->setTextFormat(Qt::PlainText);
    catalogError_->setObjectName("gridTemplateError");
    catalogError_->setWordWrap(true);
    catalogError_->hide();
    layout->addWidget(catalogError_);
    status_=new QLabel;
    status_->setWordWrap(true);
    layout->addWidget(status_);
    connect(templates_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{loadTemplate();});
    connect(apply,&QPushButton::clicked,this,[this]{reloadTemplates(templates_->currentData().toString());});
    connect(save_,&QPushButton::clicked,this,[this]{saveTemplate();});
    connect(remove_,&QPushButton::clicked,this,[this]{removeTemplate();});
    changing_=false;
    if(tablesFile.isEmpty()&&!user_paths::present(catalog_.path))
        showCatalogError(log_templates::create(catalog_.path,settings_));
    setEnabled(false);
}

void EcuLogGrid::reset(const QStringList &names)
{
    table_->clear();table_->setRowCount(0);table_->setColumnCount(0);
    dirty_=false;status_->clear();
    setEnabled(!names.isEmpty());
    {
        QScopedValueRollback<bool> guard(changing_,true);
        for(auto *box:{x_,y_,data_}){
            box->clear();
            for(int i=0;i<names.size();++i)box->addItem(names[i],i);
            box->model()->sort(0);
        }
    }
    if(names.isEmpty())return;
    reloadTemplates(settings_->value("grid/template").toString());
}

void EcuLogGrid::showCatalogError(const QString &error)
{
    catalogError_->setText(error.isEmpty()?QString():QDir::toNativeSeparators(catalog_.path)+" — "+error);
    catalogError_->setVisible(!error.isEmpty());
    save_->setEnabled(error.isEmpty());
    remove_->setEnabled(error.isEmpty()&&templates_->currentIndex()>0);
}

void EcuLogGrid::reloadTemplates(const QString &preferred)
{
    const auto error=catalog_.read();
    showCatalogError(error);
    const QSignalBlocker block(templates_);
    templates_->clear();
    templates_->addItem(tr("Auto axes"));
    if(error.isEmpty()){
        for(const auto &name:catalog_.names())templates_->addItem(name,name);
    }
    int index=templates_->findData(preferred);
    if(index<0&&x_->findText("Engine Load (Calculated) (g/rev)")>=0&&y_->findText("Engine Speed (RPM)")>=0)
        index=templates_->findData(log_templates::defaultName());
    templates_->setCurrentIndex(qMax(0,index));
    loadTemplate();
}

void EcuLogGrid::autoAxes()
{
    columns_->setText(automatic(samples_,x_->currentData().toInt()));
    rows_->setText(automatic(samples_,y_->currentData().toInt()));
}

void EcuLogGrid::loadTemplate()
{
    if(samples_.empty())return;
    const int index=templates_->currentIndex();
    remove_->setEnabled(save_->isEnabled()&&index>0);
    {
        QScopedValueRollback<bool> guard(changing_,true);
        if(index==0){
            mapping_->setCurrentIndex(1);
            if(x_->currentIndex()<0||y_->currentIndex()<0||data_->currentIndex()<0||x_->currentIndex()==y_->currentIndex()){
                x_->setCurrentIndex(x_->findData(0));
                y_->setCurrentIndex(y_->findData(qMin(1,y_->count()-1)));
                data_->setCurrentIndex(data_->findData(qMin(2,data_->count()-1)));
            }
            autoAxes();
        }else{
            const auto t=catalog_.table(templates_->currentData().toString());
            // Plain subaruEdit files only describe axis points.
            if(!t.x.isEmpty()||!t.y.isEmpty()||!t.data.isEmpty()){
                x_->setCurrentIndex(x_->findText(t.x));
                y_->setCurrentIndex(y_->findText(t.y));
                data_->setCurrentIndex(data_->findText(t.data));
            }else if(t.name==log_templates::defaultName()){
                x_->setCurrentIndex(x_->findText("Engine Load (Calculated) (g/rev)"));
                y_->setCurrentIndex(y_->findText("Engine Speed (RPM)"));
                data_->setCurrentIndex(data_->findText("Commanded Air/Fuel Ratio (OBD) (AFR)"));
            }else if(x_->currentIndex()==y_->currentIndex()){
                x_->setCurrentIndex(x_->findData(0));
                y_->setCurrentIndex(y_->findData(qMin(1,y_->count()-1)));
                data_->setCurrentIndex(data_->findData(qMin(2,data_->count()-1)));
            }
            columns_->setText(t.cols);rows_->setText(t.rows);
            view_->setCurrentIndex(t.view);
            mapping_->setCurrentIndex(t.mapping);
        }
    }
    if(index>0)settings_->setValue("grid/template",templates_->currentData().toString());
    else if(save_->isEnabled())settings_->remove("grid/template");
    updateGrid();
}

void EcuLogGrid::saveTemplate()
{
    if(x_->currentIndex()<0||y_->currentIndex()<0||data_->currentIndex()<0||
       parseAxis(columns_->text()).empty()||parseAxis(rows_->text()).empty()){
        updateGrid();return;
    }
    const auto name=QInputDialog::getText(this,tr("Save grid template"),tr("Name")).trimmed();
    if(name.isEmpty())return;
    if(templates_->findText(name)>=0){
        status_->setText(tr("Name already used. Choose another template name."));return;
    }
    const auto error=catalog_.add({name,rows_->text(),columns_->text(),x_->currentText(),y_->currentText(),
                                   data_->currentText(),view_->currentIndex(),mapping_->currentIndex()});
    if(!error.isEmpty()){showCatalogError(error);return;}
    reloadTemplates(name);
}

void EcuLogGrid::removeTemplate()
{
    const auto name=templates_->currentData().toString();
    if(name.isEmpty()||QMessageBox::question(this,tr("Delete template"),tr("Delete the selected grid template?"))!=QMessageBox::Yes)return;
    const auto error=catalog_.remove(name);
    if(!error.isEmpty()){showCatalogError(error);return;}
    reloadTemplates(QString());
}

void EcuLogGrid::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if(dirty_)updateGrid();
}

void EcuLogGrid::updateGrid()
{
    if(changing_||samples_.empty())return;
    dirty_=!isVisible();
    if(dirty_)return;
    table_->clear();
    if(x_->currentIndex()<0||y_->currentIndex()<0||data_->currentIndex()<0){
        status_->setText(tr("Choose the missing X, Y or data channel for this log."));return;
    }
    const auto xs=parseAxis(columns_->text()),ys=parseAxis(rows_->text());
    if(xs.empty()||ys.empty()){
        status_->setText(tr("Enter 1–64 increasing bounds on each axis. Use spaces and decimal points."));return;
    }
    const auto width=xs.size()+1;
    std::vector<Cell> cells(width*(ys.size()+1));
    const int x=x_->currentData().toInt(),y=y_->currentData().toInt(),z=data_->currentData().toInt();
    const bool nearestPoint=mapping_->currentIndex()==0;
    int used=0;
    for(const auto &point:samples_){
        const auto &v=point.values;
        if(!std::isfinite(v[x])||!std::isfinite(v[y])||!std::isfinite(v[z]))continue;
        const auto col=bin(xs,v[x],nearestPoint);
        const auto row=bin(ys,v[y],nearestPoint);
        cells[row*width+col].add(v[z]);++used;
    }
    ChannelStats range;
    const int mode=view_->currentIndex();
    for(const auto &cell:cells)if(cell.stats.count)range.add(cell.get(mode));
    table_->setUpdatesEnabled(false);
    table_->setColumnCount(int(width));table_->setRowCount(int(ys.size()+1));
    table_->setHorizontalHeaderLabels(labels(xs));table_->setVerticalHeaderLabels(labels(ys));
    for(std::size_t i=0;i<cells.size();++i){
        const auto &cell=cells[i];
        if(!cell.stats.count)continue;
        const double v=cell.get(mode);
        const double level=range.high>range.low?(v-range.low)/(range.high-range.low):0.5;
        auto *item=new QTableWidgetItem(QString::number(v,'g',6));
        item->setTextAlignment(Qt::AlignCenter);
        item->setBackground(QColor::fromHsvF((1-level)/3.,0.70,0.98));
        item->setForeground(Qt::black);
        item->setToolTip(tr("%1 samples | Min %2 | Max %3 | Avg %4")
            .arg(int(cell.stats.count)).arg(cell.stats.low).arg(cell.stats.high).arg(cell.stats.mean));
        table_->setItem(int(i/width),int(i%width),item);
    }
    table_->setUpdatesEnabled(true);
    const auto rule=nearestPoint?tr("Nearest point, ties go lower."):tr("Inclusive upper bounds.");
    status_->setText(tr("%1 / %2 samples · %3 populated cells · %4 >> means above range.")
                     .arg(used).arg(int(samples_.size())).arg(int(range.count)).arg(rule));
}
