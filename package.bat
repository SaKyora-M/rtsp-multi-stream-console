@echo off
setlocal enabledelayedexpansion
rem ============================================================
rem  RTSP packaging script (Qt 6.11.1 MinGW 64-bit / Release)
rem  Usage: double-click, or run from a terminal:  package.bat
rem  Output: .\dist\  (folder to hand out)  +  RTSP-win64.zip
rem ============================================================

set "SRC=%~dp0"
if "%SRC:~-1%"=="\" set "SRC=%SRC:~0,-1%"
set "QTDIR=D:\QT\6.11.1\mingw_64"
set "MINGW=D:\QT\Tools\mingw1310_64"
set "CMAKE=D:\QT\Tools\CMake_64\bin\cmake.exe"
set "BUILD=%SRC%\build\win-release"
set "DIST=%SRC%\dist"
set "ZIP=%SRC%\RTSP-win64.zip"

if not exist "%QTDIR%\bin\windeployqt.exe" (
    echo [ERROR] Qt not found: %QTDIR%
    exit /b 1
)
if not exist "%CMAKE%" (
    echo [ERROR] cmake not found: %CMAKE%
    exit /b 1
)
if not exist "%MINGW%\bin\mingw32-make.exe" (
    echo [ERROR] MinGW not found: %MINGW%
    exit /b 1
)

set "PATH=%MINGW%\bin;%QTDIR%\bin;%PATH%"

echo ============================================
echo  [1/5] Configure (Release)
echo ============================================
"%CMAKE%" -S "%SRC%" -B "%BUILD%" -G "MinGW Makefiles" ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_PREFIX_PATH="%QTDIR%" ^
    -DCMAKE_MAKE_PROGRAM="%MINGW%\bin\mingw32-make.exe" ^
    -DCMAKE_C_COMPILER="%MINGW%\bin\gcc.exe" ^
    -DCMAKE_CXX_COMPILER="%MINGW%\bin\g++.exe"
if errorlevel 1 goto :fail

echo ============================================
echo  [2/5] Build
echo ============================================
"%CMAKE%" --build "%BUILD%" --parallel
if errorlevel 1 goto :fail

echo ============================================
echo  [3/5] Collect executable
echo ============================================
if exist "%DIST%" rmdir /s /q "%DIST%"
mkdir "%DIST%"
copy /y "%BUILD%\appRTSP.exe" "%DIST%\" >nul
if errorlevel 1 (
    echo [ERROR] appRTSP.exe not found in "%BUILD%"
    goto :fail
)

echo ============================================
echo  [4/5] windeployqt
echo ============================================
"%QTDIR%\bin\windeployqt.exe" --release --qmldir "%SRC%" --compiler-runtime --no-translations --dir "%DIST%" "%DIST%\appRTSP.exe"
if errorlevel 1 goto :fail

echo ============================================
echo  [5/5] Self check
echo ============================================
set "MISSING="
for %%F in (appRTSP.exe Qt6Core.dll Qt6Gui.dll Qt6Qml.dll Qt6Quick.dll Qt6Network.dll) do (
    if not exist "%DIST%\%%F" set "MISSING=!MISSING! %%F"
)
if not exist "%DIST%\platforms\qwindows.dll" set "MISSING=!MISSING! platforms\qwindows.dll"
if not exist "%DIST%\qml\" set "MISSING=!MISSING! qml\ (--qmldir failed?)"
if defined MISSING (
    echo [ERROR] missing files: !MISSING!
    goto :fail
)
echo QtQuick modules deployed:
for /d %%D in ("%DIST%\qml\QtQuick\*") do echo    %%~nxD

if exist "%ZIP%" del "%ZIP%"
powershell -NoProfile -Command "Compress-Archive -Path '%DIST%\*' -DestinationPath '%ZIP%' -Force"
if errorlevel 1 (
    echo [WARN] zip failed, but "%DIST%" is ready to use.
    goto :done
)

:done
echo.
echo ============================================
echo  DONE
echo    folder : %DIST%
if exist "%ZIP%" echo    zip    : %ZIP%
echo ============================================
echo Next: verify on a clean VM without Qt:
echo    set "PATH=C:\Windows\System32;C:\Windows" ^&^& dist\appRTSP.exe
echo ============================================
goto :eof

:fail
echo.
echo [FAILED] See the error above.
exit /b 1
