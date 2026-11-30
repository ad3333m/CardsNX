# Integration tracker — upstream backlog (2026-11-30)

Base: Music Polish Memory Fix `40f8f7ec5a1ec26fa1df4cafad3d9ef2b8b1630e` (reported working on Switch V1). Work in `integration/all-fixes` only. No changes to upstream or the existing music release. All changes below are **candidates**, not verified hardware fixes. No issue is closed by this tracker. A successful build is not proof of an OLED or sleep regression fix.

## Pull requests (26 reviewed for scope and integration)

Sources: https://github.com/ad3333m/CardsNX/pulls

| PR | Integration disposition |
|---|---|
| 111 | Already present: music search, reliability and memory fix. |
| 109 | Partial: QR failure UI, transactional settings recovery, per-controller input/sideways Joy-Con, opt-in forwarder placement and confirmed import of current or legacy HomeNX order. Grid rendering/reordering redesign still needs reconciliation with current GPU budget and cartridge presentation; hardware testing pending. |
| 108 | Integrated: legacy update ZIP and folder merge. |
| 107 | Integrated: application focus after wake. |
| 105 | Integrated: SteamGridDB error classification and TLS roots retry. |
| 103 | Integrated: sleep network policy. |
| 102 | Integrated: missed wake recovery adapted alongside #107. |
| 98 | Integrated by missing-key merge, retaining newer French strings. |
| 95 | Integrated: charger wake music behavior. |
| 92 | Integrated: hide icons in Wii U look. |
| 91 | Integrated: exact-name forwarder title art. |
| 90 | Integrated: accent contrast adapted to current task rendering. |
| 88 | Integrated: Bluetooth pairing diagnostics. |
| 87 | Integrated: stick drift and idle detection. |
| 86 | Integrated: bounded network log, DM counter and idle USB. |
| 85 | Integrated: network and Discord cache optimization; migrated hosts path preserved. |
| 84 | Integrated: artwork worker changes with exact-name forwarder search preserved. |
| 83 | Integrated: NEON, rendering and texture optimization. |
| 82 | Deferred: pausing SDL_mixer while idle can stop the native PCM callback; needs an explicit activity/wake contract and hardware test. |
| 81 | Integrated: boot and game return optimizations. |
| 80 | Integrated: daemon scheduling and catalogue work. |
| 79 | Integrated/adapted: PCM-safe FFT gating, event-first daemon IPC (1 s fallback), clock and artwork notifications, deadline-driven workers, deep-idle Nextendo/list scheduling and USB wait policy. Host deadline tests added; measure real idle power and wake responsiveness. |
| 78 | Integrated: local clock for achievements, reapplied on current source. |
| 77 | Integrated: apply auto-sleep policy; current thermal and low-battery handling retained. |
| 76 | Integrated: avoid global network teardown on request failure. |
| 75 | Integrated: Turkish translation and selector; 82 rows lacking a contributed translation use English fallback. |

Credits to the original PR authors; PR numbers and co-author attribution are retained in integration commit history. French and Turkish merges retain current keys.

## Issues (39 tracked)

Source: https://github.com/ad3333m/CardsNX/issues

