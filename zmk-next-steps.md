# anaphase — post-migration options

Menu of follow-up work after the v0.3.0 migration (2026-08-09). Everything here is
optional; items are independent unless noted. "Verified" = checked against the actual
ZMK v0.3.0 / Zephyr 3.5 trees during the migration sessions.

---

## 1. Repo cleanup (§6.1 of the portability report)

**Effort: ~1–2 h. Risk: low (Kconfig-only, CI catches mistakes). No hardware behaviour change.**

- Move the ~85%-identical content of the two `*_defconfig` files into
  `Kconfig.defconfig` defaults; leave per-half files holding only `BOARD_*`,
  role, and widget selection (~15 lines each).
  - Gotcha learned on hardware: choice-*default* overrides from board
    Kconfig.defconfig are unreliable — set choice symbols directly in defconfig
    (that's why `ZMK_LV_FONT_DEFAULT_SMALL_UNSCII_8` lives there).
- Cannot merge: `Kconfig` / `Kconfig.board` / `Kconfig.defconfig` (distinct roles in
  board resolution) and the two one-line `.keymap` includes.
- Optional: split preference-style settings (sleep timeouts, TX power) into a
  `zmk-config/anaphase.conf` so board defaults vs user prefs are distinguishable.

## 2. ZMK Studio — ✅ DONE 2026-08-09, verified on hardware
(Runtime keymap editing works over **USB only** — the studio-rpc-usb-uart
snippet is a serial transport. Over BLE the client sees the keyboard but has
no RPC channel, so edits silently no-op; a BLE transport exists at v0.3.0
(gatt_rpc_transport.c) and could be enabled later if cable-only annoys.
Remember: Studio edits live in NVS and override the compiled keymap until
"Restore Stock Settings".)

**Effort: ~3–5 h. Risk: medium (touches kscan/chosen plumbing). RAM/flash headroom confirmed fine (25%/34%).**

Available at v0.3.0. Verified present: `ZMK_STUDIO` Kconfig, `studio-rpc-usb-uart`
snippet, `&studio_unlock` behavior, `zmk,physical-layout` binding with `keys` property.

Required changes (left/central only — Studio talks to the central):
1. A `zmk,physical-layout` node with per-key `keys = <&key_physical_attrs ...>`
   positions. **Cannot be auto-extracted from the PCB** — switches hang off the JST
   row connectors (R1–R4), not footprints on the main board. Sources: measure the
   case/plate CAD, or draw it once in KLE. (Report open question: does a KLE/QMK
   JSON of this layout exist anywhere?)
2. Point `chosen zmk,physical-layout` at it (replaces `zmk,matrix_transform` chosen;
   the transform node is referenced *from* the layout instead — B9 coincidence
   documented in anaphase.dtsi still applies).
3. `CONFIG_ZMK_STUDIO=y` + build left with the `studio-rpc-usb-uart` snippet
   (`build.yaml` gains a `snippet:` line).
4. A `&studio_unlock` binding somewhere (SYS layer has free slots).

Bonus once running: layer *renaming* at runtime (`ZMK_KEYMAP_SETTINGS_STORAGE`),
and it renders the physical layout — which is most of the work toward publishing
the board upstream if that ever appeals.

## 3. Layer name on the right half — ✅ DONE 2026-08-09, verified on hardware
(Implemented per the DIY spec below, extended twice: also relays the active
profile nickname, and mirrors the central's activity state so the right OLED
wakes on left-half keypresses and blanks on whole-keyboard idle — with a
freshness watchdog so a dead left half can't pin the screen on (verified on
hardware: right blanked ~50s after left power-off). See status_relay.c /
stat_rly behavior on peripheral-status-relay. Kill switch:
CONFIG_ANAPHASE_STATUS_RELAY=n. The v0.4 re-port risk below stands.)

Answer to "was this possible now?": **no** — verified at v0.3.0 the split GATT service
still has no layer characteristic (six characteristics, none carry layer or endpoint
state), and `keymap.c` isn't even compiled on peripherals. Nothing in v0.4/main is
known to change this (unverified — worth a check when v0.4 lands).

**Research done (2026-08-09):** no off-the-shelf module exists. Searched GitHub topic
lists and the awesome-zmk index: even `mctechnology17/zmk-nice-oled` (v0.3.0-tested,
the most complete OLED module) shows layers on the central only and gives peripherals
animations/battery — because the data isn't on that side. The closest building block
is `badjeff/zmk-split-peripheral-output-relay` (sideloads a custom GATT service into
the existing split connection, central→peripheral event relay) — but it's designed
for haptics/output events, has ~8 commits, unclear maintenance, no stated version
pin. Using it for layer state would be a contorted fit on top of an unmaintained dep.

**DIY spec (preferred if ever done) — "layer relay" via the existing split behavior
channel, no new GATT:**

