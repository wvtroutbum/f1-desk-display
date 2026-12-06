#pragma once
// Settings for the T-Display-S3 test board. Copy this file to include/test_config.h
// (that copy is ignored by git, so your Wi-Fi password never ends up on GitHub) and fill it in.

#define TEST_WIFI_SSID     "your-2.4GHz-network"
#define TEST_WIFI_PASSWORD "your-password"
#define TEST_DRIVER_NUMBER 81          // 81 = Piastri, 3 = Verstappen
#define TEST_TIMEZONE      0           // index into TIMEZONES in src/settings.cpp (0 = US Eastern)
#define TEST_REPLAY        true        // start in test mode (replay the last race)
