#!/usr/bin/env python3
"""FITS/DNG image viewer with Bayer debayering and RGB histograms."""
from __future__ import annotations

import os
import sys
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk
from typing import NamedTuple
from urllib.parse import unquote, urlparse

import numpy as np
from astropy.io import fits
from PIL import Image, TiffImagePlugin, TiffTags

try:
    from tkinterdnd2 import DND_FILES, TkinterDnD
except ImportError:  # Drag and drop remains optional; the Open button always works.
    DND_FILES = None
    TkinterDnD = None

try:
    import rawpy
except ImportError:  # DNG support remains optional; FITS files always work.
    rawpy = None

# Drag-and-drop tracing is on by default; set FITSVIEW_DEBUG_DND=0 to silence it.
DND_DEBUG = os.environ.get("FITSVIEW_DEBUG_DND", "1").strip().lower() not in ("0", "false", "no", "off", "")
DND_EVENTS = ("<<DropEnter>>", "<<DropPosition>>", "<<DropLeave>>", "<<Drop>>")
DND_FIELDS = (
    "action", "actions", "button", "code", "data", "name", "types", "modifiers",
    "supportedsourcetypes", "sourcetypes", "supportedtargettypes", "commonsourcetypes",
    "commontargettypes", "targettype", "x_root", "y_root",
)

FITS_EXTENSIONS = {".fits", ".fit", ".fts"}
DNG_EXTENSIONS = {".dng"}
DISPLAY_MAX = 16383
# Label -> full-scale value; None means "infer from the data".
SCALE_OPTIONS: tuple[tuple[str, float | None], ...] = (
    ("Auto", None),
    ("8-bit (255)", 255.0),
    ("10-bit (1023)", 1023.0),
    ("12-bit (4095)", 4095.0),
    ("14-bit (16383)", 16383.0),
    ("16-bit (65535)", 65535.0),
    ("Float 0-1", 1.0),
)
AUTO_SCALES = (255.0, 1023.0, 4095.0, 16383.0, 65535.0)
METADATA_VALUE_LIMIT = 160
ACTIVE_AREA_TAG = 50829
ACTIVE_AREA_COLOR = "#ff3b30"
ZOOM_STEP = 1.2
ZOOM_LIMITS = (0.05, 32.0)
# DNG/TIFF-EP tags Pillow's own table does not name.
DNG_TAG_NAMES = {
    33421: "CFARepeatPatternDim",
    36880: "OffsetTime",
    36881: "OffsetTimeOriginal",
    36882: "OffsetTimeDigitized",
    33422: "CFAPattern",
    50829: "ActiveArea",
    50830: "MaskedAreas",
    51041: "NoiseProfile",
    51043: "TimeCodes",
}


class LoadedImage(NamedTuple):
    data: np.ndarray
    pattern: str
    is_rgb: bool
    metadata: tuple[tuple[str, str, str, str], ...] = ()
    # (top, left, bottom, right) of the active area inside `data`, DNG only.
    active_area: tuple[int, int, int, int] | None = None


