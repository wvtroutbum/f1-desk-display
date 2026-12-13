#pragma once
// Driver photo and car picture for the driver page, from F1's own image server (media.formula1.com).
// Downloaded and decoded by the network task; the UI picks up each finished picture.
// Nothing is stored in flash: they're fetched again after a restart.
#include <stdint.h>

enum DriverImageKind { IMG_PHOTO = 0, IMG_CAR = 1 };

// Network task. code: F1's driver id, e.g. "oscpia01" (empty = no photo); team: F1's team slug,
// e.g. "mclaren". Returns false if nothing could be fetched (try again later).
bool driverImagesLoad(const char *code, const char *team);
// Network task: the driver changed, so drop the pictures on screen until the new ones arrive.
void driverImagesClear();

// UI. If a new picture (or "none") is waiting for this slot, hands over its pixels (ARGB8888,
// caller frees with free()) and returns true. *px == nullptr means "show nothing".
bool driverImageTake(DriverImageKind kind, uint8_t **px, int *w, int *h);
