#include "orbitwatch/earth_view.hpp"
#include <QLabel>
#include <QQuick3DGeometry>
#include <QQuick3DInstancing>
#include <algorithm>
#include <QQuickWidget>
#include <QQuickItem>
#include <QVector3D>
#include <QQuickWindow>
#include <QQmlError>
#include <QVBoxLayout>

static void initializeEarthResources() { Q_INIT_RESOURCE(earth); }

namespace orbitwatch {
namespace {
QVector3D scenePosition(const Position& position) {
    // The reference sphere has radius 100. Rotate Z-up scenario axes into
    // the Y-up scene while preserving handedness.
    constexpr double scale = 100.0 / 6371000.0;
    return {float(position[0] * scale), float(position[2] * scale), float(-position[1] * scale)};
}

void setTrack(QQuick3DGeometry& geometry, const Object* object) {
    geometry.clear();
    if (!object) {
        geometry.update();
        return;
    }
    QByteArray vertices;
    vertices.reserve(object->positions.size() * 3 * sizeof(float));
    auto low = scenePosition(object->positions.front());
    auto high = low;
    for (const auto& position : object->positions) {
        const auto point = scenePosition(position);
        const float coordinates[] = {point.x(), point.y(), point.z()};
        vertices.append(reinterpret_cast<const char*>(coordinates), sizeof(coordinates));
        low = {std::min(low.x(), point.x()), std::min(low.y(), point.y()), std::min(low.z(), point.z())};
        high = {std::max(high.x(), point.x()), std::max(high.y(), point.y()), std::max(high.z(), point.z())};
    }
    geometry.setStride(3 * sizeof(float));
    geometry.setPrimitiveType(QQuick3DGeometry::PrimitiveType::LineStrip);
    geometry.addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, 0,
                          QQuick3DGeometry::Attribute::F32Type);
    geometry.setVertexData(vertices);
    geometry.setBounds(low, high);
    geometry.update();
}
}

class MarkerInstances final : public QQuick3DInstancing {
public:
    int setSample(const Scenario& scenario, std::size_t sample, const std::array<int, 2>& selected,
                  float maximumRadius) {
        static const QColor ordinary("#52d6ff");
        static const QColor first("#ff665a");
        static const QColor second("#ffc05c");
        const float maximumRadiusSquared = maximumRadius * maximumRadius;
        int outOfRange = 0;
        const int count = static_cast<int>(scenario.objects.size());
        QByteArray entries;
        entries.reserve(count * sizeof(InstanceTableEntry));
        for (int index = 0; index < count; ++index) {
            const auto position = scenePosition(scenario.objects[index].positions[sample]);
            if (position.lengthSquared() > maximumRadiusSquared) ++outOfRange;
            const auto& color = index == selected[0] ? first : index == selected[1] ? second : ordinary;
            const float size = index == selected[0] || index == selected[1] ? 0.045f : 0.022f;
            const auto entry = calculateTableEntry(position, {size, size, size}, {}, color);
            entries.append(reinterpret_cast<const char*>(&entry), sizeof(entry));
        }
        entries_ = std::move(entries);
        markDirty();
        return outOfRange;
    }

protected:
    QByteArray getInstanceBuffer(int* count) override {
        if (count) *count = static_cast<int>(entries_.size() / sizeof(InstanceTableEntry));
        return entries_;
    }

private:
    QByteArray entries_;
};

EarthView::EarthView(QWidget* parent) : QWidget(parent) {
    initializeEarthResources();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    view_ = new QQuickWidget(this);
    auto* view = view_;
    view->setObjectName("earthQuickView");
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(QColor("#050b16"));
    auto* error = new QLabel(this);
    error->setObjectName("earthErrorLabel");
    error->setWordWrap(true);
    error->setStyleSheet("color: #ffd5be; background: #231820; padding: 16px;");
    error->hide();
    connect(view, &QQuickWidget::statusChanged, this, [view, error](QQuickWidget::Status status) {
        if (status != QQuickWidget::Error) return;
        QStringList messages;
        for (const auto& entry : view->errors()) messages.append(entry.toString());
        error->setText("Earth view could not be loaded. The 2D analysis remains available.\n" + messages.join('\n'));
        error->show();
    });
    connect(view, &QQuickWidget::sceneGraphError, this, [error](QQuickWindow::SceneGraphError, const QString& message) {
        error->setText("3D graphics initialization failed. Use the 2D analysis tab.\n" + message);
        error->show();
    });
    layout->addWidget(view, 1);
    layout->addWidget(error);
    markers_ = new MarkerInstances;
    markers_->QObject::setParent(view);
    for (auto& track : tracks_) {
        track = new QQuick3DGeometry;
        track->QObject::setParent(view);
    }
    view->setSource(QUrl("qrc:/earth/qml/Earth.qml"));
    if (auto* root = view->rootObject()) {
        root->setProperty("markerInstances", QVariant::fromValue<QQuick3DInstancing*>(markers_));
        root->setProperty("firstTrackGeometry", QVariant::fromValue(tracks_[0]));
        root->setProperty("secondTrackGeometry", QVariant::fromValue(tracks_[1]));
    }
}

void EarthView::setSample(const std::shared_ptr<const Scenario>& scenario, std::size_t sample,
                          const Event* event) {
    auto* root = view_->rootObject();
    if (!root) return;

    const float maximumRadius = root->property("maximumRenderableRadius").toFloat();
    std::array<const Object*, 2> pair{};
    std::array<int, 2> selected{-1, -1};
    if (event) {
        const std::array ids{&event->first, &event->second};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto object = std::find_if(scenario->objects.begin(), scenario->objects.end(),
                [id = ids[i]](const Object& candidate) { return candidate.id == *id; });
            if (object != scenario->objects.end()) {
                pair[i] = &*object;
                selected[i] = static_cast<int>(object - scenario->objects.begin());
            }
        }
    }
    const int outOfRange = markers_->setSample(*scenario, sample, selected, maximumRadius);
    if (trackScenario_.lock() != scenario || trackedObjects_ != pair) {
        for (std::size_t i = 0; i < tracks_.size(); ++i)
            setTrack(*tracks_[i], pair[i]);
        trackScenario_ = scenario;
        trackedObjects_ = pair;
    }
    root->setProperty("firstTrackIndex", selected[0]);
    root->setProperty("secondTrackIndex", selected[1]);
    root->setProperty("objectCount", static_cast<int>(scenario->objects.size()));
    root->setProperty("outOfRangeObjects", outOfRange);
    if (pair[0] && pair[1]) {
        const auto separation = distance(pair[0]->positions[sample], pair[1]->positions[sample]);
        root->setProperty("pairDistance", QString::number(separation, 'f', 3));
    }
}
}
