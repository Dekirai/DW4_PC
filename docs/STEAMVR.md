# SteamVR on Windows

**SteamVR is experimental. It has only been tested on Meta Quest 2 via Virtual Desktop.**
The Windows download includes VR for one seated player with two Touch controllers.
The normal game and VR share your saves, account and settings.

## Try it on a Quest 2

1. Set up your game data in DW4_PC.exe once. Connect to Virtual Desktop, start SteamVR and check both controllers.
2. Hold **Shift** as you start DW4_PC.exe, or run `DW4_PC.exe --vr`. For a permanent shortcut, append a space and `--vr` after the closing quote of its Target. Launch normally to use the monitor.
3. Sit facing forward. Press **F8** to centre. During gameplay you see through the character's eyes. The camera height setting adjusts the eye height relative to your form. **F6** switches between first and third person. **F7** toggles the virtual screen. The title, scripted scenes, unsupported camera sequences and F1 use that screen automatically.
4. Use controlled strokes with room around both hands. Keep the straps on. The physical tracking origin is seated. Leaning moves the viewpoint, walking uses the left stick. SteamVR supplies the lens field of view.

## Touch controls

| Input | Effect |
| --- | --- |
| Left stick | Walk relative to the headset in first person, navigate menus |
| Left stick press | Start or pause |
| Left Menu button | Open or close F1 when SteamVR passes this button to the game |
| Right stick left or right | Snap, smooth turning or off. Defaults to a 30 degree turn per flick |
| Right stick up or down | Flick up for the next weapon or down for the previous one. Let the stick centre between changes. In the lobby, down opens fast travel when available. |
| Right stick in menus and quick panels | Directional navigation |
| Right stick click | Tap for Z, hold for 0.6 seconds to open or close F1 |
| Deliberate swing with either hand | Attack in a field or dungeon. Move the grip about 20 cm and briefly settle between strokes |
| Right index trigger or A | Attack, shoot, hold to charge, confirm or interact |
| Left index trigger | Guard or cancel |
| Right B | Jump while moving or standing. Back in menus |
| Left X / Y | Alternate jump / Y action |
| Left / right grip | Disk / technique panel |

The equipped weapon follows the tracked hand. A swing sends the usual attack input. Attacks follow the viewing direction even while moving backwards. Movement, range, pickups, timing, damage and hit detection use the normal combat rules. SteamVR's dashboard suspends the Touch controls. If a binding is missing, check the selected controller profile and the **DW4 Touch controllers** binding in SteamVR.

## Title and login

At **Press Start**, press A or squeeze the right trigger, then release it. Move either stick down twice to **Online** and confirm. In **Log in**, select the user name or password field with A to open the on-screen keyboard. Move the stick to a key, press A to type, X to delete, Y to change case or B to finish the field. The left stick click also works at Start prompts. The login panel takes priority over F1.

## VR comfort

Hold the right stick button for 0.6 seconds, then choose **Display > VR comfort**. The controller menu opens by default in SteamVR. The left Touch Menu button also works if your SteamVR binding provides it. Use the left stick to navigate, A to confirm and B to go back. Left stick click still pauses the game. Changes are local to this player and saved in the [vr] section of settings.ini when you close F1. The desktop game uses its usual controls.

* **Status on left wrist** and **Map on right wrist** start enabled. Raise the hand into view and turn it like a watch for a moment. Lower it to hide the panel. Turn either option off to keep that display in view. Losing tracking also restores the fixed display for that hand.
* The map follows the **Global minimap** setting, including its filters. Turning the global map off keeps the original dungeon map. The left wrist shows current HP, MP and level during play. The status panel follows the game's own visibility.
* **Snap** turns once per flick. Set the angle from 15 to 90 degrees. Release the stick before turning again.
* **Smooth** turns while you hold the stick. Set full-stick speed from 30 to 180 degrees per second. The default is 90. Push the stick partway for finer control.
* **Off** disables horizontal Touch turns. Looking around with the headset and vertical weapon selection still work. Return the stick to centre after opening a menu or changing modes.
* **HUD size** scales the status display from 75 to 125 percent. **HUD vertical offset** moves it down or up by up to 20 percent of its height. Positive values move it up. Both keep the same stereo depth.
* Turn **Swing attacks** off to wave without triggering attacks. A and the right trigger still attack. **Reset VR comfort** restores these settings without changing camera height, bindings or saves.

