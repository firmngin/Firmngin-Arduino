#ifndef FNG_HEALTH_IDF_H
#define FNG_HEALTH_IDF_H

#include "firmngin_health.h"

// ESP-IDF collector: fills a health batch with everything this chip and
// sdkconfig can measure reliably, and leaves the rest with its *_Known flags
// false. Registers the idle hooks on its first run, so per-core usage covers the
// window between two batches. No Arduino API; the same source compiles under
// Arduino-ESP32, which is ESP-IDF underneath.
// `reader` may be null. It is a plain function pointer so this layer never needs
// the public std::function seam.
void fng_health_idf_collect(FirmnginHealthBatch &batch, FirmnginHealthStorageReader reader, void *context);

#endif // FNG_HEALTH_IDF_H
