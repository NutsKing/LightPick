#pragma once
#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cmath>
#include <functional>
#include "review.hpp"
#include "imaging.hpp"
#include "preferences.hpp"
#include <dwmapi.h>

#include "embedded.hpp"
#include "player.hpp"
#include "clipboard.hpp"
