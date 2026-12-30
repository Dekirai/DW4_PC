# Merchant services in 0.6.0

Visit a weapon, armor, chip or disk merchant in the shop area. Choose **Sell**,
then **Buyback + X-Data**. The first two Sell entries still open the regular
device and disk lists. The extra services use the shop's existing message box,
12-row list, cursor and page controls. Confirm with A and back out with B.
Both new confirmations start on **Cancel**, even with fast menus on.

## Buy back

Sell an item from **Sell > Devices**. While that merchant is still open, choose
**Buy back** to see sold devices, most recent first. Each row costs exactly
the Bits the player received. A sale near the wallet limit shows only the Bits
that fit. The merchant refuses a positive-price sale when no Bits fit.

Buying back restores a single copy to the Device Folder with its original
record, +value and Mod count. It requires a free slot and enough Bits. The
merchant keeps up to 36 receipts. At capacity, buy an item back or finish
the visit before selling more. Closing the merchant ends buyback. Switching
between Buy and Sell within the same visit keeps the receipts. Disk quantities
and sales at a Security Hole do not create receipts.

## Salvage for X-Data

Choose **Salvage for X-Data** and highlight an item. The right column shows
the payout. The description shows the current balance and the amount to add.
Confirming permanently consumes that item. It cannot be bought back.

| Name color | +value | X-Data |
|---|---:|---:|
| Blue | 1–30 | 1 |
| Green | 31–100 | 2 |
| Yellow | 101–500 | 3 |
| Orange | 501–999 | 4 |
| Pink | 1,000 or more | 5 |

Only identified colored weapons, cores and boards qualify. The entire reward
must fit under the 9,999 X-Data limit. Favorites, equipped items, pieces saved
in a form loadout and weapons required to keep a form playable are protected.
The number of Mod slots does not change the reward.

## Implementation and checks

The name and payout share `device_grade`. Each simulated shop window owns
its own `quick_menus::Merchant`. Receipts live in the window alongside the
other shop state. There is no host-side cache, network operation or new save
field. The ordinary player record carries inventory, Bits and X-Data. A sale
updates the wallet immediately. Only sales still outstanding when the visit
ends emit Bits-earned events, so repeatedly buying back the same sale cannot
grant quest progress.

Confirmation checks the packed copy, quoted amount and eligibility again.
Changes to the folder or balance can therefore invalidate a question without
removing an item or spending currency. Use `dw4_quick_menus_tests` with the
extracted game data for the real shop paths at both menu speeds. Its standalone
checks cover color boundaries, a second online slot, wallet and folder limits,
stale confirmations and single-use receipts. The existing
`dw4_weapon_discard_tests` covers the last-usable-weapon rule.
