@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1

if not exist "%~dp0build" mkdir "%~dp0build"

cl /nologo /O2 /MT /EHsc /W4 /std:c++17 /LD ^
    /I"%~dp0src" ^
    "%~dp0src\dllmain.cpp" ^
    "%~dp0src\hook.cpp" ^
    "%~dp0src\kfc7_api.cpp" ^
    "%~dp0src\option_panel.cpp" ^
    "%~dp0src\option_select.cpp" ^
    "%~dp0src\resolver.cpp" ^
    "%~dp0src\scene_hooks.cpp" ^
    /Fe:"%~dp0build\fxrestore.dll" ^
    /Fo:"%~dp0build\\" ^
    /link /DLL

if errorlevel 1 exit /b 1
echo Build succeeded: %~dp0build\fxrestore.dll
