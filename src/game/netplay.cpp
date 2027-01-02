#include "netplay.hpp"
#include "dw4/save_data.hpp"

#include "online/cpu_gate.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h> // (linked in CMakeLists.txt: dw4_game, dw4_netplay_tests)
using socket_handle = SOCKET;
#define DW4_INVALID_SOCKET INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_handle = int;
#define DW4_INVALID_SOCKET (-1)
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>

namespace dw4::game {
namespace {

// The LAN protocol. 53 (release 0.4.0, with the online protocol 63): the start message carries the host's play rules
// (Cheats::play_rules) after the loading zone mode, and a pad may carry the aim help's bit (pad_button::aim), which a
// build of 52 would take for a held button. The new fights and windows compute other steps from the same pads.
// 52 (development build): the message kGesture, a player's gesture for the others:
// u8 slot | u8 op | u8 gesture | u64 frame it starts or stops at (GestureMessage). The host passes a guest's on to the other
// guests, hence the slot, as in kInput. Drawing only.
// 51 (release 0.3.2, with the online protocol 61): the simulation's repairs (Engine::repairs) hold in
// every step, where a build of 50 (0.3.0 and 0.3.1) goes on without them on the same pads: the last boss's mechas walk to
// another place and an enemy's drop lies elsewhere. So the two refuse each other by the hello (lan_hello_problem). Nothing
// on the wire changed.
// 50 (release 0.3.0, with the online protocol 59): the X-Data shop asks a price that follows only from
// the boosts bought before (dw4/engine/boost_price.hpp) and sells several points at once, where a build of 49 (0.2.9 and
// 0.2.10) asks its old price for one point. On the same pads the two would part, and nothing would say so: the state
// fingerprints of a LAN game hold neither X-Data nor boosts. So the two refuse each other by the hello
// (lan_hello_problem). Nothing on the wire changed.
// 49 (release 0.2.9, with the online protocol 57): shared favorite input and persistent weapon mods.
// 47 (release 0.2.6, with the online protocol 55): the Appraisal Keeper opens a menu of three lines
// (Appraise / Fuse Weapons / Buy a Loot Box, weapon_fusion.cpp and loot_box.cpp, docs/SEAMLESS.md 9.1.6) where a build of 46
// opens the old appraisal list at once, so the same pads would appraise there and fuse or buy here; the two refuse each
// other by the hello (lan_hello_problem). Nothing on the wire changed (the box number rides in the snapshot's player slot).
// 46 (release 0.2.5, with the online protocol 54): the simulation plays two things differently on the same
// pads. The dungeon floor map moves and opens its cursors (the original's two map classes, docs/ROUND_FIX_MAP_NOTES.md 8.2), so
// a build of 45 parts from it at the first floor map; and the start weapons break and sell while every form keeps a weapon it
// can use (GameSystem::device_may_leave, docs/ROUND_WEAPON_NOTES.md 3), which a build of 45 refuses in the same menu. The two
// refuse each other by the hello (lan_hello_problem). Nothing on the wire changed.
// 45 (round pause loadout, with the online protocol 52): START > Equipment > Weapon Slot is the Digi-Lab's
// loadout (subwnd.cpp SlotWindow in mode 0: "Equip Weapon Unit." / "Edit Slot" / "Remove Equipment", the Device Folder
// list with the swap between sockets, the weapon package loaded at once), and its later stages add the disks' Break and
// the Device Folder's quick equip; a build of 44 walks the original's pause Weapon Slot (the reorder cursor) on the same
// pads, so the two would part at the first such menu and refuse each other by the hello (lan_hello_problem). Nothing on
// the wire changed.
// 44 (round det51, with the online protocol 51): the simulation's math is dw4::sim on every platform (the
// original's MSL routines and the Gekko arithmetic, no host libm), so a PC and an Android device play the same session; a
// build of 43 (0.2.1 and earlier: the PC's host libm, Android's own hello tag) would part from it, so the two refuse each
// other by the hello (online/cpu_gate.hpp lan_hello_problem, lan_rejection_text), nothing else on the wire changed.
// 54 (0.5.0): the host's whole randomizer run in START.
// 55 (0.6.0): Ultimate and timed runs.
// 56: visiting enemy families score in Undead Yard (online 66).
// 57: boat and train shortcuts change the destination of a stage exit (online 67).
// 58: Randomizer rules. Optional kVrPose (slot u8 followed by kVrBytes)
// has no simulation frame. Peers without it ignore unknown framed messages.
constexpr std::uint32_t kProtocol = 58;
// 47: // 43 (round 50): the start message's loading zone mode may be 2, the zone table's rule 2 (any arrangement within an area; 1 stays the round 48 rule), which a build of protocol 42 would play with rule 1; 42 (round 48, the first phase of the online / PC feature package joined: one plain save file per slot, GC save import, Discord Rich Presence, name tags, local achievements, the randomizer): the start message carries the host's randomizer seed and its enemy and loading zone modes (SessionStart::rand_seed / rand_enemies / rand_zones), the snapshot's cheats too, so every machine plays the host's randomizer; a session shares only each owner's Digimon World 4 save (B2-GDJE-NDMWSaveData.gci of slot A) instead of every file in the card folder, so the session cards' free blocks no longer count other games' files and no other file leaves the PC; a generator whose wave starts again spawns from its first point again (round 47's 1:1 finding); 41 (round 46, motion and load model parts A and B joined): motion: an ACTION combiner state keeps the original's clock (igAnimationState speed +0x38 and base +0x40, time = ((t >> 18) * speed) << 18 + base, 801D3628); a MOTIONSET state not evaluated yet starts again at every combiner update (801CFFB4 0x801D00D0..0x801D0164: time 0 and the fade start at that update) until the traversal's evaluation (801D0C14) or the motion phase's update (802F0EB0) marks it evaluated, so a clip set while its actor is culled or before the stage's first picture starts (and its fade and WAITCHECK 'M' count) from the actor's first traversal; MOTIONSET's 'S' in field 3 freezes the combiner's first state (letter 1, 0x802F12C0) or the new clip (letter 2, 0x802F1370) at speed 0 and the motion phase gives the last state the node clock's scale again (0x802F108C), so n_leomon's KYRO01 (staggf03) and f_apocaly's ACTN05 (stagBS01) hold their first picture; WAITCHECK 'M' compares the state time unsigned (0x802F03A8); load model part A: the CRI servers' pass of the next retrace runs after the frame's managers and before the movie player (Engine::update_managers), as the original's ADXT and file server threads run at the retrace before the frame's update (8029D434 / 8029D3DC at priorities 12 / 14 after VIWaitForRetrace): a stream started anywhere in an update - a delivery, start.lua / first.lua, the demo, a manager - is first read in the next field (the hold CriStreams::Handle::hold is gone; such streams read a field earlier on the drive's clock), a PLAYING counts from the next update (ISREADY / ISALLREADY a field later where the first read did not move, e.g. a drive still busy at a stage start), the entries' update (802F53B8) sees the statuses of the pass before it; the decoder takes the input SJ's chunk up to the ring's end and its 36-byte extra area and the output's free chunk up to its end, capped at the unit (80290520 / 80293E5C / 80290838), a one-shot's last frame puts out only the file's samples, and the renderer moves the least of the ARAM ring's free chunk up to its end and the output's data up to its end and extra area (802A6DF8), so refills split at the rings' ends as in the original; load model part B: the stage loader's loading thread follows the original's work on each file's content (Engine loader_work: the steps of igIGBFile::readFile 800528DC in file order - type metadata, directory entries, reference index, making the objects, the object pass through the reader's 128 KB buffer, the memory blocks read in place, the passes after the last byte - fitted to Dolphin hooks on each step) instead of the r29 chunk statistics (chunk_extra / LoaderCost); it takes a chunk up at its first look after the server pass marked it done, on the grid of its 16666666 ns sleeps from its request (802A9DC4 sleeps, it does not wait for the retrace), works around the main thread's window after each retrace and asks for the next chunk, which the next server pass issues; a file is routed in the update after the work after its last chunk ends; the long updates of state 5 and start.lua are refitted to 14 Dolphin loads (Engine::loader_register_cost / loader_start_cost) (replays differ); 40 (round 44, timing, logic and audio joined): a stage change runs the original's module reload (80021944 -> 8028A87C) after NEXTSTAGE's frame: the module resets at its start (every manager's RAMs, the messenger, the demo, the movies, beCri's effect off and stage bank unload), no update and the last picture for its whole fields, then the update with the descriptor request, its world clock sample late by the rest of a field; the reload's length is fitted to 16 Dolphin reloads (0.448 fields + 0.753 / 1000 DB objects + 0.656 / 1000 other memory blocks + 0.166 / 1000 other objects), a field shorter than the old teardown update (the descriptor read after a teardown on the original's field in 15 of the 16; the stages themselves still load off by the chunk model, the title 3 fields early); a movie's frames start on time once the codec has the last but one picture, so a skip in its last frames changes the stage a field earlier; a transform recorder's world matrix is the original's product of the modelview stack top and the traversal's inverse view (801DE9C0: 80128690 with +0xA4, the inverse 8012A92C of the camera's view; every transform and model node pushes its local matrix times the top through 80128690 from the view, 801DC85C / 8030FAA4), so a MOVERL JOINT follower (the stag0203 train) and its riders carry the original's rounding noise (rotation 1e-9..1e-7, translation up to 5e-5) and their land / wall queries follow the original bit for bit; the model turn basis 801292D4 calls the DOL's MSL sin / cos (the same singles as the host libm for every float angle up to 2^19 pi / 2, now independent of the host); the messenger's delivery pass runs before the stage loader like the serial scheduler's modules (80304C58 before 802F8A64), so start.lua / first.lua and the loader's sends follow the frame's pass (a delay-0 post of a stage script arrives a frame later); the CTRLITEM folders (SYSctlDeviceFolder / DiskFolder / FlagFolder / Bit) send GAMERAM CTRLITEM and read the answer from the message object (80306A1C / 80306B00), so its bool is what the soft reset's unchecked read finds; a stream that a delivery of the messenger's pass or the stage loader's scripts (start.lua / first.lua) start ahead of the step's CRI server pass waits for the next field's pass (the original's ADXT / file server threads run at the retrace before the frame): its first read, PLAYING and ISREADY a field later (joined: the step runs the module reload's covered fields, then the pads, the clock, beSystem's stage change, the camera viewer, the messenger, the loader, the CRI pass, the demo and the managers; stag0203's start.lua and posted streams read on Dolphin's fields); the SNDF tick moves the command ring's messages into the MIDI ring behind the events the last tick's pass left there and drains it; a request's track pass during the drain (803C5734) plays in the same tick, the tick's own pass after the drain (803C3820) leaves its notes for the next tick (803C37A8..803C381C): the second note of 0xA9010A00 starts one AX frame later and GETSTATUS reports no voice in between; three players' camera centre divides by 3 (fdivs 0x802F2CFC / 0x802F45DC), bit capsules update only while _isOnCtrl (80309168) and run end_g_000bcaps.lua on every update without a player (0x8034ED10) (replays differ); 39: the movie's 38 joined with main's 38 (r42resid; both below): every field runs the CRI servers once on its VI time (in a frame that updates after the stage loader's update and before the messenger, the demo and the managers; in a field a movie frame covers, the open's and the codec's retrace waits, after the open's check of the pass before it) (the frames' clock lateness while Sofdec decodes left out), so a stream started in an update is served in the next field and the movie's open, stream, pictures and end keep their fields; STAGECTL PADINPUT DISABLE hands out the fifth pad the pad update never touches (80312138: no input and not connected), checked at each read (replays differ); 38 (movie): the movie's 37 joined with the audio's 37 (both below): the fields a movie frame covers run only the CRI server pass and the SNDF's AX frames on their retrace's VI time while the entries' fades stay with the frame's update, and the movie's sound plays through the AX mix at the DSP rate from the first AX frame at or after Sofdec's unpause (audio only); a skip or the teardown (802AF560) leaves the picture the codec took last on the screen (picture only); a beMovieInfoData list's first empty or foreign entry before the name ends the search (8031EE8C: nothing plays) and the beMovie update returns there before its end script (8031EC10), and PLAY keeps the name (0x8031F308) only once the movie layer answered LAYERCTL GETLAYERNODE and the movie has its scene, so a movie no layer takes plays without skip and end script and a file the codec cannot open plays nothing and leaves no name (802AEC7C); 38 (resid): the HITWALL step direction comes from two fused multiply-adds like 802FDA0C (0x802FDB10 / 0x802FDB14), and the wall / floor rays round like 801238E8 and 802FE7F0 (fused cross and dot products, fused hit point and position moves), so a wall slide no longer drifts a bit off the original; every module sends through one message object (808413E0) whose bool list keeps its first entry (80304618 resets only the count, 8004155C keeps the entries), and the soft reset reads that entry when SUBWND ISRUN gets no answer (stages without a status window: stag0001 returns to the title, stag0203 keeps a model's ACTION ISCOMEND 1 and stays black); the soft reset and NEXTSTAGE set the clear colour black (vtable +0x2C8, 0xFF000000); the camera path, the player input's wanted heading and the wall / floor rays compute like the Gekko (fused multiply-adds rounded once to single, frsqrte + Newton square roots, the DOL's MSL sin / cos / atan2 / asin / acos: 80128774, 8012947C / 80129134, 8012A860, 8012A92C + 8012D434 at 8034C65C, CHECKWALL's side axis through the Euler (0, pi/2, 0) matrix and its cos(acos()) push ratio, the hit distance 801F63BC, CHECKWALLFULL's turn matrix), moving collision children are tested in their vertex space (801F6050: the segment through the inverse, the hit back through the matrix), beMessenger's message objects swap at every post commit (803061BC) and delivery (80304C58) so the soft reset's unchecked bools[0] reads the object the last post or delivery left current (the port's own sends touch none), the stage loader's SOUND SEARCH / MAKEBINLIST / ISDONETRANS and DMgetCount's SUBWND ISRUN go through the messenger, the CRI servers run after the stage loader's update and before the messenger, the demo and the managers (a stream's PLAYING and SOUND ISALLREADY on the original's frame), and STAGECTL PADINPUT only changes what the pad getter 80312138 hands out (an ENABLE from the frame's demo counts for the managers after it, the pads keep their history), and a ride carries its model through 8012A92C (in place) and the paired-single 80128690 like 8030CEB0 (main had moved to 37 meanwhile); 37 (movie): the opening movie runs at 30 Hz like the original: the frame of MOVIE PLAY waits for Sofdec's open (the file's first ten sectors on the simulated drive, 802ADC8C), every later frame of the movie takes two fields (the codec's VIWaitForRetrace 802AE8B8: no update, input or new picture in the second), the player leaves its prep two server passes after its stream's first data (803E38C4), takes one picture per frame and reads PLAYEND two frames after the last (the end script follows), the frames start 0.011 field late while it decodes, so a skip's NEXTSTAGE arrives two updates later; STAGECTL PADINPUT DISABLE hands the pad readers the empty fifth pad (80312138) while the four slots keep taking the controllers (a press in the frame of the ENABLE skips the opening, a button held across it does not), the reset button's release time counts fields in the 30 Hz frames, and a MOVIE PLAY after the end script cleared the beMovie name is taken again (8031EDE4 / 0x8031EE64); 37 (audio): the SNDF's tick takes whole milliseconds off its tracks' waits (803C325C: round(us / 1000), 5 per AX frame of 4995.5 us, kept in 16.16) and a track's pass ends after any event with a delta, a delta of 0 too (803C49F4), so a sequence with waits steps on the original's ticks (GETSTATUS of its track); the audio (the AX mix at the DSP rate, the AX ucode compressor, the mirrored SNDF) adds no state; 36: SFP sound effects run through the Cri's 48 sfp entries (802F56B0: the first free entry, else the oldest of a priority not above the sound's, stopped; an entry stays until 8031D0F0 reports its sequence gone, 802F53B8) and a model of the SNDF in game time (803C325C once per AX frame: voice records, the AX voice pool with priorities and the drop callback, 803C0CC0 / 8023C9D8), so a sound effect may fail to start (play id 0) once all entries hold sounds of higher priority; SOUND ONFREEZE / OFFREEZE silence and restore the running type 4 sounds (802F68D0); the random detune comes from the C library's rand() (seed 1, 8009C1CC); 35: model sound cues run as sound subcommands (MODELCTRL SETSOUND 8030DE1C -> 80310754: delay counted with the system step from the model's next subcommand pass, the end call 803106C0 fades a type 4 sound at the next sequence start), the SE repeat guard and play ids follow; MOVIE PLAY starts the movie's sound 29 and its pictures 37 fields later (Sofdec prep), the movie and the title after it come 37 fields later; 34: GETBONEMATRIX answers only while the model's action runs (802F18A4: RAM +0x14, set by the action start 0x802F1EA8, cleared by NDSP 0x802F1CD4), so a bone follower of a model after NDSP (or before its first action) gets no answer and keeps its last matrix instead of the old bone times the current model matrix; 33: beParticleCtrl2 tests an effect's lifetime like 80312268 state 1 (0x80312374..0x803123B4): the world time minus the ParticleTimer's _timeBias against the info's lifetime, with no exception for ONFREEZE (ONFREEZE / OFFREEZE only switch _timeRunning, 0x80312900..0x80312934); the start leaves _timeBias at the last visit's value, so an effect whose timer the culling traversal did not reach in its start frame is stopped at the next update (torches restarted out of view, SkullGreymon's Dark Shot charge glow started out of view no longer appears when the camera turns to it) and a frozen effect out of view ages on; GETBONEMATRIX (802F18A4) reads the bone matrices the last traversal of the model's actors left (combiner +0x54 via 80215C38) instead of evaluating the pose at the query, so a bone follower (MOVERL ACTOR: Lucemon's ball f_luce2) stands on the last picture's bone, a frame behind, and keeps its place while the actor is culled or hidden (identities before the first traversal, 801D13DC); 32: the stage camera's traversal culls like igFrustCullTraversal (8040B3EC, 801E9AB4 / 801E97C8 / 801E8BF0 / 801E994C): a node whose igAABox bound lies outside the frustum (game camera, 1.1 guard band for "inside") is skipped with its subtree, so an actor out of view evaluates no combiner (no fade retirement, MOTIONSET bakes from the last traversal), recorders, LOD caches and NodeAnim clocks below it keep their values, and the shadow casters are culled against the light box; ParticleTimer keeps _timeRunning / _timeBias / _time (8031A0A4: the effect time of an effect started out of view counts from its first visit, ONFREEZE keeps the last visit's time; the lifetime test still counted from the start and paused for ONFREEZE until 33); 31: a script message with a delay argument (the Lua sd overloads 31 / 32, 802ECDE0 / 802ECE80 -> 803061BC) is always posted, also with delay 0, and arrives at the next frame's delivery pass (80304C58, before the managers) instead of inside the script, so hit_n_agumon.lua's SQ_WAIT for the player and bck_e_skulgrey.lua's SQ_ATMAP come a frame later like the original; a pass delivers at most as many messages as the pool had records when it began (32, one more per post while all are in use); the SUBWND programs and the soft reset hold the posted messages (80304FA8: their times move on with the world clock until the program ends, a REMOVE before the program window exists comes back a frame later); sd returns no values (0x802EA7F8..0x802EA860); 30: the quick panels' cursor reads the C-stick and the D-pad like 8034A24C..8034A294 (was the main stick and the D-pad), so walking with a panel open no longer picks another technique or disk; the host devices deliver main stick, D-pad and C-stick separately (movement keys and a left stick no longer set D-pad bits, a controller's D-pad no longer walks, keyboard C-stick keys), the C-stick's full deflection is 59/74; 29: the ADX renderer reads the DSP's progress in whole AX frames like 802A72F0 (the voice address AX copies back at each frame boundary, 8023E4A8: 240 samples per 5 ms frame of a 48 kHz voice, one frame behind, frames of 54 MHz / 1686 = 32028.5 Hz, so a stream plays 0.09 % faster than at 32000 Hz), a pause drops the ARAM ring (802A7534), so the BGM refills come on the original's field and with its size and the stage loads interleave with them like Dolphin; the boot reads ndmw.afs sectors 0..3; the loader skips state 101 without a SOUND RAM (0x802F9524); the loading thread makes a file's objects in 0.8 + 0.33 fields per 1000, kept in milli-fields (was truncated to whole fields), and an object-record chunk costs 1.1 fields; 28: holding B, X and START on a controller for more than 3 s presses the console's reset button (the controller's built-in combination, as Dolphin's SI device: tapped for 0.5 s, OSGetResetButtonState's 40 ms hold); beSystem 80316258 latches the release and reboots: black for 181 fields (the apploader reloading the game, Dolphin's 258 fields from the release to the license screen), then a new engine boots with the license screen, the memory card check, the logos and the opening (was: nothing; the game's own soft reset after 1 s still returns to the title); making, formatting or writing a save file turns the reset button off until the request ends (beSystem +0x5F: LoadIntf 0x8035FDF0 / 0x8036012C, SaveIntf 0x8037B744 / 0x8037BE7C / 0x8037C178), in the call shop's character select also STAGECTL's soft reset (+0x63), and the host's START that closes the character select turns the soft reset off until the next stage (0x8035F8F4); GAMEDATAINIT of slot 0 (8036CE1C: LOADCTRL2 GENERATE_TITLE, LoadIntf new game / called box of player 1) rebuilds all 13 common variables from table 804EA930: NINZU, DIFFICULTY, CAMERAMODE, LIGHTMODE 0, FLAG / FLAGFOLDER / COUNTER cleared, BKCHIPSTAGE / BKCHIPNAME null, BKCHIPPOS / BKCHIPDATA 0, GATESTAGENAME unset, GATESTAGENO 0 (only the gate stage was reset), so a defeated player's bit capsule no longer survives into a new game of the same session and a call-shop change of player 1 drops the modes to 0 like the original (LOADCTRL2 writes DIFFICULTY / CAMERAMODE / LIGHTMODE back only in title mode, 0x803687C0); SAVECTRL clears BKCHIPSTAGE of every player not in the party when it sets NINZU (0x80378ECC..0x80378F68); 27: the start message carries the host's fast loading choice (Cheats::fast_loading, a PC option that changes the load frames), so every machine loads with it; 26: SYSgetGateStageName answers nil while GAMERAM GATESTAGENAME is unset (802EBE94 -> 80269ECC -> 80273330), SYSsetGateStage(nil) stores the empty string (802EBCFC), GAMEDATAINIT of slot 0 (title, new game, called box of player 1; 8036CE1C) clears the name and number: stagML11 start.lua sets 'GateOff' after boot, so the lobby exit g_cyexit goes SQ_POWEROF like the original; 25: CHKBULLET runs the target's hit script only when a shooter that is not a player answers MODELCTRL GETRECNO with one record, and GETRECNO answers only for a generated model (8030E778..8030E7C8, 8030D910 case 16): the shots of a removed enemy no longer hurt, the bullet still ends (BHit); 24: SQ_ERAS starts without the subcommand cleanup 803108A0 (0x8030E884..0x8030E8C8): the queued effects and hitboxes stay for the rest of the update, so the subcommand pass 803107E0 (0x8030D008, after the wait) still starts a delay-0 effect queued in the frame the model jumped to SQ_ERAS, and REMOVE on the next update runs the cleanup (0x8030DC68; started sequence-dead effects get their SQ_ERAS there); the Bind / Sleep / Freeze / Pwr Dwn carrier x_200mind03 now starts its ring x_200mind02, which hits and sets BIND / SLEEP / ATTACKDOWN / POWERDOWN; SQ_ERAS and SQ_ERAS2 keep a sequence-long MUTEKI (only an ordinary start ends it, 0x8030EA0C); the subcommand pass covers only the entries it began with (803107E0 reads the count once), effects queued during the hitbox pass or by a sequence started inside it wait for the next pass; 23: a stage load waits for its files on the simulated disc like the original's loading thread (802F8A64 / 802F9E98 / 8006FD34, igAdxFile 802AA1B0): every file in 64-sector requests through the loader's ADXSTM, interleaved with the ADX streams' refills, the thread's work per chunk (more where the object buffer starts), the time after the last chunk and the long teardown / routing / state 5 / start.lua updates, so the stage starts on the original's field within the drive's and the thread's noise (500-900 fields after the title, was a constant 106); the drive model uses Dolphin's rotational latency (the disc angle of whole emulated seconds), with Dolphin's clock 107.33e6 ticks ahead of the port's; 22: a Lua script error ends only its invocation like igLuaState::runBuffer 80272768 (the lua_State and all stage globals stay, a nested chunk's caller goes on, the script's _ERRORMESSAGE runs first; the port used to install a fresh VM with only func.lua); the Lua stack is the original's fixed 1024 slots with luaD_checkstack 80278088 (Lua entry maxstacksize + 8, C calls upvalues + 20, the binding's getglobal / setglobal / gettable tag methods; "stack overflow" lends 40 slots to _ERRORMESSAGE) instead of 16384 aggregate values; ^ calls the math library's pow tag method (8027BC14) instead of stopping; the collection before a chunk load uses protectedparser's nblocks/8 >= GCthreshold/10 (80278708); an ACTION start sets the RAM's switch-mask bit before the action lookup (802F1794), so a name the model has no action for still shows the model and turns its kind 0x400 collision on, and ACTION_BROADCAST (action starters, SE sets) goes out after the first commands ran (80305ED0 at 0x802F21D8); the same running action sends no SE again; the item class update (803AB5AC) runs only while the item's sequence has a CTRL mode and _isOnCtrl is set (80309168), so bits are taken from SQ_ENT2 on, not during SQ_ENTR; an item name label goes on the near player's own ITNAMEFONT line (one per player, the next item waits), follows its owner and only the owner can pick that item up (803AC0E8), so one A press takes one item; the item erase hook (803ABE0C) drops the label when SQ_ERAS starts, a frame before the removal, and the item's sequence hook (vtable +B8, 803ABFB8) runs it when SQ_EXIT starts, so a vanishing drop's name goes at the start of its fade; 21: the Lua VM collects garbage like Lua 4.0.1 (mark & sweep of luaC_collectgarbage 80279830 at a threshold of twice the live bytes) and counts live data instead of a cumulative 32 MB allowance per stage, so scripts no longer stop with "VM heap allocation budget exhausted" after a long stay in one stage (story run c9: hit_p_girumon.lua in stag0304 after ~140000 frames); a kind 0x400 HitLand child is enabled by its bit of the check switch mask, read in every candidate pass (803009D0 at 0x80300CA0); that mask object is the one of the model's ACTION switch, so an action start shows the collision and NDSP (REMOVE of a broken box or wall) or FADESET HIDE (the dng310f3 fade scaffolds) drops it at once, not at the next frame, and the model's generated flag no longer gates it; HITLANDMODEL ONHIT / OFFHIT only act through the info's name list (empty for kind 0x400); its broad phase is the bound of the copy transform's first child moved by the model translation, unrotated, X/Z only (0x80300CEC..0x80300D80; a turned car or boat can stick out of it), not a circle over all triangles; a locked effect form (and a MOVERL follow) takes 8030CB2C's position-lock path 0x8030CD54 instead of 8030A448: no channel step, turn or KEIKATIMER query, placed on the kept source node plus the offset (without the GENERATE rotation) before the wait, subcommands and walls, so its hitboxes fire from this update's placement; the next MOVE / MOVEEX / MOVERL ends the lock (8030A71C) and the effect moves on; the translated byte +78 keeps its value while locked; MOVERL gives an empty channel list its four move objects like MOVE (8030A6BC, 0x8030A81C); MATisAllPlayer (80302B40) wants only the live players (manager bytes from PLAYER GETMATRIX) on the mat, so the others can leave while a defeated player's bit capsule is out, and MATgetPlayerNo (80302C3C) is the first live player that stepped on (else 0); the player's erase hook (vtable +B4, 8034E3C0: bit capsule, BKCHIPBITEXP, quick panel) runs when SQ_ERAS starts (command handler 0x8030E884, also for a JUMP), a frame before the removal, not with it; 20: GENERATE empties the RAM's motion channel list like the fresh info work (802C6340 / 802C6D18 field 39), so a remade bullet accelerates from 0 again (Megadramon bolts); the rest of the fresh work too: HP 0 -> 100 unless the generator set it, record -1, no status work (DOWN / UP values, poison), no subcommands, player Spiral / Slam / combo state, GAMERAM UPDATA[0..6] / DOWNDATA[0..5] cleared, SETMETAL in dng204b1..dng205b3 (8034D61C); the motion step 8030A448 does nothing while the channel list is empty and rebuilds the basis only when an applied angle changed (8030C85C), so a ride's turn, a follow's tilt and a placement's X / Z rotation stay (the stag0203 train and stag0103 boat carry the player's heading); the HitLand candidate pass 803009D0 copies a kind 0x400 child's model matrix at query time (80128CF4 at 0x80300CE0), so a model moved earlier in the frame (the ridden stag0203 car, boats, moving floors) is met where it is now, not where it was before ModelCtrl ran; 19: the MODELCTRL command loop 8030C3AC walks the list and index it loaded at entry; a sequence a LUACALL / AIMAP script or an ACTION start selects inside it runs nested, then the old list continues and its index becomes the new sequence's cursor (only JUMP skips the store; Lucemon SQ_SWITCH7 inherits index 4), the AIMAP WPos script no longer cuts the loop; delayed model subcommands (SETEFFECT, HITBOX) and the Slam double-tap timer count the system frame step (world time delta / 16666667, 80310754 / 8034C78C); the player's Atck02 wait still checks the action end after releasing A selected SQ_WAIT (8034D47C); 18: a FADESET that restarts the running ACTION fade timer keeps its last sample (8031DE44) and the fade value is no longer clamped to [0, 1] (802F057C): erase effects of defeated enemies stay full longer; a DW4_CARD_RECORD player gets its form and status once the stage database is loaded; 17: SAVEUTILITY runs the beSv*Api requests on the simulated memory card (card_timing.hpp: mount, file work and Dolphin's EXI access times), beSvStartApi / beSvEndApi take two updates, the logo reports missing, full and broken cards (803B18BC state 1, sub 50); the box camera blends its rotations with the normalized linear blend 8012C15C and writes them with 801299D8 (was a spherical blend), translation fused (8012D3F4): camera-relative steering differs during box blends; SOUND entries like the Cri object (four SE stream channels with the original choice, serials, a 50 ms repeat guard per sound effect, the replaced stream fades only while running and unpaused, VOLUMECTL2 fades through the fade table, stream volume + base volume, SESTOP stops every effect); the stage loader reads the final chunk of the last queued file on the simulated drive 14 fields before its load ends (state 4 ends no earlier than three fields after that booking); 16: SOUND ISREADY / ISALLREADY follow the simulated disc reads of the ADX streams (disc_timing.hpp: drive timing, CRI reader, decoder, renderer); a replaced BGM stops when its fade-out reaches -21 dB (802F53B8); 15: water surfaces run only while in view and restart their drop cycle when they come back (80317EA8); GENERATE resets the turn rates (0, players Y 7); messenger index -2 = the first free RAM; KIND_OBJECT GENERATE with ints takes string0/int0 as its owner; 14: two-string GENERATEs of effect and bullet kinds use the effect form (placed at their source); 13: walking and turning need the held stick direction mask (activation radius 0.4, was magnitude > 0.25); beResetNode keeps only the translation (stagBS04 Daemon ATCKON1 route via its recorder); 12: named RAM timers of generators, camera shake, quick panel and status, AIH homing turn and aim height, motion end exactly 0 kept, water period overshoot; 11: posted panel/GAMERAM effects and HUD values, quick panel line mode 2; MOTIONSET cross-fades blend the track quaternions (bone matrices during fades); named RAM timers AITIMER / ATDELAY / KEIKATIMER (channel, turn and MUTEKI steps), CHKBULLET turns to the bullet matrix; new-game UNIQUE from the world clock (was std::random_device); 10: managers wait for the active stage, mat RAM init pass; 9: GENERATE starts with empty sequence labels (respawn SQ_ENTR dual section); 8: once-played clips hold at duration - 1/30, bake from the last traversal, PLAYERgetPos, box camera timer; 7: MOTIONSET restarts, MOVEEX rotation, per-player base flags; 6: chained effects shoot for their root model, frame camera first; 5: HUD attack-delay ring; 4: first-info order; 3: NTSC clock, generator
// (The hello's game tag: online::kLanGame, online/cpu_gate.hpp: "GDJEB2" on every platform.)
enum : std::uint8_t { kHello = 1, kWelcome, kStart, kInput, kFingerprint, kDesync, kLeave, kReject, kGesture, kVrPose };

double pose_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

socket_handle to_socket(std::intptr_t value) { return static_cast<socket_handle>(value); }

void close_socket(std::intptr_t value) {
    if (value == std::intptr_t(DW4_INVALID_SOCKET) || value == -1) return;
#ifdef _WIN32
    closesocket(to_socket(value));
#else
    close(to_socket(value));
#endif
}

void make_non_blocking(socket_handle s) {
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
}

bool would_block() {
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EWOULDBLOCK || errno == EAGAIN;
#endif
}

// A non-blocking connect that is still under way (connect's own answer).
bool connect_pending() {
#ifdef _WIN32
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EINPROGRESS || errno == EWOULDBLOCK;
#endif
}

// Where a non-blocking connect is: 1 connected, 0 still under way, -1 failed
// (refused, unreachable). Asked without waiting.
int connect_state(socket_handle s) {
#ifdef _WIN32
    // (select, not WSAPoll: WSAPoll did not report a failed connect before Windows 10 2004.)
    fd_set writable, failed;
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    FD_SET(s, &writable);
    FD_SET(s, &failed);
    timeval none{0, 0};
    const int ready = select(0, nullptr, &writable, &failed, &none);
    if (ready < 0) return -1;
    if (ready == 0) return 0;
    if (FD_ISSET(s, &failed)) return -1;
#else
    pollfd entry{s, POLLOUT, 0};
    const int ready = ::poll(&entry, 1, 0);
    if (ready < 0) return -1;
    if (ready == 0) return 0;
#endif
    int problem = 0;
#ifdef _WIN32
    int size = sizeof problem;
#else
    socklen_t size = sizeof problem;
#endif
    if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&problem), &size) != 0) return -1;
    return problem == 0 ? 1 : -1;
}

