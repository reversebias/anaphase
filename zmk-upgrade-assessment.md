# ZMK Portability Assessment — Custom Split Wireless Board (2022 → v0.3.0)

## Purpose

This is the brief for an **assessment session**. The output is a written report.
Do not modify, migrate, or "fix" anything during this pass.

Two questions to answer:

1. **What does this firmware actually do?** Four years on, the source is the only
   record. Every capability must be catalogued before anything is touched.
2. **What in here is a bodge, and is it still needed?** A 2022 ZMK config for
   custom hardware is largely workarounds. Some are now redundant, some are
   load-bearing, and telling them apart is most of the value of this exercise.

The keyboard is a daily-driver with no archived `.uf2`. A change that silently
drops a feature will not be noticed until the feature is needed.

---

## 1. Context

**Hardware:** fully custom split wireless keyboard. Non-standard nRF52840 modules
— not a nice!nano, Xiao, or any off-the-shelf controller. Defined in ZMK as a
**board**, not a shield. Two SPI-driven SSD1306 OLEDs. Maltron-derived layout with
combination layers (mod1 → L1, mod2 → L2, mod1+mod2 → L3, i.e. `conditional_layers`).

**Software:** `zmk-config` last modified March 2022. At that time the tree was
pre-Zephyr-3.0 and ZMK had no numbered releases at all — everyone tracked `main`,
and the first tag, v0.1.0, did not appear until 2024-11-29. A hand-written SPI
driver for the SSD1306 was required because mainline Zephyr's was I²C-only. A set
of custom LVGL widgets exists.

**Known defect:** rare crash requiring a hardware reset. Out of scope for this
report except where the excavation turns up a plausible cause — if it does, note
it, don't chase it.

**Target:**

| | Version | Zephyr | Notes |
|---|---|---|---|
| **Target** | **v0.3.0** (2025-08-01) | 3.5 | Latest numbered release. HWMv1, LVGL 8.x. |
| Not now | `main` / v0.4 | 4.1 | HWMv2 + LVGL 9.3, both breaking |

Pin `config/west.yml` to `v0.3.0`. This decision is made — do not relitigate it,
but do size the v0.4 delta as an appendix so it can be decided later on real
numbers.

---

## 2. Ground rules

1. **Read-only pass.** No edits, no branches, no "quick fixes."
2. **Every finding gets a status.** "Probably unused" is not a status.
   "Present in source, purpose undetermined, needs owner input" is.
3. **Verify upstream claims against the actual tree** at the pinned revision —
   driver bindings, Kconfig symbol names, LVGL APIs. Where verification isn't
   possible, say so explicitly rather than asserting from memory.
4. **Preserve provenance.** When reporting that something can be deleted, state
   what replaces it and how that was confirmed.

---

## Part A — Feature excavation

The primary deliverable. Walk the whole repository and build a table:

| Feature | Defined in | Depends on | v0.3.0 risk | Status |
|---|---|---|---|---|

### Sources to mine

**`config/*.keymap`** — every layer and how it's reached; every binding;
`conditional_layers` definitions; combos; macros; custom behaviors (hold-taps,
mod-morphs, tap-dances, sticky keys); encoder/sensor bindings; `&bootloader`,
`&sys_reset`, `&bt` bindings.

**`config/*.conf`** — every non-default `CONFIG_` line is a past decision.
Produce a line-by-line verdict: does the symbol still exist at v0.3.0, is the
default now different, and what was it presumably set for. Pay attention to
timeouts, sleep behaviour, BLE settings, display config, and log levels.

**Board definition** (`config/boards/…` or a `boards/` root) — `.dts`, `.dtsi`,
`_defconfig`, `Kconfig`, `Kconfig.board`, `Kconfig.defconfig`, `board.cmake`,
`.overlay`, `.yaml`. Inventory every file and what it configures: kscan
(matrix/direct, GPIO flags, `diode-direction`), split role assignment, SPI bus
and display GPIOs (reset, DC, CS), power (DC-DC, LDO, battery divider), pin
mappings.

**Display widgets** — each widget, what event it subscribes to, what it renders.

**Anything else in the tree.** Scripts, CI files, notes, README fragments,
`.gitignore` entries that hint at deleted artifacts.

### Dead code check

Flag anything defined but never referenced: layers with no way in, behaviors
never bound, Kconfig symbols for features not present, widgets not registered.
Report separately from live features — these are candidates for deletion, but the
owner decides.

---

## Part B — Bodge archaeology

The interesting half. For each workaround found, classify it:

