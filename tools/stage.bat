@echo off
rem Stages the QuadPyro stand-in in ..\out\deploy for deploy (quadbuild\tools\deploy.bat quadpyro <this folder>).
rem Run build.bat first. Game data (HOG/PIG) is never staged: the user copies it on the test box.
setlocal
set SRC=%~dp0..\out
set DST=%~dp0..\out\deploy
if exist "%DST%" rmdir /s /q "%DST%"
mkdir "%DST%"
copy /y "%SRC%\quadpyro.exe" "%DST%\" >nul
if errorlevel 1 (
  echo STAGE FAILED: quadpyro.exe
  exit /b 1
)
copy /y "%SRC%\build.log" "%DST%\" >nul
copy /y "%~dp0runbench.bat" "%DST%\" >nul
echo STAGE OK: %DST%
dir /b "%DST%"
endlocal
