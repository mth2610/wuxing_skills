# Story Module Landmines

> Distilled lessons for `story/` (`Symptom → Cause → Rule`). Cross-cutting traps belong in root `ENGINE_LANDMINES.md`.

### Truncated UTF-8 Vietnamese text in fixed UI buffers
- **Symptom:** Garbled replacement glyphs (``) at the end of wrapped dialogue/reader lines when truncating a section slice to a fixed byte buffer.
- **Cause:** Vietnamese UTF-8 characters occupy 2–3 bytes; slicing at `outCap - 1` can land on a continuation byte (`0x80..0xBF`).
- **Rule:** Always step back while `(byte & 0xC0) == 0x80` before writing `'\0'` (enforced in `StoryNovel_CopySectionText`).