| Class | Meaning | Action |
|---|---|---|
| **Obsolete** | Upstream now does this natively | Delete, cite the replacement |
| **Superseded** | Upstream does it differently | Migrate to the upstream mechanism |
| **Still required** | No upstream equivalent | Port as-is |
| **Unknown** | Purpose undetermined | Escalate to owner |

For every item, state **what breaks if it's dropped**. That's the sentence that
prevents a silent regression.

### Where to dig

**`config/west.yml` — check this first, it is the highest-value single file.**
Does it point at `zmkfirmware/zmk`, or at a **fork**? Are there extra `projects`
entries? In 2022 it was common to build against a personal or community fork to
get unmerged features. If this config does, every patch in that fork is an
out-of-tree dependency that must be re-homed, and identifying them is a large
part of the migration scope.

A concrete example worth checking for: mouse keys existed only as a long-running
PR in 2022 and people forked to get them. Mouse move and scroll are now upstream
as of v0.2.0, so such a fork would be **Obsolete** — but note the API changed
between the old PR and the merged version (`&mwh` became `&msc`, and the
`MOVE_VERT`/`MOVE_HOR`/`SCROLL_*` constants were replaced), so any keymap
bindings using the old names need updating.

**Shadowed upstream files.** Anything in this repo occupying a path that also
exists upstream is an override. Identify each, and where feasible diff against
the upstream version of that era to isolate exactly what was changed and why.

**Build system hooks.** Root `CMakeLists.txt`, `Kconfig`, `zephyr/module.yml`,
`module.yml`. These declare out-of-tree drivers and modules — the SSD1306 driver
is presumably wired in this way. Also check for `.patch` / `.diff` files and any
script that applies them.

**Comment scan.** Grep the tree for `HACK`, `FIXME`, `TODO`, `XXX`, `WORKAROUND`,
`temporary`, `don't remove`, `broken`, `upstream`. 2022-you left notes; read them.

**Git history.** `git log` over the config and board files. Commit messages are
often the only surviving explanation for why a value is what it is. Note any
commit that looks like a bug workaround, and check whether the underlying bug was
since fixed upstream.

**Magic numbers.** Debounce values, timeouts, poll intervals, stack sizes, heap
sizes set away from defaults. Each one was tuned against 2022 behaviour and may
now be wrong in either direction. LVGL heap sizing is especially worth flagging
given the crash symptom.

---

## Part C — Portability verdict by subsystem

For each, give a risk rating (**clean / minor / substantial / unknown**), the
specific changes required, and the evidence.

### C1. Build system — expected: minor

The 2022 workflow will not run on current Actions. Required:

- `.github/workflows/build.yml` → call the shared reusable workflow:
  ```yaml
  on: [push, pull_request, workflow_dispatch]
  jobs:
    build:
      uses: zmkfirmware/zmk/.github/workflows/build-user-config.yml@main
  ```
- `build.yaml` at repo root — the board/shield matrix. Did not exist in the 2022
  layout; report the correct board identifiers derived from the actual board
  directory names.
- `config/west.yml` — pin ZMK revision to `v0.3.0`, and resolve any fork found
  in Part B.

Board IDs do **not** gain SoC qualifiers until Zephyr 4.1, so plain board names
remain correct at v0.3.0.

### C2. Board definition — expected: minor to substantial

HWMv1 survives through Zephyr 3.6, so the existing directory structure stays
valid at v0.3.0. No `board.yml`, no restructuring. The work is in drift:

- GPIO flag and binding forms changed across Zephyr 3.0→3.5 — identify anything
  using deprecated syntax
- kscan properties: `wakeup-source`, `diode-direction`, row/col GPIO ordering
- Kconfig symbols in `_defconfig` that no longer exist or changed default
- **nRF52840 high-voltage DC-DC**: v0.3.0 changed the default. Check whether this
  board sets it explicitly; if it relies on the old default, behaviour changes
- Split role assignment — report whether this uses two board definitions or one
  with variants

### C3. Keymap — expected: clean

Confirm rather than assume, but the syntax has been stable. `&kp`, `&mo`, `&lt`,
`&mt`, `&trans`, `&none`, `&bt` unchanged. `conditional_layers` unchanged, so the
mod1+mod2 → L3 arrangement should port untouched.

Specific checks:
- Custom hold-tap definitions — new properties exist (`require-prior-idle-ms`,
  `hold-trigger-on-release`) but nothing was removed. Report these as *available
  improvements*, not required changes.
