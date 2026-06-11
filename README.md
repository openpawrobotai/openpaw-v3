# 🐾 OpenPaw Robot — V3 (Current Generation)

Third-generation hardware of the **OpenPaw / PawMe** open-source family companion robot.

## 📁 Repository Layout

| Folder | Contents |
|:---|:---|
| `Mechanical/` | CAD, STLs & mechanical design files *(import from Drive in progress)* |
| `Electrical/` | Schematics & PCB design files |
| `Firmware/` | ESP32 firmware — main code, bring-up & test firmwares, eye-expression assets |
| `Design/` | Industrial design & product renders |
| `Docs/` | Research & product documentation |

## 🧠 Firmware

The firmware in this repo was imported from [tonhazarika/PAWME_FIRMWARE_2](https://github.com/tonhazarika/PAWME_FIRMWARE_2) (the active V3 firmware source).

- `Firmware/MAIN_CODE/` — main production firmware
- `Firmware/pawme_bringup_test/` — board bring-up test sketch
- `Firmware/pawme_face_test/` — display/eyes test sketch
- `Firmware/Test Firmwares/` — standalone module tests (audio, I2C sensors, remote control)
- `Firmware/Eyes Expressions Designs/` — eye expression headers + `expression_designer.html` tool

## 🤖 Other Versions

- [openpaw-v1](https://github.com/Open-Paw-Robot/openpaw-v1) — first prototype
- [openpaw-v2](https://github.com/Open-Paw-Robot/openpaw-v2) — second prototype

---

*Part of the [Open-Paw-Robot](https://github.com/Open-Paw-Robot) organization — open-source AI companion robot for the whole family.*