class FitsImageViewer:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title("FITS / DNG Image Viewer")
        self.root.geometry("1280x820")
        self.root.minsize(900, 620)
        self.raw: np.ndarray | None = None
        self.rgb: np.ndarray | None = None
        self.path: Path | None = None
        self.pattern = "RGGB"
        self.active_area: tuple[int, int, int, int] | None = None
        self.is_debayered = False
        self.zoom = 1.0
        self.display_size = (0, 0)
        self.tk_image: object | None = None
        # 8-bit frame kept between renders so panning and zooming skip renormalising.
        self._display_cache: Image.Image | None = None
        self._display_key: float | None = None
        self._reduced_cache: Image.Image | None = None
        self._reduced_key: int | None = None
        self._auto_scale: float | None = None
        self._build_ui()

    def _build_ui(self) -> None:
        self.root.columnconfigure(0, weight=1)
        self.root.rowconfigure(1, weight=1)
        toolbar = ttk.Frame(self.root, padding=(10, 8))
        toolbar.grid(row=0, column=0, sticky="ew")
        toolbar.columnconfigure(9, weight=1)
        ttk.Button(toolbar, text="Open Image", command=self.open_file).grid(row=0, column=0, padx=(0, 8))
        self.debayer_button = ttk.Button(toolbar, text="Debayer", command=self.debayer, state="disabled")
        self.debayer_button.grid(row=0, column=1, padx=(0, 16))
        ttk.Label(toolbar, text="Y scale:").grid(row=0, column=2, padx=(0, 5))
        self.scale = tk.StringVar(value="log")
        ttk.Radiobutton(toolbar, text="Log", variable=self.scale, value="log", command=self.draw_histogram).grid(row=0, column=3, sticky="w")
        ttk.Radiobutton(toolbar, text="Linear", variable=self.scale, value="linear", command=self.draw_histogram).grid(row=0, column=4, sticky="w")
        ttk.Label(toolbar, text="Range:").grid(row=0, column=5, padx=(16, 5))
        self.range_choice = tk.StringVar(value=SCALE_OPTIONS[0][0])
        range_box = ttk.Combobox(toolbar, textvariable=self.range_choice, state="readonly",
                                 width=14, values=[label for label, _ in SCALE_OPTIONS])
        range_box.grid(row=0, column=6, sticky="w")
        range_box.bind("<<ComboboxSelected>>", lambda _event: self.render())
        self.show_full = tk.BooleanVar(value=False)
        self.full_frame_check = ttk.Checkbutton(toolbar, text="Full raw frame", variable=self.show_full,
                                                command=self.toggle_full_frame, state="disabled")
        self.full_frame_check.grid(row=0, column=7, sticky="w", padx=(16, 0))
        self.auto_enlarge = tk.BooleanVar(value=True)
        ttk.Checkbutton(toolbar, text="Auto enlarge", variable=self.auto_enlarge,
                        command=self.render).grid(row=0, column=8, sticky="w", padx=(12, 0))
        self.status = ttk.Label(toolbar, text="Open Image / drop a FITS or DNG file / paste a path with Ctrl+V")
        self.status.grid(row=0, column=9, sticky="e", padx=(15, 0))

        body = ttk.Panedwindow(self.root, orient="horizontal")
        body.grid(row=1, column=0, sticky="nsew", padx=10, pady=(0, 10))
        image_frame = ttk.Frame(body)
        image_frame.columnconfigure(0, weight=1)
        image_frame.rowconfigure(0, weight=1)
        self.canvas = tk.Canvas(image_frame, background="#404040", highlightthickness=0, cursor="crosshair")
        self.canvas.grid(row=0, column=0, sticky="nsew")
        xbar = ttk.Scrollbar(image_frame, orient="horizontal", command=self.on_xview)
        ybar = ttk.Scrollbar(image_frame, orient="vertical", command=self.on_yview)
        xbar.grid(row=1, column=0, sticky="ew")
        ybar.grid(row=0, column=1, sticky="ns")
        self.canvas.configure(xscrollcommand=xbar.set, yscrollcommand=ybar.set)
        # Windows/macOS report wheel ticks as <MouseWheel>; X11 sends button 4/5.
        self.canvas.bind("<MouseWheel>", self.on_zoom)
        self.canvas.bind("<Button-4>", self.on_zoom)
        self.canvas.bind("<Button-5>", self.on_zoom)
        self.canvas.bind("<Double-Button-1>", self.reset_zoom)
        self.canvas.bind("<ButtonPress-1>", lambda e: self.canvas.scan_mark(e.x, e.y))
        self.canvas.bind("<B1-Motion>", self.on_pan)
        if DND_FILES:  # Whole window, so drops on the histogram pane land too.
            self.root.drop_target_register(DND_FILES)
            self.root.dnd_bind("<<Drop>>", self.on_drop)
            if DND_DEBUG:
                for name in DND_EVENTS[:-1]:
                    self.root.dnd_bind(name, lambda e, n=name: log_dnd_event(n, e))
        # Wayland->XWayland drops are known to be intermittent, so keep paste as
        # a deterministic second way in.
        self.root.bind_all("<Control-v>", self.paste_file)
        self.root.bind_all("<Control-V>", self.paste_file)
        body.add(image_frame, weight=4)

        tabs = ttk.Notebook(body)
        hist_frame = ttk.Frame(tabs, padding=8)
        hist_frame.columnconfigure(0, weight=1)
        hist_frame.rowconfigure(0, weight=3)
        hist_frame.rowconfigure(1, weight=2)
        self.hist = tk.Canvas(hist_frame, background="#20242b", highlightthickness=0, width=380)
        self.hist.grid(row=0, column=0, sticky="nsew")

        table_frame = ttk.Frame(hist_frame)
        table_frame.grid(row=1, column=0, sticky="nsew", pady=(8, 0))
        table_frame.columnconfigure(0, weight=1)
        table_frame.rowconfigure(0, weight=1)
        columns = ("bin", "range", "r", "g", "b")
        self.hist_table = ttk.Treeview(table_frame, columns=columns, show="headings", height=12)
        headings = {"bin": "Bin", "range": "Range", "r": "R", "g": "G", "b": "B"}
        widths = {"bin": 56, "range": 118, "r": 78, "g": 78, "b": 78}
        anchors = {"bin": "center", "range": "center", "r": "e", "g": "e", "b": "e"}
        for column in columns:
            self.hist_table.heading(column, text=headings[column])
            self.hist_table.column(column, width=widths[column], anchor=anchors[column], stretch=True)
        table_ybar = ttk.Scrollbar(table_frame, orient="vertical", command=self.hist_table.yview)
        self.hist_table.configure(yscrollcommand=table_ybar.set)
        self.hist_table.grid(row=0, column=0, sticky="nsew")
        table_ybar.grid(row=0, column=1, sticky="ns")
        tabs.add(hist_frame, text="RGB Histogram")

        meta_frame = ttk.Frame(tabs, padding=8)
        meta_frame.columnconfigure(0, weight=1)
        meta_frame.rowconfigure(0, weight=1)
        meta_columns = ("group", "keyword", "value", "comment")
        self.meta_table = ttk.Treeview(meta_frame, columns=meta_columns, show="headings")
        meta_headings = {"group": "Group", "keyword": "Keyword", "value": "Value", "comment": "Comment"}
        meta_widths = {"group": 74, "keyword": 185, "value": 240, "comment": 200}
        for column in meta_columns:
            self.meta_table.heading(column, text=meta_headings[column])
            self.meta_table.column(column, width=meta_widths[column], anchor="w", stretch=column != "group")
        meta_ybar = ttk.Scrollbar(meta_frame, orient="vertical", command=self.meta_table.yview)
        meta_xbar = ttk.Scrollbar(meta_frame, orient="horizontal", command=self.meta_table.xview)
        self.meta_table.configure(yscrollcommand=meta_ybar.set, xscrollcommand=meta_xbar.set)
        self.meta_table.grid(row=0, column=0, sticky="nsew")
        meta_ybar.grid(row=0, column=1, sticky="ns")
        meta_xbar.grid(row=1, column=0, sticky="ew")
        tabs.add(meta_frame, text="File Header")
        body.add(tabs, weight=2)

    def open_file(self) -> None:
        filetypes = [
            ("FITS/DNG files", "*.fits *.fit *.fts *.dng"),
            ("FITS files", "*.fits *.fit *.fts"),
            ("DNG files", "*.dng"),
            ("All files", "*.*"),
        ]
        filename = filedialog.askopenfilename(filetypes=filetypes)
        if filename:
            self.load_file(filename)

    def on_drop(self, event) -> None:
        if DND_DEBUG:
            log_dnd_event("<<Drop>>", event)
        filename = parse_drop_filename(event.data)
        if filename:
            self.load_file(filename)

    def paste_file(self, event=None) -> None:
        filename = clipboard_filename(self.root)
        if filename:
            self.load_file(filename)
        else:
            self.status.configure(text="剪贴板里没有可用的文件路径")

    def load_file(self, filename: str) -> None:
        try:
            loaded = load_image(filename)
        except Exception as exc:
            messagebox.showerror("Cannot open image", str(exc))
            return
        self.path = Path(filename)
        self.pattern = loaded.pattern
        self.active_area = None if loaded.is_rgb else loaded.active_area
        self.show_full.set(False)
        self.zoom = 1.0
        self.invalidate_display()
        if loaded.is_rgb:  # Already demosaiced by the decoder, nothing left to debayer.
            self.raw = None
            self.rgb = loaded.data
            self.is_debayered = True
            self.debayer_button.configure(state="disabled")
        else:
            self.raw = loaded.data
            self.rgb = None
            self.is_debayered = False
            self.debayer_button.configure(state="normal")
        self.full_frame_check.configure(state="normal" if self.has_masked_border() else "disabled")
        self.show_metadata(loaded.metadata)
        self.update_status()
        self.render()

    def show_metadata(self, rows: tuple[tuple[str, str, str, str], ...]) -> None:
        for item in self.meta_table.get_children():
            self.meta_table.delete(item)
        for row in rows:
            self.meta_table.insert("", "end", values=row)

    def has_masked_border(self) -> bool:
        """True when the sensor frame carries pixels outside the active area."""
        if self.raw is None or self.active_area is None:
            return False
        h, w = self.raw.shape[:2]
        return self.active_area != (0, 0, h, w)

    def bayer_frame(self) -> tuple[np.ndarray | None, str]:
        """The Bayer frame to show, plus the CFA pattern at its top-left pixel."""
        if self.raw is None or self.active_area is None or self.show_full.get():
            return self.raw, self.pattern
        top, left, bottom, right = self.active_area
        return self.raw[top:bottom, left:right], shift_bayer_pattern(self.pattern, top, left)

    def toggle_full_frame(self) -> None:
        self.invalidate_display()
        if self.is_debayered and self.raw is not None:  # re-decode from the newly chosen frame
            self.debayer()
            return
        self.update_status()
        self.render()

    def debayer(self) -> None:
        frame, pattern = self.bayer_frame()
        if frame is None:
            return
        self.rgb = debayer_bayer(frame, pattern)
        self.is_debayered = True
        self.invalidate_display()
        self.update_status()
        self.render()

    def update_status(self) -> None:
        data = self.image_data()
        if data is None or self.path is None:
            return
        h, w = data.shape[:2]
        if self.is_debayered:
            detail = "Debayered RGB" if self.raw is not None else "RGB"
        else:
            detail = f"Bayer {self.bayer_frame()[1]}"
        scope = ""
        if self.has_masked_border():
            scope = "  |  Full raw frame" if self.show_full.get() else "  |  Active area"
        shown = self.display_size[0]
        # The on-screen scale, not the zoom factor: fit-to-canvas is part of it.
        zoom = f"  |  {shown / w * 100:.0f}%" if shown else ""
        self.status.configure(text=f"{self.path.name}  |  {w}×{h}  |  {detail}{scope}{zoom}")

    def image_data(self) -> np.ndarray | None:
        if self.is_debayered and self.rgb is not None:
            return self.rgb
        return self.bayer_frame()[0]

    def resolved_full_scale(self) -> float:
        """The selected full-scale value, or one inferred from the current image."""
        choice = self.range_choice.get()
        for label, value in SCALE_OPTIONS:
            if label == choice:
                if value is not None:
                    return value
                break
        if self._auto_scale is None:  # scanning the whole frame is too slow to redo per draw
            data = self.image_data()
            self._auto_scale = detect_full_scale(data) if data is not None else float(DISPLAY_MAX)
        return self._auto_scale

    def invalidate_display(self) -> None:
        """Drop the cached 8-bit frame; the next draw rebuilds it from the raw data."""
        self._display_cache = None
        self._display_key = None
        self._reduced_cache = None
        self._reduced_key = None
        self._auto_scale = None

    def display_source(self) -> Image.Image | None:
        """The frame as an 8-bit image, rebuilt only when the data or the range changes."""
        data = self.image_data()
        if data is None:
            return None
        full_scale = self.resolved_full_scale()
        if self._display_cache is None or self._display_key != full_scale:
            self._display_cache = Image.fromarray(normalize_for_display(data, full_scale))
            self._display_key = full_scale
            self._reduced_cache = None
            self._reduced_key = None
        return self._display_cache

    def reduced_source(self, source: Image.Image, scale: float) -> Image.Image:
        """A pre-shrunk copy for zoomed-out views, so a wheel tick never filters the full frame."""
        factor = reduction_factor(scale)
        if factor == 1:
            return source
        if self._reduced_cache is None or self._reduced_key != factor:
            self._reduced_cache = source.reduce(factor)
            self._reduced_key = factor
        return self._reduced_cache

    def rescale(self) -> None:
        """Recompute the on-screen size and scroll region for the current zoom."""
        data = self.image_data()
        if data is None:
            return
        if self.canvas.winfo_width() <= 1:  # first render: the canvas has no geometry yet
            self.root.update_idletasks()
        max_w = max(100, self.canvas.winfo_width() - 4)
        max_h = max(100, self.canvas.winfo_height() - 4)
        h, w = data.shape[:2]
        scale = display_scale(data.shape, (max_w, max_h), self.zoom, self.auto_enlarge.get())
        self.display_size = (max(1, int(w * scale)), max(1, int(h * scale)))
        self.canvas.configure(scrollregion=(0, 0, self.display_size[0], self.display_size[1]))

    def draw_viewport(self) -> None:
        """Redraw the visible window only; the full zoomed image is never materialised."""
        source = self.display_source()
        if source is None:
            return
        width, height = self.display_size
        view_w = max(1, min(self.canvas.winfo_width(), width))
        view_h = max(1, min(self.canvas.winfo_height(), height))
        x = viewport_offset(self.canvas.canvasx(0), view_w, width)
        y = viewport_offset(self.canvas.canvasy(0), view_h, height)
        source = self.reduced_source(source, width / max(1, source.size[0]))
        box = viewport_box((x, y), (view_w, view_h), self.display_size, source.size)
        # Enlarging shows the sensor pixels as they are; only shrinking needs filtering.
        resample = Image.Resampling.NEAREST if source.size[0] <= width else Image.Resampling.LANCZOS
        tile = source.resize((view_w, view_h), resample, box=box, reducing_gap=2.0)
        from PIL import ImageTk
        self.tk_image = ImageTk.PhotoImage(tile)
        self.canvas.delete("all")
        self.canvas.create_image(x, y, image=self.tk_image, anchor="nw")
        self.draw_active_area(self.display_size)

    def render(self, update_histogram: bool = True) -> None:
        if self.image_data() is None:
            return
        self.rescale()
        self.draw_viewport()
        if update_histogram:  # the histogram only depends on the data, not on the zoom
            self.draw_histogram()
        self.update_status()

    def on_xview(self, *args) -> None:
        self.canvas.xview(*args)
        self.draw_viewport()

    def on_yview(self, *args) -> None:
        self.canvas.yview(*args)
        self.draw_viewport()

    def on_pan(self, event) -> None:
        self.canvas.scan_dragto(event.x, event.y, gain=1)
        self.draw_viewport()

    def draw_active_area(self, size: tuple[int, int]) -> None:
        """Outline the active area while the masked border is on screen."""
        if not (self.show_full.get() and self.has_masked_border()) or self.raw is None:
            return
        top, left, bottom, right = self.active_area
        # Debayering halves the frame, so scale from the raw frame the rectangle is measured in.
        frame_h, frame_w = self.raw.shape[:2]
        sx, sy = size[0] / frame_w, size[1] / frame_h
        self.canvas.create_rectangle(left * sx, top * sy, right * sx, bottom * sy,
                                     outline=ACTIVE_AREA_COLOR, width=2)

    def on_zoom(self, event) -> None:
        direction = wheel_direction(event)
        if direction == 0 or self.image_data() is None:
            return
        zoom = next_zoom(self.zoom, direction)
        if zoom == self.zoom:
            return
        width, height = self.display_size
        # Where the cursor sits in the image right now; it has to stay there.
        anchor_x = image_anchor(self.canvas.canvasx(event.x), width)
        anchor_y = image_anchor(self.canvas.canvasy(event.y), height)
        self.zoom = zoom
        self.rescale()
        new_width, new_height = self.display_size
        self.canvas.xview_moveto(anchor_scroll_fraction(anchor_x, new_width, event.x))
        self.canvas.yview_moveto(anchor_scroll_fraction(anchor_y, new_height, event.y))
        self.draw_viewport()
        self.update_status()

    def reset_zoom(self, _event=None) -> None:
        """Back to the fit-the-canvas view."""
        if self.image_data() is None or self.zoom == 1.0:
            return
        self.zoom = 1.0
        self.rescale()
        self.canvas.xview_moveto(0.0)
        self.canvas.yview_moveto(0.0)
        self.draw_viewport()
        self.update_status()

    def draw_histogram(self) -> None:
        self.hist.delete("all")
        for item in self.hist_table.get_children():
            self.hist_table.delete(item)
        data = self.image_data()
        if data is None:
            self.hist.create_text(180, 120, text="No image", fill="#9aa4b2")
            return
        width, height = max(240, self.hist.winfo_width()), max(180, self.hist.winfo_height())
        left, top, right, bottom = 42, 18, width - 12, height - 30
        self.hist.create_rectangle(left, top, right, bottom, outline="#59616d")
        full_scale = self.resolved_full_scale()
        histogram_map = compute_histogram_map(data, full_scale)
        colors = [("r", "#ef6262"), ("g", "#65c466"), ("b", "#5e9bea")]
        max_count = max(1.0, max(float(counts.max()) for counts in histogram_map.values()))
        for channel_name, color in colors:
            counts = histogram_map[channel_name]
            points = []
            for i, count in enumerate(counts):
                x = left + (i + 0.5) * (right - left) / 256
                value = np.log10(max(1.0, count)) if self.scale.get() == "log" else count
                ymax = np.log10(max_count) if self.scale.get() == "log" else max_count
                y = bottom - value / max(1.0, ymax) * (bottom - top)
                points.extend((x, y))
            self.hist.create_line(*points, fill=color, width=1)
        self.hist.create_text(left, height - 12, text="0", fill="#9aa4b2", anchor="w")
        self.hist.create_text(right, height - 12, text=format_level(full_scale, full_scale), fill="#9aa4b2", anchor="e")
        self.hist.create_text(8, top, text="count", fill="#9aa4b2", anchor="w", angle=90)
        ranges = histogram_bin_ranges(full_scale)
        for bin_index in range(256):
            low, high = ranges[bin_index]
            self.hist_table.insert(
                "",
                "end",
                values=(
                    bin_index,
                    f"{format_level(low, full_scale)}-{format_level(high, full_scale)}",
                    int(histogram_map["r"][bin_index]),
                    int(histogram_map["g"][bin_index]),
                    int(histogram_map["b"][bin_index]),
                ),
            )


