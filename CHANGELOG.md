English | [简体中文](CHANGELOG.zh-CN.md) | [繁體中文](CHANGELOG.zh-TW.md) | [日本語](CHANGELOG.ja.md)

# Changelog

## 1.2.1 - 2026-12-23

### Changed
- Shorten the descriptions of the mod and its settings; the details are in the README
- Rename the two tie settings and shorten the Shift+Alt drag tip to "New pattern copy"

## 1.2.0 - 2026-12-19

### Changed
- **Breaking:** Run on Cubase Pro 16.0.10.208 instead of 16.0.5.174; keep 1.0 while you stay on Cubase 16.0.5
- Require Cubays 1.2.0 or later

## 1.0.0 - 2026-12-18

_First stable release._

### Changed
- Require Cubays 1.0.0 or later

## 0.5.0 - 2026-11-28

### Changed
- **Breaking:** End a tie that crosses an Alt cut at the cut, in front of any note or tie in its way, instead of keeping extra steps for its tail; for Cubase's own wrapping, as in the step count boxes, turn on "Wrap a crossing tie round on an Alt cut" and turn off "Clear leftover tie steps on an Alt cut"

### Added
- Add the setting "Wrap a crossing tie round on an Alt cut" (off by default) to wrap a tie that crosses the cut round to the start of the lane as Cubase does
- Add the setting "Clear leftover tie steps on an Alt cut" (on by default; off is Cubase's own behaviour) to keep broken tie leftovers from silencing a note inside the new length or turning a single note into a longer tie, and, with the wrap setting off, from wrapping, shortening or clearing a sounding tie that crosses the cut

## 0.4.1 - 2026-11-27

### Changed
- Do less work on each mouse move while dragging an event edge with Alt

### Fixed
- Stop a single note inside the new length from becoming a longer tied note when an Alt truncate keeps a tie's tail
