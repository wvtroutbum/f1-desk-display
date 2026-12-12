#pragma once
// Displays on the same home network find each other so they can share OpenF1's free limit
// (30 requests a minute per internet connection, not per display).
//
// Every few seconds each display broadcasts a tiny UDP packet on the local network saying it's
// here and whether it's busy with OpenF1 right now; nothing leaves the home network.

void peersTick();               // call often from the network task
void peersNoteOpenF1Use();      // call when this display makes an OpenF1 request
bool peersSettled();           // false for a few seconds after joining Wi-Fi, while listening for others
int peersOpenF1Share();         // displays currently using OpenF1 on this network, this one included (>= 1)