def load_image(filename: str) -> LoadedImage:
    """Load a FITS or DNG file into the viewer's 14-bit sample space."""
    suffix = Path(filename).suffix.lower()
    if suffix in DNG_EXTENSIONS:
        return load_dng(filename)
    return load_fits(filename)


def load_fits(filename: str) -> LoadedImage:
    with fits.open(filename, memmap=False) as hdul:
        for index, hdu in enumerate(hdul):
            if hdu.data is None:
                continue
            planes = extract_image_planes(hdu.data)
            if planes is None:  # Tables and odd-shaped HDUs: keep looking.
                continue
            data, is_rgb = planes
            pattern = normalize_bayer_pattern(str(hdu.header.get("BAYERPAT", "RGGB")))
            rows = fits_header_rows(hdu.header, f"HDU {index}")
            if index:  # The primary header usually carries the observation keywords.
                rows = fits_header_rows(hdul[0].header, "HDU 0") + rows
            return LoadedImage(data=np.asarray(data, dtype=np.float32), pattern=pattern,
                               is_rgb=is_rgb, metadata=tuple(rows))
    raise ValueError("没有找到二维图像或 RGB 三通道 HDU")


def extract_image_planes(data) -> tuple[np.ndarray, bool] | None:
    """Reduce a FITS array to a 2D Bayer frame or an (H, W, 3) RGB image."""
    array = np.asarray(data)
    if array.dtype.fields is not None or array.ndim == 0:  # table HDU
        return None
    array = array.squeeze()  # (1, H, W) and (H, W, 1) are really 2D frames
    if array.ndim == 2:
        return array, False
    if array.ndim == 3:
        if array.shape[0] == 3:  # FITS stores colour plane-major: (3, H, W)
            return np.moveaxis(array, 0, -1), True
        if array.shape[-1] == 3:
            return array, True
    return None