// How long a guest waits for the host's machine to answer its connect.
constexpr auto kConnectWait = std::chrono::seconds(10);

std::string where_text(const std::string& host, int port) { return host + ":" + std::to_string(port); }

struct Writer {
    std::vector<std::uint8_t> out;
    void u8(std::uint8_t v) { out.push_back(v); }
    void u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
    }
    void u64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
    }
    void f32(float v) {
        std::uint32_t bits;
        std::memcpy(&bits, &v, 4);
        u32(bits);
    }
    void bytes(const std::vector<std::uint8_t>& v) {
        u32(std::uint32_t(v.size()));
        out.insert(out.end(), v.begin(), v.end());
    }
    void text(const std::string& v) {
        u32(std::uint32_t(v.size()));
        out.insert(out.end(), v.begin(), v.end());
    }
    void pad(const PadSample& p) {
        u8(p.connected ? 1 : 0);
        f32(p.left.x);
        f32(p.left.y);
        f32(p.right.x);
        f32(p.right.y);
        u32(p.buttons);
    }
    void gear(const CardGear& book) {
        u8(book.enabled);
        u8(std::uint8_t(std::min<std::size_t>(book.sets.size(), 4)));
        int count = 0;
        for (const auto& [id, sets] : book.sets) {
            if (++count > 4) break;
            u32(id);
            for (const auto& set : sets)
                for (const auto ref : set) { u32(ref.word); u8(ref.ordinal); }
        }
    }
    void cards(const std::vector<CardFile>& files) {
        u32(std::uint32_t(files.size()));
        for (const auto& f : files) {
            text(f.name);
            bytes(f.bytes);
        }
    }
};

