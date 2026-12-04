@echo off
rem Builds build\vergil.dll (32-bit, release) with Visual Studio 2022's x86 tools, against dmc4_hook's plugin header
rem and ImGui sources. DMC4_HOOK = the dmc4_hook checkout (default: next to this repo).
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
if errorlevel 1 call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1
cd /d %~dp0
if "%DMC4_HOOK%"=="" set DMC4_HOOK=%~dp0..\dmc4_hook
if not exist "%DMC4_HOOK%\plugin_sdk\include\dmc4_plugin.h" (
    echo dmc4_hook not found at %DMC4_HOOK%: set DMC4_HOOK to its checkout
    exit /b 1
)
set IMGUI=%DMC4_HOOK%\dependencies\imgui
if not exist build mkdir build
cl /nologo /LD /O2 /MT /EHsc /std:c++20 /W3 /D_CRT_SECURE_NO_WARNINGS /DIMGUI_DISABLE_OBSOLETE_FUNCTIONS /I"%DMC4_HOOK%\plugin_sdk\include" /I"%IMGUI%" src\vergil_plugin.cpp "%IMGUI%\imgui.cpp" "%IMGUI%\imgui_draw.cpp" "%IMGUI%\imgui_widgets.cpp" "%IMGUI%\imgui_tables.cpp" /Fobuild\ /Febuild\vergil.dll
echo build exit %errorlevel%