def load_dng(filename: str) -> LoadedImage:
    if rawpy is None:
        raise ValueError("读取 DNG 需要 rawpy，请先执行 python -m pip install rawpy")
    metadata = dng_metadata_rows(filename)
    tagged_area = dng_active_area(filename)
    with rawpy.imread(filename) as raw:
        pattern = bayer_pattern_from_raw(getattr(raw, "raw_pattern", None), raw.color_desc)
        if pattern is None:  # Linear/non-Bayer DNG: let LibRaw produce the RGB image.
            rgb = raw.postprocess(output_bps=16, no_auto_bright=True, use_camera_wb=True)
            data = np.asarray(rgb, dtype=np.float32) * (DISPLAY_MAX / 65535.0)
            return LoadedImage(data=data, pattern="RGGB", is_rgb=True, metadata=metadata)
        # Keep the whole sensor frame; the viewer crops to the active area on demand.
        colors = np.asarray(raw.raw_colors)
        pattern = bayer_pattern_from_raw(colors[:2, :2], raw.color_desc) or pattern
        active = resolve_active_area(tagged_area, raw.raw_image.shape, raw.sizes)
        black = np.asarray(raw.black_level_per_channel, dtype=np.float32)[colors]
        data = scale_to_display_range(raw.raw_image, black, raw.white_level)
    return LoadedImage(data=data, pattern=pattern, is_rgb=False, metadata=metadata, active_area=active)


