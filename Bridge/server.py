import io
import time
import threading
import textwrap
import requests
import pychromecast
from flask import Flask, Response
from PIL import Image, ImageDraw, ImageFont, ImageEnhance

app = Flask(__name__)
is_playing = False
last_art_url = ""
cached_art = None


def clean_text(text):
    if not text:
        return ""
    return " ".join(str(text).encode("ascii", "ignore").decode().split())


def render_message(line1, line2=""):
    img = Image.new("1", (128, 64), 0)
    draw = ImageDraw.Draw(img)
    font = ImageFont.load_default()
    draw.text((0, 3), clean_text(line1)[:21], font=font, fill=1)
    if line2:
        draw.text((0, 20), clean_text(line2)[:21], font=font, fill=1)
    return img.tobytes()


latest_frame = render_message("Searching Bose...")


def render_frame(title, artist, art_url):
    global last_art_url, cached_art
    img = Image.new("1", (128, 64), 0)
    draw = ImageDraw.Draw(img)
    font = ImageFont.load_default()

    draw.text((0, 3), clean_text(title)[:21], font=font, fill=1)

    if art_url and art_url != last_art_url:
        try:
            resp = requests.get(art_url, timeout=5)
            cover = Image.open(io.BytesIO(resp.content)).convert("L")
            cover = cover.resize((48, 48), Image.LANCZOS)
            cover = ImageEnhance.Contrast(cover).enhance(1.5)
            cached_art = cover.convert("1")
            last_art_url = art_url
        except Exception as e:
            print("Art fetch error:", e)
            cached_art = None
    elif not art_url:
        cached_art = None
        last_art_url = ""

    if cached_art:
        img.paste(cached_art, (0, 16))

    lines = textwrap.wrap(clean_text(artist), width=12)[:2]
    y = 18
    for line in lines:
        draw.text((54, y), line, font=font, fill=1)
        y += 11

    return img.tobytes()


def chromecast_loop():
    global latest_frame, is_playing
    while True:
        print("Searching for Bose Soundbar on Wi-Fi...")
        latest_frame = render_message("Searching Bose...")
        chromecasts, browser = pychromecast.get_chromecasts(timeout=10)

        if not chromecasts:
            print("No Chromecast devices found. Retrying...")
            latest_frame = render_message("Bose Not Found", "Retrying...")
            time.sleep(5)
            continue

        target = None
        for cc in chromecasts:
            print("Found device:", cc.cast_info.friendly_name)
            if "bose" in cc.cast_info.friendly_name.lower() or "soundbar" in cc.cast_info.friendly_name.lower():
                target = cc
                break

        if not target:
            target = chromecasts[0]

        print("Connecting to:", target.cast_info.friendly_name)
        latest_frame = render_message("Connecting Bose...")
        target.wait()
        mc = target.media_controller

        while True:
            try:
                status = mc.status
                title = status.title or "Nothing Playing"
                artist = status.artist or ""
                if not artist and status.media_metadata:
                    artist = status.media_metadata.get("subtitle") or ""
                art_url = status.images[0].url if status.images else ""
                is_playing = (status.player_state == "PLAYING")
                latest_frame = render_frame(title, artist, art_url)
            except Exception as e:
                print("Poll error:", e)
            time.sleep(2)


@app.route("/frame")
def get_frame():
    payload = bytes(latest_frame) + bytes([1 if is_playing else 0])
    return Response(payload, mimetype="application/octet-stream")


if __name__ == "__main__":
    t = threading.Thread(target=chromecast_loop, daemon=True)
    t.start()
    app.run(host="0.0.0.0", port=5000)