@echo off
rem Proxy Menu - baut aus dem Quellcode und packt das Zip
rem Alles, was im Fenster steht, landet auch in bauen-log.txt
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Transcript -Path '%~dp0bauen-log.txt' -Force | Out-Null; try { & '%~dp0werkzeuge\bauen.ps1' } catch { Write-Host $_ -ForegroundColor Red; Write-Host $_.ScriptStackTrace }; Stop-Transcript | Out-Null"
echo.
echo Alles steht auch in bauen-log.txt (in diesem Ordner).
echo Taste druecken zum Schliessen.
pause >nul
