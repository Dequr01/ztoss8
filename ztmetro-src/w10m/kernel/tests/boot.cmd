@echo off
rem boot.cmd [SERVICE...]: waits until the phone has settled, starts the services, and prints how all of them are.
rem The last program of a first start, oobe.exe, calls for AntiTheftSvc; on a busy computer only after a minute.
if "%1"=="" goto table
C:\t\svctable.exe 45 > nul
for %%s in (%*) do sc start %%s > nul
:table
C:\t\svctable.exe 100 AntiTheftSvc
