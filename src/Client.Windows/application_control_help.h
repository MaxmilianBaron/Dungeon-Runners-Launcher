#pragma once

namespace dr {
static const char ApplicationControlTitle[]="Windows blocked the application";
static const char ApplicationControlHelp[]="Check Windows Security > Protection history for the blocked file. Use Repair to verify the game files, or ask your administrator about the application policy.";
static const char VerificationRepository[]="https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher";
static const char VerificationCommunity[]="https://discord.gg/hpXWhuS9Yj";
inline const char* application_control_message(unsigned long error,const char* fallback) { return error==4551 ? ApplicationControlHelp : fallback; }
}
