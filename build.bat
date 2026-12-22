@echo off
rem builds the SteamVR driver (driver\questlhsync\bin\win64\driver_questlhsync.dll), the dashboard app
rem (QuestLHSync.exe next to it) and the installer (out\QuestLHSync-Installer.exe). SteamVR must be closed to
rem replace a loaded DLL; "build.bat overlay" builds only the dashboard app (close QuestLHSync.exe first) and
rem "build.bat installer" only the installer. Needs Visual Studio 2022 (or its Build Tools) with C++.
setlocal
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio with C++ not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
set OUT=driver\questlhsync\bin\win64
set MH=third_party\minhook
set OVR=third_party\openvr
if not exist build\driver mkdir build\driver
if not exist build\overlay mkdir build\overlay
if not exist %OUT% mkdir %OUT%
if /i "%1"=="overlay" goto overlay
if /i "%1"=="installer" goto installer
cl /nologo /LD /O2 /EHsc /std:c++17 /MT /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS ^
  /I%OVR%\headers /I%MH%\include /Fobuild\driver\ ^
  src\driver\driver_main.cpp src\driver\sync.cpp src\driver\net.cpp src\driver\gravity.cpp src\driver\relations.cpp src\driver\openhouse.cpp src\driver\lhs_driver.cpp ^
  %MH%\src\buffer.c %MH%\src\hook.c %MH%\src\trampoline.c %MH%\src\hde\hde64.c ^
  /Fe:%OUT%\driver_questlhsync.dll /link /NOLOGO ws2_32.lib iphlpapi.lib shell32.lib ole32.lib setupapi.lib hid.lib || exit /b 1
del %OUT%\driver_questlhsync.exp %OUT%\driver_questlhsync.lib 2>nul
echo built %OUT%\driver_questlhsync.dll
:overlay
rem LighthouseSync's dashboard (src\dashboard, Dear ImGui) in place of upstream's src\overlay, same file name
if not exist build\imgui mkdir build\imgui
set IMGUI_DEFS=/DIMGUI_DISABLE_DEMO_WINDOWS /DIMGUI_DISABLE_DEBUG_TOOLS
cl /nologo /c /utf-8 /O2 /EHsc /std:c++17 /MT /W3 /DNDEBUG %IMGUI_DEFS% /Ithird_party\imgui /Fobuild\imgui\ ^
  third_party\imgui\imgui.cpp third_party\imgui\imgui_draw.cpp third_party\imgui\imgui_tables.cpp third_party\imgui\imgui_widgets.cpp || exit /b 1
set RC_DEFS=
if exist src\common\lhs_build.h set RC_DEFS=/DLHS_STAMPED
rc /nologo %RC_DEFS% /Isrc\common /fo build\overlay\dashboard.res src\dashboard\dashboard.rc || exit /b 1
rem C++20 for C++/WinRT (ble_win.cpp): under C++17 it uses the experimental coroutines, which VS 2026 rejects
cl /nologo /utf-8 /O2 /EHsc /std:c++20 /permissive- /MT /W3 /DNDEBUG /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS %IMGUI_DEFS% ^
  /I%OVR%\headers /Ithird_party\imgui /Isrc\common /Fobuild\overlay\ ^
  src\dashboard\dashboard_main.cpp src\dashboard\ui.cpp src\dashboard\theme.cpp src\dashboard\swr.cpp src\dashboard\preview.cpp ^
  src\dashboard\ble_win.cpp src\dashboard\updater_win.cpp src\dashboard\icon.cpp src\dashboard\panel_link_win.cpp src\dashboard\openhouse_link_win.cpp ^
  src\dashboard\usb_dongles_win.cpp ^
  build\imgui\*.obj build\overlay\dashboard.res ^
  /Fe:%OUT%\QuestLHSync.exe /link /NOLOGO /SUBSYSTEM:WINDOWS %OVR%\lib\win64\openvr_api.lib gdi32.lib user32.lib shell32.lib ^
  d3d11.lib dxgi.lib dwmapi.lib winhttp.lib bcrypt.lib windowsapp.lib ws2_32.lib || exit /b 1
copy /y %OVR%\bin\win64\openvr_api.dll %OUT%\ >nul
echo built %OUT%\QuestLHSync.exe
if /i "%1"=="overlay" exit /b 0
:installer
if not exist build\installer mkdir build\installer
if not exist out mkdir out
cl /nologo /utf-8 /O2 /EHsc /std:c++17 /MT /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS ^
  /Fobuild\installer\ src\installer\installer_main.cpp ^
  /Fe:out\QuestLHSync-Installer.exe /link /NOLOGO /SUBSYSTEM:WINDOWS winhttp.lib gdi32.lib user32.lib dwmapi.lib || exit /b 1
echo built out\QuestLHSync-Installer.exe
