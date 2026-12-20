@echo off
rem Builds the add-on build\vice-real-phone.addon64, the program build\vice-phone-link.exe and the self-test.
rem "build.cmd test" also runs the self-test. It needs the add-on version of ReShade's dxgi.dll in RESHADE_DLL, Python and ffmpeg.
setlocal
cd /d "%~dp0"
if not defined VSCMD_VER call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build\test mkdir build\test
set RS=/external:I third_party\reshade\include /external:I third_party\reshade\imgui /external:W0
cl /nologo /c /O2 /MT /W3 /Fobuild\ src\barrier_slot.c || exit /b 1
rc /nologo /fo build\font.res src\font.rc || exit /b 1
cl /nologo /LD /O2 /MT /EHsc /std:c++20 /DNOMINMAX /W4 %RS% /Fobuild\ /Febuild\vice-real-phone.addon64 src\real_phone.cpp build\barrier_slot.obj build\font.res user32.lib gdi32.lib winmm.lib /link /IMPLIB:build\real_phone.lib || exit /b 1
cl /nologo /O2 /MT /EHsc /std:c++20 /DNOMINMAX /W4 /Fobuild\ /Febuild\test\fake_phone.exe tests\fake_phone.cpp d3d12.lib dxgi.lib user32.lib || exit /b 1
cl /nologo /O2 /MT /EHsc /std:c++20 /DNOMINMAX /W4 /DRUNNER_D3D /Fobuild\ /Febuild\test\fake_phone_runner.exe tests\fake_phone.cpp d3d12.lib dxgi.lib user32.lib || exit /b 1
cl /nologo /O2 /MT /EHsc /std:c++20 /DNOMINMAX /W4 /Fobuild\ /Febuild\test\unit.exe tests\unit.cpp build\font.res user32.lib gdi32.lib || exit /b 1
cl /nologo /O2 /MT /EHsc /std:c++20 /DNOMINMAX /W4 /Fobuild\ /Febuild\vice-phone-link.exe src\phone_link.cpp ws2_32.lib ole32.lib mfplat.lib mfuuid.lib wmcodecdspuuid.lib || exit /b 1
cl /nologo /O2 /MT /EHsc /std:c++20 /W3 /D_CRT_SECURE_NO_WARNINGS /Fobuild\ /Febuild\test\adb.exe tests\fake_adb.cpp || exit /b 1
if /i not "%~1"=="test" exit /b 0
if not defined RESHADE_DLL echo Set RESHADE_DLL to the dxgi.dll of ReShade in the folder of your game runner.& exit /b 1
copy /y "%RESHADE_DLL%" build\test\dxgi.dll >nul || exit /b 1
copy /y build\vice-real-phone.addon64 build\test\ >nul || exit /b 1
rem fake_phone_runner.exe uses the Direct3D version of the runners (the D3D12 folder beside dxgi.dll).
if not exist build\test\D3D12 mkdir build\test\D3D12
for %%I in ("%RESHADE_DLL%") do copy /y "%%~dpID3D12\D3D12Core.dll" build\test\D3D12\ >nul || exit /b 1
python tests\run.py || exit /b 1