def bayer_pattern_from_raw(raw_pattern, color_desc) -> str | None:
    """Translate LibRaw's 2x2 colour-index grid into an RGGB-style pattern string."""
    if raw_pattern is None:
        return None
    grid = np.asarray(raw_pattern)
    if grid.shape != (2, 2):
        return None
    desc = color_desc.decode() if isinstance(color_desc, bytes) else str(color_desc)
    try:
        letters = "".join(desc[int(index)] for index in grid.ravel())
    except IndexError:
        return None
    if set(letters) != {"R", "G", "B"} or letters.count("G") != 2:
        return None
    return letters


def shift_bayer_pattern(pattern: str, top: int, left: int) -> str:
    """The 2x2 pattern seen from an origin moved by (top, left) pixels."""
    grid = normalize_bayer_pattern(pattern)
    return "".join(grid[((row + top) % 2) * 2 + (col + left) % 2] for row in range(2) for col in range(2))


def dng_active_area(filename: str) -> tuple[int, int, int, int] | None:
    """Read the DNG ActiveArea tag (top, left, bottom, right) from the raw SubIFD."""
    try:
        with Image.open(filename) as image:
            main = image.tag_v2
            candidates = [read_tiff_ifd(image.fp, main, offset).get(ACTIVE_AREA_TAG)
                          for offset in main.get(330, ())]
            candidates.append(main.get(ACTIVE_AREA_TAG))
    except Exception:  # A missing or unreadable tag just means "no active area".
        return None
    for rect in candidates:
        if rect is not None and len(tuple(rect)) == 4:
            return tuple(int(value) for value in rect)
    return None


