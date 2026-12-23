@echo off
rem builds one part of the tests: alignment, driver, dashboard, tests, or link (last). tests\run.py runs the first four
rem side by side. The result is build\tests\lhs_tests.exe, with the replay tool next to it
setlocal
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio with C++ not found & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0.."
set OUT=build\tests
set MH=third_party\minhook
set OVR=third_party\openvr
if not exist %OUT%\%1 mkdir %OUT%\%1
set FLAGS=/nologo /MP /O2 /EHsc /MT /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS
rem in front of every file that uses Windows, so nothing real is touched (see there)
set ISOLATE="/FI%CD%\tests\support\isolate.h"
goto %1

rem the app's own code, with the settings build.bat uses. sync.cpp uses nothing of Windows, and has names that windows.h
rem takes
:alignment
cl %FLAGS% /c /std:c++17 /Fo%OUT%\alignment\ src\driver\sync.cpp || exit /b 1
exit /b 0
:driver
cl %FLAGS% /c /std:c++17 %ISOLATE% /DTEST_NO_NETWORK /I%OVR%\headers /I%MH%\include /Fo%OUT%\driver\ ^
  src\driver\net.cpp src\driver\gravity.cpp src\driver\relations.cpp src\driver\openhouse.cpp src\driver\lhs_driver.cpp ^
  %MH%\src\buffer.c %MH%\src\hook.c %MH%\src\trampoline.c %MH%\src\hde\hde64.c || exit /b 1
exit /b 0
:dashboard
cl %FLAGS% /c /utf-8 /std:c++20 /permissive- %ISOLATE% /DUNICODE /D_UNICODE /Fo%OUT%\dashboard\ ^
  src\dashboard\openhouse_link_win.cpp src\dashboard\usb_dongles_win.cpp tests\openhouse_link_test.cpp || exit /b 1
exit /b 0
rem pose_test.cpp has driver_main.cpp in it
:tests
cl %FLAGS% /c /utf-8 /std:c++17 %ISOLATE% /I%OVR%\headers /I%MH%\include /Fo%OUT%\tests\ ^
  tests\support\main.cpp tests\support\room.cpp tests\alignment_test.cpp tests\driver_test.cpp tests\pose_test.cpp ^
  tests\recording_test.cpp tests\headset_test.cpp tests\reader_test.cpp || exit /b 1
rem the headset's code, in C. Its variables shadow each other here and there
cl %FLAGS% /wd4267 /wd4244 /c /Fo%OUT%\tests\ tests\support\reader.c || exit /b 1
exit /b 0
:link
cl %FLAGS% /std:c++17 /Fo%OUT%\link\ src\tools\replay.cpp %OUT%\alignment\sync.obj /Fe:%OUT%\qlhs_replay.exe /link /NOLOGO || exit /b 1
link /NOLOGO /OUT:%OUT%\lhs_tests.exe %OUT%\alignment\*.obj %OUT%\driver\*.obj %OUT%\dashboard\*.obj %OUT%\tests\*.obj ^
  cfgmgr32.lib ws2_32.lib iphlpapi.lib shell32.lib ole32.lib setupapi.lib hid.lib winmm.lib || exit /b 1
exit /b 0
