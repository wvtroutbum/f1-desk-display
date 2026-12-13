#pragma once
// Team radio playback. Only boards with a usable speaker play sound (the 9" CrowPanel Advance);
// on the 7" the speaker shares pins with the screen, so it just shows the banner.
#include <stdint.h>

bool radioHasSpeaker();                       // true if this board can play clips
void radioPlay(const char *url, int volume);  // download and play an MP3 clip (replaces any playing one)
bool radioPlaying();                          // downloading or playing right now