struct Reader {
    const std::vector<std::uint8_t>& in;
    std::size_t at = 0;
    void need(std::size_t n) {
        if (at + n > in.size()) throw std::runtime_error("short network message");
    }
    std::uint8_t u8() {
        need(1);
        return in[at++];
    }
    std::uint32_t u32() {
        need(4);
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= std::uint32_t(in[at++]) << (8 * i);
        return v;
    }
    std::uint64_t u64() {
        need(8);
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= std::uint64_t(in[at++]) << (8 * i);
        return v;
    }
    float f32() {
        const std::uint32_t bits = u32();
        float v;
        std::memcpy(&v, &bits, 4);
        return v;
    }
    std::vector<std::uint8_t> bytes() {
        const auto n = u32();
        need(n);
        std::vector<std::uint8_t> v(in.begin() + std::ptrdiff_t(at), in.begin() + std::ptrdiff_t(at + n));
        at += n;
        return v;
    }
    std::string text() {
        const auto v = bytes();
        return std::string(v.begin(), v.end());
    }
    PadSample pad() {
        PadSample p;
        p.connected = u8() != 0;
        p.left.x = f32();
        p.left.y = f32();
        p.right.x = f32();
        p.right.y = f32();
        p.buttons = u32();
        return p;
    }
    CardGear gear() {
        CardGear book;
        book.enabled = u8() != 0;
        const int count = u8();
        if (count > 4) throw std::runtime_error("too many gear sets");
        for (int i = 0; i < count; ++i) {
            auto& sets = book.sets[u32()];
            for (auto& set : sets)
                for (auto& ref : set) { ref.word = u32(); ref.ordinal = u8(); }
        }
        return book;
    }
    std::vector<CardFile> cards() {
        std::vector<CardFile> files(u32());
        if (files.size() > 127) throw std::runtime_error("too many card files");
        for (auto& f : files) {
            f.name = text();
            f.bytes = bytes();
        }
        return files;
    }
};

} // namespace

