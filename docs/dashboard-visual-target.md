# Dashboard visual target

The user-provided reference video `2026-12-04_22-28-54.mp4` is an additional visual reference for the intended AllianceX360 dashboard. It shows an Xbox 360 NXE-era dashboard presentation and should guide the next UI iterations.

## Main scene

- Wide 16:9 composition.
- Soft luminous green-to-white atmospheric background with a low horizon.
- Dark grey reflective floor with subtle circular/radial detailing.
- Large glossy lime-green square tiles arranged as a horizontal perspective carousel.
- The focused tile is larger and brought forward; neighboring tiles recede in depth.
- Use original project-made artwork and icons rather than extracting copyrighted UI assets from the reference video.

## Navigation and content

- Main categories represented by recognizable pictograms: games/controller, friends/social, media/music, photos/video, system/settings and disc/game library.
- Smooth horizontal movement between category tiles.
- A focused category opens a dark blue-grey content panel with a green focus bar.
- Secondary screens use restrained green selection highlights and clear hierarchy.
- Avatar silhouette may appear beside selected entertainment/media tiles as a visual placeholder; support a real user avatar later.

## Interaction

- Keyboard navigation for development builds and Xbox-controller navigation when gamepad input is implemented.
- Focus, selection, back, and confirm states must be distinct.
- Animate tile focus and transitions without blocking input.
- Keep layout responsive to window size and support 16:9 first.

## Implementation stages

1. Build the dashboard scene and perspective tile carousel with native Win32/GDI drawing or a dedicated renderer.
2. Add reusable category and content-panel state, with keyboard focus and smooth transitions.
3. Add controller input and avatar/profile integration.
4. Replace placeholder content with data from the actual library and, later, booted system dashboard components.

## Scope honesty

This document describes the visual target, not current implemented functionality. The current Win32 dashboard is still a basic library shell; it does not yet reproduce the 3D carousel, reflective scene, avatar system, or original Xbox 360 dashboard runtime.
