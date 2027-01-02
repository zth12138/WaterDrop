@echo off
setlocal
pushd "%~dp0"
set "OUTDIR=release\5.59_GPT"
set "OBJ=%TEMP%\Waterdrop-%RANDOM%-%RANDOM%.o"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
if not exist "%OUTDIR%" goto failed
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.58_GPT\Waterdrop.ini" copy /y "release\5.58_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.57_GPT\Waterdrop.ini" copy /y "release\5.57_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.56_GPT\Waterdrop.ini" copy /y "release\5.56_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.55_GPT\Waterdrop.ini" copy /y "release\5.55_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.54_GPT\Waterdrop.ini" copy /y "release\5.54_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.52_GPT\Waterdrop.ini" copy /y "release\5.52_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.50_GPT\Waterdrop.ini" copy /y "release\5.50_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.49_GPT\Waterdrop.ini" copy /y "release\5.49_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.48_GPT\Waterdrop.ini" copy /y "release\5.48_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.47_GPT\Waterdrop.ini" copy /y "release\5.47_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.46_GPT\Waterdrop.ini" copy /y "release\5.46_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.45_GPT\Waterdrop.ini" copy /y "release\5.45_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.44_GPT\Waterdrop.ini" copy /y "release\5.44_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.43_GPT\Waterdrop.ini" copy /y "release\5.43_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.42_GPT\Waterdrop.ini" copy /y "release\5.42_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.41_GPT\Waterdrop.ini" copy /y "release\5.41_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.40_GPT\Waterdrop.ini" copy /y "release\5.40_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.39_GPT\Waterdrop.ini" copy /y "release\5.39_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.38.2_GPT\Waterdrop.ini" copy /y "release\5.38.2_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.38.1_GPT\Waterdrop.ini" copy /y "release\5.38.1_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.38_GPT\Waterdrop.ini" copy /y "release\5.38_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\5.33_GPT\Waterdrop.ini" copy /y "release\5.33_GPT\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
if not exist "%OUTDIR%\Waterdrop.ini" if exist "release\Waterdrop.ini" copy /y "release\Waterdrop.ini" "%OUTDIR%\Waterdrop.ini" >nul
windres.exe -i drop.rc -o "%OBJ%"
if errorlevel 1 goto failed
g++.exe -std=c++11 -O2 -Wall -static -mwindows main.cpp "%OBJ%" -o "%OUTDIR%\Waterdrop.exe" -lshell32 -lgdi32 -luser32 -ladvapi32 -Wl,--nxcompat,--dynamicbase -s
if errorlevel 1 goto failed
g++.exe -std=c++11 -O2 -Wall -static -shared demo.cpp -o "%OUTDIR%\Waterdrop.Preview.dll" -Wl,--nxcompat,--dynamicbase -s
if errorlevel 1 goto failed
del "%OBJ%" 2>nul
call settings.cmd "%OUTDIR%\Waterdrop.Settings.exe"
if errorlevel 1 goto failed
copy /y "使用说明.txt" "%OUTDIR%\使用说明.txt" >nul
if errorlevel 1 goto failed
echo Built Waterdrop 5.59 in %OUTDIR%
popd
endlocal
exit /b 0
:failed
if exist "%OBJ%" del "%OBJ%" 2>nul
popd
endlocal
exit /b 1
