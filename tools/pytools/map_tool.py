#!/usr/bin/env python3
"""Map Tool: trace or sketch a 2D game floor layout and label points.

Run with:  python3 map_tool.py [project.mapproj]
"""

from __future__ import annotations

import math
import os
import sys
import tkinter as tk
from tkinter import filedialog, messagebox, simpledialog, ttk

from PIL import Image, ImageTk

from model import Project, line_angle, line_length, snap_point

APP_NAME = "Map Tool"
PROJECT_EXT = ".mapproj"
PROJECT_TYPES = [("Map Tool project", f"*{PROJECT_EXT}"), ("All files", "*")]
IMAGE_TYPES = [
    ("Images", "*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff"),
    ("All files", "*"),
]

MIN_ZOOM, MAX_ZOOM, ZOOM_STEP = 0.05, 32.0, 1.25
HIT_RADIUS = 8  # screen pixels for selecting points
SCROLL_STEP = 60  # screen pixels per wheel notch / arrow key

CANVAS_BG = "#3a3a3a"
FLOOR_COLOUR = "#00dcff"
LABEL_COLOUR = "#ff5050"
SELECT_COLOUR = "#ffe000"
ORIGIN_COLOUR = "#7CFC00"
BOUNDS_COLOUR = "#dddddd"

MODES = [
    ("select", "Select / Pan", "s"),
    ("origin", "Set Origin (0,0)", "o"),
    ("floor", "Draw Floor", "f"),
    ("label", "Label Points", "l"),
]
MODE_HINTS = {
    "select": "Click a point to select it (Delete removes it). Drag to pan.",
    "origin": "Click to place the 0,0 origin.",
    "floor": "Click to add floor points (the last joins the first). Backspace undoes. Shift flips snapping.",
    "label": "Click to place a labelled point.",
}


