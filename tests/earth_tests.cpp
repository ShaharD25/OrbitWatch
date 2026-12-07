#include "orbitwatch/earth_view.hpp"
#include "orbitwatch/window.hpp"
#include <memory>
#include <QApplication>
#include <QImage>
#include <QLabel>
#include <QQuickItem>
#include <QSlider>
#include <QDoubleSpinBox>
#include <QQuick3DGeometry>
#include <QQuick3DInstancing>
#include <QQuickWindow>
#include <atomic>
#include <QQuickWidget>
#include <QTest>
#include <QPushButton>
#include <QTableWidget>
#include <QElapsedTimer>
#include <QWheelEvent>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void wheel(QQuickWidget& view, int delta) {
    const QPoint center(view.width()/2, view.height()/2);
    QWheelEvent event(center, view.mapToGlobal(center), QPoint(), QPoint(0,delta),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&view, &event);
}

void checkDisplayRange() {
    orbitwatch::EarthView earth;
    earth.resize(600, 500);
    earth.show();
    auto* view = earth.findChild<QQuickWidget*>("earthQuickView");
    require(view && view->rootObject(), "Missing range test scene");
    auto* root = view->rootObject();
    auto* warning = root->findChild<QQuickItem*>("rangeWarning");
    require(warning && !warning->isVisible(), "Range warning must start hidden");

    const auto scenario = std::make_shared<const orbitwatch::Scenario>(orbitwatch::Scenario{
        "Display range", {0, 1000000, 2000000},
        {{"A", {{1e9, 0, 0}, {7e6, 0, 0}, {7e6, 0, 0}}},
         {"B", {{1e9 + 100, 0, 0}, {1e9, 0, 0}, {7e6 + 200, 0, 0}}}}, {}});
    const auto analysis = orbitwatch::analyze(*scenario, 150);
    require(analysis.events.size()==1 && analysis.events.front().distance_m==100,
            "Analysis must accept and calculate an event outside the 3D display range");

    earth.setSample(scenario, 0, &analysis.events.front());
    require(warning->isVisible() && warning->property("text").toString().contains("2 of 2") &&
            warning->property("text").toString().contains("2D Analysis"),
            "Far event objects need a visible warning directing users to 2D");
    earth.setSample(scenario, 1, &analysis.events.front());
    require(warning->isVisible() && warning->property("text").toString().contains("1 of 2"),
            "A single far object must trigger the warning");
    earth.setSample(scenario, 2, &analysis.events.front());
    require(!warning->isVisible(), "Warning must clear when objects move back into range");
}

void checkRenderedTracks(QQuickWidget& view) {
    auto* root = view.rootObject();
    auto* markers = root->findChild<QObject*>("objectMarkers");
    auto* first = root->findChild<QObject*>("firstTrack");
    auto* second = root->findChild<QObject*>("secondTrack");
    require(markers && first && second, "Missing marker or path model");

    // Keep camera and time fixed, and remove markers so they cannot hide the lines.
    const auto withMarkers = view.grabFramebuffer();
    markers->setProperty("opacity", 0.0);
    QTest::qWait(50);
    const auto withoutMarkers = view.grabFramebuffer();
    require(!withoutMarkers.isNull() && withMarkers != withoutMarkers, "Object instances did not render");
    first->setProperty("opacity", 0.0);
    second->setProperty("opacity", 0.0);
    QTest::qWait(50);
    const auto baseline = view.grabFramebuffer();
    require(!baseline.isNull(), "Missing framebuffer for track checks");

    first->setProperty("opacity", 1.0);
    QTest::qWait(50);
    const auto firstOnly = view.grabFramebuffer();
    first->setProperty("opacity", 0.0);
    second->setProperty("opacity", 1.0);
    QTest::qWait(50);
    const auto secondOnly = view.grabFramebuffer();
    first->setProperty("opacity", 1.0);
    markers->setProperty("opacity", 1.0);

    require(!firstOnly.isNull() && firstOnly != baseline, "Object A path did not render independently");
    require(!secondOnly.isNull() && secondOnly != baseline, "Object B path did not render independently");
}