- Deprecated combo Kconfigs — v0.3.0 restored prompts for two of these, implying
  a deprecation path. Check whether this config uses them.
- Parametrised macros — behaviour was fixed in v0.3.0, so semantics may differ
  subtly from 2022 if any are used.
- Any binding using names from a forked/unmerged feature (see the mouse-key note
  in Part B).

### C4. SSD1306 SPI driver — expected: obsolete, but verify

The custom driver may be deletable. Zephyr's display drivers were migrated onto
the **MIPI DBI** abstraction, which handles 4-wire SPI, and the SSD1306 driver
went with it.

**Verify against the actual Zephyr tree at 3.5 — do not take this on trust.**

- Does the `solomon,ssd1306` / `solomon,ssd1306fb` binding at Zephyr 3.5 support
  an SPI/MIPI-DBI bus?
- What devicetree structure is required — a `zephyr,mipi-dbi-spi` bus node with
  the panel as a child?
- **Feature parity:** does the custom driver do anything mainline doesn't?
  Unusual init sequence, charge-pump or contrast handling, partial refresh,
  rotation, non-standard resolution or offset. This is the deciding question.

Report both paths — (a) delete and use mainline, (b) keep and fix up — with a
recommendation. Path (a) is strongly preferred *if* parity holds, since it
retires the driver permanently. Parity must be demonstrated.

### C5. LVGL widgets — expected: minor at v0.3.0

Determine the actual version delta: identify the LVGL version in the old tree and
at v0.3.0 (8.x). If both are 8.x, expect minor churn. If the old code is 7.x,
expect a real port — styles, object API, and event registration all changed at
7→8.

Also check whether mainline now covers anything the widgets hand-roll. v0.2.0
added display on/off pin support, a configurable display update period, and a fix
to only default to the mono theme at 1bpp — all plausibly hand-implemented in a
2022 custom widget set.

Size the **LVGL 9.3** port separately as v0.4 appendix material:
`lv_obj_add_event_cb` → `lv_obj_add_event`, `LV_IMG_CF_*` → `LV_COLOR_FORMAT_*`,
reworked display object API.

### C6. `.conf` symbol audit — expected: minor

Line-by-line verdict on every `CONFIG_` set in the tree. Three outcomes per line:
still valid, renamed/moved (give the new name), or removed (say what replaces the
behaviour).

---

## Part D — Report format

One markdown document:

1. **Executive summary** — overall risk, and the two or three things that will
   actually consume the time
2. **Feature inventory table** (Part A) — the primary deliverable
3. **Bodge register** (Part B) — each item classified, with "what breaks if
   dropped"
4. **Subsystem verdicts** (Part C) with risk ratings
5. **File-by-file change list** — every file needing edits, with the reason
6. **Open questions for the owner** — anything undetermined from context, and
   anything where upstream behaviour couldn't be verified. Be liberal here;
   a question is cheaper than a wrong assumption.
7. **Effort estimate** per subsystem
8. **Appendix: v0.4 / Zephyr 4.1 scope** — HWMv2 board migration and LVGL 9.3
   port, estimated but not planned

---

## Deferred — do not address in this pass

Noted so they aren't lost, and so the assessment doesn't drift into them.

- **Rebuilding a 2022 rollback `.uf2`.** Separate exercise. CI can't do it (the
  shared workflow pulls a modern Docker image; the old tree needs a 2022
  toolchain), so it means a local Docker build against a pinned old
  `zmk-build-arm` tag. If Part B happens to surface the exact ZMK revision or
  Docker tag the 2022 build used, **record it** — that's the hard part of that
  job and it's free to note in passing.
- **ZMK Studio.** Available at v0.3.0. Needs a physical layout with the `keys`
  property, removal of any chosen `zmk,matrix-transform`, CDC-ACM console config
  on the board, a `&studio_unlock` binding, and headroom in RAM. If the
  excavation reveals whether a KLE or QMK JSON version of this layout exists
  anywhere, note it — that determines whether the physical layout is an import or
  a from-scratch job.
- **Mouse keys.** Upstream as of v0.2.0.
- **Ctrl+Backspace → word delete** via mod-morph:
  ```dts
  ctrl_bspc: ctrl_bspc {
      compatible = "zmk,behavior-mod-morph";
      #binding-cells = <0>;
      bindings = <&kp BSPC>, <&kp LA(BSPC)>;
      mods = <(MOD_LCTL|MOD_RCTL)>;
  };
  ```
- **Watchdog and crash instrumentation.** After a working baseline exists.

Each of these added during migration makes a regression harder to attribute.