The original HUD sits just below your line of sight. During stereo gameplay the PC window mirrors the left eye. Desktop-only overhead labels and enemy health overlays are hidden on that mirror. The virtual screen still uses the desktop layout. Some areas have missing backs or ceilings beyond the original camera's range. VR uses the equipped game model, so custom model replacements may look different from the desktop view.

During online and LAN play, other players can see a headset icon beside your name and your Digimon looking around, leaning and moving each arm. The game shares head and controller poses relative to the seated origin up to 20 times per second while you are in the world. Room coordinates stay on your PC. Opening the SteamVR dashboard or switching to the flat panel suspends sharing. A lost controller returns its arm to the game's animation. Tracking expires after 450 ms without an update.

All 17 forms work on receiving clients with or without a headset. Elbows follow the proportions of the Digimon. The usual player visibility and name display settings apply. Revivals, knockdowns and game gestures can temporarily take priority over tracking. To check online play, join the same area with another account and wave one hand. Check the other arm, weapon and name independently, then open the SteamVR dashboard and confirm the normal pose returns.

The default eye resolution is 65% of SteamVR's recommendation per dimension, capped at 1728 pixels on the longer side. In standalone builds, DW4_VR_RESOLUTION accepts 0.5 to 1.3 to override the automatic scale. The local launcher also accepts a manual scale in that range. The latest timing summary is in dw4-vr-performance.txt in the working directory. It records frame delivery, tracking, focus and sampled GPU times when available. It cannot measure wireless or headset latency.

For standalone builds, DW4_VR_UNITS_PER_METRE changes physical scale, default 8. DW4_VR_VIEW=third starts the chase camera. If the view stays on the virtual screen, press F7 once and exit any story dialogue. If SteamVR cannot display the scene, check that it and the game use the same GPU.

## Combat and wrist controls

The combat bearing follows your headset when a strike starts and when you release a fully charged attack. You can keep walking backwards or sideways. Turning after a pistol shot has started leaves that shot on its original course.

| Action | Touch controls |
| --- | --- |
| Guard | Cross tracked wrists in front of your chest and hold briefly. Separate them to release. |
| Draw a weapon by hand | Hold a hand at the left hip for slot 1 or right hip for slot 2, then draw upward. Reach to either shoulder and pull forward for slot 3. |
| Aim guns | Enable **Aim guns by hand** and point the firing controller up or down by up to 30 degrees. **Gun aiming guide** shows the firing angle. Level shots can still use aim assistance. If tracking drops out, aim with your headset. |
| Choose a firing hand | Enable **Shoot with either hand** and hand aiming. Hold the other trigger as you release the first to switch hands after cooldown. Release it early to cancel. Both guns share the usual attack rate. Cross your wrists to guard. |
| Open the Digivice | Raise a wrist and press X. Move the right stick left or right to change pages, up or down to scroll. Touch the two controllers together gently to advance a page. B closes the panel. |
| Map | Enable Global minimap. While viewing the right wrist, hold both grips and move your hands apart. Keep both grips down to zoom or use the right stick. Overlapping floors share one surface. |
| Inspect | Move the right stick vertically or press A to cycle through three weapons, Core and Board. Rotate the aiming hand. Cores and Boards use badges with socket indicators. |
| Training | In the Home Server, extend a hand, pause, then swing. Check reach, distance, speed, angle and duration. A accepts the recommended settings and X repeats the test. |
| Disk or Tech | Tap the left grip for Disks or the right grip for Techs. Move the right stick up or down in the list. A confirms. Tap the same grip again to close. Releasing the grip alone does nothing. |
| Cast or interact | With a technique selected, hold the main hand near the chest, then extend it. The same movement accepts a reachable talk or item prompt. Hit switches and boxes with a swing. Follow ordinary exit and story requirements. |
| Pick up loot | With **Reach to interact** enabled, stand by an item until its name appears. Hold your main hand low in front of you for about a fifth of a second, then lift it about 20 cm. The item must fit in your inventory or overflow bank. You can also use A or the attack trigger. |