def resolve_active_area(rect, shape, sizes) -> tuple[int, int, int, int] | None:
    """Pick the active-area rectangle in full-frame coordinates, tag first, margins second."""
    height, width = int(shape[0]), int(shape[1])
    top, left = int(sizes.top_margin), int(sizes.left_margin)
    margins = (top, left, top + int(sizes.height), left + int(sizes.width))
    candidate = margins
    if rect is not None:  # Trust the tag only if it sizes the frame LibRaw decoded.
        tagged = tuple(int(value) for value in rect)
        if (tagged[2] - tagged[0], tagged[3] - tagged[1]) == (int(sizes.height), int(sizes.width)):
            candidate = tagged
    top, left, bottom, right = candidate
    if 0 <= top < bottom <= height and 0 <= left < right <= width:
        return candidate
    return None


def fits_header_rows(header, group: str) -> list[tuple[str, str, str, str]]:
    """Flatten a FITS header into (group, keyword, value, comment) rows."""
    rows = []
    for card in header.cards:
        keyword = card.keyword or "COMMENT"  # blank-keyword cards are free text
        if keyword in ("COMMENT", "HISTORY"):
            rows.append((group, keyword, format_metadata_value(str(card.value)), ""))
            continue
        rows.append((group, keyword, format_metadata_value(card.value), str(card.comment or "")))
    return rows


def dng_metadata_rows(filename: str) -> tuple[tuple[str, str, str, str], ...]:
    """Read the DNG's TIFF tags: the main IFD, the raw SubIFDs and the EXIF block."""
    rows: list[tuple[str, str, str, str]] = []
    try:
        with Image.open(filename) as image:
            main = image.tag_v2
            rows.extend(tiff_ifd_rows(main, "IFD0"))
            for index, offset in enumerate(main.get(330, ())):  # 330 = SubIFDs, where the raw plane lives
                rows.extend(tiff_ifd_rows(read_tiff_ifd(image.fp, main, offset), f"SubIFD{index}"))
            rows.extend(tiff_ifd_rows(image.getexif().get_ifd(0x8769), "Exif"))
    except Exception:  # The header list is a bonus; never let it block opening the image.
        return ()
    return tuple(rows)


def read_tiff_ifd(fp, reference, offset: int):
    """Load the IFD at a byte offset, borrowing the file's byte order."""
    header = b"II\x2a\x00\x08\x00\x00\x00" if reference._prefix == b"II" else b"MM\x00\x2a\x00\x00\x00\x08"
    ifd = TiffImagePlugin.ImageFileDirectory_v2(ifh=header)
    fp.seek(offset)
    ifd.load(fp)
    return ifd


def tiff_ifd_rows(ifd, group: str) -> list[tuple[str, str, str, str]]:
    return [(group, tiff_tag_name(tag), format_metadata_value(value), "") for tag, value in ifd.items()]


def tiff_tag_name(tag: int) -> str:
    name = TiffTags.lookup(tag).name
    if name == "unknown":
        return DNG_TAG_NAMES.get(tag, f"Tag {tag}")
    return name


def format_metadata_value(value, limit: int = METADATA_VALUE_LIMIT) -> str:
    """One-line, length-capped text for a header value of any type."""
    if isinstance(value, (bytes, bytearray)):
        text = bytes(value).decode("latin-1").replace("\x00", "").strip()
        if not text.isprintable():  # binary blobs read better as hex
            text = bytes(value).hex(" ")
    elif isinstance(value, bool):
        text = "T" if value else "F"
    elif isinstance(value, (tuple, list)):
        text = ", ".join(format_metadata_value(item, limit) for item in value)
    else:
        text = str(value)
    text = " ".join(text.split())
    return text if len(text) <= limit else text[: limit - 1] + "\u2026"


