@echo off
rem services.cmd NAME...: starts the services, gives them 15 seconds, and says how each is: what "sc start"
rem returned, the state, and the exit code.
for %%s in (%*) do call :start %%s
ping -n 16 127.0.0.1 > nul
for %%s in (%*) do call :look %%s
exit /b 0
:start
sc start %1 > nul
set r_%1=%errorlevel%
exit /b 0
:look
set s=none
set e=
for /f "tokens=1,3,4" %%a in ('sc query %1') do call :line %%a %%b %%c
call echo %1: start %%r_%1%%, %s% %e%
exit /b 0
:line
if "%1"=="STATE" set s=%3
if "%1"=="WIN32_EXIT_CODE" set e=%2
exit /b 0
