#ifndef CONFIG_H
#define CONFIG_H

// =============================================================
//  WiFi credentials
// =============================================================
//  HOW TO USE THIS FILE:
//
//  1. Copy this file in the same folder and rename the copy to
//     "config.h" (i.e. remove the ".example" part).
//  2. Open the new config.h and replace the placeholders below with
//     your own WiFi network name (SSID) and password.
//  3. Save. The firmware will pick up your credentials automatically.
//
//  IMPORTANT:
//  config.h is excluded from git on purpose, so your credentials
//  stay on your own machine. Never commit config.h to a public repo.
// =============================================================

const char* WIFI_SSID = "YOUR_WIFI_NAME_HERE";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD_HERE";

#endif
