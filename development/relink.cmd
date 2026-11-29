@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0.."
rc /nologo /fo app.res src\app.rc
if errorlevel 1 exit /b %errorlevel%
link /nologo main.obj capture.obj encoder.obj mainwindow.obj selftest.obj app.res /OUT:TimelapseStudio.exe /SUBSYSTEM:WINDOWS /LIBPATH:"build-deps\qt\lib" Qt6Widgets.lib Qt6Gui.lib Qt6Core.lib d3d11.lib dxgi.lib dwmapi.lib mf.lib mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib runtimeobject.lib windowsapp.lib user32.lib gdi32.lib shell32.lib psapi.lib
