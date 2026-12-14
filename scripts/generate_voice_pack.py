#!/usr/bin/env python3
"""
Offline Voice-Pack Generator for Wuxing Skills.
Reads `assets/story/loc/<lang>/*_dialogue.tsv` and generates per-line audio files
under `assets/audio/voice/<lang>/<lineId>.{mp3,wav}` so the game can ship or
hot-patch recorded/AI voice packs post-release without recompiling.

Engines:
  - edge (default for vi, recommended): Microsoft Edge Neural TTS (`pip3 install edge-tts`)
    Produces natural male/female neural Vietnamese (`vi-VN-NamMinhNeural`, `vi-VN-HoaiMyNeural`)
    and English (`en-US-AriaNeural`, `en-GB-RyanNeural`, `en-US-GuyNeural`) `.mp3` clips.
    Works on macOS 12+, Windows, Linux, Android (no macOS 13+ Linh voice required).
  - mac: Built-in macOS `say` (`.wav`).

Usage:
    pip3 install edge-tts
    python3 scripts/generate_voice_pack.py --lang vi
    python3 scripts/generate_voice_pack.py --lang en
    python3 scripts/generate_voice_pack.py --lang vi --only scene_cake_0
"""
import argparse
import asyncio
import glob
import os
import subprocess
import sys


def pick_edge_voice(speaker: str, lang: str):
    """Returns (voice_name, rate_str, pitch_str) for edge-tts."""
    s = speaker or ""
    if lang.startswith("en"):
        if any(k in s for k in ("Keeper", "Phac", "Sam", "Ninh", "Old")):
            return "en-GB-RyanNeural", "-8%", "-4Hz"
        if any(k in s for k in ("A Ba", "Duc", "Coi", "Uncle", "Man")):
            return "en-US-GuyNeural", "+0%", "+0Hz"
        if any(k in s for k in ("Tieu Linh", "Ti")):
            return "en-US-AnaNeural", "+8%", "+4Hz"
        return "en-US-AriaNeural", "+0%", "+0Hz"

    # Vietnamese neural casting (NamMinh = male, HoaiMy = female)
    if any(k in s for k in ("Từ", "Phác", "Sầm", "Ninh", "Lão", "Ông", "Chú")):
        return "vi-VN-NamMinhNeural", "-10%", "-6Hz"   # Elder male
    if any(k in s for k in ("A Bá", "Đực", "Còi", "Thợ", "Lính", "Bính")):
        return "vi-VN-NamMinhNeural", "+2%", "+0Hz"    # Young/adult male
    if any(k in s for k in ("Tiểu Linh", "Tí")):
        return "vi-VN-HoaiMyNeural", "+10%", "+6Hz"    # Spirit / child
    if any(k in s for k in ("Lựu", "Sương", "Bà")):
        return "vi-VN-HoaiMyNeural", "-10%", "-4Hz"    # Elder female
    if any(k in s for k in ("A Mây", "Hạnh", "Liên", "Cô", "Chị")):
        return "vi-VN-HoaiMyNeural", "+2%", "+2Hz"     # Young female
    return "vi-VN-NamMinhNeural", "-2%", "-2Hz"        # Narrator


def pick_mac_voice(speaker: str, lang: str):
    if lang.startswith("en"):
        if any(k in speaker for k in ("Keeper", "Phac", "Sam", "Ninh")):
            return "Daniel", "162"
        if any(k in speaker for k in ("A Ba", "Duc", "Coi")):
            return "Alex", "182"
        if any(k in speaker for k in ("Tieu Linh", "Ti")):
            return "Samantha", "198"
        return "Samantha", "178"
    if any(k in speaker for k in ("Từ", "Phác", "Sầm", "Lựu", "Sương", "Ninh")):
        return "Linh", "156"
    if any(k in speaker for k in ("Tiểu Linh", "Tí")):
        return "Linh", "198"
    return "Linh", "178"


def load_entries(lang: str, only: str):
    tsv_files = sorted(glob.glob(f"assets/story/loc/{lang}/*_dialogue.tsv"))
    entries = []
    for path in tsv_files:
        with open(path, "r", encoding="utf-8-sig") as fp:
            for raw in fp:
                line = raw.rstrip("\r\n")
                if not line or line.startswith("#"):
                    continue
                parts = line.split("\t")
                if len(parts) < 2:
                    continue
                key = parts[0].strip()
                speaker = parts[1].strip() if len(parts) >= 3 else ""
                text = parts[2].strip() if len(parts) >= 3 else parts[1].strip()
                if not key or not text:
                    continue
                if only and key != only:
                    continue
                entries.append((key, speaker, text))
    return entries


async def generate_edge(entries, lang: str, out_dir: str, concurrency: int, force: bool):
    import edge_tts

    sem = asyncio.Semaphore(concurrency)
    done = 0

    async def synth_one(key: str, speaker: str, text: str):
        nonlocal done
        out_mp3 = os.path.join(out_dir, f"{key}.mp3")
        if not force and os.path.exists(out_mp3) and os.path.getsize(out_mp3) > 0:
            done += 1
            return
        voice, rate, pitch = pick_edge_voice(speaker, lang)
        async with sem:
            comm = edge_tts.Communicate(text, voice=voice, rate=rate, pitch=pitch)
            await comm.save(out_mp3)
        done += 1
        print(f"  [{done}/{len(entries)}] {key}.mp3 ({voice})")

    await asyncio.gather(*(synth_one(k, sp, tx) for k, sp, tx in entries))
    return done


def main():
    ap = argparse.ArgumentParser(description="Generate external voice pack from dialogue TSVs.")
    ap.add_argument("--lang", default="vi", help="Language code (vi, en, ...)")
    ap.add_argument("--only", default="", help="Generate only a single key")
    ap.add_argument("--engine", choices=["edge", "mac"], default="edge",
                    help="TTS engine: 'edge' (neural Vietnamese/English MP3, recommended) or 'mac' (macOS say WAV)")
    ap.add_argument("--concurrency", type=int, default=4, help="Parallel requests for edge-tts")
    ap.add_argument("--force", action="store_true", help="Overwrite existing audio files")
    args = ap.parse_args()

    entries = load_entries(args.lang, args.only)
    if not entries:
        print(f"No dialogue entries found for lang={args.lang}", file=sys.stderr)
        return 1

    out_dir = f"assets/audio/voice/{args.lang}"
    os.makedirs(out_dir, exist_ok=True)

    if args.engine == "edge":
        try:
            import edge_tts  # noqa: F401
        except ImportError:
            print("edge-tts is not installed. Install it once with:\n  pip3 install edge-tts", file=sys.stderr)
            return 2
        count = asyncio.run(generate_edge(entries, args.lang, out_dir, args.concurrency, args.force))
        print(f"Generated/verified {count} neural MP3 clips in {out_dir}/")
        return 0

    generated = 0
    for key, speaker, text in entries:
        voice, rate = pick_mac_voice(speaker, args.lang)
        out_wav = os.path.join(out_dir, f"{key}.wav")
        if not args.force and os.path.exists(out_wav) and os.path.getsize(out_wav) > 0:
            generated += 1
            continue
        subprocess.run(
            ["say", "-v", voice, "-r", rate, "--data-format=LEI16@22050", "-o", out_wav, text],
            check=True,
        )
        generated += 1
    print(f"Generated {generated} macOS WAV clips in {out_dir}/")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
