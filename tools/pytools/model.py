"""Map Tool data model: project state, text output, PNG export, save/load.

Kept free of any GUI code so it can be unit tested on its own.

Coordinate spaces
-----------------
* "World" coordinates are the pixel coordinates of the background image
  (or of an unbounded blank sheet when no image is imported). Everything the
  user clicks is stored in world coordinates, so floor points and labelled
  points stay attached to the image features they were traced over.
* "Map" coordinates are what the tool outputs: world coordinates relative to
  the user-defined origin (map = world - origin). +x right, +y down.
"""

from __future__ import annotations

import base64
import io
import json
import math
from dataclasses import dataclass, field

from PIL import Image, ImageDraw

FILE_FORMAT = "map_tool"
FILE_VERSION = 1

DEFAULT_WIDTH = 1280
DEFAULT_HEIGHT = 720

# Colours used when overlays are drawn into an exported PNG.
FLOOR_COLOUR = (0, 220, 255)
LABEL_COLOUR = (255, 80, 80)
LABEL_TEXT_COLOUR = (255, 255, 255)


@dataclass
class LabelledPoint:
    label: str
    x: int  # world coordinates
    y: int


@dataclass
class Project:
    background: Image.Image | None = None
    origin: tuple[int, int] = (0, 0)  # world coordinates
    width: int = DEFAULT_WIDTH
    height: int = DEFAULT_HEIGHT
    floor: list[tuple[int, int]] = field(default_factory=list)  # world coords
    labels: list[LabelledPoint] = field(default_factory=list)
    next_label_number: int = 1

    # ------------------------------------------------------------------ edits

    def set_background(self, image: Image.Image, resize_map: bool = True) -> None:
        """Use `image` as the background, optionally sizing the map to match it."""
        self.background = normalise_image(image)
        if resize_map:
            self.width, self.height = self.background.size

    def add_floor_point(self, x: int, y: int) -> None:
        self.floor.append((int(x), int(y)))

    def add_label(self, x: int, y: int, label: str | None = None) -> LabelledPoint:
        """Add a labelled point. A blank label becomes `Point #N`.

        N comes from a counter that only ever increases (until the labels are
        cleared), so deleting a point never produces duplicate default names.
        """
        label = (label or "").strip()
        if not label:
            label = f"Point #{self.next_label_number}"
        self.next_label_number += 1
        point = LabelledPoint(label, int(x), int(y))
        self.labels.append(point)
        return point

    def clear_floor(self) -> None:
        self.floor.clear()

    def clear_labels(self) -> None:
        self.labels.clear()
        self.next_label_number = 1

    # ------------------------------------------------------------ conversion

    def to_map(self, x: int, y: int) -> tuple[int, int]:
        return x - self.origin[0], y - self.origin[1]

    def floor_map_points(self) -> list[tuple[int, int]]:
        return [self.to_map(x, y) for x, y in self.floor]

    def label_map_points(self) -> list[tuple[str, int, int]]:
        return [(p.label, *self.to_map(p.x, p.y)) for p in self.labels]

    # ---------------------------------------------------------------- output

    def floor_c_array(self, name: str = "area_points") -> str:
        pts = ", ".join(f"{{{x}, {y}}}" for x, y in self.floor_map_points())
        return f"area_point {name}[] = {{{pts}}};"

    def labels_text(self) -> str:
        return "\n".join(f"{label}: ({x}, {y})" for label, x, y in self.label_map_points())

    def points_export_text(self) -> str:
        """Everything for the "Export Points" file."""
        floor = self.floor_map_points()
        lines = [
            "// Map Tool export",
            f"// Origin (world/image pixels): {self.origin[0]}, {self.origin[1]}",
            f"// Map size: {self.width} x {self.height}",
            "",
            "typedef struct {",
            "    int x;",
            "    int y;",
            "} area_point;",
            "",
            f"// Floor layout: {len(floor)} points, closed polygon (last point joins the first)",
            self.floor_c_array(),
            "",
            "// Floor layout points",
        ]
        # The lists are written as comments so the whole file stays valid C.
        lines += [f"//   {i}: ({x}, {y})" for i, (x, y) in enumerate(floor, 1)] or ["//   (none)"]
        lines += ["", "// Labelled points"]
        lines += [f"//   {label}: ({x}, {y})" for label, x, y in self.label_map_points()] or ["//   (none)"]
        return "\n".join(lines) + "\n"

    def render_export(self, include_overlays: bool = False) -> Image.Image:
        """Render the map area (origin to origin + width/height) as an image.

        Anything not covered by the background image is black. Overlays (the
        floor polygon and labelled points) are optional.
        """
        out = Image.new("RGB", (self.width, self.height), (0, 0, 0))
        ox, oy = self.origin
        if self.background is not None:
            bg = self.background
            mask = bg if bg.mode == "RGBA" else None
            out.paste(bg.convert("RGB"), (-ox, -oy), mask)
        if include_overlays:
            draw = ImageDraw.Draw(out)
            floor = self.floor_map_points()
            if len(floor) >= 2:
                draw.line(floor + [floor[0]], fill=FLOOR_COLOUR, width=2)
            for x, y in floor:
                draw.rectangle((x - 2, y - 2, x + 2, y + 2), fill=FLOOR_COLOUR)
            for label, x, y in self.label_map_points():
                draw.ellipse((x - 4, y - 4, x + 4, y + 4), fill=LABEL_COLOUR)
                draw.text((x + 7, y - 6), label, fill=LABEL_TEXT_COLOUR)
        return out

    # ------------------------------------------------------------- save/load

    def to_dict(self) -> dict:
        image_b64 = None
        if self.background is not None:
            buf = io.BytesIO()
            self.background.save(buf, format="PNG")
            image_b64 = base64.b64encode(buf.getvalue()).decode("ascii")
        return {
            "format": FILE_FORMAT,
            "version": FILE_VERSION,
            "origin": list(self.origin),
            "width": self.width,
            "height": self.height,
            "floor": [list(p) for p in self.floor],
            "labels": [{"label": p.label, "x": p.x, "y": p.y} for p in self.labels],
            "next_label_number": self.next_label_number,
            "image_png_base64": image_b64,
        }

    @classmethod
    def from_dict(cls, data: dict) -> "Project":
        if data.get("format") != FILE_FORMAT:
            raise ValueError("Not a Map Tool project file.")
        if data.get("version", 0) > FILE_VERSION:
            raise ValueError("Project file was made by a newer version of Map Tool.")
        background = None
        if data.get("image_png_base64"):
            raw = base64.b64decode(data["image_png_base64"])
            background = normalise_image(Image.open(io.BytesIO(raw)))
        labels = [LabelledPoint(str(p["label"]), int(p["x"]), int(p["y"])) for p in data.get("labels", [])]
        return cls(
            background=background,
            origin=(int(data["origin"][0]), int(data["origin"][1])),
            width=int(data["width"]),
            height=int(data["height"]),
            floor=[(int(x), int(y)) for x, y in data.get("floor", [])],
            labels=labels,
            next_label_number=int(data.get("next_label_number", len(labels) + 1)),
        )

    def save(self, path: str) -> None:
        with open(path, "w", encoding="utf-8") as f:
            json.dump(self.to_dict(), f)

    @classmethod
    def load(cls, path: str) -> "Project":
        with open(path, encoding="utf-8") as f:
            return cls.from_dict(json.load(f))


