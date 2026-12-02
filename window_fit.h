#ifndef FASTECU_WINDOW_FIT_H
#define FASTECU_WINDOW_FIT_H
#include "window_geometry_core.h"
#include <QApplication>
#include <QEvent>
#include <QLayout>
#include <QMainWindow>
#include <QMargins>
#include <QPointer>
#include <QScreen>
#include <QScrollArea>
#include <QTimer>
#include <QWindow>

// Qt coordinates are logical pixels on each monitor. Leave maximize/fullscreen
// to the platform window manager; constrain normal windows to the work area.
class WindowFit : public QObject
{
public:
    static void attach(QWidget *window)
    {
        auto *guard = new WindowFit(window);
        guard->schedule();
    }
    // Keep controls reachable on a screen smaller than a layout's minimum.
    // The content retains its own minimum size; the outer viewport can shrink.
    static QScrollArea *scrollable(QWidget *content)
    {
        auto *area = new QScrollArea;
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        area->setWidget(content);
        area->setMinimumSize(0,0);
        return area;
    }
    static void wrapCentral(QMainWindow *window)
    {
        if (auto *content = window->takeCentralWidget())
            window->setCentralWidget(scrollable(content));
    }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == widget && (event->type() == QEvent::Show ||
            event->type() == QEvent::WinIdChange || event->type() == QEvent::WindowStateChange))
            schedule();
        return QObject::eventFilter(watched,event);
    }
private:
    explicit WindowFit(QWidget *window):QObject(window),widget(window),originalMax(window->maximumSize()),originalMin(window->minimumSize())
    {
        widget->installEventFilter(this);
        connect(qApp,&QGuiApplication::screenRemoved,this,[this](QScreen *){schedule();});
        connect(qApp,&QGuiApplication::screenAdded,this,[this](QScreen *){schedule();});
    }
    QWidget *widget;
    QSize originalMax,originalMin;
    QPointer<QWindow> handle;
    QPointer<QScreen> screen;
    QMetaObject::Connection screenConnection, geometryConnection;
    bool queued=false;
    void schedule()
    {
        if(queued)return;
        queued=true;
        QTimer::singleShot(0,this,[this]{queued=false;fit();});
    }
    void fit()
    {
        if(!widget->isVisible())return;
        auto *currentHandle=widget->windowHandle();
        if(handle.data()!=currentHandle){
            disconnect(screenConnection);handle=currentHandle;
            if(handle)screenConnection=connect(handle.data(),&QWindow::screenChanged,this,[this](QScreen *){schedule();});
        }
        QScreen *current=handle?handle->screen():nullptr;
        if(!current)current=QGuiApplication::primaryScreen();
        if(!current)return;
        if(screen.data()!=current){
            disconnect(geometryConnection);screen=current;
            geometryConnection=connect(current,&QScreen::availableGeometryChanged,this,[this](const QRect &){schedule();});
        }
        if(widget->isMaximized()||widget->isFullScreen()){
            widget->setMaximumSize(originalMax);widget->setMinimumSize(originalMin);return;
        }
        if(widget->isMinimized())return;
        const QRect area=current->availableGeometry();
        if(area.isEmpty())return;
        const auto margins=handle?handle->frameMargins():QMargins();
        const int dx=qMax(0,margins.left())+qMax(0,margins.right());
        const int dy=qMax(0,margins.top())+qMax(0,margins.bottom());
        const QSize cap(window_geometry::contentLimit(area.width(),dx,originalMax.width()),
                        window_geometry::contentLimit(area.height(),dy,originalMax.height()));
        // Restore the original limit on a larger screen, but never let a
        // previous screen's minimum force the normal window past this one.
        widget->setMinimumSize(originalMin.boundedTo(cap));
        widget->setMaximumSize(cap);
        const QRect frame=widget->frameGeometry();
        const auto wanted=window_geometry::fitFrame({frame.x(),frame.y(),frame.width(),frame.height()},
                                                    {area.x(),area.y(),area.width(),area.height()});
        if(frame.width()!=wanted.w||frame.height()!=wanted.h)
            widget->resize(QSize(qMax(1,wanted.w-dx),qMax(1,wanted.h-dy)).boundedTo(cap));
        const QPoint delta=QPoint(wanted.x,wanted.y)-widget->frameGeometry().topLeft();
        if(!delta.isNull())widget->move(widget->pos()+delta);
    }
};
#endif