class MapToolApp:
    def __init__(self, root: tk.Tk, path: str | None = None):
        self.root = root
        self.project = Project()
        self.path: str | None = None
        self.dirty = False
        self.selection: tuple[str, int] | None = None  # ("floor"|"label", index)

        # View transform: screen = (world - view_origin) * zoom
        self.zoom = 1.0
        self.view_x = -20.0
        self.view_y = -20.0
        self._pan_start: tuple[int, int, float, float] | None = None
        self._redraw_pending = False
        self._photo: ImageTk.PhotoImage | None = None  # keep a reference
        self._mouse: tuple[int, int] | None = None  # last cursor position on the canvas
        self._fit_when_sized = False
        self._repaint_job: str | None = None

        self.mode = tk.StringVar(value="floor")
        self.width_var = tk.StringVar()
        self.height_var = tk.StringVar()
        self.status_var = tk.StringVar()
        self.coords_var = tk.StringVar()
        self.snap_var = tk.BooleanVar(value=False)  # snap floor edges to fixed angles
        self._shift = False  # Shift held: flips snap_var while drawing the floor

        self._build_menu()
        self._build_layout()
        self._bind_events()
        self.root.protocol("WM_DELETE_WINDOW", self.exit_app)
        self.mode.trace_add("write", lambda *_: self._on_mode_change())
        self.snap_var.trace_add("write", lambda *_: self._draw_cursor_overlay())

        if path:
            self._open_path(path)
        self._refresh_all()
        self._on_mode_change()

    # ================================================================ UI build

    def _build_menu(self) -> None:
        menubar = tk.Menu(self.root)
        file_menu = tk.Menu(menubar, tearoff=False)
        file_menu.add_command(label="New Project", accelerator="Ctrl+N", command=self.new_project)
        file_menu.add_command(label="Open Project...", accelerator="Ctrl+O", command=self.open_project)
        file_menu.add_command(label="Save Project", accelerator="Ctrl+S", command=self.save_project)
        file_menu.add_command(label="Save Project As...", accelerator="Ctrl+Shift+S", command=self.save_project_as)
        file_menu.add_separator()
        file_menu.add_command(label="Import Background Image...", accelerator="Ctrl+I", command=self.import_image)
        file_menu.add_command(label="Remove Background Image", command=self.remove_image)
        file_menu.add_separator()
        file_menu.add_command(label="Export Map as PNG...", accelerator="Ctrl+E", command=self.export_png)
        file_menu.add_command(label="Export Points...", accelerator="Ctrl+P", command=self.export_points)
        file_menu.add_separator()
        file_menu.add_command(label="Exit", accelerator="Ctrl+Q", command=self.exit_app)
        menubar.add_cascade(label="File", menu=file_menu)

        edit_menu = tk.Menu(menubar, tearoff=False)
        edit_menu.add_command(label="Undo Last Floor Point", accelerator="Backspace", command=self.undo_floor_point)
        edit_menu.add_command(label="Delete Selected Point", accelerator="Delete", command=self.delete_selected)
        edit_menu.add_separator()
        edit_menu.add_command(label="Clear Floor Layout", command=self.clear_floor)
        edit_menu.add_command(label="Clear All Labelled Points", command=self.clear_labels)
        menubar.add_cascade(label="Edit", menu=edit_menu)

        view_menu = tk.Menu(menubar, tearoff=False)
        view_menu.add_command(label="Zoom In", accelerator="+  / Ctrl+Wheel", command=lambda: self.zoom_by(ZOOM_STEP))
        view_menu.add_command(label="Zoom Out", accelerator="-", command=lambda: self.zoom_by(1 / ZOOM_STEP))
        view_menu.add_command(label="Actual Size (100%)", accelerator="0", command=self.zoom_actual)
        view_menu.add_command(label="Fit Map to Window", accelerator="Home", command=self.fit_map)
        menubar.add_cascade(label="View", menu=view_menu)

        tool_menu = tk.Menu(menubar, tearoff=False)
        for value, text, key in MODES:
            tool_menu.add_radiobutton(label=text, value=value, variable=self.mode, accelerator=key.upper())
        tool_menu.add_separator()
        tool_menu.add_checkbutton(label="Snap Floor Angles", variable=self.snap_var, accelerator="A")
        menubar.add_cascade(label="Tool", menu=tool_menu)

        self.root.config(menu=menubar)

    def _build_layout(self) -> None:
        # Status bar and side panel are packed before the canvas so they keep
        # their space when the window is small; the canvas gets what is left.
        status = ttk.Frame(self.root, padding=(6, 2))
        status.pack(fill="x", side="bottom")
        ttk.Label(status, textvariable=self.coords_var).pack(side="right")
        ttk.Label(status, textvariable=self.status_var).pack(side="left")

        main = ttk.Frame(self.root)
        main.pack(fill="both", expand=True)

        side = ttk.Frame(main, padding=6, width=340)
        side.pack(side="right", fill="y")
        side.pack_propagate(False)

        self.canvas = tk.Canvas(main, bg=CANVAS_BG, highlightthickness=0, width=800, height=600)
        self.canvas.pack(side="left", fill="both", expand=True)

        tools = ttk.LabelFrame(side, text="Tool", padding=6)
        tools.pack(fill="x")
        for value, text, key in MODES:
            ttk.Radiobutton(tools, text=f"{text}  [{key.upper()}]", value=value, variable=self.mode).pack(anchor="w")

        mapf = ttk.LabelFrame(side, text="Map", padding=6)
        mapf.pack(fill="x", pady=(6, 0))
        self.origin_label = ttk.Label(mapf)
        self.origin_label.grid(row=0, column=0, columnspan=4, sticky="w")
        ttk.Label(mapf, text="Width").grid(row=1, column=0, sticky="w")
        w_entry = ttk.Entry(mapf, textvariable=self.width_var, width=7)
        w_entry.grid(row=1, column=1, padx=(4, 10))
        ttk.Label(mapf, text="Height").grid(row=1, column=2, sticky="w")
        h_entry = ttk.Entry(mapf, textvariable=self.height_var, width=7)
        h_entry.grid(row=1, column=3, padx=(4, 0))
        ttk.Button(mapf, text="Apply Size", command=self.apply_size).grid(row=2, column=0, columnspan=4, sticky="ew", pady=(4, 0))
        for entry in (w_entry, h_entry):
            entry.bind("<Return>", lambda e: self.apply_size())
            entry.bind("<KP_Enter>", lambda e: self.apply_size())

        floorf = ttk.LabelFrame(side, text="Floor layout (C array)", padding=6)
        floorf.pack(fill="x", pady=(6, 0))
        frow = ttk.Frame(floorf)
        frow.pack(fill="x")
        self.floor_count_label = ttk.Label(frow)
        self.floor_count_label.pack(side="left")
        ttk.Checkbutton(frow, text="Snap angles [A]", variable=self.snap_var).pack(side="right")
        self.floor_text = tk.Text(floorf, height=6, wrap="word", font="TkFixedFont", relief="sunken", borderwidth=1)
        self.floor_text.pack(fill="x")
        fb = ttk.Frame(floorf)
        fb.pack(fill="x", pady=(4, 0))
        ttk.Button(fb, text="Copy", command=lambda: self._copy(self.project.floor_c_array())).pack(side="left")
        ttk.Button(fb, text="Undo Point", command=self.undo_floor_point).pack(side="left", padx=4)
        ttk.Button(fb, text="Clear Floor", command=self.clear_floor).pack(side="left")

        labelf = ttk.LabelFrame(side, text="Labelled points", padding=6)
        labelf.pack(fill="both", expand=True, pady=(6, 0))
        lbb = ttk.Frame(labelf)
        lbb.pack(side="bottom", fill="x", pady=(4, 0))
        lb_frame = ttk.Frame(labelf)
        lb_frame.pack(fill="both", expand=True)
        self.label_list = tk.Listbox(lb_frame, font="TkFixedFont", exportselection=False, activestyle="none")
        sb = ttk.Scrollbar(lb_frame, orient="vertical", command=self.label_list.yview)
        self.label_list.config(yscrollcommand=sb.set)
        self.label_list.pack(side="left", fill="both", expand=True)
        sb.pack(side="right", fill="y")
        self.label_list.bind("<<ListboxSelect>>", self._on_list_select)
        self.label_list.bind("<Double-Button-1>", self._on_list_double)
        self.label_list.bind("<Delete>", lambda e: self.delete_selected())
        ttk.Button(lbb, text="Copy", command=lambda: self._copy(self.project.labels_text())).pack(side="left")
        ttk.Button(lbb, text="Delete Selected", command=self.delete_selected).pack(side="left", padx=4)
        ttk.Button(lbb, text="Clear All", command=self.clear_labels).pack(side="left")

        ttk.Label(
            side,
            text="Pan: right/middle-drag, wheel, Shift+wheel, arrows\nZoom: Ctrl+wheel, + / -, 0, Home",
            foreground="#666",
            justify="left",
        ).pack(anchor="w", pady=(6, 0))

    def _bind_events(self) -> None:
        c = self.canvas
        c.bind("<Configure>", self._on_configure)
        c.bind("<ButtonPress-1>", self._on_left_press)
        c.bind("<B1-Motion>", self._on_drag)
        c.bind("<ButtonRelease-1>", self._on_release)
        for btn in (2, 3):
            c.bind(f"<ButtonPress-{btn}>", self._start_pan)
            c.bind(f"<B{btn}-Motion>", self._on_drag)
            c.bind(f"<ButtonRelease-{btn}>", self._on_release)
        c.bind("<Motion>", self._on_motion)
        c.bind("<Leave>", self._on_leave)
        # Mouse wheel: X11 uses buttons 4/5, Windows/macOS use <MouseWheel>.
        c.bind("<Button-4>", lambda e: self._on_wheel(e, 1))
        c.bind("<Button-5>", lambda e: self._on_wheel(e, -1))
        c.bind("<MouseWheel>", lambda e: self._on_wheel(e, 1 if e.delta > 0 else -1))

        r = self.root
        r.bind("<Control-n>", lambda e: self.new_project())
        r.bind("<Control-o>", lambda e: self.open_project())
        r.bind("<Control-s>", lambda e: self.save_project())
        r.bind("<Control-S>", lambda e: self.save_project_as())
        r.bind("<Control-i>", lambda e: self.import_image())
        r.bind("<Control-e>", lambda e: self.export_png())
        r.bind("<Control-p>", lambda e: self.export_points())
        r.bind("<Control-q>", lambda e: self.exit_app())
        r.bind("<Key>", self._on_key)
        for key in ("Shift_L", "Shift_R"):
            r.bind(f"<KeyPress-{key}>", lambda e: self._set_shift(True))
            r.bind(f"<KeyRelease-{key}>", lambda e: self._set_shift(False))
        # Work around lost repaints (see _schedule_repaint). The toplevel's
        # bindings also fire for every child widget, so filter on event.widget.
        r.bind("<Map>", lambda e: e.widget is r and self._schedule_repaint(), add="+")
        r.bind("<Configure>", lambda e: e.widget is r and self._schedule_repaint(), add="+")

    def _schedule_repaint(self) -> None:
        """Repaint every widget once the window has stopped moving or resizing.

        Under XWayland (e.g. Hyprland), the window manager can resize or remap
        the window just after Tk first draws it. The repaint events for widgets
        whose size did not change can get lost, so the side panel shows as grey
        blocks until the mouse hovers over each control. Sending every widget a
        synthetic <Expose> makes Tk redraw them.
        """
        if self._repaint_job is not None:
            self.root.after_cancel(self._repaint_job)
        self._repaint_job = self.root.after(150, self._repaint_all)

    def _repaint_all(self) -> None:
        self._repaint_job = None
        stack = [self.root]
        while stack:
            w = stack.pop()
            stack.extend(w.winfo_children())
            if w.winfo_ismapped():
                # Text widgets only repaint the area named in the event.
                w.event_generate("<Expose>", x=0, y=0, width=w.winfo_width(), height=w.winfo_height())

    # ============================================================= coordinates

    def world_to_screen(self, x: float, y: float) -> tuple[float, float]:
        # +0.5 puts markers in the centre of the pixel they refer to.
        return (x + 0.5 - self.view_x) * self.zoom, (y + 0.5 - self.view_y) * self.zoom

    def screen_to_world(self, sx: float, sy: float) -> tuple[int, int]:
        return math.floor(self.view_x + sx / self.zoom), math.floor(self.view_y + sy / self.zoom)

    # ================================================================ drawing

    def request_redraw(self) -> None:
        if not self._redraw_pending:
            self._redraw_pending = True
            self.root.after_idle(self._redraw)

    def _redraw(self) -> None:
        self._redraw_pending = False
        c = self.canvas
        c.delete("all")
        p = self.project
        z = self.zoom
        cw, ch = c.winfo_width(), c.winfo_height()
        ox, oy = p.origin

        # Map area is black underneath, matching how the PNG export looks.
        bx0, by0 = (ox - self.view_x) * z, (oy - self.view_y) * z
        bx1, by1 = (ox + p.width - self.view_x) * z, (oy + p.height - self.view_y) * z
        c.create_rectangle(bx0, by0, bx1, by1, fill="black", outline="")

        self._draw_background(cw, ch)

        c.create_rectangle(bx0, by0, bx1, by1, outline=BOUNDS_COLOUR, dash=(6, 4))
        c.create_text(bx1, by1 + 4, text=f"{p.width} x {p.height}", anchor="ne", fill=BOUNDS_COLOUR)

        # Origin crosshair at the top-left corner of the origin pixel.
        c.create_line(bx0 - 12, by0, bx0 + 12, by0, fill=ORIGIN_COLOUR, width=2)
        c.create_line(bx0, by0 - 12, bx0, by0 + 12, fill=ORIGIN_COLOUR, width=2)
        c.create_text(bx0 - 4, by0 - 4, text="0,0", anchor="se", fill=ORIGIN_COLOUR)

        # Floor polygon (closed: the last point joins the first).
        pts = [self.world_to_screen(x, y) for x, y in p.floor]
        flat = [v for pt in pts for v in pt]
        if len(pts) >= 3:
            c.create_polygon(flat, fill=FLOOR_COLOUR, stipple="gray25", outline=FLOOR_COLOUR, width=2)
        elif len(pts) == 2:
            c.create_line(flat, fill=FLOOR_COLOUR, width=2)
        for i, (sx, sy) in enumerate(pts):
            selected = self.selection == ("floor", i)
            r = 5 if selected else 3
            c.create_rectangle(sx - r, sy - r, sx + r, sy + r, fill=SELECT_COLOUR if selected else FLOOR_COLOUR, outline="black")

        # Labelled points.
        for i, lp in enumerate(p.labels):
            sx, sy = self.world_to_screen(lp.x, lp.y)
            selected = self.selection == ("label", i)
            if selected:
                c.create_oval(sx - 9, sy - 9, sx + 9, sy + 9, outline=SELECT_COLOUR, width=2)
            c.create_oval(sx - 5, sy - 5, sx + 5, sy + 5, fill=LABEL_COLOUR, outline="black")
            c.create_text(sx + 9, sy + 1, text=lp.label, anchor="w", fill="black")
            c.create_text(sx + 8, sy, text=lp.label, anchor="w", fill=SELECT_COLOUR if selected else "white")

        self._draw_cursor_overlay()

    def _floor_target(self, wx: int, wy: int) -> tuple[tuple[int, int], bool]:
        """Where a floor click at world (wx, wy) would put the next point, and
        whether it was snapped. Snapping is on when the toggle and Shift differ."""
        floor = self.project.floor
        if self.mode.get() == "floor" and floor and self.snap_var.get() != self._shift:
            return snap_point(floor[-1], (wx, wy))
        return (wx, wy), False

    def _cursor_readout(self) -> tuple[str, tuple[int, int] | None, bool]:
        """Text for the cursor readout, the world point it describes (the snapped
        point while drawing the floor) and whether that point was snapped."""
        if self._mouse is None:
            return "", None, False
        (wx, wy), snapped = self._floor_target(*self.screen_to_world(*self._mouse))
        mx, my = self.project.to_map(wx, wy)
        text = f"x {mx}, y {my}"
        if self.mode.get() == "floor" and self.project.floor:
            last = self.project.floor[-1]
            angle = line_angle(last, (wx, wy))
            text += "\nangle " + ("-" if angle is None else f"{angle:.1f}\u00b0")
            text += f"  length {line_length(last, (wx, wy)):.1f}"
            if snapped:
                text += "  snap"
        return text, (wx, wy), snapped

    def _draw_cursor_overlay(self) -> None:
        """Cursor-following coordinate readout and, while drawing the floor, a
        preview of the next edge. Drawn separately from _redraw so it can follow
        the mouse without re-rendering the background."""
        c = self.canvas
        c.delete("cursor")
        text, world, snapped = self._cursor_readout()
        zoom = f"zoom {self.zoom * 100:.0f}%"
        status = text.replace("\n", "   ")
        self.coords_var.set(f"{status}    {zoom}" if text else zoom)
        if world is None:
            return
        sx, sy = self._mouse
        floor = self.project.floor
        if self.mode.get() == "floor" and floor:
            cx, cy = self.world_to_screen(*world)
            lx, ly = self.world_to_screen(*floor[-1])
            colour = SELECT_COLOUR if snapped else FLOOR_COLOUR
            c.create_line(lx, ly, cx, cy, fill=colour, width=2, tags="cursor")
            if snapped:  # the cursor is off the line, so mark where the point will go
                c.create_rectangle(cx - 3, cy - 3, cx + 3, cy + 3, fill=colour, outline="black", tags="cursor")
            if len(floor) >= 2:  # the edge that will close the polygon
                fx, fy = self.world_to_screen(*floor[0])
                c.create_line(cx, cy, fx, fy, fill=FLOOR_COLOUR, dash=(4, 4), tags="cursor")
        # Readout box beside the cursor, flipped to stay inside the canvas.
        tid = c.create_text(0, 0, text=text, anchor="nw", fill="white", font="TkFixedFont", tags="cursor")
        x0, y0, x1, y1 = c.bbox(tid)
        w, h = x1 - x0, y1 - y0
        tx = sx + 16 if sx + 16 + w + 4 < c.winfo_width() else sx - 16 - w
        ty = sy + 18 if sy + 18 + h + 4 < c.winfo_height() else sy - 18 - h
        tx, ty = max(4, tx), max(2, ty)  # a wide readout can't flip clear of a narrow canvas
        c.coords(tid, tx, ty)
        box = c.create_rectangle(tx - 4, ty - 2, tx + w + 4, ty + h + 2, fill="black", outline=BOUNDS_COLOUR, tags="cursor")
        c.tag_lower(box, tid)

    def _draw_background(self, cw: int, ch: int) -> None:
        bg = self.project.background
        self._photo = None
        if bg is None or cw <= 1 or ch <= 1:
            return
        z = self.zoom
        iw, ih = bg.size
        # Only the visible part of the image is cropped and scaled, so large
        # images and high zoom levels stay cheap.
        x0 = max(0, math.floor(self.view_x))
        y0 = max(0, math.floor(self.view_y))
        x1 = min(iw, math.ceil(self.view_x + cw / z))
        y1 = min(ih, math.ceil(self.view_y + ch / z))
        if x1 <= x0 or y1 <= y0:
            return
        sw = max(1, round((x1 - x0) * z))
        sh = max(1, round((y1 - y0) * z))
        resample = Image.Resampling.NEAREST if z >= 1 else Image.Resampling.BILINEAR
        region = bg.crop((x0, y0, x1, y1))
        if region.size != (sw, sh):
            region = region.resize((sw, sh), resample)
        self._photo = ImageTk.PhotoImage(region)
        self.canvas.create_image((x0 - self.view_x) * z, (y0 - self.view_y) * z, image=self._photo, anchor="nw")

    def _refresh_all(self) -> None:
        """Update side panel, title and canvas from the project."""
        p = self.project
        self.origin_label.config(text=f"Origin at image pixel ({p.origin[0]}, {p.origin[1]})")
        self.width_var.set(str(p.width))
        self.height_var.set(str(p.height))

        self.floor_count_label.config(text=f"{len(p.floor)} point(s)")
        self.floor_text.config(state="normal")
        self.floor_text.delete("1.0", "end")
        self.floor_text.insert("1.0", p.floor_c_array())
        self.floor_text.config(state="disabled")

        self.label_list.delete(0, "end")
        for label, x, y in p.label_map_points():
            self.label_list.insert("end", f"{label}: ({x}, {y})")
        if self.selection and self.selection[0] == "label":
            self.label_list.selection_set(self.selection[1])
            self.label_list.see(self.selection[1])

        name = os.path.basename(self.path) if self.path else "Untitled"
        self.root.title(f"{'*' if self.dirty else ''}{name} - {APP_NAME}")
        self.request_redraw()

    def _changed(self) -> None:
        self.dirty = True
        self._refresh_all()

    # ========================================================== event handling

    def _on_mode_change(self) -> None:
        self.status_var.set(MODE_HINTS[self.mode.get()])
        cursors = {"select": "fleur", "origin": "crosshair", "floor": "crosshair", "label": "tcross"}
        self.canvas.config(cursor=cursors[self.mode.get()])
        self._draw_cursor_overlay()

    def _on_left_press(self, event: tk.Event) -> None:
        self.canvas.focus_set()
        mode = self.mode.get()
        wx, wy = self.screen_to_world(event.x, event.y)
        if mode == "select":
            hit = self._hit_test(event.x, event.y)
            self._set_selection(hit)
            if hit is None:
                self._start_pan(event)
        elif mode == "origin":
            self.project.origin = (wx, wy)
            self._changed()
        elif mode == "floor":
            self._shift = bool(event.state & 0x0001)
            (wx, wy), _ = self._floor_target(wx, wy)
            self.project.add_floor_point(wx, wy)
            self._changed()
        elif mode == "label":
            default = f"Point #{self.project.next_label_number}"
            label = simpledialog.askstring(
                "Label point", f"Label for ({wx - self.project.origin[0]}, {wy - self.project.origin[1]})\n"
                f"(leave blank for '{default}'):", parent=self.root)
            if label is not None:  # None means cancelled
                self.project.add_label(wx, wy, label)
                self.selection = ("label", len(self.project.labels) - 1)
                self._changed()

    def _start_pan(self, event: tk.Event) -> None:
        self.canvas.focus_set()
        self._pan_start = (event.x, event.y, self.view_x, self.view_y)

    def _on_drag(self, event: tk.Event) -> None:
        if self._pan_start:
            x0, y0, vx, vy = self._pan_start
            self.view_x = vx - (event.x - x0) / self.zoom
            self.view_y = vy - (event.y - y0) / self.zoom
            self.request_redraw()
        self._on_motion(event)

    def _on_release(self, event: tk.Event) -> None:
        self._pan_start = None

    def _on_motion(self, event: tk.Event) -> None:
        self._mouse = (event.x, event.y)
        self._shift = bool(event.state & 0x0001)
        if not self._redraw_pending:  # a pending full redraw will draw it anyway
            self._draw_cursor_overlay()

    def _set_shift(self, held: bool) -> None:
        if held != self._shift:
            self._shift = held
            self._draw_cursor_overlay()

    def _on_leave(self, event: tk.Event) -> None:
        if self._pan_start:  # keep tracking while a pan drag leaves the canvas
            return
        self._mouse = None
        self._draw_cursor_overlay()

    def _on_wheel(self, event: tk.Event, direction: int) -> None:
        if event.state & 0x0004:  # Ctrl: zoom around the cursor
            self.zoom_by(ZOOM_STEP if direction > 0 else 1 / ZOOM_STEP, event.x, event.y)
        elif event.state & 0x0001:  # Shift: horizontal scroll
            self.scroll_by(-direction * SCROLL_STEP, 0)
        else:
            self.scroll_by(0, -direction * SCROLL_STEP)

    def _on_key(self, event: tk.Event) -> None:
        # Don't steal keys while the user is typing in an entry field.
        if isinstance(event.widget, (tk.Entry, ttk.Entry, tk.Text)) or event.state & 0x0004:
            return
        key = event.keysym
        for value, _, shortcut in MODES:
            if key.lower() == shortcut:
                self.mode.set(value)
                return
        if key.lower() == "a":
            self.snap_var.set(not self.snap_var.get())
        elif key in ("Delete", "KP_Delete"):
            self.delete_selected()
        elif key == "BackSpace":
            if self.selection:
                self.delete_selected()
            else:
                self.undo_floor_point()
        elif key == "Escape":
            self._set_selection(None)
        elif key in ("plus", "equal", "KP_Add"):
            self.zoom_by(ZOOM_STEP)
        elif key in ("minus", "KP_Subtract"):
            self.zoom_by(1 / ZOOM_STEP)
        elif key in ("0", "KP_0"):
            self.zoom_actual()
        elif key == "Home":
            self.fit_map()
        elif key in ("Left", "Right", "Up", "Down"):
            dx = {"Left": -1, "Right": 1}.get(key, 0) * SCROLL_STEP
            dy = {"Up": -1, "Down": 1}.get(key, 0) * SCROLL_STEP
            self.scroll_by(dx, dy)

    def _hit_test(self, sx: float, sy: float) -> tuple[str, int] | None:
        best, best_d = None, HIT_RADIUS ** 2
        candidates = [("label", i, lp.x, lp.y) for i, lp in enumerate(self.project.labels)]
        candidates += [("floor", i, x, y) for i, (x, y) in enumerate(self.project.floor)]
        for kind, i, x, y in candidates:
            px, py = self.world_to_screen(x, y)
            d = (px - sx) ** 2 + (py - sy) ** 2
            if d <= best_d:
                best, best_d = (kind, i), d
        return best

    def _set_selection(self, sel: tuple[str, int] | None) -> None:
        self.selection = sel
        self.label_list.selection_clear(0, "end")
        if sel and sel[0] == "label":
            self.label_list.selection_set(sel[1])
            self.label_list.see(sel[1])
        self.request_redraw()

    def _on_list_select(self, event: tk.Event) -> None:
        sel = self.label_list.curselection()
        if sel:
            self.selection = ("label", sel[0])
            self.request_redraw()

    def _on_list_double(self, event: tk.Event) -> None:
        sel = self.label_list.curselection()
        if sel:
            lp = self.project.labels[sel[0]]
            self.centre_on(lp.x, lp.y)

    # ================================================================== view

    def zoom_by(self, factor: float, sx: float | None = None, sy: float | None = None) -> None:
        if sx is None:
            sx, sy = self.canvas.winfo_width() / 2, self.canvas.winfo_height() / 2
        new_zoom = min(MAX_ZOOM, max(MIN_ZOOM, self.zoom * factor))
        # Keep the world point under (sx, sy) fixed on screen.
        wx, wy = self.view_x + sx / self.zoom, self.view_y + sy / self.zoom
        self.zoom = new_zoom
        self.view_x, self.view_y = wx - sx / new_zoom, wy - sy / new_zoom
        self.request_redraw()

    def zoom_actual(self) -> None:
        self.zoom_by(1.0 / self.zoom)

    def scroll_by(self, dx: float, dy: float) -> None:
        self.view_x += dx / self.zoom
        self.view_y += dy / self.zoom
        self.request_redraw()

    def centre_on(self, x: float, y: float) -> None:
        cw, ch = self.canvas.winfo_width(), self.canvas.winfo_height()
        self.view_x = x - cw / 2 / self.zoom
        self.view_y = y - ch / 2 / self.zoom
        self.request_redraw()

    def _on_configure(self, event: tk.Event) -> None:
        if self._fit_when_sized:
            self._fit_when_sized = False
            self.fit_map()
        self.request_redraw()

    def fit_map(self) -> None:
        p = self.project
        cw, ch = self.canvas.winfo_width(), self.canvas.winfo_height()
        if cw <= 1 or ch <= 1:  # window not shown yet: fit once it has a size
            self._fit_when_sized = True
            return
        margin = 40
        self.zoom = min(MAX_ZOOM, max(MIN_ZOOM, min((cw - margin) / p.width, (ch - margin) / p.height)))
        self.centre_on(p.origin[0] + p.width / 2, p.origin[1] + p.height / 2)

    # ================================================================ edits

    def apply_size(self) -> None:
        try:
            w, h = int(self.width_var.get()), int(self.height_var.get())
            if w < 1 or h < 1:
                raise ValueError
        except ValueError:
            messagebox.showerror(APP_NAME, "Width and height must be whole numbers of 1 or more.", parent=self.root)
            self.width_var.set(str(self.project.width))
            self.height_var.set(str(self.project.height))
            return
        if (w, h) != (self.project.width, self.project.height):
            self.project.width, self.project.height = w, h
            self._changed()
        self.canvas.focus_set()

    def undo_floor_point(self) -> None:
        if self.project.floor:
            self.project.floor.pop()
            if self.selection and self.selection[0] == "floor":
                self.selection = None
            self._changed()

    def delete_selected(self) -> None:
        if not self.selection:
            return
        kind, i = self.selection
        if kind == "label" and i < len(self.project.labels):
            del self.project.labels[i]
        elif kind == "floor" and i < len(self.project.floor):
            del self.project.floor[i]
        self.selection = None
        self._changed()

    def clear_floor(self) -> None:
        if self.project.floor and messagebox.askyesno(APP_NAME, "Clear the whole floor layout?", parent=self.root):
            self.project.clear_floor()
            self.selection = None
            self._changed()

    def clear_labels(self) -> None:
        if self.project.labels and messagebox.askyesno(APP_NAME, "Delete all labelled points?", parent=self.root):
            self.project.clear_labels()
            self.selection = None
            self._changed()

    def _copy(self, text: str) -> None:
        self.root.clipboard_clear()
        self.root.clipboard_append(text)
        self.status_var.set("Copied to clipboard.")

    # ================================================================= files

    def _confirm_discard(self) -> bool:
        """Return True if it's OK to throw away the current project."""
        if not self.dirty:
            return True
        answer = messagebox.askyesnocancel(APP_NAME, "Save changes to the current project first?", parent=self.root)
        if answer is None:
            return False
        if answer:
            return self.save_project()
        return True

    def _reset_view(self) -> None:
        self.selection = None
        self.zoom = 1.0
        self.fit_map()

    def new_project(self) -> None:
        if not self._confirm_discard():
            return
        self.project = Project()
        self.path = None
        self.dirty = False
        self._reset_view()
        self._refresh_all()

    def open_project(self) -> None:
        if not self._confirm_discard():
            return
        path = filedialog.askopenfilename(parent=self.root, title="Open project", filetypes=PROJECT_TYPES)
        if path:
            self._open_path(path)

    def _open_path(self, path: str) -> None:
        try:
            project = Project.load(path)
        except Exception as exc:  # bad JSON, bad image data, missing keys...
            messagebox.showerror(APP_NAME, f"Could not open project:\n{exc}", parent=self.root)
            return
        self.project = project
        self.path = path
        self.dirty = False
        self._reset_view()
        self._refresh_all()

    def save_project(self) -> bool:
        if not self.path:
            return self.save_project_as()
        try:
            self.project.save(self.path)
        except OSError as exc:
            messagebox.showerror(APP_NAME, f"Could not save project:\n{exc}", parent=self.root)
            return False
        self.dirty = False
        self._refresh_all()
        self.status_var.set(f"Saved {self.path}")
        return True

    def save_project_as(self) -> bool:
        path = filedialog.asksaveasfilename(
            parent=self.root, title="Save project as", defaultextension=PROJECT_EXT, filetypes=PROJECT_TYPES)
        if not path:
            return False
        self.path = path
        return self.save_project()

    def import_image(self) -> None:
        path = filedialog.askopenfilename(parent=self.root, title="Import background image", filetypes=IMAGE_TYPES)
        if not path:
            return
        try:
            image = Image.open(path)
            had_image = self.project.background is not None
            # First image sizes the map to match; replacing one keeps the size.
            self.project.set_background(image, resize_map=not had_image)
        except Exception as exc:
            messagebox.showerror(APP_NAME, f"Could not import image:\n{exc}", parent=self.root)
            return
        self._changed()
        self.fit_map()

    def remove_image(self) -> None:
        if self.project.background is not None and messagebox.askyesno(
                APP_NAME, "Remove the background image?", parent=self.root):
            self.project.background = None
            self._changed()

    def export_png(self) -> None:
        overlays = messagebox.askyesnocancel(
            APP_NAME, "Draw the floor layout and labelled points on the exported image?\n\n"
            "(No = background image only)", parent=self.root)
        if overlays is None:
            return
        path = filedialog.asksaveasfilename(
            parent=self.root, title="Export map as PNG", defaultextension=".png",
            filetypes=[("PNG image", "*.png")])
        if not path:
            return
        try:
            self.project.render_export(include_overlays=overlays).save(path, format="PNG")
        except (OSError, ValueError) as exc:
            messagebox.showerror(APP_NAME, f"Could not export image:\n{exc}", parent=self.root)
            return
        self.status_var.set(f"Exported {path}")

    def export_points(self) -> None:
        path = filedialog.asksaveasfilename(
            parent=self.root, title="Export points", defaultextension=".txt",
            filetypes=[("Text file", "*.txt"), ("C header", "*.h"), ("All files", "*")])
        if not path:
            return
        try:
            with open(path, "w", encoding="utf-8") as f:
                f.write(self.project.points_export_text())
        except OSError as exc:
            messagebox.showerror(APP_NAME, f"Could not export points:\n{exc}", parent=self.root)
            return
        self.status_var.set(f"Exported {path}")

    def exit_app(self) -> None:
        if self._confirm_discard():
            self.root.destroy()


def main() -> None:
    root = tk.Tk()
    root.minsize(800, 550)
    MapToolApp(root, sys.argv[1] if len(sys.argv) > 1 else None)
    root.mainloop()


if __name__ == "__main__":
    main()