struct NetSession::Peer {
    std::intptr_t socket = -1;
    std::vector<std::uint8_t> in, out;
    int slot = -1;
    bool hello{};
    bool closed{};
    bool connecting{}; // a guest's connect to the host is under way (nothing is sent before it is done)
    std::chrono::steady_clock::time_point connect_until;
    std::vector<CardFile> cards;
    CardGear gear;
    std::uint64_t last_frame{}; // highest input frame received
};

NetSession::NetSession() {
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
}

NetSession::~NetSession() {
    for (auto& peer : peers_) close_socket(peer->socket);
    close_socket(listener_);
#ifdef _WIN32
    WSACleanup();
#endif
}

bool NetSession::host(int port, int players, int delay, std::uint64_t data_hash, std::string& error, bool loopback) {
    // (Only a machine whose math self-test passes: online/cpu_gate.hpp.)
    if (const auto refusal = online::lan_refusal()) {
        error = *refusal;
        return false;
    }
    const socket_handle s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == DW4_INVALID_SOCKET) {
        error = "cannot create a socket";
        return false;
    }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
    address.sin_port = htons(std::uint16_t(port));
    if (bind(s, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || listen(s, 4) != 0) {
        close_socket(std::intptr_t(s));
        error = "Cannot host on port " + std::to_string(port) + ": another program may use it. Choose another port.";
        return false;
    }
    make_non_blocking(s);
    listener_ = std::intptr_t(s);
    role_ = Role::host;
    slot_ = 0;
    refused_note_.clear();
    players_wanted_ = std::clamp(players, 1, 4);
    delay_ = std::clamp(delay, 1, 30);
    data_hash_ = data_hash;
    joined_ = {};
    joined_[0] = true;
    return true;
}

