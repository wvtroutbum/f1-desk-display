#pragma once
// Driver photo and car picture for the driver page, from F1's own image server (media.formula1.com).
// Downloaded and decoded by the network task; the UI picks up each finished picture.
// Nothing is stored in flash: they're fetched again after a restart.
#include <stdint.h>

enum DriverImageKind { IMG_PHOTO = 0, IMG_CAR = 1, IMG_ENGINE = 2, IMG_COUNT = 3 };

// Network task. driver: car number the pictures belong to; code: F1's driver id, e.g. "oscpia01"
// (empty = no photo); team: F1's team slug, e.g. "mclaren". Returns false if something is missing.
bool driverImagesLoad(int driver, const char *code, const char *team);

// Network task. The engine screen's picture, from this repo's assets/engines (see engines.h).
bool engineImageLoad(int driver, const char *image);

// UI. If a new picture (or "none") is waiting for this slot, hands over its pixels (ARGB8888,
// caller frees with free()) and the driver they belong to, and returns true. *px == nullptr: none.
bool driverImageTake(DriverImageKind kind, uint8_t **px, int *w, int *h, int *driver);
