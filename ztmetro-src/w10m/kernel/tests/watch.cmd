@echo off
rem watch.cmd SERVICE TIMES: starts a service and says every ten seconds how it is.
sc start %1 > nul
for /l %%i in (1,1,%2) do call :look %1 %%i
exit /b 0
:look
ping -n 11 127.0.0.1 > nul
for /f "tokens=1,3,4" %%a in ('sc query %1') do if "%%a"=="STATE" echo %2: %%c
exit /b 0
