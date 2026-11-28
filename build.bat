REM build.bat - build the reconstructed CacheGate with MSVC (x64).
@echo off
setlocal EnableDelayedExpansion
if /I "%~1"=="/clean" if exist "%~dp0build" rmdir /s /q "%~dp0build"

set "MSVC=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207"
if not exist "%MSVC%\bin\Hostx64\x64\cl.exe" for /d %%m in ("C:\Program Files (x86)\Microsoft Visual Studio\2022\*\VC\Tools\MSVC\*") do if not defined MSVC2 set "MSVC2=%%~m"
if defined MSVC2 set "MSVC=%MSVC2%"
set "WININC=C:\Program Files (x86)\Windows Kits\10\Include"
for /f "delims=" %%v in ('dir /b /ad "%WININC%\10.0.*" /o-n') do if not defined SDKVER set "SDKVER=%%v"
set "UCRT=%WININC%\%SDKVER%\ucrt"
set "UM=%WININC%\%SDKVER%\um"
set "SHARED=%WININC%\%SDKVER%\shared"
set "WINLIB=C:\Program Files (x86)\Windows Kits\10\Lib\%SDKVER%"
set "SRC=%~dp0src"
set "OUT=%~dp0build"
if not exist "%OUT%" mkdir "%OUT%"

set "CPPFILES="
for /r "%SRC%" %%f in (*.cpp) do set "CPPFILES=!CPPFILES! "%%f""

echo [build] compiling...
"%MSVC%\bin\Hostx64\x64\cl.exe" /nologo /c /EHsc /std:c++17 /O2 /W3 /utf-8 /MT /Zc:wchar_t /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0601 ^
  /I"%MSVC%\include" /I"%UCRT%" /I"%UM%" /I"%SHARED%" /I"%SRC%\BloodLib" /I"%SRC%\CacheGate" ^
  /Fo"%OUT%\\" %CPPFILES%
if errorlevel 1 ( echo BUILD FAILED & exit /b 1 )

echo [build] version resource + link...
for /d %%k in ("C:\Program Files (x86)\Windows Kits\10\bin\10.0.*") do set "KITBIN=%%k"
"%KITBIN%\x64\rc.exe" /nologo /DUNICODE /D_UNICODE /I"%UCRT%" /I"%UM%" /I"%SHARED%" /I"%MSVC%\include" /fo"%OUT%\version.res" "%SRC%\CacheGate\version.rc"
if errorlevel 1 ( echo RC FAILED & exit /b 1 )
"%MSVC%\bin\Hostx64\x64\link.exe" /nologo /MACHINE:X64 /SUBSYSTEM:CONSOLE /OUT:"%OUT%\CacheGate.exe" ^
  /MAP:"%OUT%\CacheGate.map" /LIBPATH:"%MSVC%\lib\x64" /LIBPATH:"%WINLIB%\ucrt\x64" /LIBPATH:"%WINLIB%\um\x64" ^
  "%OUT%\version.res" "%OUT%\*.obj" ws2_32.lib iphlpapi.lib advapi32.lib version.lib user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib
if errorlevel 1 ( echo LINK FAILED & exit /b 1 )

copy /y "%~dp0config\cachegate.config.xml" "%OUT%\" >nul
copy /y "%~dp0config\cached-list.config.xml" "%OUT%\" >nul
echo BUILD OK: %OUT%\CacheGate.exe
