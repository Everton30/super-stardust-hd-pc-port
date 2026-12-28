@echo off
rem Faz a versao do Steam Deck neste PC, a partir do jogo ja preparado. Abra com dois cliques.
rem Aqui so se procura o Python. O trabalho e feito por ferramentas\steam_deck.py.
setlocal
cd /d "%~dp0"
title Super Stardust HD Everton1989 - versao do Steam Deck
chcp 65001 >nul
set "PYTHON="
call :procurar "%SystemDrive%\"
call :procurar "%LocalAppData%\Programs\Python"
call :procurar "%ProgramFiles%"
if not defined PYTHON for /f "delims=" %%P in ('where python 2^>nul') do call :testar "%%P"
if not defined PYTHON for /f "delims=" %%P in ('where py 2^>nul') do call :testar "%%P"
if not defined PYTHON goto sem_python
"%PYTHON%" "ferramentas\steam_deck.py"
goto fim

:sem_python
set "FALTA=Falta o Python 3.10 ou mais novo. Baixe em https://www.python.org/downloads/ e tente de novo."
echo %FALTA%

:fim
echo.
pause
exit /b

:procurar
pushd "%~1" 2>nul
for /d %%D in (Python3*) do call :testar "%%~fD\python.exe"
popd
exit /b

:testar
if not exist "%~1" exit /b
"%~1" -c "import sys; sys.exit(sys.version_info < (3, 10))" >nul 2>&1
if not "%errorlevel%"=="0" exit /b
set "PYTHON=%~1"
exit /b