bool NetSession::join(const std::string& host_name, int port, std::uint64_t data_hash, std::vector<CardFile> card_a,
                      std::string& error, const CardGear& gear) {
    // (Only a machine whose math self-test passes: online/cpu_gate.hpp.)
    if (const auto refusal = online::lan_refusal()) {
        error = *refusal;
        return false;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(host_name.c_str(), std::to_string(port).c_str(), &hints, &found) != 0 || !found) {
        error = "Cannot find \"" + host_name + "\" on the network: check the host's address (its LAN page shows it).";
        return false;
    }
    // The connect runs without blocking the game: poll() sees it done (then
    // the hello goes out), refused or unanswered after kConnectWait, and the
    // lobby says so (connect_error_).
    const socket_handle s = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
    bool pending = false;
    if (s != DW4_INVALID_SOCKET) {
        make_non_blocking(s);
        const bool connected = connect(s, found->ai_addr, int(found->ai_addrlen)) == 0;
        pending = !connected && connect_pending();
        if (!connected && !pending) {
            close_socket(std::intptr_t(s));
            freeaddrinfo(found);
            error = "Nobody is hosting at " + where_text(host_name, port) + ": check the address and the port, and that the host waits for players.";
            return false;
        }
    }
    freeaddrinfo(found);
    if (s == DW4_INVALID_SOCKET) {
        error = "cannot create a socket";
        return false;
    }
    auto peer = std::make_unique<Peer>();
    peer->socket = std::intptr_t(s);
    peer->slot = 0; // the host
    peer->connecting = pending;
    peer->connect_until = std::chrono::steady_clock::now() + kConnectWait;
    peers_.push_back(std::move(peer));
    role_ = Role::guest;
    target_ = where_text(host_name, port);
    connect_error_.clear();
    data_hash_ = data_hash;
    card_a_ = std::move(card_a);
    Writer hello;
    hello.u32(kProtocol);
    hello.text(online::kLanGame);
    hello.u64(data_hash_);
    hello.cards(card_a_);
    hello.gear(gear);
    send(*peers_.front(), kHello, hello.out);
    return true;
}

