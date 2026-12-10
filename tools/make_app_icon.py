from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
ICON_PATH = ROOT / "res" / "app.ico"
PREVIEW_PATH = ROOT / "res" / "app-icon-preview.png"
FONT_PATH = "/mnt/c/Windows/Fonts/segoeuib.ttf"


def render_master() -> Image.Image:
    image = Image.new("RGBA", (1024, 1024), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    draw.rounded_rectangle(
        (72, 72, 952, 952),
        radius=224,
        fill=(7, 24, 43, 255),
        outline=(214, 236, 255, 220),
        width=14,
    )

    draw.rounded_rectangle(
        (388, 236, 810, 626),
        radius=104,
        fill=(24, 111, 205, 255),
    )
    draw.rounded_rectangle(
        (304, 310, 758, 690),
        radius=104,
        fill=(38, 145, 235, 255),
    )
    draw.rounded_rectangle(
        (206, 392, 682, 818),
        radius=94,
        fill=(244, 250, 255, 255),
        outline=(255, 255, 255, 255),
        width=14,
    )

    draw.rounded_rectangle(
        (242, 430, 646, 472),
        radius=21,
        fill=(10, 132, 255, 255),
    )

    font = ImageFont.truetype(FONT_PATH, 360)
    text = "1"
    box = draw.textbbox((0, 0), text, font=font)
    text_width = box[2] - box[0]
    text_height = box[3] - box[1]
    text_x = 444 - text_width / 2
    text_y = 636 - text_height / 2 - box[1]
    draw.text(
        (text_x, text_y),
        text,
        font=font,
        fill=(8, 43, 78, 255),
    )

    return image


def main() -> None:
    ICON_PATH.parent.mkdir(parents=True, exist_ok=True)
    master = render_master()
    master.resize((512, 512), Image.Resampling.LANCZOS).save(PREVIEW_PATH)
    master.save(
        ICON_PATH,
        format="ICO",
        sizes=[(16, 16), (20, 20), (24, 24), (32, 32),
               (40, 40), (48, 48), (64, 64), (128, 128), (256, 256)],
    )
    print(f"wrote {ICON_PATH}")
    print(f"wrote {PREVIEW_PATH}")


if __name__ == "__main__":
    main()
