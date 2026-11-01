#pragma once

#include "tools/BrushTool.h"

namespace nsp {

class EraserTool : public BrushTool {
public:
    QString name() const override { return QStringLiteral("Goma"); }

protected:
    bool eraserMode() const override { return true; }
};

} // namespace nsp
