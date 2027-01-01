@echo off
setlocal

rem Builds bin\mado-demo.exe and bin\mado-test.exe. "build.bat" for debug, "build.bat release" for optimized.

cd /d "%~dp0"

where cl >nul 2>nul
if not errorlevel 1 goto have_cl

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_msvc
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_PATH=%%i"
if not defined VS_PATH goto no_msvc
rem vcvars64.bat calls vswhere itself and expects it on PATH.
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl >nul 2>nul
if errorlevel 1 goto no_msvc

:have_cl
if not exist bin mkdir bin
if not exist obj mkdir obj
del /q obj\*.obj obj\*.res 2>nul

rem /external: Windows SDK headers are not ours, so their warnings can't fail the build.
rem /we4062: a switch on an enum must handle every member.
rem _CRT_SECURE_NO_WARNINGS: portable code uses fopen, not MSVC's _s versions.
set DEFINES=/DWIN32_LEAN_AND_MEAN /DNOMINMAX /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS
set FLAGS=/nologo /std:c++20 /utf-8 /MP4 /W4 /WX /we4062 /EHsc /external:anglebrackets /external:W0 /Isrc %DEFINES% /Fo:obj\ /Fd:obj\
set MODE=/Zi /Od /MTd /FS
set LINK_FLAGS=/nologo /WX /DEBUG
if "%1"=="release" set MODE=/O2 /DNDEBUG /MT
if "%1"=="release" set LINK_FLAGS=/nologo /WX

rem The library: an app lists these in its own build script. One mado_render_*.cpp only.
set MADO=src\mado.cpp src\mado_damage.cpp src\mado_theme.cpp src\mado_widgets.cpp src\mado_render_d2d.cpp
set MADO_OBJ=obj\mado.obj obj\mado_damage.obj obj\mado_theme.obj obj\mado_widgets.obj obj\mado_render_d2d.obj
set MADO_LIBS=user32.lib gdi32.lib ole32.lib d2d1.lib dwrite.lib windowscodecs.lib

set DEMO=src\demo\main.cpp src\demo\demo_app.cpp src\demo\demo_text.cpp src\demo\demo_script.cpp src\demo\demo_bench.cpp src\demo\demo_fuzz.cpp src\demo\log.cpp
set DEMO_OBJ=obj\main.obj obj\demo_app.obj obj\demo_text.obj obj\demo_script.obj obj\demo_bench.obj obj\demo_fuzz.obj obj\log.obj
set DEMO_LIBS=dwmapi.lib imm32.lib

rem The tests use a renderer that draws nothing.
set TEST=src\tests\mado_test.cpp src\tests\mado_interaction_test.cpp src\tests\mado_render_null.cpp
set TEST_OBJ=obj\mado_test.obj obj\mado_interaction_test.obj obj\mado_render_null.obj obj\mado.obj obj\mado_damage.obj obj\mado_theme.obj obj\mado_widgets.obj obj\log.obj

rc /nologo /fo obj\app.res src\demo\app.rc
if errorlevel 1 exit /b 1
cl /c %FLAGS% %MODE% %MADO% %DEMO% %TEST%
if errorlevel 1 exit /b 1
link %LINK_FLAGS% /SUBSYSTEM:WINDOWS /MANIFEST:NO /OUT:bin\mado-demo.exe %MADO_OBJ% %DEMO_OBJ% obj\app.res %MADO_LIBS% %DEMO_LIBS%
if errorlevel 1 exit /b 1
link %LINK_FLAGS% /SUBSYSTEM:CONSOLE /OUT:bin\mado-test.exe %TEST_OBJ%
if errorlevel 1 exit /b 1
exit /b 0

:no_msvc
echo error: MSVC not found. Install Visual Studio with the C++ workload.
exit /b 1