def line_angle(start: tuple[int, int], end: tuple[int, int]) -> float | None:
    """Angle of the line start -> end in degrees, measured clockwise from the
    horizontal through `start` (because +y is down), in the range [0, 360).

    (100, 100) -> (150, 150) is 45; straight up is 270. None if the points match.
    """
    dx, dy = end[0] - start[0], end[1] - start[1]
    if dx == 0 and dy == 0:
        return None
    return math.degrees(math.atan2(dy, dx)) % 360


def line_length(start: tuple[int, int], end: tuple[int, int]) -> float:
    """Length (hypotenuse) of the line start -> end in pixels."""
    return math.hypot(end[0] - start[0], end[1] - start[1])


# Snap directions for one quadrant, mirrored into the other three below. Most
# are whole-pixel steps, so every snapped point lies exactly on the line:
# 26.6 and 63.4 are really the 2:1 and 1:2 slopes (atan 1/2 = 26.565 degrees).
# 30 and 60 cannot be hit exactly in whole pixels, so they get the nearest pixel.
_QUADRANT_SNAPS: list[tuple[tuple[float, float], bool]] = [
    ((1, 0), True),  # 0
    ((2, 1), True),  # 26.6
    ((math.cos(math.radians(30)), math.sin(math.radians(30))), False),  # 30
    ((1, 1), True),  # 45
    ((math.cos(math.radians(60)), math.sin(math.radians(60))), False),  # 60
    ((1, 2), True),  # 63.4
]
SNAP_DIRECTIONS: list[tuple[tuple[float, float], bool]] = []
for _quarter in range(4):  # rotate 90 degrees clockwise each time: (x, y) -> (-y, x)
    for (_dx, _dy), _exact in _QUADRANT_SNAPS:
        for _ in range(_quarter):
            _dx, _dy = -_dy, _dx
        SNAP_DIRECTIONS.append(((_dx, _dy), _exact))
SNAP_ANGLES = [math.degrees(math.atan2(dy, dx)) % 360 for (dx, dy), _ in SNAP_DIRECTIONS]
SNAP_TOLERANCE = 1.7  # degrees: just under half the 3.4 degree gap between 26.6 and 30


def snap_point(
    start: tuple[int, int], end: tuple[int, int], tolerance: float = SNAP_TOLERANCE
) -> tuple[tuple[int, int], bool]:
    """Snap `end` so the line start -> end lies on the nearest snap angle, if the
    line's angle is within `tolerance` degrees of one. Returns (point, snapped).

    The cursor is projected onto the snap line, so the length is kept as far as
    whole pixels allow. A snapped point never lands back on `start`.
    """
    angle = line_angle(start, end)
    if angle is None:
        return end, False
    best = min(range(len(SNAP_ANGLES)), key=lambda i: _angle_diff(angle, SNAP_ANGLES[i]))
    if _angle_diff(angle, SNAP_ANGLES[best]) > tolerance:
        return end, False
    (vx, vy), exact = SNAP_DIRECTIONS[best]
    dx, dy = end[0] - start[0], end[1] - start[1]
    t = (dx * vx + dy * vy) / (vx * vx + vy * vy)  # projection, in steps of (vx, vy)
    if exact:
        k = max(1, round(t))
        sx, sy = k * vx, k * vy
    else:
        # Round along the longer axis, then pick the closest pixel on the other.
        if abs(vx) >= abs(vy):
            sx = round(t * vx) or (1 if vx > 0 else -1)
            sy = round(sx * vy / vx)
        else:
            sy = round(t * vy) or (1 if vy > 0 else -1)
            sx = round(sy * vx / vy)
    return (start[0] + int(sx), start[1] + int(sy)), True


def _angle_diff(a: float, b: float) -> float:
    d = abs(a - b) % 360
    return min(d, 360 - d)


def normalise_image(image: Image.Image) -> Image.Image:
    """Convert to RGB, or RGBA if the image has any transparency."""
    image.load()
    has_alpha = image.mode in ("RGBA", "LA", "PA") or (image.mode == "P" and "transparency" in image.info)
    return image.convert("RGBA" if has_alpha else "RGB")
