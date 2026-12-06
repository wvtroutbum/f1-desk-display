#pragma once
// Data sources:
//   Jolpica (Ergast-compatible)  standings, results, calendar      https://api.jolpi.ca/ergast/f1
//   OpenF1                       live timing + past-session replay https://api.openf1.org/v1
//   RSS                          headlines (F1.com, Autosport)
// All of it runs on the network task (core 0); results land in `app` (app_state.h).

void netTaskStart();
