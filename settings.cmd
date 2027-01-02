@echo off
setlocal
if not exist release\5.38.1_GPT mkdir release\5.38.1_GPT
set "net=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319"
if not exist "%net%\csc.exe" set "net=%WINDIR%\Microsoft.NET\Framework\v4.0.30319"
set "out=%~1"
if "%out%"=="" set "out=release\5.38.1_GPT\Waterdrop.Settings.exe"
"%net%\csc.exe" /nologo /optimize+ /platform:x86 /target:winexe /codepage:65001 /win32icon:drop.ico /resource:panel.xaml /resource:field.jpg /r:"%net%\WPF\WindowsBase.dll" /r:"%net%\WPF\PresentationCore.dll" /r:"%net%\WPF\PresentationFramework.dll" /r:System.Xaml.dll /out:"%out%" panel.cs
exit /b %errorlevel%
