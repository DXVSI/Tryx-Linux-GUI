#pragma once

#include "gpuinventory.h"
#include <QStringList>

struct SystemMetrics;

namespace tryx::worker_metrics {
const GpuMetrics *gpuForPin(const SystemMetrics &metrics,
                            tryx::GpuSelectionPin *pin);
void collectPaseMetricValues(const SystemMetrics &metrics,
                             const GpuMetrics *selectedGpu,
                             const QString &temperatureUnit,
                             QStringList *labels, QStringList *values,
                             QStringList *units);
// Overlay metrics a legacy (cm01) display can show: the collected labels
// that panorama::Device::send_sysinfo writes into its PcInfo payload, in
// their collected order, followed by the clock, which the firmware draws
// from the payload timestamp.
QStringList legacyOverlayMetrics(const QStringList &collectedLabels);
}
