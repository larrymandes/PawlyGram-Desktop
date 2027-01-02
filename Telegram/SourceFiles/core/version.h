/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/const_string.h"

#define TDESKTOP_REQUESTED_ALPHA_VERSION (0ULL)

#ifdef TDESKTOP_ALLOW_CLOSED_ALPHA
#define TDESKTOP_ALPHA_VERSION TDESKTOP_REQUESTED_ALPHA_VERSION
#else // TDESKTOP_ALLOW_CLOSED_ALPHA
#define TDESKTOP_ALPHA_VERSION (0ULL)
#endif // TDESKTOP_ALLOW_CLOSED_ALPHA

// used in Updater.cpp and Setup.iss for Windows
#ifdef _WIN32
constexpr auto AppId = "{D5C91719-23F1-5B52-B176-823DCFFCF787}"_cs;
constexpr auto AppName = "PawlyGram Desktop"_cs;
constexpr auto AppWindowName = "PawlyGram"_cs;
constexpr auto AppProtocolId = "pawlygram"_cs;
#else
constexpr auto AppId = "{53F49750-6209-4FBF-9CA8-7A333C87D1ED}"_cs;
constexpr auto AppNameOld = "Telegram Win (Unofficial)"_cs;
constexpr auto AppName = "Telegram Desktop"_cs;
constexpr auto AppWindowName = "Telegram"_cs;
constexpr auto AppProtocolId = "tdesktop"_cs;
#endif
constexpr auto AppFile = "Telegram"_cs;
constexpr auto AppVersion = 7006000;
constexpr auto AppVersionStr = "7.6";
constexpr auto AppBetaVersion = false;
constexpr auto AppAlphaVersion = TDESKTOP_ALPHA_VERSION;