void NetSession::send(Peer& peer, std::uint8_t type, const std::vector<std::uint8_t>& payload) {
    if (peer.closed) return;
    // Don't add stale tracking to a backlog ahead of gameplay input.
    if (type == kVrPose && peer.out.size() > 4096) return;
    peer.out.push_back(type);
    const auto size = std::uint32_t(payload.size());
    for (int i = 0; i < 4; ++i) peer.out.push_back(std::uint8_t(size >> (8 * i)));
    peer.out.insert(peer.out.end(), payload.begin(), payload.end());
}

void NetSession::broadcast(std::uint8_t type, const std::vector<std::uint8_t>& payload, int except_slot) {
    for (auto& peer : peers_)
        if (peer->hello && peer->slot != except_slot) send(*peer, type, payload);
}

// The slot plays on released from this step on, and nobody sends a stop for a gesture of whoever left.
void NetSession::gone_from(int slot, std::uint64_t frame) {
    left_from_[std::size_t(slot)] = frame;
    poses_[std::size_t(slot)] = {};
    if (started_ && slot != slot_) gestures_.push_back({slot, GestureOp::stop, 0, frame});
}

void NetSession::drop_peer(Peer& peer) {
    if (peer.closed) return;
    peer.closed = true;
    close_socket(peer.socket);
    peer.socket = -1;
    if (role_ == Role::host && peer.slot > 0 && peer.hello && !started_) {
        // Before the start (a guest's Cancel on the LAN page): the slot is
        // free again for the next guest, as if it had never joined; nobody
        // else hears of it (a kLeave would mark the slot gone from step 1 on
        // every machine, also once another guest took it).
        joined_[std::size_t(peer.slot)] = false;
        left_from_[std::size_t(peer.slot)] = 0;
        messages_.push_back("Player " + std::to_string(peer.slot + 1) + " left before the start.");
    } else if (role_ == Role::host && peer.slot > 0 && peer.hello) {
        // The slot plays on released from the first step it never sent.
        const std::uint64_t from = peer.last_frame + 1;
        gone_from(peer.slot, from);
        Writer leave;
        leave.u8(std::uint8_t(peer.slot));
        leave.u64(from);
        broadcast(kLeave, leave.out);
        messages_.push_back("Player " + std::to_string(peer.slot + 1) + " left the session.");
    } else if (role_ == Role::guest && !started_) {
        // (Before the start: the host stopped waiting, or nothing hosts behind a tunnel's port.)
        messages_.push_back("The host closed the connection before the game started: it stopped waiting for players.");
    } else if (role_ == Role::guest) {
        // Without the host every other player stops where the host was.
        for (int slot = 0; slot < 4; ++slot)
            if (slot != slot_ && joined_[std::size_t(slot)] && !left_from_[std::size_t(slot)]) gone_from(slot, peer.last_frame + 1);
        messages_.push_back("The host left; playing on alone.");
    }
}

void NetSession::store_input(int slot, std::uint64_t frame, const PadSample& sample) {
    if (slot < 0 || slot > 3) return;
    inputs_[frame][std::size_t(slot)] = sample;
}

void NetSession::poll() {
    if (role_ == Role::offline) return;
    // New guests (host lobby only).
    if (role_ == Role::host && !started_ && listener_ != -1) {
        for (;;) {
            const socket_handle s = accept(to_socket(listener_), nullptr, nullptr);
            if (s == DW4_INVALID_SOCKET) break;
            int slot = -1;
            for (int candidate = 1; candidate < 4 && slot < 0; ++candidate) {
                bool used = false;
                for (const auto& peer : peers_) used = used || (!peer->closed && peer->slot == candidate);
                if (!used) slot = candidate;
            }
            make_non_blocking(s);
            auto peer = std::make_unique<Peer>();
            peer->socket = std::intptr_t(s);
            peer->slot = slot;
            if (slot < 0) {
                Writer reject;
                reject.text("The session is full.");
                send(*peer, kReject, reject.out);
            }
            peers_.push_back(std::move(peer));
        }
    }
    for (auto& owned : peers_) {
        auto& peer = *owned;
        if (peer.closed) continue;
        // A guest's connect under way: nothing goes out or comes in before it is done.
        if (peer.connecting) {
            const int state = connect_state(to_socket(peer.socket));
            if (state == 0 && std::chrono::steady_clock::now() < peer.connect_until) continue;
            if (state != 1) {
                connect_error_ = state == 0 ? "Nobody answered at " + target_ +
                                                  ": check the address, that both machines are on the same network, and that the host's "
                                                  "firewall lets the game in."
                                            : "Nobody is hosting at " + target_ +
                                                  ": check the address and the port, and that the host waits for players.";
                peer.closed = true;
                close_socket(peer.socket);
                peer.socket = -1;
                continue;
            }
            peer.connecting = false;
        }
        // Send what is queued.
        while (!peer.out.empty()) {
            const int sent = ::send(to_socket(peer.socket), reinterpret_cast<const char*>(peer.out.data()), int(peer.out.size()), 0);
            if (sent > 0) {
                peer.out.erase(peer.out.begin(), peer.out.begin() + sent);
                continue;
            }
            if (sent < 0 && would_block()) break;
            drop_peer(peer);
            break;
        }
        if (peer.closed) continue;
        // Receive.
        char buffer[16384];
        for (;;) {
            const int got = recv(to_socket(peer.socket), buffer, int(sizeof buffer), 0);
            if (got > 0) {
                peer.in.insert(peer.in.end(), buffer, buffer + got);
                continue;
            }
            if (got < 0 && would_block()) break;
            drop_peer(peer);
            break;
        }
        // Complete messages.
        while (peer.in.size() >= 5) {
            const std::uint32_t size = std::uint32_t(peer.in[1]) | std::uint32_t(peer.in[2]) << 8 | std::uint32_t(peer.in[3]) << 16 |
                                       std::uint32_t(peer.in[4]) << 24;
            if (size > 64u * 1024u * 1024u) {
                drop_peer(peer);
                break;
            }
            if (peer.in.size() < 5 + size) break;
            const std::uint8_t type = peer.in[0];
            const std::vector<std::uint8_t> payload(peer.in.begin() + 5, peer.in.begin() + 5 + std::ptrdiff_t(size));
            peer.in.erase(peer.in.begin(), peer.in.begin() + 5 + std::ptrdiff_t(size));
            try {
                handle(peer, type, payload);
            } catch (const std::exception&) {
                drop_peer(peer);
                break;
            }
        }
    }
}

