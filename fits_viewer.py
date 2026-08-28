#!/usr/bin/env python3
"""FITS image viewer with Bayer debayering and RGB histograms."""
from __future__ import annotations

import sys
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk
from urllib.parse import unquote, urlparse

import numpy as np
from astropy.io import fits
from PIL import Image

try:
    from tkinterdnd2 import DND_FILES, TkinterDnD
except ImportError:  # Drag and drop remains optional; the Open button always works.
    DND_FILES = None
    TkinterDnD = None


class FitsImageViewer:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title("FITS Image Viewer")
        self.root.geometry("1280x820")
        self.root.minsize(900, 620)
        self.raw: np.ndarray | None = None
        self.rgb: np.ndarray | None = None
        self.path: Path | None = None
        self.is_debayered = False
        self.zoom = 1.0
        self.tk_image: object | None = None
        self._build_ui()

    def _build_ui(self) -> None:
        self.root.columnconfigure(0, weight=1)
        self.root.rowconfigure(1, weight=1)
        toolbar = ttk.Frame(self.root, padding=(10, 8))
        toolbar.grid(row=0, column=0, sticky="ew")
        toolbar.columnconfigure(3, weight=1)
        ttk.Button(toolbar, text="Open FITS", command=self.open_file).grid(row=0, column=0, padx=(0, 8))
        self.debayer_button = ttk.Button(toolbar, text="Debayer", command=self.debayer, state="disabled")
        self.debayer_button.grid(row=0, column=1, padx=(0, 16))
        ttk.Label(toolbar, text="Y scale:").grid(row=0, column=2, padx=(0, 5))
        self.scale = tk.StringVar(value="log")
        ttk.Radiobutton(toolbar, text="Log", variable=self.scale, value="log", command=self.draw_histogram).grid(row=0, column=3, sticky="w")
        ttk.Radiobutton(toolbar, text="Linear", variable=self.scale, value="linear", command=self.draw_histogram).grid(row=0, column=4, sticky="w")
        self.status = ttk.Label(toolbar, text="Drop a FITS file here or click Open FITS")
        self.status.grid(row=0, column=5, sticky="e", padx=(15, 0))

        body = ttk.Panedwindow(self.root, orient="horizontal")
        body.grid(row=1, column=0, sticky="nsew", padx=10, pady=(0, 10))
        image_frame = ttk.Frame(body)
        image_frame.columnconfigure(0, weight=1)
        image_frame.rowconfigure(0, weight=1)
        self.canvas = tk.Canvas(image_frame, background="#15181d", highlightthickness=0, cursor="crosshair")
        self.canvas.grid(row=0, column=0, sticky="nsew")
        xbar = ttk.Scrollbar(image_frame, orient="horizontal", command=self.canvas.xview)
        ybar = ttk.Scrollbar(image_frame, orient="vertical", command=self.canvas.yview)
        xbar.grid(row=1, column=0, sticky="ew")
        ybar.grid(row=0, column=1, sticky="ns")
        self.canvas.configure(xscrollcommand=xbar.set, yscrollcommand=ybar.set)
        self.canvas.bind("<MouseWheel>", self.on_zoom)
        self.canvas.bind("<ButtonPress-1>", lambda e: self.canvas.scan_mark(e.x, e.y))
        self.canvas.bind("<B1-Motion>", lambda e: self.canvas.scan_dragto(e.x, e.y, gain=1))
        if DND_FILES:
            self.canvas.drop_target_register(DND_FILES)
            self.canvas.dnd_bind("<<Drop>>", self.on_drop)
        body.add(image_frame, weight=4)

        hist_frame = ttk.LabelFrame(body, text="RGB Histogram (256 bins)", padding=8)
        hist_frame.columnconfigure(0, weight=1)
        hist_frame.rowconfigure(0, weight=3)
        hist_frame.rowconfigure(1, weight=2)
        self.hist = tk.Canvas(hist_frame, background="#20242b", highlightthickness=0, width=360)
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
        body.add(hist_frame, weight=2)

    def open_file(self) -> None:
        filename = filedialog.askopenfilename(filetypes=[("FITS files", "*.fits *.fit *.fts"), ("All files", "*.*")])
        if filename:
            self.load_file(filename)

    def on_drop(self, event) -> None:
        filename = parse_drop_filename(event.data)
        if filename:
            self.load_file(filename)

    def load_file(self, filename: str) -> None:
        try:
            with fits.open(filename, memmap=False) as hdul:
                hdu = next((h for h in hdul if h.data is not None), None)
                if hdu is None or np.asarray(hdu.data).ndim != 2:
                    raise ValueError("没有找到二维图像 HDU")
                self.raw = np.asarray(hdu.data, dtype=np.float32)
                self.rgb = None
                self.path = Path(filename)
                self.is_debayered = False
                self.zoom = 1.0
                self.debayer_button.configure(state="normal")
                pattern = str(hdu.header.get("BAYERPAT", "RGGB"))
                self.status.configure(text=f"{self.path.name}  |  {self.raw.shape[1]}×{self.raw.shape[0]}  |  Bayer {pattern}")
                self.render()
        except Exception as exc:
            messagebox.showerror("Cannot open FITS", str(exc))

    def debayer(self) -> None:
        if self.raw is None:
            return
        pattern = "RGGB"
        if self.path:
            try:
                with fits.open(self.path, memmap=False) as hdul:
                    pattern = str(hdul[0].header.get("BAYERPAT", "RGGB")).upper()
            except Exception:
                pass
        self.rgb = debayer_bayer(self.raw, pattern)
        self.is_debayered = True
        self.status.configure(text=f"{self.path.name if self.path else ''}  |  Debayered RGB  |  {self.rgb.shape[1]}×{self.rgb.shape[0]}")
        self.render()

    def image_data(self) -> np.ndarray | None:
        if self.is_debayered and self.rgb is not None:
            return self.rgb
        return self.raw

    def render(self) -> None:
        data = self.image_data()
        if data is None:
            return
        self.root.update_idletasks()
        max_w = max(100, self.canvas.winfo_width() - 4)
        max_h = max(100, self.canvas.winfo_height() - 4)
        h, w = data.shape[:2]
        fit = min(max_w / w, max_h / h)
        display = normalize_for_display(data)
        size = (max(1, int(w * fit * self.zoom)), max(1, int(h * fit * self.zoom)))
        image = Image.fromarray(display).resize(size, Image.Resampling.LANCZOS)
        from PIL import ImageTk
        self.tk_image = ImageTk.PhotoImage(image)
        self.canvas.delete("all")
        self.canvas.create_image(0, 0, image=self.tk_image, anchor="nw")
        self.canvas.configure(scrollregion=(0, 0, size[0], size[1]))
        self.draw_histogram()

    def on_zoom(self, event) -> None:
        if self.image_data() is None:
            return
        self.zoom = min(8.0, max(0.25, self.zoom * (1.2 if event.delta > 0 else 1 / 1.2)))
        self.render()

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
        histogram_map = compute_histogram_map(data)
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
        self.hist.create_text(right, height - 12, text="16383", fill="#9aa4b2", anchor="e")
        self.hist.create_text(8, top, text="count", fill="#9aa4b2", anchor="w", angle=90)
        ranges = histogram_bin_ranges()
        for bin_index in range(256):
            self.hist_table.insert(
                "",
                "end",
                values=(
                    bin_index,
                    f"{ranges[bin_index][0]}-{ranges[bin_index][1]}",
                    int(histogram_map["r"][bin_index]),
                    int(histogram_map["g"][bin_index]),
                    int(histogram_map["b"][bin_index]),
                ),
            )


