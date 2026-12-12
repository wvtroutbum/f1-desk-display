#pragma once
#include <lvgl.h>

void uiInit();
void uiTick();                 // call from loop(): pulls new data into the screens
void uiShowWifiSetup(const char *message = nullptr);
void wifiBeginSaved();   // join the remembered network
void uiShowStatus();
void uiApplyBrightness();

// Live-timing lookups provided by f1data.cpp
const char *liveAcronym(int number);
const char *liveTeamColour(int number);
bool liveIsMine(int number);          // is this our driver's car in the session being shown?
