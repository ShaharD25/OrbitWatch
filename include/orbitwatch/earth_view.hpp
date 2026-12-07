#pragma once
#include "core.hpp"
#include <QWidget>
#include <memory>

class QQuickWidget;
class QQuick3DGeometry;

namespace orbitwatch {
class MarkerInstances;
// Presentation only: this component never transforms scientific scenario data.
class EarthView : public QWidget {
public:
    explicit EarthView(QWidget* parent = nullptr);
    void setSample(const std::shared_ptr<const Scenario>& scenario, std::size_t sample, const Event* event);
private:
    QQuickWidget* view_;
    MarkerInstances* markers_;
    std::array<QQuick3DGeometry*, 2> tracks_;
    std::weak_ptr<const Scenario> trackScenario_;
    std::array<const Object*, 2> trackedObjects_{};
};
}
