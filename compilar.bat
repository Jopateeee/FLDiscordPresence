@echo off
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto semvs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -find Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`) do set "CMAKE=%%i"
if not defined CMAKE goto semvs
"%CMAKE%" -S . -B build -A x64 || goto erro
"%CMAKE%" --build build --config Release || goto erro
echo.
echo PRONTO! O plugin esta em build\DiscordPresence_artefacts\Release\VST3
pause
exit /b 0
:semvs
echo Instale o Visual Studio Community com "Desenvolvimento para desktop com C++".
pause
exit /b 1
:erro
echo.
echo Deu erro. Copie as mensagens acima e mande no chat.
pause
exit /b 1
