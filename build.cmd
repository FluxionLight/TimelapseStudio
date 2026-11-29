@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
rc /nologo /fo app.res src\app.rc
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++20 /Zc:__cplusplus /permissive- /EHsc /MD /utf-8 /O2 /DQT_NO_DEBUG /DQT_NO_KEYWORDS /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"build-deps\qt\include" /I"build-deps\qt\include\QtCore" /I"build-deps\qt\include\QtGui" /I"build-deps\qt\include\QtWidgets" /I"C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\cppwinrt" src\main.cpp src\capture.cpp src\encoder.cpp src\mainwindow.cpp src\selftest.cpp app.res /link /OUT:TimelapseStudio.exe /SUBSYSTEM:WINDOWS /LIBPATH:"build-deps\qt\lib" Qt6Widgets.lib Qt6Gui.lib Qt6Core.lib d3d11.lib dxgi.lib dwmapi.lib mf.lib mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib runtimeobject.lib windowsapp.lib user32.lib gdi32.lib shell32.lib psapi.lib