| Issue | Disposition / next evidence |
|---|---|
| 110 | OLED black screen: needs clean-install boot/start.log and OLED test; no confirmed root cause. |
| 106 | NXToggle state unavailable: #108 addresses legacy installation migration, but the exact state error needs logs and reproduction. |
| 104 | Candidate via #108, legacy upgrade test and ZIP layout check. |
| 101 | Candidate via #107: repeat sleep/wake in a game, confirm focus and inputs. |
| 100 | OLED black screen: same investigation as #110; not verified. |
| 99 | Old FW 21.2.0 / AMS 1.10.2: needs crash reports and real compatibility test. |
| 97 | #105 diagnostics and #84 artwork workers improve troubleshooting; actual image resolution/failed background selection still needs reproduction. |
| 96 | Candidate via #105/#76/#85: distinguish auth/DNS/TLS/server failures and retry transient roots. |
| 94 | Existing forwarder logging plus new fallback for missing play statistics; needs test with forwarders and multiple profiles. |
| 93 | New deterministic game-host selection independent of display sorting; test all sort modes and no-host fallback. |
| 89 | Preserve PDM values when event totals omit a title; reset report not yet reproduced. |
| 74 | Host selection candidate only; Horizon exit needs launch/daemon/crash logs. |
| 73 | Base includes memory-pack enable guard and delayed attachment. Do not force-enable unsafe achievements; reproduce with packs off/on, crash logs. |
| 71 | Game freezes: #107/#102/#103/#80 are relevant but cause unknown without logs. |
| 70 | Base already contains Homebrew Menu application mode (original hbmenu required); test card visibility and launch. |
| 68 | Game keyboard freeze: applet/focus interaction not reproduced; requires in-game prompt and logs. |
| 66 | Candidate via #105/#76/#85; no SteamGridDB key used in CI. |
| 65 | RetroAchievements integration not implemented; needs authentication and emulator-side integration. |
| 64 | Existing custom page heading; now also shown on empty classic pages. Test both looks. |
| 58 | Current daemon excludes sleep from game/homebrew play clock; power-button vs quick-settings reproduction needed, official NX Activity Log behavior not verified. |
| 53 | Multiple candidates #76/#80/#81/#83/#84/#85/#86/#87/#103 and #79; measure CPU/RAM/power. #82 deferred. |
| 52 | Base already has Settings > Storage > Delete save data; verify confirmation and account scope. No real saves deleted. |
| 51 | Candidates #102/#103/#107; long Wi-Fi-on sleep and wake testing required. |
| 43 | Base has 20 s delay and opt-in memory-pack guard; dmnt panic still requires logs and hardware repro. |
| 38 | Mode mismatch: legacy migration #108 relevant; exact mode-selection failure unverified. |
| 31 | Base already supports L/R actions and repeated None slots. Fixed missing icons with one empty column and preserved exact row positions after compact layout changes. Added exhaustive host test of all 1,024 visibility patterns; hardware focus/settings access still needs verification. |
| 20 | HOME return crash: #107/#81/#83 candidates; old firmware/AMS needs repro. |
| 19 | Black screen in CardsNX: safe-start exists in base; still needs start.log and hardware repro. |
| 18 | Base includes manual clock IPC and gallery with videos; test clock persistence and video playback. |
| 17 | Base includes applet launch handling; verify launching without closing the suspended game. |
| 16 | Candidate via #88; test real AirPods and other BT audio. |
| 15 | NRO black screen: deterministic host selection candidate; test applet/full RAM and collect logs. |
| 14 | CardsNX hide card existed; #92 extends equivalent behavior to Wii U look. |
| 13 | #91 forwarder title art, #85 Discord cache and partial #109 QR failure/retry UI; CAPTCHA must use supported sign-in, no bypass. Order reset and real QR failure still need repro. |
| 12 | #81/#83/#84 optimize rendering/loading; measure cold and cached art. |
| 10 | Base already has Card/Title/Background picture selectors and custom image gallery; verify local file selection. |
| 9 | Base already implements custom named collections; test creation/reordering/persistence. |
| 7 | Album gallery exists; missing console/SD photos require service and storage repro. |
| 1 | Per-controller input and sideways Joy-Con mapping from #109 integrated as a candidate; real two-controller pairing and navigation tests required. |

## Follow-up audit

- CI #46469597091 passed both frontend and NRO builds at 2889e3e.
- Subsequent audit: atomic shutdown flag, generation-aware wake, shared queue notifications, close connections while artwork producers are blocked during sleep, guarded companion settings consumption, checked file replacement with rollback and PCM reopen/playback error handling. New tests cover failed renames, interrupted settings replacement and PCM reopen.
- Device pausing (#82) remains deferred: the native PCM callback must keep running until a verified wake/ownership contract is in place; no hardware audio claims.

## Validation gates

- Build the exact integration branch, including all original music tests plus host selection, wake, network, SteamGridDB, TLS and old-update tests.
- Do not overwrite Music Polish release: integration uses Actions artifacts.
- Hardware matrix: Erista and OLED/Mariko; sleep/wake with and without Wi-Fi; game focus and keyboard; HOME return; applet and full-memory NRO launch; music in HOME and overlay (including the original regression query); update from old install in a backup emuMMC.
- Keep the existing tested Music Polish ZIP as rollback. Never mark hardware-dependent reports solved based on CI alone.
