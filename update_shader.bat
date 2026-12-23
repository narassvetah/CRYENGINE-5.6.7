@echo off
cd /d "%~dp0"
echo === BloodHit: shader update ===
where py >nul 2>nul && (py update_bloodhit_shader.py --apply) || (python update_bloodhit_shader.py --apply)
echo.
echo Finished. Read the lines above, then press any key.
pause >nul