ZMK's central can already invoke *behaviors* on peripherals over the stock
`RUN_BEHAVIOR` characteristic — that's how `&bootloader`/`&sys_reset` locality works.
Verified at v0.3.0: `zmk_split_central_invoke_behavior(source, binding, event,
pressed)` is exported in `zmk/split/central.h` and called from `behavior.c`.

Design (all code lives in the board directory, like the widgets — no module needed):
1. **Peripheral side**: a tiny custom behavior `layer_ind` (DT node + driver, compiled
   both halves, inert on central). Its `binding_pressed(param1 = layer_id)` raises a
   local `layer_indicator_changed` event.
2. **Central side**: listener on `zmk_layer_state_changed` → build a
   `zmk_behavior_binding {.behavior_dev = "layer_ind", .param1 = highest_layer}` →
   `zmk_split_central_invoke_behavior()` to each peripheral.
3. **Peripheral widget**: subscribes to the local event; maps layer id → name using a
   table generated at compile time from the shared keymap devicetree
   (`DT_FOREACH_CHILD` over the `zmk,keymap` node reading `display-name` — the DT is
   present on the peripheral even though `keymap.c` isn't compiled).

Effort: ~0.5–1 day. Risks, honestly:
- **API stability**: `zmk_split_central_invoke_behavior` is exported but not a
  documented public API; the v0.4 split-transport rework *will* touch it (there is
  already a `split/transport/types.h` abstraction forming). Budget a re-port.
- **Staleness**: updates sent while the halves are disconnected are lost — display
  shows the last-known layer until the next layer change (self-healing; could resend
  on reconnect if it bothers you).
- **Shared channel**: rides the same GATT characteristic as reset behaviors — a bug
  here can't break typing (keystrokes flow the other direction) but could interfere
  with `&bootloader` locality. Failure domain is acceptable but not zero.
- **Daily-driver rule**: same as the migration — land it as its own commit, after a
  stable baseline, so any BLE weirdness has one candidate cause.
- **c. Skip** remains legitimate: layer state is arguably central-half information.

## 4. New OLED content available at v0.3.0 (wasn't possible in 2022)

All verified in-tree; each is a small widget change (~1–2 h each given the LVGL 8
widget skeleton now exists):

- **Right-half battery on the LEFT screen** — `ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_FETCHING=y`
  + subscribe to `zmk_peripheral_battery_state_changed` (verified in
  `battery_state_changed.h`). Probably the highest-value one: today the right half's
  charge is only visible on the right half. Left screen has a free row (y=29, the old
  WPM slot).
- **Caps-lock / HID indicators** — `ZMK_HID_INDICATORS=y` + `zmk_hid_indicators_changed`
  event; `ZMK_SPLIT_PERIPHERAL_HID_INDICATORS=y` propagates to the right half too
  (verified in split Kconfig). Small "CAPS" label when active.
- **Icons instead of text** — LVGL 8 mono `lv_img` works fine at 1bpp;
  `corneish_zen/widgets/icons/` is a ready template (battery glyphs, BT status).
  Cosmetic, moderate effort, flash is cheap (34% used).
- **Screen-estate note**: visible area is 64×48 = 6 rows of 8px text. Currently 4
  rows used (1/11/21/39). Rows at y≈29 free on left; right half uses 3.

## 4.5 macOS mode — ✅ DONE 2026-08-10, verified on hardware
(Not in the original menu; requested after a mac work laptop arrived. Branch
macos-mode: profile-driven M-layer overlays keep Windows/Linux CTRL muscle
memory on macOS — clipboard/tabs/app-switcher/word-nav/word-delete/Spotlight/
screenshots/mod-clicks. Profiles 2/3 = mac, USB = PC. Kill switch:
CONFIG_ANAPHASE_MACOS_MODE=n. The Ctrl+Backspace word-delete from §5 below
shipped as part of this (mac side; PC side needs nothing). Traps documented
in-tree: Kconfig first-default race, combo highest-layer filtering, and the
mod-morph global-mask clobber that took the tab swapper four versions.)

## 5. Keymap niceties (from the report, C3)

**Effort: minutes each. Risk: behavioural — tune on the daily driver carefully.**

- `require-prior-idle-ms` on the three `&mt` mod-taps (suppresses accidental holds
  during fast typing; `&mt LSHFT ESC` is the classic misfire candidate).
- The deferred **Ctrl+Backspace → word delete** mod-morph from the original brief:
  ```dts
  ctrl_bspc: ctrl_bspc {
      compatible = "zmk,behavior-mod-morph";
      #binding-cells = <0>;
      bindings = <&kp BSPC>, <&kp LA(BSPC)>;
      mods = <(MOD_LCTL|MOD_RCTL)>;
  };
  ```
- **Mouse keys** — upstream since v0.2.0 (`&mmv`, `&msc`); FUNC/FNSHFT layers have
  free `&none` slots.

## 6. Power / robustness (deferred items from the original brief)

- **Soft-off** — `&soft_off` behavior + `zmk,soft-off-wakeup-sources` (verified in
  tree, `pm.c`). Deeper than `ZMK_SLEEP` deep sleep; direct-wired GPIOs make wakeup
  sources easy. Only worth it if months-scale storage matters; current 2-month
  battery life says low priority.
- **Watchdog / crash instrumentation** — the brief deferred this until a working
  baseline existed; one now does. Only revisit if the monthly crash *survives* the
  migration (the LVGL pool/stack changes are plausible passive fixes — verdict needs
  ~3 clean months).

## 7. v0.4 / main (Zephyr 4.1) — parked

Report appendix estimated 9–15 h: HWMv2 board restructure (board IDs gain SoC
qualifiers), LVGL 8→9.3 port, SSD1306→MIPI-DBI devicetree change. Nothing here is
urgent; v0.3.0 is a supported tagged release. Recheck when v0.4 tags.
**Note if attempted:** the width=128 / 64-visible-window arrangement and the theme
polarity are exactly the sort of thing the MIPI-DBI + LVGL 9 moves will disturb —
re-test the OLEDs first.

---

## Suggested order (if doing several)

1. **#1 cleanup** — while the migration context is fresh; makes everything after
   easier to read.
2. **#4 right-battery-on-left** — best value/effort on the list.
3. **#2 Studio** — the physical layout is the only real work; unlocks #3's sibling
   feature (layer *renaming*) for free.
4. **#5 keymap niceties** — one at a time, live with each for a week.
5. **#3 peripheral layer name** — only if (a) still wanted after Studio, and (b) a
   maintained community module turns up.

---

# Someday list — consolidated 2026-08-10 (post macOS-mode)

**Live watch items:** monthly crash (probation, ~3 quiet months to credit the
LVGL fixes); stuck-modifier ghost (instrument the mute combo if it recurs);
right-half charge interval (meter on the wake-mirror's cost).

**Parked, unchanged:** v0.4/Zephyr 4.1 (re-port status_relay.c + mac_mode.c
first); soft-off; watchdog/crash instrumentation; anaphase.conf preference
split; accurate Studio physical layout (schematic grid works); publishing the
board upstream.

**Small itches, fix-if-felt:** reverse app-switcher cycling (ALT+SHIFT+TAB);
ALT+` -> cmd+` same-app window cycling; Spotlight-tap unavailable with SHIFT
layer held (one M_SHIFT cell); BLE transport for Studio (wireless editing);
require-prior-idle-ms / hold-trigger-key-positions on the three &mt mods
("timeless homerow mods" recipe - NOT Studio-editable, needs firmware).

**Declined:** battery sharing on screens; caps-lock indicator; icon widgets;
CTRL+SHIFT+BSPC morph; MRU ctrl-tab session (Firefox setting instead).

**Community finds (2026-08 search, all viable on current hardware):**
- urob/zmk-auto-layer - smart layers/num-word: FUNC numpad without holding
  the thumb; also the elegant version of a mouse layer (auto-exit).
- &caps_word - upstream AT v0.3.0 already; just needs a binding.
- &sk / &sl sticky keys - one-tap shift for single capitals suits the
  shift-as-layer design (&sl SHIFT).
- &key_repeat, tap-dance - upstream, free to try.
- ssbb/zmk-antecedent-morph - adaptive keys (niche).
- urob/zmk-leader-key - leader sequences as combo alternative.
- Per-OS unicode (zmk-helpers ZMK_UNICODE_*) bound per M-layer vs base layer
  = unicode entry that follows the active host OS. Novel synergy with our
  mode system; linux needs IBus, mac needs the unicode-hex input source.
- CONFIG_ZMK_SPLIT_BLE_CENTRAL_BATTERY_LEVEL_PROXY (in-tree at v0.3.0):
  exposes the right half's battery as a second GATT BAS instance - host-side
  battery widgets see both halves, zero screen estate, one Kconfig.
- Dynamic macros (record/replay) - community modules exist, maintenance and
  v0.3.0 compat unverified.

**Mouse keys sketch (discussed, not planned):** dedicated MOUSE layer,
&tog from SYS (ESC position also exits); movement on the FUNC arrow
positions (same fingers as arrows); scroll on PG_UP/PG_DN positions;
L/M/R click on the left thumb cluster; identical in both OS modes; combos
supply mod-clicks. Start &tog-only (zero deps), upgrade to auto-layer
smart-mouse later. Keymap-only, ~1h.

## Unicode + 8 profiles — ✅ built 2026-08-10, macOS leg verified on hardware
(Branch unicode-symbols: 8 BLE profiles (BT_MAX_PAIRED=9), profile_os.h
single-source OS table, &uni step-sequencer behavior, 21-symbol palette on
SYSTEM right hand — Greek by letter, operators by FUNC-number position.
macOS verified end-to-end (full palette typed; required selecting the
Unicode Hex Input source, removing US, and unticking auto-switch-per-
document). Windows leg (EnableHexNumpad registry + logoff) and Linux leg
(IBus) still to be tested when those machines are re-paired. Kill switch:
CONFIG_ANAPHASE_UNICODE=n.)
