@echo off
setlocal enabledelayedexpansion
rem ============================================================
rem  RTSP 多路推流控制台 - 打包脚本 (Release + windeployqt + zip)
rem  Usage: 双击运行, 或在终端执行  package.bat
rem  Output: .\dist\  (可直接分发)  +  RTSP-win64_V<版本>.zip
rem
rem  三个工具路径都可以用环境变量覆盖, 默认值是开发机上的 Qt 位置:
rem    QTDIR       Qt 安装目录 (需含 bin\windeployqt.exe)
rem    MINGW       MinGW 工具链目录
rem    CMAKE_EXE   cmake.exe 完整路径
rem    APP_VERSION 版本号, 只影响 zip 文件名
rem ============================================================

set "SRC=%~dp0"
if "%SRC:~-1%"=="\" set "SRC=%SRC:~0,-1%"

if not defined QTDIR set "QTDIR=D:\QT\6.11.1\mingw_64"
if not defined MINGW set "MINGW=D:\QT\Tools\mingw1310_64"
if not defined CMAKE_EXE set "CMAKE_EXE=D:\QT\Tools\CMake_64\bin\cmake.exe"
if not defined APP_VERSION set "APP_VERSION=3.0"

set "CMAKE=%CMAKE_EXE%"
set "BUILD=%SRC%\build\win-release"
set "DIST=%SRC%\dist"
set "ZIP=%SRC%\RTSP-win64_V%APP_VERSION%.zip"

if not exist "%QTDIR%\bin\windeployqt.exe" (
    echo [ERROR] Qt not found: %QTDIR%
    echo         请设置环境变量 QTDIR 指向你的 Qt 安装目录, 例如:
    echo         set QTDIR=C:\Qt\6.11.1\mingw_64
    exit /b 1
)
if not exist "%CMAKE%" (
    echo [ERROR] cmake not found: %CMAKE%
    echo         请设置环境变量 CMAKE_EXE 指向 cmake.exe
    exit /b 1
)
if not exist "%MINGW%\bin\mingw32-make.exe" (
    echo [ERROR] MinGW not found: %MINGW%
    echo         请设置环境变量 MINGW 指向你的 MinGW 工具链目录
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