void NetSession::handle(Peer& peer, std::uint8_t type, const std::vector<std::uint8_t>& payload) {
    Reader r{payload};
    switch (type) {
    case kHello: {
        if (role_ != Role::host || started_ || peer.slot < 0) return;
        const auto protocol = r.u32();
        const auto game = r.text();
        const auto hash = r.u64();
        auto cards = r.cards();
        // (Another protocol names who has to update; then "Another game.", "Different game data.".)
        if (const auto problem = online::lan_hello_problem(protocol, kProtocol, game, hash, data_hash_)) {
            Writer reject;
            reject.text(*problem);
            send(peer, kReject, reject.out);
            // (The host's own player sees why nobody joined: the lobby's status line.)
            if (const auto note = online::lan_refused_note(protocol, kProtocol)) refused_note_ = *note;
            return;
        }
        peer.gear = r.gear();
        peer.hello = true;
        peer.cards = std::move(cards);
        // (A slot freed before the start plays from step 1 for its new guest.)
        joined_[std::size_t(peer.slot)] = true;
        left_from_[std::size_t(peer.slot)] = 0;
        Writer welcome;
        welcome.u8(std::uint8_t(peer.slot));
        send(peer, kWelcome, welcome.out);
        messages_.push_back("Player " + std::to_string(peer.slot + 1) + " joined.");
        break;
    }
    case kWelcome:
        slot_ = r.u8();
        break;
    case kStart: {
        start_.players = r.u8();
        start_.delay = r.u8();
        start_.stage = r.text();
        start_.cheats = r.u8();
        start_.exp_rate = int(r.u32());
        start_.damage_dealt = int(r.u32());
        start_.damage_taken = int(r.u32());
        start_.randomizer = {r.u32(), r.u8(), r.u32()};
        if (!start_.randomizer.valid()) throw std::runtime_error("unsupported LAN randomizer");
        start_.fast_loading = r.u8() != 0;
        start_.play_rules = r.u8();
        start_.card_a = r.cards();
        start_.card_b = r.cards();
        start_.gear_a = r.gear();
        start_.gear_b = r.gear();
        for (auto& enabled : start_.use_gear) enabled = r.u8() != 0;
        const auto mask = r.u8();
        // (The start's mask says who plays from step 1: a leave heard in the
        // lobby, from a host of the same LAN protocol before this fix, counts no more.)
        for (int slot = 0; slot < 4; ++slot) joined_[std::size_t(slot)] = (mask >> slot) & 1;
        left_from_ = {};
        delay_ = start_.delay;
        started_ = true;
        for (std::uint64_t frame = 1; frame <= std::uint64_t(delay_); ++frame)
            for (int slot = 0; slot < 4; ++slot)
                if (joined_[std::size_t(slot)]) store_input(slot, frame, PadSample{true, {}, {}, 0});
        break;
    }
    case kInput: {
        const int slot = r.u8();
        const auto frame = r.u64();
        const auto sample = r.pad();
        if (role_ == Role::host) {
            if (slot != peer.slot || left_from_[std::size_t(slot)]) return;
            peer.last_frame = std::max(peer.last_frame, frame);
            store_input(slot, frame, sample);
            broadcast(kInput, payload, peer.slot);
        } else {
            peer.last_frame = std::max(peer.last_frame, frame);
            store_input(slot, frame, sample);
        }
        break;
    }
    case kGesture: {
        GestureMessage message;
        message.slot = r.u8();
        message.op = GestureOp(r.u8());
        message.id = r.u8();
        message.tick = r.u64();
        // (An unknown op or number of a later build is the gestures' to ignore; it costs nobody the session.)
        if (!started_ || message.slot > 3 || message.slot == slot_) return;
        if (role_ == Role::host) {
            if (message.slot != peer.slot || left_from_[std::size_t(message.slot)]) return;
            broadcast(kGesture, payload, peer.slot);
        }
        // (Each step takes them; nobody does so for long only while no step runs.)
        if (gestures_.size() < 256) gestures_.push_back(message);
        break;
    }
    case kVrPose: {
        if (!active() || peer.closed || payload.size() != 1 + kVrBytes) return;
        const auto slot = payload[0];
        if (slot == slot_ || !slot_joined(slot) || left_from_[slot]) return;
        if (role_ == Role::host && (!peer.hello || peer.slot != slot)) return;
        const auto pose = decode_vr_pose(std::span(payload).subspan(1));
        if (!pose) return;
        const auto now = pose_seconds();
        auto& stream = poses_[slot];
        if (!stream.allow(pose->mask != 0, now)) return;
        stream.track.push(*pose, now);
        if (role_ == Role::host) broadcast(kVrPose, payload, peer.slot);
        break;
    }
    case kFingerprint: {
        const auto frame = r.u64();
        const auto value = r.u64();
        if (role_ != Role::host) return;
        if (const auto own = fingerprints_.find(frame); own != fingerprints_.end()) {
            if (own->second != value && !desync_) {
                desync_ = frame;
                Writer d;
                d.u64(frame);
                broadcast(kDesync, d.out);
                messages_.push_back("Desync detected at step " + std::to_string(frame) + ".");
            }
        } else {
            pending_fingerprints_[frame] = value;
        }
        break;
    }
    case kDesync:
        if (!desync_) {
            desync_ = r.u64();
            messages_.push_back("Desync detected at step " + std::to_string(*desync_) + ".");
        }
        break;
    case kLeave: {
        const int slot = r.u8();
        const auto from = r.u64();
        if (slot >= 0 && slot < 4) gone_from(slot, from);
        messages_.push_back("Player " + std::to_string(slot + 1) + " left the session.");
        break;
    }
    case kReject:
        // (A host of 0.2.1 or earlier says only "Another program version.": lan_rejection_text.)
        messages_.push_back("Rejected: " + online::lan_rejection_text(r.text()));
        drop_peer(peer);
        break;
    default:
        break;
    }
}

bool NetSession::lobby(const SessionStart& host_start, std::string& status, std::string& error) {
    poll();
    if (started_) return true;
    if (role_ == Role::guest) {
        if (peers_.empty() || peers_.front()->closed) {
            error = messages_.empty() ? "The connection to the host closed." : messages_.back();
            // A rejection (another program version, other game data) says
            // why, not only that the host is gone; a connect that failed
            // says that nobody hosts or answers there.
            for (const auto& message : messages_)
                if (message.rfind("Rejected: ", 0) == 0) error = message;
            if (!connect_error_.empty()) error = connect_error_;
            return false;
        }
        status = slot_                         ? "Joined as player " + std::to_string(slot_ + 1) + "; waiting for the host to start..."
                 : peers_.front()->connecting ? "Connecting to " + target_ + "..."
                                              : "Connected to " + target_ + "; waiting for the host's answer...";
        return false;
    }
    int ready = 1;
    for (const auto& peer : peers_) ready += peer->hello && !peer->closed ? 1 : 0;
    status = "Waiting for players: " + std::to_string(ready) + " of " + std::to_string(players_wanted_);
    if (!refused_note_.empty()) status += ". " + refused_note_;
    if (ready < players_wanted_) return false;
    // Everyone is here: start.
    start_ = host_start;
    start_.players = players_wanted_;
    start_.delay = delay_;
    start_.card_b.clear();
    start_.use_gear[0] = start_.gear_a.enabled;
    for (const auto& peer : peers_) {
        if (!peer->hello || peer->closed || peer->slot < 1 || peer->slot > 3) continue;
        start_.use_gear[std::size_t(peer->slot)] = peer->gear.enabled;
        if (peer->slot == 1) {
            start_.card_b = peer->cards;
            start_.gear_b = peer->gear;
        }
    }
    std::uint8_t mask = 0;
    for (int slot = 0; slot < 4; ++slot)
        if (joined_[std::size_t(slot)]) mask |= std::uint8_t(1 << slot);
    Writer w;
    w.u8(std::uint8_t(start_.players));
    w.u8(std::uint8_t(start_.delay));
    w.text(start_.stage);
    w.u8(start_.cheats);
    w.u32(std::uint32_t(start_.exp_rate));
    w.u32(std::uint32_t(start_.damage_dealt));
    w.u32(std::uint32_t(start_.damage_taken));
    w.u32(start_.randomizer.seed);
    w.u8(start_.randomizer.rules);
    w.u32(start_.randomizer.options);
    w.u8(start_.fast_loading ? 1 : 0);
    w.u8(start_.play_rules);
    w.cards(start_.card_a);
    w.cards(start_.card_b);
    w.gear(start_.gear_a);
    w.gear(start_.gear_b);
    for (bool enabled : start_.use_gear) w.u8(enabled);
    w.u8(mask);
    broadcast(kStart, w.out);
    poll();
    started_ = true;
    close_socket(listener_);
    listener_ = -1;
    for (std::uint64_t frame = 1; frame <= std::uint64_t(delay_); ++frame)
        for (int slot = 0; slot < 4; ++slot)
            if (joined_[std::size_t(slot)]) store_input(slot, frame, PadSample{true, {}, {}, 0});
    return true;
}

