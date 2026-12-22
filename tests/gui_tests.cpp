#include "orbitwatch/window.hpp"
#ifdef ORBITWATCH_HAS_3D
#include <QQuickItem>
#include <QQuickWidget>
#endif
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QTextBrowser>
#include <QScrollBar>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QGraphicsView>
#include <QPixmap>
#include <algorithm>
#include <vector>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QTimer>
#include <QTabWidget>
#include <iostream>
#include <stdexcept>

template<class T> T* widget(QWidget& window, const char* name) {
    auto* result=window.findChild<T*>(name);
    if(!result) throw std::runtime_error(std::string("Missing widget: ")+name);
    return result;
}
void require(bool condition,const char* description) {
    if(!condition) throw std::runtime_error(description);
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    orbitwatch::Window window;
    window.resize(window.minimumSize());
    window.show();
    auto* tabs=widget<QTabWidget>(window,"viewTabs");
    tabs->setCurrentIndex(tabs->count()-1);
    QElapsedTimer elapsed;
    elapsed.start();
    int stage=0;
    QTimer poll;
    QObject::connect(&poll,&QTimer::timeout,&app,[&] {
        try {
            if(elapsed.elapsed()>20000) throw std::runtime_error("GUI analysis timeout");
            auto* analyze=widget<QPushButton>(window,"analyzeButton");
            auto* table=widget<QTableWidget>(window,"eventsTable");
            auto* exportButton=widget<QPushButton>(window,"exportButton");
            auto* slider=widget<QSlider>(window,"timeSlider");
            if(stage==0) {
                widget<QPushButton>(window,"demoButton")->click();
                require(slider->maximum()==999,"500-object demo should have 1000 samples");
                require(widget<QListWidget>(window,"objectsList")->count()==500,"Objects panel does not reflect loaded data");
                auto* search=widget<QLineEdit>(window,"objectSearch"); search->setText("OBJ-500");
                int visible=0; auto* objects=widget<QListWidget>(window,"objectsList");
                for(int i=0;i<objects->count();++i) if(!objects->item(i)->isHidden()) ++visible;
                require(visible==1,"Object search did not filter loaded data"); search->clear();
                widget<QDoubleSpinBox>(window,"thresholdInput")->setValue(200000);
                analyze->click();
                require(!analyze->isEnabled(),"Analyze must be disabled during work");
                stage=1;
                return;
            }
            if(!analyze->isEnabled()) return;
            if(stage==2) {
                require(table->rowCount()==0 && !exportButton->isEnabled(),"Cancelled analysis published results");
                std::cout<<"GUI flow and cancellation passed\n";
                app.exit(0);
                return;
            }
            require(table->rowCount()>0 && exportButton->isEnabled(),"Analysis did not publish events");
            int row=-1;
            for(int i=0;i<table->rowCount();++i)
                if(table->item(i,0)->text()=="OBJ-1" && table->item(i,1)->text()=="OBJ-2") { row=i; break; }
            require(row>=0,"Known encounter missing from GUI");
            require(table->item(row,5)->text().toDouble()==100,"Known minimum should be 100 m");
            require(table->rowCount()>1, "Keyboard navigation requires two events");
            auto* details = widget<QTextBrowser>(window,"selectedEventDetails");
#ifdef ORBITWATCH_HAS_3D
            tabs->setCurrentIndex(0);
#endif
            auto* filter = widget<QLineEdit>(window, "eventSearch");
            filter->setText("missing-id");
            require(table->currentRow() == -1 && exportButton->isEnabled() &&
                    !widget<QPushButton>(window, "focusEventButton")->isEnabled(),
                    "Empty filter results should clear selection and retain full export");
            filter->setText(" obj-2 ");
            require(!table->isRowHidden(row) && table->currentRow() >= 0, "Second object match missing");
            for (int i = 0; i < table->rowCount(); ++i) {
                const bool match = table->item(i,0)->text().contains("OBJ-2") ||
                                   table->item(i,1)->text().contains("OBJ-2");
                require(table->isRowHidden(i) != match, "Incorrect event visibility");
            }
            filter->clear();
            const int neighbor = row == 0 ? 1 : row - 1;
            table->setCurrentCell(neighbor, 0);
            slider->setValue(0);
            const auto key = row == 0 ? Qt::Key_Up : Qt::Key_Down;
            QKeyEvent move(QEvent::KeyPress, key, Qt::NoModifier);
            QApplication::sendEvent(table, &move);
            require(table->currentRow()==row, "Keyboard did not select the known event");
            require(slider->value()==500, "Keyboard selection did not navigate to the event minimum");
#ifdef ORBITWATCH_HAS_3D
            auto* root = widget<QQuickWidget>(window, "earthQuickView")->rootObject();
            require(root && root->property("firstTrackIndex").toInt()==0 &&
                    root->property("secondTrackIndex").toInt()==1,
                    "Keyboard selection did not update the pair on the globe");
#endif
            const auto detail = details->toPlainText();
            require(detail.contains("Position B"), "Selected event details omit the second position");
            auto* scroll = details->verticalScrollBar();
            scroll->setValue(scroll->maximum());
            require(scroll->isVisible() && scroll->value()>0, "Event details must scroll at the minimum window size");
            slider->setValue(slider->value()+1);
            require(scroll->value()==scroll->maximum(), "Time navigation reset the details scroll position");
            require(detail.contains("OBJ-1") && detail.contains("OBJ-2") && detail.contains("100.000 m"),"Event details do not match actual result");
            require(widget<QPushButton>(window,"exportCsvButton")->isEnabled(),"CSV export not enabled");
            widget<QPushButton>(window,"focusEventButton")->click();
            require(tabs->currentIndex()==tabs->count()-1,"Focus event must open 2D view");
            const auto screenshot=qEnvironmentVariable("ORBITWATCH_SCREENSHOT");
            if(!screenshot.isEmpty()) require(window.grab().save(screenshot),"Could not save screenshot");
            std::vector<double> frame_ms;
            auto* view=window.findChild<QGraphicsView*>();
            require(view!=nullptr,"Missing graphics view");
            for(int sample=501;sample<601;++sample) {
                QElapsedTimer frame; frame.start();
                slider->setValue(sample); view->viewport()->repaint();
                frame_ms.push_back(frame.nsecsElapsed()/1e6);
            }
            std::sort(frame_ms.begin(),frame_ms.end());
            std::cout<<"500 objects, selected paths: update+repaint median "<<frame_ms[50]<<" ms, p95 "<<frame_ms[95]<<" ms (not presentation FPS)\n";
            widget<QComboBox>(window,"projectionSelector")->setCurrentIndex(2);
            slider->setValue(501);
            widget<QDoubleSpinBox>(window,"thresholdInput")->setValue(20000);
            require(table->rowCount()==0 && !exportButton->isEnabled(),"Threshold change must invalidate results");
            require(!widget<QPushButton>(window,"exportCsvButton")->isEnabled() && !widget<QPushButton>(window,"focusEventButton")->isEnabled(),"Stale event actions remain enabled");
            analyze->click();
            widget<QPushButton>(window,"cancelButton")->click();
            stage=2;
        } catch(const std::exception& error) {
            std::cerr<<error.what()<<'\n';
            app.exit(1);
        }
    });
    poll.start(20);
    return app.exec();
}