def scale_to_display_range(raw: np.ndarray, black_level, white_level) -> np.ndarray:
    """Map sensor counts onto 0-16383 so 12/16-bit sensors share the 14-bit histogram."""
    black = np.asarray(black_level, dtype=np.float32)
    span = float(white_level) - float(np.max(black))
    if not np.isfinite(span) or span <= 0:
        span = float(DISPLAY_MAX)
    data = np.asarray(raw, dtype=np.float32) - black
    return np.clip(data, 0.0, None) * (DISPLAY_MAX / span)


def normalize_bayer_pattern(pattern: str) -> str:
    cleaned = (pattern or "").upper().replace(" ", "")
    return cleaned if cleaned in {"RGGB", "BGGR", "GRBG", "GBRG"} else "RGGB"


def robust_range(values: np.ndarray) -> tuple[float, float]:
    if values.size == 0:
        return 0.0, 1.0
    lo, hi = np.percentile(values, (0.5, 99.5))
    if not np.isfinite(lo) or not np.isfinite(hi) or hi <= lo:
        lo, hi = float(np.min(values)), float(np.max(values))
    return (lo, hi if hi > lo else lo + 1.0)


def scale_span(full_scale: float) -> float:
    """Width of the value space: integer scales cover full_scale + 1 discrete levels."""
    return float(full_scale) + 1.0 if full_scale >= 255 else float(full_scale)


def detect_full_scale(data: np.ndarray) -> float:
    """Guess the full-scale value from the data when the user picked Auto."""
    array = np.asarray(data)
    if array.size == 0:
        return float(DISPLAY_MAX)
    if np.issubdtype(array.dtype, np.floating):  # only float frames can carry NaN/inf
        array = array[np.isfinite(array)]
        if array.size == 0:
            return float(DISPLAY_MAX)
    peak = float(array.max())
    if peak <= 1.0:  # normalised float data
        return 1.0
    return next((scale for scale in AUTO_SCALES if peak <= scale), peak)


def format_level(value: float, full_scale: float) -> str:
    return f"{value:.4f}" if full_scale < 255 else f"{int(value)}"


def display_scale(shape, canvas_size, zoom: float = 1.0, enlarge: bool = True) -> float:
    """Scale that fits the frame in the canvas; without `enlarge` it only ever shrinks."""
    height, width = int(shape[0]), int(shape[1])
    max_w, max_h = canvas_size
    fit = min(max_w / max(1, width), max_h / max(1, height))
    if not enlarge:  # small frames stay at their native pixel size
        fit = min(fit, 1.0)
    return fit * zoom


def wheel_direction(event) -> int:
    """+1 to zoom in, -1 to zoom out, 0 when the event carries no wheel tick."""
    num = getattr(event, "num", None)
    if num in (4, 5):  # X11 delivers wheel ticks as button presses
        return 1 if num == 4 else -1
    delta = getattr(event, "delta", 0) or 0
    return 1 if delta > 0 else (-1 if delta < 0 else 0)


def next_zoom(zoom: float, direction: int, step: float = ZOOM_STEP) -> float:
    low, high = ZOOM_LIMITS
    return min(high, max(low, zoom * (step if direction > 0 else 1 / step)))


def image_anchor(position: float, length: int) -> float:
    """Where a canvas coordinate falls in the image, as a 0-1 fraction."""
    if length <= 0:
        return 0.0
    return min(1.0, max(0.0, position / length))


def anchor_scroll_fraction(anchor: float, length: int, pointer: int) -> float:
    """Scroll fraction that puts `anchor` back under the cursor at `pointer`."""
    if length <= 0:
        return 0.0
    return min(1.0, max(0.0, (anchor * length - pointer) / length))


def reduction_factor(scale: float, limit: int = 64) -> int:
    """Power-of-two prefilter step that keeps the frame at or above its on-screen size."""
    factor = 1
    while factor * 2 <= limit and scale * factor * 2 <= 1.0:
        factor *= 2
    return factor


def viewport_offset(position: float, view_length: int, total_length: int) -> int:
    """Top-left of the visible window, clamped inside the scaled image."""
    return int(min(max(0.0, position), max(0, total_length - view_length)))


def viewport_box(offset, view, display_size, source_size) -> tuple[float, float, float, float]:
    """Source-image rectangle that maps onto the visible part of the scaled image."""
    width, height = display_size
    src_w, src_h = source_size
    if width <= 0 or height <= 0:
        return (0.0, 0.0, float(src_w), float(src_h))
    sx, sy = src_w / width, src_h / height
    left = min(max(0.0, offset[0] * sx), src_w)
    top = min(max(0.0, offset[1] * sy), src_h)
    right = min(max(left, (offset[0] + view[0]) * sx), src_w)
    bottom = min(max(top, (offset[1] + view[1]) * sy), src_h)
    return (left, top, right, bottom)


def normalize_for_display(data: np.ndarray, full_scale: float = DISPLAY_MAX) -> np.ndarray:
    finite = np.where(np.isfinite(data), data, 0)
    clipped = np.clip(finite, 0, full_scale)  # overflow saturates at the top level
    levels = np.floor(clipped / scale_span(full_scale) * 256.0)
    return np.clip(levels, 0, 255).astype(np.uint8)


