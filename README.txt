Frame Timing Analyzer 1.1.0
Target: Geode 5.11.2 / Geometry Dash 2.2081 / Android and Windows

What this version does:
- Reads standard GDR2 binary replay files (Eclipse/GDReplayFormat v2).
- Extracts replay metadata and input events, including delta-coded frames,
  press/release state, player 1/player 2, platformer button IDs, and optional
  per-input extension payloads (skipped safely when not interpreted).
- Counts press events and estimates each press's phase against 240, 360 and
  480 FPS frame boundaries using the replay's recorded tick rate.
- Shows macro click count, near-boundary counts, and a per-click list with the
  advance-to-previous / delay-to-next-target-frame distance at all three rates,
  plus live click timing.
- Does not delay, modify, inject, buffer, or replay game inputs.

How to use:
1. Build and install the mod with Geode for GD 2.2081.
2. Open Geode mod settings for Frame Timing Analyzer.
3. Choose your Eclipse .gdr2 in "GDR2 macro file".
4. Enter a level. The HUD shows the macro's click timing summary.

Important interpretation:
The advance/delay values are distances to the nearest target FPS frame boundary,
not proven safe gameplay windows. A real frame-perfect success window depends on
level geometry, player physics, collision state, and the exact input simulation.
This mod does not simulate those conditions and must not label these estimates
as guaranteed frame-perfect windows.

Test fixture:
TEAR.gdr2 is included. Its standard GDR2 header indicates author Wspacess,
bot EclipseBot, level Tears of sin, a 240 TPS recording, and 63 input records.
The parser extracts 63 records and counts only press (down) events for analysis.

Build status:
The source has not been compiled against the Geode SDK in this environment.
Use the included build.yml GitHub Actions workflow or run `geode build` with
GEODE_SDK installed. Android compatibility therefore still needs a real build
and in-game test before calling this release verified.