void NetSession::close() {
    for (auto& peer : peers_) close_socket(peer->socket);
    peers_.clear();
    close_socket(listener_);
    listener_ = -1;
    role_ = Role::offline;
    started_ = false;
    slot_ = 0;
    joined_ = {};
    left_from_ = {};
    inputs_.clear();
    gestures_.clear();
    poses_ = {};
    fingerprints_.clear();
    pending_fingerprints_.clear();
    desync_.reset();
    refused_note_.clear();
    target_.clear();
    connect_error_.clear();
}

bool NetSession::slot_joined(int slot) const { return slot >= 0 && slot < 4 && joined_[std::size_t(slot)]; }

void NetSession::submit_local(std::uint64_t frame, const PadSample& sample) {
    store_input(slot_, frame, sample);
    Writer w;
    w.u8(std::uint8_t(slot_));
    w.u64(frame);
    w.pad(sample);
    if (role_ == Role::host) broadcast(kInput, w.out);
    else if (!peers_.empty()) send(*peers_.front(), kInput, w.out);
}

bool NetSession::others_here() const {
    if (!active()) return false;
    for (int slot = 0; slot < 4; ++slot)
        if (slot != slot_ && joined_[std::size_t(slot)] && !left_from_[std::size_t(slot)]) return true;
    return false;
}

void NetSession::send_gesture(GestureOp op, int id, std::uint64_t frame) {
    if (!active()) return;
    Writer w;
    w.u8(std::uint8_t(slot_));
    w.u8(std::uint8_t(op));
    w.u8(std::uint8_t(id));
    w.u64(frame);
    if (role_ == Role::host) broadcast(kGesture, w.out);
    else if (!peers_.empty()) send(*peers_.front(), kGesture, w.out);
}

std::vector<GestureMessage> NetSession::take_gestures() { return std::exchange(gestures_, {}); }

bool NetSession::PoseStream::allow(bool present, double now) {
    // A small burst absorbs two regular samples arriving together on TCP.
    // One withdrawal is always immediate and does not refill the budget.
    if (!present) return std::exchange(visible, false);
    if (next > now + kVrInterval) return false;
    next = std::max(now, next) + kVrInterval;
    visible = true;
    return true;
}

void NetSession::send_vr_pose(const VrPose& pose) {
    if (!others_here() || !slot_joined(slot_)) return;
    auto packet = encode_vr_pose(pose);
    if (!poses_[std::size_t(slot_)].allow(packet.front() != 0, pose_seconds())) return;
    packet.insert(packet.begin(), std::uint8_t(slot_));
    if (role_ == Role::host) broadcast(kVrPose, packet);
    else if (!peers_.empty()) send(*peers_.front(), kVrPose, packet);
}

std::optional<VrPose> NetSession::vr_pose(int slot) const {
    if (!active() || slot == slot_ || !slot_joined(slot) || left_from_[std::size_t(slot)]) return {};
    return poses_[std::size_t(slot)].track.sample(pose_seconds());
}

bool NetSession::ready(std::uint64_t frame) const {
    const auto found = inputs_.find(frame);
    for (int slot = 0; slot < 4; ++slot) {
        if (!joined_[std::size_t(slot)]) continue;
        const auto gone = left_from_[std::size_t(slot)];
        if (gone && frame >= gone) continue;
        if (found == inputs_.end() || !found->second[std::size_t(slot)]) return false;
    }
    return true;
}

std::array<PadSample, 4> NetSession::take(std::uint64_t frame) {
    std::array<PadSample, 4> pads{};
    if (const auto found = inputs_.find(frame); found != inputs_.end())
        for (int slot = 0; slot < 4; ++slot) {
            const auto gone = left_from_[std::size_t(slot)];
            if (joined_[std::size_t(slot)] && !(gone && frame >= gone) && found->second[std::size_t(slot)])
                pads[std::size_t(slot)] = *found->second[std::size_t(slot)];
        }
    inputs_.erase(inputs_.begin(), inputs_.upper_bound(frame));
    return pads;
}

std::optional<std::uint8_t> NetSession::playing_after_leave(std::uint64_t frame) const {
    std::uint8_t joined = 0, playing = 0;
    for (std::size_t slot = 0; slot < 4; ++slot) {
        if (!joined_[slot]) continue;
        joined |= std::uint8_t(1u << slot);
        if (!left_from_[slot] || frame < left_from_[slot]) playing |= std::uint8_t(1u << slot);
    }
    return playing != joined ? std::optional(playing) : std::nullopt;
}

void NetSession::report_fingerprint(std::uint64_t frame, std::uint64_t value) {
    if (role_ == Role::host) {
        fingerprints_[frame] = value;
        if (const auto pending = pending_fingerprints_.find(frame); pending != pending_fingerprints_.end()) {
            if (pending->second != value && !desync_) {
                desync_ = frame;
                Writer d;
                d.u64(frame);
                broadcast(kDesync, d.out);
                messages_.push_back("Desync detected at step " + std::to_string(frame) + ".");
            }
            pending_fingerprints_.erase(pending);
        }
        while (fingerprints_.size() > 256) fingerprints_.erase(fingerprints_.begin());
    } else if (!peers_.empty()) {
        Writer w;
        w.u64(frame);
        w.u64(value);
        send(*peers_.front(), kFingerprint, w.out);
    }
}

std::string NetSession::take_message() {
    if (messages_.empty()) return {};
    auto message = messages_.front();
    messages_.pop_front();
    return message;
}

} // namespace dw4::game

namespace dw4::game {

bool lan_interface(std::string_view name) {
    // Linux / Android names: wlan0, wl*, eth0, en* (systemd's), ap0 / swlan0
    // (a hotspot), br* (a bridge), rndis0 / usb0 (USB tethering's side of the
    // device). Not: rmnet* / ccmni* / v4-rmnet* (mobile data), tun* / ppp* /
    // ipsec* (VPNs), dummy*, the rest.
    static constexpr std::string_view kNames[] = {"wlan", "wl", "eth", "en", "ap", "swlan", "br", "rndis", "usb"};
    for (const auto prefix : kNames)
        if (name.substr(0, prefix.size()) == prefix) return true;
    return false;
}

std::vector<std::string> local_addresses() {
    // IPv4 only (the sessions are IPv4); no loopback, no link-local 169.254.x.
    // An adapter with a gateway is the network's (a virtual adapter of a VM
    // or WSL has none): those first, the others only when none has one.
    std::vector<std::string> routed, other;
    const auto add = [&](std::uint32_t host_order, bool gateway) {
        if ((host_order >> 24) == 127 || (host_order >> 16) == 0xA9FE || host_order == 0) return;
        char text[INET_ADDRSTRLEN] = {};
        in_addr address{};
        address.s_addr = htonl(host_order);
        if (!inet_ntop(AF_INET, &address, text, sizeof text)) return;
        auto& list = gateway ? routed : other;
        if (std::find(list.begin(), list.end(), text) == list.end()) list.emplace_back(text);
    };
#ifdef _WIN32
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buffer;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.assign(size, 0);
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS,
                                      nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    if (result == NO_ERROR)
        for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter; adapter = adapter->Next) {
            if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (auto* unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next)
                if (unicast->Address.lpSockaddr && unicast->Address.lpSockaddr->sa_family == AF_INET)
                    add(ntohl(reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr)->sin_addr.s_addr), adapter->FirstGatewayAddress != nullptr);
        }
#else
    // (getifaddrs does not tell the gateway: the interface's name does. Wi-Fi,
    // Ethernet and a hotspot's own network first; mobile data, a VPN's tunnel
    // and the like only when none of those is up: lan_interface.)
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (const ifaddrs* entry = list; entry; entry = entry->ifa_next)
            if (entry->ifa_addr && entry->ifa_addr->sa_family == AF_INET && (entry->ifa_flags & IFF_UP) && !(entry->ifa_flags & IFF_LOOPBACK))
                add(ntohl(reinterpret_cast<const sockaddr_in*>(entry->ifa_addr)->sin_addr.s_addr), lan_interface(entry->ifa_name ? entry->ifa_name : ""));
        freeifaddrs(list);
    }
#endif
    auto& out = routed.empty() ? other : routed;
    if (out.size() > 4) out.resize(4);
    return out;
}

} // namespace dw4::game
