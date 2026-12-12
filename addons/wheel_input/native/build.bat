@echo off
rem Builds the force feedback library into ..\bin. Needs Visual Studio with C++. Close Godot first.
rem "build.bat test" builds and runs the tests on a simulated wheel instead.
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
	echo Visual Studio with C++ not found.
	exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build mkdir build
set FLAGS=/nologo /std:c++17 /O2 /MT /EHsc /W4 /Fobuild\
set LIBS=dinput8.lib dxguid.lib user32.lib ole32.lib

if "%1"=="test" (
	cl %FLAGS% test\test.cpp src\wheel_motor.cpp src\wheel_motor_directinput.cpp /Febuild\test.exe /link %LIBS% || exit /b 1
	build\test.exe
	exit /b
)
cl %FLAGS% /LD src\*.cpp /Febuild\wheel_motor.dll /link %LIBS% || exit /b 1
copy /y build\wheel_motor.dll ..\bin\ >nul || exit /b 1
echo Done, bin\wheel_motor.dll is new.