def compute_histogram_map(data: np.ndarray, full_scale: float = DISPLAY_MAX) -> dict[str, np.ndarray]:
    if data.ndim == 2:
        counts = compute_histogram_counts(data, full_scale)
        return {"r": counts.copy(), "g": counts.copy(), "b": counts.copy()}
    return {
        "r": compute_histogram_counts(data[:, :, 0], full_scale),
        "g": compute_histogram_counts(data[:, :, 1], full_scale),
        "b": compute_histogram_counts(data[:, :, 2], full_scale),
    }


def compute_histogram_counts(channel: np.ndarray, full_scale: float = DISPLAY_MAX) -> np.ndarray:
    finite = channel[np.isfinite(channel)]
    if finite.size == 0:
        return np.zeros(256, dtype=np.int64)
    # Clipping first is what folds everything above full scale into the last bin.
    clipped = np.clip(finite, 0, full_scale)
    counts, _ = np.histogram(clipped, bins=256, range=(0, scale_span(full_scale)))
    return counts.astype(np.int64)


def histogram_bin_ranges(full_scale: float = DISPLAY_MAX) -> list[tuple[float, float]]:
    width = scale_span(full_scale) / 256.0
    if full_scale >= 255:
        return [(int(index * width), int((index + 1) * width) - 1) for index in range(256)]
    return [(index * width, (index + 1) * width) for index in range(256)]


def debayer_bayer(raw: np.ndarray, pattern: str = "RGGB") -> np.ndarray:
    """Return a simple 2x2 Bayer decode, preserving channel sample values."""
    raw = np.asarray(raw)
    h, w = raw.shape
    h -= h % 2
    w -= w % 2
    raw = raw[:h, :w]
    pattern = normalize_bayer_pattern(pattern)
    positions = [(0, 0), (0, 1), (1, 0), (1, 1)]
    by_color = {color: [positions[i] for i, value in enumerate(pattern) if value == color] for color in "RGB"}
    rgb = np.empty((h // 2, w // 2, 3), dtype=np.float32)
    r = by_color["R"][0]
    b = by_color["B"][0]
    g1, g2 = by_color["G"]
    rgb[:, :, 0] = raw[r[0]::2, r[1]::2]
    g1 = raw[g1[0]::2, g1[1]::2]
    g2 = raw[g2[0]::2, g2[1]::2]
    rgb[:, :, 1] = (g1 + g2) / 2
    rgb[:, :, 2] = raw[b[0]::2, b[1]::2]
    return rgb


def parse_drop_filename(data: str) -> str | None:
    text = (data or "").strip()
    if not text:
        return None
    try:
        items = tk.Tcl().splitlist(text)
    except tk.TclError:
        items = [text]
    for item in items:
        candidate = _normalize_drop_item(item)
        if candidate:
            return candidate
    return None


def log_dnd_event(name: str, event) -> str:
    """Dump everything tkdnd hands us, and echo back the action so the drag proceeds."""
    print(f"[dnd] {name}", file=sys.stderr)
    for field in DND_FIELDS:
        value = getattr(event, field, "<missing>")
        if value not in ("", "<missing>"):
            print(f"[dnd]     {field} = {value!r}", file=sys.stderr)
    widget = getattr(event, "widget", None)
    print(f"[dnd]     widget = {widget!r}", file=sys.stderr)
    sys.stderr.flush()
    return getattr(event, "action", "copy") or "copy"


def clipboard_filename(widget) -> str | None:
    """Read a file path off the clipboard, the way a file manager copy leaves it."""
    for target in ("text/uri-list", "UTF8_STRING", "STRING"):
        try:
            value = widget.tk.call("selection", "get", "-selection", "CLIPBOARD", "-type", target)
        except tk.TclError:
            continue
        candidate = parse_uri_list(decode_selection(value))
        if candidate and Path(candidate).exists():
            return candidate
    return None


def decode_selection(value) -> str:
    """Tk hands back non-string selection types as a list of 0xNN byte tokens."""
    text = value if isinstance(value, str) else str(value)
    tokens = text.split()
    if tokens and all(token.startswith("0x") for token in tokens):
        try:
            return bytes(int(token, 16) for token in tokens).decode("utf-8", "replace")
        except ValueError:
            return text
    return text


def parse_uri_list(text: str) -> str | None:
    """Pick the first usable path out of a text/uri-list payload."""
    for line in (text or "").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        candidate = _normalize_drop_item(line)
        if candidate:
            return candidate
    return None


def _normalize_drop_item(item: str) -> str | None:
    text = item.strip().strip("{}")
    if not text:
        return None
    if text.startswith("file://"):
        parsed = urlparse(text)
        if parsed.scheme != "file":
            return None
        text = unquote(parsed.path or "")
        if parsed.netloc and parsed.netloc not in {"", "localhost"}:
            text = f"//{parsed.netloc}{text}"
    return text or None


def main() -> None:
    root = TkinterDnD.Tk() if TkinterDnD else tk.Tk()
    app = FitsImageViewer(root)
    if len(sys.argv) > 1:
        root.after(100, lambda: app.load_file(sys.argv[1]))
    root.mainloop()


if __name__ == "__main__":
    main()
