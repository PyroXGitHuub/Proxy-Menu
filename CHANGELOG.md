# Changelog

## 1.4
- Money: "set balance exactly" and "add amount" work again while Free Shopping or a lock is on
  (they switch off first and say so, instead of being undone a second later).
- New: "take amount off" for cash (at least $1 stays).
- Clear messages for the game's limits (cash at most $20,000, BuckMe up to its account limit)
  instead of failing silently; the BuckMe row shows the account's current limit.
- Every booking by hand and every refusal is written to `shvi.log`.
- Default amount is now $10,000.
- Release builds no longer contain the folder they were built in.

## 1.3
- Saved cars: save your tuned car and spawn it again with every part (needs ViceHook for the tuning).
- New Misc tab: bring your last car, call a saved car.
- The installer keeps `proxy_garage.ini` on updates and backs up all settings before uninstalling.

## 1.2
- Free Shopping: cash stays at $20,000 and BuckMe is filled up to its limit, so purchases cost nothing.
- "Unlock BuckMe account" (EXP): passes the story mission "Buck Me" via ViceHook once it is offered.

## 1.1
- Spawner preview: the car stands exactly where it will spawn, plus a live camera window next to the menu.
  Preview, window and spin can each be switched off.
- The array list no longer shows behind the menu.

## 1.0
- First release as Proxy Menu: new design, vehicle spawner with preview, horn boost, money for every account,
  array list, story and mission tools, workshop access for spawned cars, teleports (workshops, airports,
  military, mission target), auto flip.