void measureRendering(QWidget& host, QQuickWidget& view) {
    auto* play = host.findChild<QPushButton*>("playButton");
    auto* slider = host.findChild<QSlider*>("timeSlider");
    require(play && slider, "Missing playback controls");
    std::atomic_int frames{0};
    const auto connection = QObject::connect(view.quickWindow(), &QQuickWindow::afterRendering,
        &view, [&frames] { ++frames; }, Qt::DirectConnection);
    QElapsedTimer elapsed;
    const int initialSample = slider->value();
    elapsed.start();
    play->click();
    QTest::qWait(3000);
    play->click();
    const double seconds = elapsed.elapsed() / 1000.0;
    std::cout << "Playback: " << frames.exchange(0) / seconds << " rendered FPS, "
              << (slider->value() - initialSample) / seconds << " samples/s\n";

    const QPoint center(view.width()/2, view.height()/2);
    auto* root = view.rootObject();
    const double initialYaw = root->property("yaw").toDouble();
    QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, center);
    elapsed.restart();
    constexpr int moves = 90;
    for (int i = 0; i < moves; ++i) {
        const auto point = center + QPoint(i + 1, i / 3);
        QMouseEvent move(QEvent::MouseMove, point, view.mapToGlobal(point),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &move);
        QTest::qWait(33);
    }
    QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, center + QPoint(moves, moves / 3));
    const int dragFrames = frames.load();
    const auto dragSeconds = elapsed.elapsed() / 1000.0;
    QObject::disconnect(connection);
    require(dragFrames > 0 && root->property("yaw").toDouble()!=initialYaw,
            "Drag benchmark did not rotate and render the scene");
    std::cout << "Dragging: " << dragFrames / dragSeconds
              << " rendered FPS for " << moves << " mouse moves\n";
}
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const bool renderCheck = app.arguments().contains("--render-check") || app.arguments().contains("--benchmark");
    try {
        std::unique_ptr<QWidget> host;
        const bool benchmark = app.arguments().contains("--benchmark");
        if(benchmark || app.arguments().contains("--integrated")) host = std::make_unique<orbitwatch::Window>();
        else host = std::make_unique<orbitwatch::EarthView>();
        auto& earth = *host;
        const bool withAnalysis=benchmark || app.arguments().contains("--with-analysis");
        earth.resize(withAnalysis?1500:1100, withAnalysis?900:650);
        earth.show();
        auto* view = earth.findChild<QQuickWidget*>("earthQuickView");
        require(view != nullptr, "Missing Quick widget");
        QTest::qWait(700);
        require(view->status() == QQuickWidget::Ready, "Earth QML failed to load");
        auto* root = view->rootObject();
        require(root != nullptr && root->findChild<QObject*>("earthGlobe"), "Missing globe model");
        auto* error = earth.findChild<QLabel*>("earthErrorLabel");
        require(error && error->isHidden(), "Graphics initialization failed");
        const auto property = [root](const char* name) { return root->property(name).toDouble(); };
        if(withAnalysis) {
            auto* demo=earth.findChild<QPushButton*>("demoButton");
            auto* analyze=earth.findChild<QPushButton*>("analyzeButton");
            auto* table=earth.findChild<QTableWidget*>("eventsTable");
            require(demo && analyze && table,"Integrated workspace missing controls");
            demo->click(); analyze->click();
            QElapsedTimer timeout; timeout.start();
            while(!analyze->isEnabled() && timeout.elapsed()<10000) QTest::qWait(20);
            require(analyze->isEnabled() && table->rowCount()>0,"Integrated analysis failed");
            auto* markers = root->property("markerInstances").value<QQuick3DInstancing*>();
            require(markers, "Globe marker instance table is missing");
            int count = 0;
            const auto instances = markers->instanceBuffer(&count);
            require(count==500 && instances.size()==count*sizeof(QQuick3DInstancing::InstanceTableEntry),
                    "Globe instance table does not contain all loaded objects");
            const auto firstPosition = markers->instancePosition(0);
            const auto firstColor = markers->instanceColor(0);
            const auto secondColor = markers->instanceColor(1);
            const auto ordinaryColor = markers->instanceColor(2);
            // The buffer uses linear colors. Compare channels to verify the red,
            // amber and cyan marker roles independently of that conversion.
            require(firstColor.redF()>firstColor.greenF() && firstColor.greenF()<secondColor.greenF() &&
                    secondColor.redF()>secondColor.greenF() && secondColor.greenF()>secondColor.blueF() &&
                    ordinaryColor.blueF()>ordinaryColor.greenF() && ordinaryColor.greenF()>ordinaryColor.redF(),
                    "Instance colors do not distinguish the selected pair");
            require(markers->instanceScale(0).x()>markers->instanceScale(2).x() &&
                    markers->instanceScale(1).x()>markers->instanceScale(2).x(),
                    "Selected pair markers are not enlarged");
            require(root->property("firstTrackIndex").toInt()==0 &&
                    root->property("secondTrackIndex").toInt()==1, "Globe does not highlight the event pair");
            auto* firstTrack = root->property("firstTrackGeometry").value<QQuick3DGeometry*>();
            auto* secondTrack = root->property("secondTrackGeometry").value<QQuick3DGeometry*>();
            require(firstTrack && secondTrack, "Globe track geometry is missing");
            const auto track = firstTrack->vertexData();
            require(track.size()==1000*3*sizeof(float) && secondTrack->vertexData().size()==track.size(),
                    "Globe tracks must include all sampled positions");
            require(root->property("pairDistance").toString()=="100.000", "Globe separation differs from event minimum");
            auto* slider = earth.findChild<QSlider*>("timeSlider");
            require(slider != nullptr, "Missing time slider");
            slider->setValue(slider->value()+1);
            require(markers->instancePosition(0)!=firstPosition, "Globe instances did not follow the time slider");
            require(firstTrack->vertexData()==track, "Track geometry changed during playback");
            require(root->property("pairDistance").toString()!="100.000", "Pair separation did not follow the time slider");
            QTest::qWait(100);
        }
        const auto initial = view->grabFramebuffer();
        if (renderCheck) {
            require(!initial.isNull(), "Empty framebuffer");
            int surfacePixels = 0;
            for (int y=initial.height()/3; y<initial.height()*2/3; ++y)
                for (int x=initial.width()/3; x<initial.width()*2/3; ++x) {
                    const auto color=initial.pixelColor(x,y);
                    if(color.blue()>45 && color.green()>35) ++surfacePixels;
                }
            require(surfacePixels>3000, "Earth surface not rendered in framebuffer");
            const auto path=qEnvironmentVariable("ORBITWATCH_SCREENSHOT");
            if(!path.isEmpty()) require(earth.grab().save(path), "Could not save preview");
        }
        if (renderCheck && withAnalysis) checkRenderedTracks(*view);
        if (benchmark) measureRendering(earth, *view);
        const QPoint center(view->width()/2, view->height()/2);
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseMove(view, center + QPoint(90,35), 30);
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, center + QPoint(90,35));
        QTest::qWait(100);
        require(std::abs(property("yaw")) > 1, "Mouse drag did not rotate camera");
        if(renderCheck) require(view->grabFramebuffer()!=initial, "Rotation did not change rendered image");
        const auto before = property("cameraDistance");
        wheel(*view, 120);
        require(property("cameraDistance") < before, "Wheel did not zoom in");
        wheel(*view, -120);
        require(std::abs(property("cameraDistance")-before)<0.001, "Wheel did not zoom out");
        for (int i=0; i<100; ++i) wheel(*view, 120);
        require(property("cameraDistance") == property("minimumDistance"), "Near zoom limit failed");
        for (int i=0; i<100; ++i) wheel(*view, -120);
        require(property("cameraDistance") == property("maximumDistance"), "Far zoom limit failed");
        QTest::mouseDClick(view, Qt::LeftButton, Qt::NoModifier, center);
        require(property("yaw")==0 && property("pitch")==-12 && property("cameraDistance")==315,
                "Double-click did not reset camera");
        if (withAnalysis) {
            auto* threshold = earth.findChild<QDoubleSpinBox*>("thresholdInput");
            require(threshold, "Missing proximity threshold");
            threshold->setValue(threshold->value()+1);
            require(root->property("firstTrackIndex").toInt()==-1 &&
                    root->property("secondTrackIndex").toInt()==-1, "Invalidated event tracks remain visible");
            auto* markers = root->property("markerInstances").value<QQuick3DInstancing*>();
            require(markers && markers->instanceColor(0)==markers->instanceColor(2) &&
                    markers->instanceScale(0)==markers->instanceScale(2),
                    "Invalidated event still highlights object instances");
        }
        checkDisplayRange();
        std::cout << "Earth load, drag, zoom limits and reset passed";
        if(renderCheck) std::cout << "; rendered surface verified";
        if(renderCheck && withAnalysis) std::cout << "; each path rendered independently";
        std::cout << '\n';
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