Your Digivice has status and inventory pages. Online, press A to refresh quests or friends, or to request a private mail preview. A mirrored monitor also shows the preview. Leaving the mail page clears it. For an incoming party invitation, A accepts and X declines. Menus do not pause a shared battle.

## Playing with others

In a shared online area, extend the right hand and squeeze its grip to mark a target, an exit or a point ahead. F4 does the same on a keyboard. A marker lasts five seconds. Wave with the right hand, bring both hands together at chest height for a heart or raise both hands to cheer. Tracked teammates can high-five, shake hands, bump fists or cheer together. Other clients see the reaction even without a headset.

Voice is off until you enable it in Audio or VR comfort. Both players need voice enabled. Hold the left grip near your mouth or hold F10 to speak. Release to stop. Sound follows the teammate's location. Party voice limits sending and receiving to party members in the current group. The server relays live audio during the shared visit and does not store it. Public lobbies do not carry voice.

## Visual settings

Turn on **Show body** to see your Digimon's arms and body when you look down. The headset hides the local head and jaw. The mirror, shadow, spectator camera and other players still see the complete character. Try the mirror while standing still in the Home Server. It closes when you move.

You can turn on a movement vignette and boss introductions. Adaptive resolution lowers pixel count under sustained GPU load and raises it more slowly as load falls. Spectator view renders an extra third-person camera for the monitor and costs additional GPU time. For a first performance test, leave spectator view off.

## Build and verification

Follow the normal Windows build instructions in a separate build tree. Use the [Valve OpenVR SDK v2.18.4](https://github.com/ValveSoftware/openvr/releases/tag/v2.18.4) at commit 89a78f2224fae83a99334ee87609be92daed17f1. Set DW4_STEAMVR=ON and DW4_OPENVR_SDK to its root. The default path is build/openvr under the checkout. Plain source builds default to OFF. The Windows release script enables it. The local prototype uses DW4_LOCAL_TEST_ONLY=ON and DW4_ONLINE_DEV=ON. Keep the output separate from release packaging.

With BUILD_TESTING=ON, build dw4_game and the VR test targets. The Windows release uses DW4_VR_ADDON=ON to embed the Valve runtime and Touch bindings. The game prepares them in a per-user cache only when requested. Standalone development builds without that option use the DLL and input directory next to the executable.

For a reproducible synthetic run in PowerShell, using your own disc path in DW4_VR_DATA, run the following from the build directory.

```powershell
.\dw4_vr_camera_tests.exe
.\dw4_vr_swing_tests.exe
.\dw4_vr_avatar_tests.exe
$env:DW4_VR_TEST_HANDS = '1'
$env:DW4_VR_TEST_SWING = '501'
$env:DW4_VR_MODE = 'preview'
$env:DW4_VR_DUMP = 'eye'
$env:DW4_VR_DUMP_FRAME = '510'
$env:DW4_GL_CHECK = '1'
.\dw4_game.exe --data "$env:DW4_VR_DATA" --stage dng101b1 --smoke-test 510 --screenshot monitor.bmp
```

Check eye-left.png and eye-right.png for parallax and the held weapon. With the synthetic stroke starting at frame 501, check player0 for SQ_ATCK1 at frame 510. Unset DW4_VR_TEST_SWING and repeat for SQ_WAIT. In preview only, set DW4_VR_TEST_X, Y, Z (metres) or DW4_VR_TEST_YAW, PITCH, ROLL (degrees), each with the same DW4_VR_TEST_ prefix, to move the synthetic headset after the initial centring pose. Set DW4_VR_TEST_HANDS=1 and DW4_VR_TEST_TURN=1 for one second of full right stick starting at preview frame 500. Use -1 to turn left. Set DW4_VR_TEST_HANDS=1 and DW4_VR_TEST_WRIST=1 (left), 2 (right) or 3 (both). For the map, also set DW4_DEV_SETTINGS to an INI with [minimap] enabled=1. For a controller test on stagis10, set DW4_VR_TEST_MENU=1 for F1 through frame 310 or 2 with DW4_TITLE_ONLINE=1 for Start and Online through frame 1190. Value 3 tests input on an already-open, logged-out loopback login screen using an empty profile. Preview never opens SteamVR. Hardware checks must still cover display orientation, tracking, comfort, controller focus, performance and headset reconnection.
