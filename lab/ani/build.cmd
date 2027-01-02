@echo off
setlocal
pushd "%~dp0"
set "OUTDIR=..\..\release\5.37_ANI_Lab"
set "OBJ=%TEMP%\WaterdropAniLab-%RANDOM%-%RANDOM%.o"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
if not exist "%OUTDIR%" goto failed
windres.exe -i drop.rc -o "%OBJ%"
if errorlevel 1 goto failed
g++.exe -std=c++11 -O2 -Wall -static -mwindows main.cpp "%OBJ%" -o "%OUTDIR%\Waterdrop.exe" -lshell32 -lgdi32 -luser32 -ladvapi32 -Wl,--nxcompat,--dynamicbase -s
if errorlevel 1 goto failed
del "%OBJ%" 2>nul
set "net=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319"
if not exist "%net%\csc.exe" set "net=%WINDIR%\Microsoft.NET\Framework\v4.0.30319"
"%net%\csc.exe" /nologo /optimize+ /platform:x86 /target:winexe /codepage:65001 /win32icon:..\..\drop.ico /resource:panel.xaml /r:"%net%\WPF\WindowsBase.dll" /r:"%net%\WPF\PresentationCore.dll" /r:"%net%\WPF\PresentationFramework.dll" /r:System.Xaml.dll /out:"%OUTDIR%\Waterdrop.Settings.exe" panel.cs
if errorlevel 1 goto failed
copy /y "使用说明.txt" "%OUTDIR%\使用说明.txt" >nul
if errorlevel 1 goto failed
echo Built Waterdrop 5.37_ANI_Lab in %OUTDIR%
popd
endlocal
exit /b 0
:failed
if exist "%OBJ%" del "%OBJ%" 2>nul
popd
endlocal
exit /b 1

