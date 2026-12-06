#pragma once
// Over-the-air updates from GitHub Releases.
// Each release carries one firmware file + manifest per board type, e.g. manifest.json
// ({"version":"1.2.3","bin":"<url>"}) for the CrowPanel and manifest-tdisplay.json for the test board.

void otaTick();               // call regularly from the network task
const char *otaRepo();        // "owner/repo" baked in at build time
