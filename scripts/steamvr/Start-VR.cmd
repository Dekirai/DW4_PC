@echo off
setlocal DisableDelayedExpansion
cd /d "%~dp0" || exit /b 1
rem Set the folder containing sys and files in VR-Data.txt, or use DW4_VR_DATA.
if not defined DW4_VR_DATA if exist "VR-Data.txt" set /p "DW4_VR_DATA="<"VR-Data.txt"
if not exist "%DW4_VR_DATA%\sys\boot.bin" goto missing
if not exist "%DW4_VR_DATA%\files\" goto missing
if not exist "openvr_api.dll" goto incomplete
if not exist "input\actions.json" goto incomplete
if not exist "input\bindings_oculus_touch.json" goto incomplete
set "client=DW4_PC.exe"
if not exist "%client%" set "client=DW4_PC_VR.exe"
if not exist "%client%" goto incomplete
set "DW4_VR_MODE=steamvr"
if not defined DW4_VR_UNITS_PER_METRE set "DW4_VR_UNITS_PER_METRE=8"
set "cards=VR-Cards"
set "stage="
if /i "%~1"=="quick" (
    set "cards=VR-Quick-Cards"
    set "stage=--stage dng101b1"
)
if not exist "%cards%\" mkdir "%cards%"
if not exist "%cards%\" goto incomplete
echo Connect Virtual Desktop, start SteamVR and wake both Touch controllers.
echo First person. F6 changes view, F7 toggles the virtual screen, F8 centres.
echo Press A to start. Choose Online with the stick and A. A on a text field opens the keyboard.
echo Hold the right stick button for 0.6 s for F1. Choose Display - VR comfort.
echo Turn your wrist like a watch. Left shows HP and MP, right shows the minimap.
echo Left stick walks, click to pause. Right stick turns and changes weapons.
echo Move either grip about 20 cm to strike. Right trigger attacks, left trigger guards.
echo Right B jumps during play. In menus A confirms, B goes back. Left grip for Disk, right grip for Tech.
"%client%" --data "%DW4_VR_DATA%" --card-dir "%~dp0%cards%" %stage%
if not errorlevel 1 exit /b 0
echo.
echo Check SteamVR and keep the game window in the foreground.
echo The headset and the game must use the same GPU.
pause
exit /b 1
:missing
echo Set the path to your extracted disc in VR-Data.txt without quotes.
echo The folder must contain sys and files.
pause
exit /b 1
:incomplete
echo Extract the complete prototype to its own writable folder.
pause
exit /b 1
