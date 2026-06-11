# 🐾 OpenPaw Robot — V3 "PawMe" (Current Generation, Nov 2025 → ongoing)

The third generation of the **OpenPaw / PawMe** robot — the pivot from the rolling sphere
([V1](https://github.com/openpawrobotai/openpaw-v1),
[V2](https://github.com/openpawrobotai/openpaw-v2)) to a **two-wheeled desktop companion**
with a tilting head, expressive dot-matrix LED eyes, camera, microphone, speaker, laser,
distance & temperature sensors.

**Platform:** Seeed Studio XIAO-ESP32S3 + Seeed camera board · N20 DC motors ·
3 servos (head) · 1× 18650 battery · custom Top/Head, Base and Display PCBs (JLCPCB) ·
USB-C charging · designed accessories: charging dock & treat dispenser.

## 📖 What Was Done (Development History)

**Timeline: industrial design from 17 Nov 2025, engineering from Jan 2026; ongoing.**

- **Nov–Dec 2025** — industrial-design phase: design discovery (3 Dec), concept reference
  pack (7 Dec), monochrome dot-matrix eyes chosen over RGB (19 Dec), final form
  "option F" picked (30 Dec), CMF specification (31 Dec).
- **Jan 2026** — engineering ramp: full design pack delivered (renders, CAD, Figma,
  animations — 5 Jan); parametric CAD recreation with internal packaging (9 Jan);
  single-18650 power decision (11 Jan); N20 motors selected (17 Jan); 3D-printed dummy
  model (21 Jan); PCB outlines handed to electronics (25 Jan); SolidWorks assembly export
  (27 Jan); Top/Head PCB completed (29 Jan).
- **Feb 2026** — Base board done (1 Feb); custom display PCBs ordered at JLCPCB (2 Feb);
  components ordered from Robu, Evelta, Sunrom, Robocraze & Flyrobo (7 Feb); first
  mechanical iteration assembled (9 Feb); head-tilt mechanism fixed (12 Feb); exploded-view
  3D PDF produced for the website & patent filing (12 Feb); display first lit up (24 Feb);
  **first full electro-mechanical assembly (25 Feb)**. XIAO-ESP32S3 ran out of I/O pins —
  battery fuel gauge deferred to the next board revision (26 Feb).
- **Mar 2026** — 🎉 **"the robot has come to life"**: boot sequence with eye expressions,
  sounds and head tilt (9 Mar); ESP-hosted web app with live video, dual joysticks,
  camera-following eyes and horn (12 Mar); motor "sound engine" masking real motor noise
  (14 Mar — flagged for the patent); higher-torque lower-RPM motors swapped in (5 Mar);
  painted, finished prototype assembled (24–29 Mar); **Red Dot Design Concept** filed
  (~15 Mar) and **A'Design Award** submitted (27 Mar); charging dock prototyping (12 Mar);
  treat dispenser deferred to a Kickstarter stretch goal (12 Mar).
- **Known issue at chat end (29 Mar 2026):** forward center-of-gravity causes occasional
  "ski" skids — front-caster fix planned for the next mechanical revision.

## 📁 Repository Layout

| Folder | Contents |
|:---|:---|
| `Mechanical/` | **Final assembly STEP (2026-03-08)**, exploded-view 3D PDF, SolidWorks source export (27 Jan, pre-validation) |
| `Electrical/Schematics/` | Top Board, Base Board & Display V1 schematics (PDF) |
| `Electrical/PCB Outlines & 3D Models/` | Main/Base PCB outlines (DXF + PDF), Top Board 3D models (.stp/.step incl. final `Top_Board_CUT`) |
| `Firmware/MAIN_CODE/` | Main production firmware (imported from [PAWME_FIRMWARE_2](https://github.com/tonhazarika/PAWME_FIRMWARE_2)) |
| `Firmware/pawme_bringup_test/`, `pawme_face_test/`, `Test Firmwares/` | Bring-up, display and module test sketches (audio, I2C sensors, remote control) |
| `Firmware/Eyes Expressions Designs/` | Eye-expression headers + `expression_designer.html` tool |
| `Design/` | Design discovery deck, concept reference, CMF specification, logo preview, product renders |
| `Docs/` | Market research, A'Design award submission package |

### File provenance notes

- `Pawme_Assembly (final, 2026-03-08).STEP` is the **latest** CAD of the full assembly with
  internal components (earlier revisions from 27/30/31 Jan and 4 Feb exist in the team
  archive; the 30 Jan one is corrupt — ignore it).
- `Top_Board_CUT (final, 2026-02-04).step` is the frozen top-board geometry.
- The SolidWorks zip (27 Jan) predates the Feb validation changes — use the STEP as truth.

## ⚠️ Missing Files (known to exist, not yet in this repo)

- **PCB design sources & Gerbers** — only outlines (DXF), schematics (PDF) and 3D models are
  archived. The native EDA projects and the fab files sent to JLCPCB (display board, 1–2 Feb
  2026; base/top boards, 7 Feb 2026) are with the electronics team.
- **Final BOM** — component orders were placed across Robu/Evelta/Sunrom/Robocraze/Flyrobo
  (7 Feb 2026) but no consolidated V3 BOM was archived.
- **STEP files dropped by the WhatsApp export** ("document omitted"):
  `Top_Board_PCB_Subassembly.STEP` (30 Jan), `Top Board.step` + `Base_Board.step` (1 Feb),
  `Rolling+Robot+Base+Board.stp` (7 Feb), `Pawme_Assembly.pdf` line drawing (22 Feb).
- **Design source archive** — the designer's full Drive folder (CAD for robot + dock, all
  iteration decks, expression/head-movement renders, animations, Figma file — 5 Jan 2026).
- **Mobile app source** — WebView app shipped as Play Store `ai.ayvalabs.pawme` (21 Feb 2026).
- **Patent & award documents** — exploded view was used for the patent filing (11 Feb);
  Red Dot submission doc (14 Mar) is a Google Doc in the team Drive.
- **Firmware lineage** — `PAWME_FIRMWARE_2` (imported here) is the current source; its
  ancestor `ESP_ROBOT_FIRMWARE` (`github.com/Lalith1011/ESP_ROBOT_FIRMWARE`) is not mirrored.

## 🤖 Other Versions

- [openpaw-v1](https://github.com/openpawrobotai/openpaw-v1) — ESP-ROLL replica (spherical ball-bot, Jul–Sep 2025)
- [openpaw-v2](https://github.com/openpawrobotai/openpaw-v2) — custom rolling robot, 10-unit batch (Sep 2025–Jan 2026)

---

*Part of the OpenPaw project — open-source AI companion robot for the whole family.*
