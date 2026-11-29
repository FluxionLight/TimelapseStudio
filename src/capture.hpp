#pragma once
#include "model.hpp"
#include <QtGui/QImage>
#include <QtCore/QStringList>
#include <memory>
#include <QtCore/QMap>
#include <unordered_map>

namespace lapse {
struct Device { QString id,name,title,process; QSize size; };
std::vector<Device> screens();
std::vector<Device> windows();
std::vector<Device> cameras();
struct Rendered { QImage image; QStringList warnings; QMap<QString,QRectF> fittedRects; bool awaitingCapture=false; };
class CaptureManager {
    struct Impl;
    std::unique_ptr<Impl> d;
public:
    CaptureManager();
    ~CaptureManager();
    Rendered render(const Scene &scene,QSize output={},const PrivacyOptions&privacy={},QSize previewLimit={});
    void release();
};
}