def robust_range(values: np.ndarray) -> tuple[float, float]:
    if values.size == 0:
        return 0.0, 1.0
    lo, hi = np.percentile(values, (0.5, 99.5))
    if not np.isfinite(lo) or not np.isfinite(hi) or hi <= lo:
        lo, hi = float(np.min(values)), float(np.max(values))
    return (lo, hi if hi > lo else lo + 1.0)


def normalize_for_display(data: np.ndarray) -> np.ndarray:
    finite = np.where(np.isfinite(data), data, 0)
    clipped = np.clip(finite, 0, 16383)
    return np.floor_divide(clipped.astype(np.uint16), 64).astype(np.uint8)


def compute_histogram_map(data: np.ndarray) -> dict[str, np.ndarray]:
    if data.ndim == 2:
        counts = compute_histogram_counts(data)
        return {"r": counts.copy(), "g": counts.copy(), "b": counts.copy()}
    return {
        "r": compute_histogram_counts(data[:, :, 0]),
        "g": compute_histogram_counts(data[:, :, 1]),
        "b": compute_histogram_counts(data[:, :, 2]),
    }


def compute_histogram_counts(channel: np.ndarray) -> np.ndarray:
    finite = channel[np.isfinite(channel)]
    if finite.size == 0:
        return np.zeros(256, dtype=np.int64)
    counts, _ = np.histogram(np.clip(finite, 0, 16383), bins=256, range=(0, 16384))
    return counts.astype(np.int64)


def histogram_bin_ranges() -> list[tuple[int, int]]:
    return [(index * 64, index * 64 + 63) for index in range(256)]


def debayer_bayer(raw: np.ndarray, pattern: str = "RGGB") -> np.ndarray:
    """Return a simple 2x2 Bayer decode, preserving channel sample values."""
    raw = np.asarray(raw)
    h, w = raw.shape
    h -= h % 2
    w -= w % 2
    raw = raw[:h, :w]
    pattern = pattern.upper().replace(" ", "")
    if pattern not in {"RGGB", "BGGR", "GRBG", "GBRG"}:
        pattern = "RGGB"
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
