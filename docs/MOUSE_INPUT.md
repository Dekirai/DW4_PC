# Mouse controls on PC

F1 > Controls > Keyboard and mouse edits player one's three slots per control.
Select a slot, then press a key or a mouse button. Right-click an idle slot to
clear it. The defaults apply to both camera styles.

| Control | Default inputs |
| --- | --- |
| A (attack, confirm) | Enter, K, left click |
| B (block, cancel) | Backspace, L, right click |
| X (jump) | J, Space |

Middle click centres the follow camera unless bound. The five button names
in `[keyboard]` are `Mouse Left`, `Mouse Right`, `Mouse Middle`, `Mouse X1` and
`Mouse X2`. Old default rows migrate once. Custom rows win, including a custom
Space binding. Saving writes `mouse_bindings=1` so clearing a new default sticks.

Scroll up or down while your own disk (Q) or technique (E) panel is open.
The wheel sends local C-stick taps before input is transmitted. Another
player's panel cannot enable it. Closing the panel or switching between
disk and technique discards pending motion. Chat, F1, the gesture wheel and
interactive overlays keep their own mouse input.

## Check a build

Run the `controls` and `pad_family` tests. Then try the following in a field.

1. In third person, hold W and attack, block and jump. The pointer stays hidden.
2. Open each panel, turn the wheel one notch, then several in a row while walking.
   Close or switch panels during a fling. Confirm no extra action afterwards.
3. Rebind the middle and side buttons. Close F1 and reopen it to check the
   labels. Restart to confirm the bindings and any deliberately empty slots.
4. Join another player as slot two. Scroll while only player one has a panel
   open. Then open your own panel and scroll. Only your cursor should move.
5. Scroll chat history, click a results panel, open F1 and change focus with
   a button held. None should leave a gameplay button held on return.
