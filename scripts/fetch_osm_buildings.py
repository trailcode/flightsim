#!/usr/bin/env python3
"""Fetch curated OpenStreetMap 3D buildings and bake a compact mesh pack.

Source: OpenStreetMap via the public OSM API map.json bbox extract.
License: ODbL - (c) OpenStreetMap contributors https://www.openstreetmap.org/copyright

Requires: Python 3.10+, shapely (pip install shapely)

Usage (from repo root):
  python3 scripts/fetch_osm_buildings.py
  python3 scripts/fetch_osm_buildings.py --from-cache /tmp/osm_fetch

Writes:
  data/osm_buildings/catalog.json
  data/osm_buildings/meshes.bin
  data/osm_buildings/README.md
"""

from __future__ import annotations

import argparse
import json
import math
import os
import struct
import sys
import time
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Any

try:
    from shapely.geometry import LinearRing, MultiPolygon, Point, Polygon
    from shapely.ops import unary_union
except ImportError as exc:  # pragma: no cover
    raise SystemExit("shapely is required: pip install shapely") from exc

ROOT = Path(__file__).resolve().parents[1]
OUT_DIR = ROOT / "data" / "osm_buildings"
MAGIC = b"FSBM"
VERSION = 1
LEVEL_HEIGHT_M = 3.0

# Curated landmarks: rich building / building:part geometry across the globe.
# view_alt_m is a good Orbit eye altitude above the sphere for "Fly to".
LANDMARKS: list[dict[str, Any]] = [
    {
        "id": "burj_khalifa",
        "name": "Burj Khalifa",
        "osm": "way/446646206",
        "lat": 25.1972,
        "lon": 55.2744,
        "bbox_d": 0.0010,
        "ground_m": 5.0,
        "view_alt_m": 3500.0,
        "default_height_m": 828.0,
        "why": "Y-plan skyscraper with dozens of height-tagged setback parts.",
    },
    {
        "id": "empire_state",
        "name": "Empire State Building",
        "osm": "way/34633854",
        "lat": 40.7484,
        "lon": -73.9857,
        "bbox_d": 0.0007,
        "ground_m": 10.0,
        "view_alt_m": 1800.0,
        "default_height_m": 443.2,
        "why": "Art Deco tower with stepped parts up to the antenna.",
    },
    {
        "id": "chrysler",
        "name": "Chrysler Building",
        "osm": "way/42500770",
        "lat": 40.7516,
        "lon": -73.9755,
        "bbox_d": 0.0005,
        "ground_m": 10.0,
        "view_alt_m": 1400.0,
        "default_height_m": 318.9,
        "why": "Terraced crown with many building:part rings.",
    },
    {
        "id": "one_wtc",
        "name": "One World Trade Center",
        "osm": "way/713565776",
        "lat": 40.7130,
        "lon": -74.0132,
        "bbox_d": 0.0008,
        "ground_m": 5.0,
        "view_alt_m": 2200.0,
        "default_height_m": 541.3,
        "why": "Tapered glass tower with antenna and podium parts.",
    },
    {
        "id": "willis_tower",
        "name": "Willis Tower",
        "osm": "way/380868216",
        "lat": 41.8787,
        "lon": -87.6360,
        "bbox_d": 0.0007,
        "ground_m": 180.0,
        "view_alt_m": 1800.0,
        "default_height_m": 442.1,
        "why": "Bundled-tube setbacks with clear height tags.",
    },
    {
        "id": "flatiron",
        "name": "Flatiron Building",
        "osm": "way/264768896",
        "lat": 40.7411,
        "lon": -73.9896,
        "bbox_d": 0.0004,
        "ground_m": 10.0,
        "view_alt_m": 400.0,
        "default_height_m": 86.9,
        "why": "Iconic triangular footprint reads clearly when extruded.",
    },
    {
        "id": "sagrada_familia",
        "name": "Sagrada Familia",
        "osm": "relation/9194723",
        "lat": 41.4035,
        "lon": 2.1744,
        "bbox_d": 0.0010,
        "ground_m": 40.0,
        "view_alt_m": 900.0,
        "default_height_m": 172.5,
        "why": "Hundreds of part/spire polygons with distinct heights.",
    },
    {
        "id": "eiffel_tower",
        "name": "Eiffel Tower",
        "osm": "way/5013364",
        "lat": 48.8583,
        "lon": 2.2945,
        "bbox_d": 0.0008,
        "ground_m": 35.0,
        "view_alt_m": 1200.0,
        "default_height_m": 330.0,
        "why": "Lattice tower with staged platforms as building parts.",
    },
    {
        "id": "louvre_pyramid",
        "name": "Louvre Pyramid",
        "osm": "way/375076234",
        "lat": 48.8610,
        "lon": 2.3358,
        "bbox_d": 0.0005,
        "ground_m": 35.0,
        "view_alt_m": 250.0,
        "default_height_m": 21.6,
        "why": "roof:shape=pyramidal glass landmark.",
    },
    {
        "id": "gherkin",
        "name": "30 St Mary Axe",
        "osm": "way/4959489",
        "lat": 51.5145,
        "lon": -0.0803,
        "bbox_d": 0.0005,
        "ground_m": 15.0,
        "view_alt_m": 700.0,
        "default_height_m": 180.0,
        "why": "Diagrid 'Gherkin' with stacked diameter parts.",
    },
    {
        "id": "elizabeth_tower",
        "name": "Elizabeth Tower",
        "osm": "way/123557148",
        "lat": 51.5007,
        "lon": -0.1246,
        "bbox_d": 0.00035,
        "ground_m": 10.0,
        "view_alt_m": 450.0,
        "default_height_m": 96.0,
        "why": "Clock tower with height-tagged Gothic stages.",
    },
    {
        "id": "reichstag",
        "name": "Reichstag",
        "osm": "relation/2201742",
        "lat": 52.5187,
        "lon": 13.3761,
        "bbox_d": 0.0009,
        "ground_m": 35.0,
        "view_alt_m": 500.0,
        "default_height_m": 47.0,
        "why": "Parliament massing plus glass dome parts.",
    },
    {
        "id": "colosseum",
        "name": "Colosseum",
        "osm": "relation/1834818",
        "lat": 41.8902,
        "lon": 12.4922,
        "bbox_d": 0.0012,
        "ground_m": 20.0,
        "view_alt_m": 700.0,
        "default_height_m": 48.0,
        "why": "Elliptical amphitheatre multipolygon (sand-coloured).",
    },
    {
        "id": "st_basils",
        "name": "Saint Basil's Cathedral",
        "osm": "relation/3030568",
        "lat": 55.7525,
        "lon": 37.6232,
        "bbox_d": 0.0007,
        "ground_m": 130.0,
        "view_alt_m": 400.0,
        "default_height_m": 47.5,
        "why": "Colourful onion-dome chapel parts on Red Square.",
    },
    {
        "id": "taj_mahal",
        "name": "Taj Mahal",
        "osm": "way/375257537",
        "lat": 27.1750,
        "lon": 78.0421,
        "bbox_d": 0.0010,
        "ground_m": 170.0,
        "view_alt_m": 600.0,
        "default_height_m": 73.0,
        "why": "White marble mausoleum with dome and minaret parts.",
    },
    {
        "id": "petronas",
        "name": "Petronas Towers",
        "osm": "way/279944536",
        "lat": 3.1580,
        "lon": 101.7112,
        "bbox_d": 0.0010,
        "ground_m": 50.0,
        "view_alt_m": 2000.0,
        "default_height_m": 451.9,
        "why": "Twin towers with skybridge and tapering parts.",
    },
    {
        "id": "shanghai_tower",
        "name": "Shanghai Tower",
        "osm": "way/165792123",
        "lat": 31.2356,
        "lon": 121.5013,
        "bbox_d": 0.0008,
        "ground_m": 5.0,
        "view_alt_m": 2500.0,
        "default_height_m": 632.0,
        "why": "Twisting supertall with stacked height bands.",
    },
    {
        "id": "tokyo_skytree",
        "name": "Tokyo Skytree",
        "osm": "way/288269147",
        "lat": 35.7101,
        "lon": 139.8107,
        "bbox_d": 0.0008,
        "ground_m": 5.0,
        "view_alt_m": 2500.0,
        "default_height_m": 634.0,
        "why": "Lattice broadcast tower with observation decks.",
    },
    {
        "id": "cn_tower",
        "name": "CN Tower",
        "osm": "way/32742038",
        "lat": 43.6426,
        "lon": -79.3871,
        "bbox_d": 0.0007,
        "ground_m": 80.0,
        "view_alt_m": 2200.0,
        "default_height_m": 553.3,
        "why": "Concrete needle with pod and antenna parts.",
    },
    {
        "id": "sydney_opera",
        "name": "Sydney Opera House",
        "osm": "relation/9596872",
        "lat": -33.8572,
        "lon": 151.2151,
        "bbox_d": 0.0010,
        "ground_m": 5.0,
        "view_alt_m": 700.0,
        "default_height_m": 67.0,
        "why": "Shell roofs and podium as distinct building parts.",
    },
]


@dataclass
class Vertex:
    x: float
    y: float
    z: float
    nx: float
    ny: float
    nz: float
    r: float
    g: float
    b: float


def fetch_map_json(lat: float, lon: float, d: float, retries: int = 6) -> dict[str, Any]:
    left, bottom, right, top = lon - d, lat - d, lon + d, lat + d
    url = f"https://api.openstreetmap.org/api/0.6/map.json?bbox={left},{bottom},{right},{top}"
    last: Exception | None = None
    for i in range(retries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "flightsim-osm-buildings/1.0"})
            with urllib.request.urlopen(req, timeout=60) as resp:
                return json.load(resp)
        except Exception as exc:  # noqa: BLE001
            last = exc
            time.sleep(1.5 + i)
    assert last is not None
    raise last


def parse_length_m(raw: str | None, default: float | None = None) -> float | None:
    if raw is None:
        return default
    s = str(raw).strip().lower().replace(",", ".")
    if not s:
        return default
    mult = 1.0
    if s.endswith("m"):
        s = s[:-1].strip()
    elif s.endswith("ft"):
        s = s[:-2].strip()
        mult = 0.3048
    elif s.endswith("'") or s.endswith("′"):
        s = s[:-1].strip()
        mult = 0.3048
    try:
        return float(s) * mult
    except ValueError:
        return default


def parse_colour(tags: dict[str, str], fallback: tuple[float, float, float]) -> tuple[float, float, float]:
    raw = tags.get("building:colour") or tags.get("colour") or tags.get("roof:colour") or tags.get("building:material")
    if not raw:
        return fallback
    s = raw.strip().lower()
    named = {
        "white": (0.92, 0.92, 0.90),
        "black": (0.12, 0.12, 0.12),
        "grey": (0.55, 0.55, 0.55),
        "gray": (0.55, 0.55, 0.55),
        "silver": (0.75, 0.78, 0.82),
        "glass": (0.55, 0.70, 0.85),
        "concrete": (0.70, 0.70, 0.68),
        "brick": (0.70, 0.35, 0.25),
        "sand": (0.82, 0.74, 0.55),
        "beige": (0.85, 0.78, 0.65),
        "brown": (0.55, 0.35, 0.22),
        "red": (0.75, 0.22, 0.18),
        "green": (0.25, 0.55, 0.30),
        "blue": (0.30, 0.45, 0.75),
        "gold": (0.85, 0.70, 0.30),
        "yellow": (0.90, 0.80, 0.25),
        "orange": (0.90, 0.50, 0.15),
        "copper": (0.72, 0.45, 0.30),
        "bronze": (0.65, 0.42, 0.22),
        "maroon": (0.55, 0.15, 0.20),
        "cream": (0.93, 0.90, 0.80),
        "ivory": (0.95, 0.94, 0.88),
        "lightgrey": (0.75, 0.75, 0.75),
        "lightgray": (0.75, 0.75, 0.75),
        "darkgrey": (0.35, 0.35, 0.35),
        "darkgray": (0.35, 0.35, 0.35),
        "metal": (0.65, 0.68, 0.72),
        "steel": (0.60, 0.64, 0.70),
        "wood": (0.55, 0.40, 0.25),
        "stone": (0.72, 0.70, 0.65),
        "terracotta": (0.80, 0.40, 0.25),
        "turquoise": (0.25, 0.70, 0.70),
    }
    if s in named:
        return named[s]
    if s.startswith("#") and len(s) in (4, 7):
        if len(s) == 4:
            r = int(s[1] * 2, 16) / 255.0
            g = int(s[2] * 2, 16) / 255.0
            b = int(s[3] * 2, 16) / 255.0
        else:
            r = int(s[1:3], 16) / 255.0
            g = int(s[3:5], 16) / 255.0
            b = int(s[5:7], 16) / 255.0
        return (r, g, b)
    return fallback


def lonlat_to_enu(lat0: float, lon0: float, lat: float, lon: float) -> tuple[float, float]:
    """Local ENU meters on a spherical Earth (east, north)."""
    r = 6371008.8
    lat0r = math.radians(lat0)
    lon0r = math.radians(lon0)
    latr = math.radians(lat)
    lonr = math.radians(lon)
    east = r * math.cos(lat0r) * (lonr - lon0r)
    north = r * (latr - lat0r)
    return east, north


def way_ring(nodes_by_id: dict[int, dict], way: dict) -> list[tuple[float, float]] | None:
    coords: list[tuple[float, float]] = []
    for nid in way.get("nodes") or []:
        n = nodes_by_id.get(nid)
        if not n:
            return None
        coords.append((float(n["lon"]), float(n["lat"])))
    if len(coords) < 3:
        return None
    if coords[0] != coords[-1]:
        coords.append(coords[0])
    return coords


def polygon_from_coords(coords: list[tuple[float, float]]) -> Polygon | None:
    if len(coords) < 4:
        return None
    try:
        poly = Polygon(coords)
        if not poly.is_valid:
            poly = poly.buffer(0)
        if poly.is_empty:
            return None
        if isinstance(poly, MultiPolygon):
            poly = max(poly.geoms, key=lambda g: g.area)
        if not isinstance(poly, Polygon) or poly.exterior is None:
            return None
        return poly
    except Exception:  # noqa: BLE001
        return None


def way_coords(nodes_by_id: dict[int, dict], way: dict) -> list[tuple[float, float]] | None:
    coords: list[tuple[float, float]] = []
    for nid in way.get("nodes") or []:
        n = nodes_by_id.get(nid)
        if not n:
            return None
        coords.append((float(n["lon"]), float(n["lat"])))
    return coords if len(coords) >= 2 else None


def assemble_rings(segments: list[list[tuple[float, float]]]) -> list[list[tuple[float, float]]]:
    """Join open way polylines into closed rings (OSM multipolygon outer/inner members)."""
    unused = [seg[:] for seg in segments if len(seg) >= 2]
    rings: list[list[tuple[float, float]]] = []

    def close_enough(a: tuple[float, float], b: tuple[float, float]) -> bool:
        return abs(a[0] - b[0]) < 1e-10 and abs(a[1] - b[1]) < 1e-10

    while unused:
        ring = unused.pop(0)
        if close_enough(ring[0], ring[-1]) and len(ring) >= 4:
            rings.append(ring)
            continue
        progress = True
        while progress and not close_enough(ring[0], ring[-1]):
            progress = False
            for i, seg in enumerate(unused):
                if close_enough(ring[-1], seg[0]):
                    ring.extend(seg[1:])
                    del unused[i]
                    progress = True
                    break
                if close_enough(ring[-1], seg[-1]):
                    ring.extend(list(reversed(seg[:-1])))
                    del unused[i]
                    progress = True
                    break
                if close_enough(ring[0], seg[-1]):
                    ring = seg[:-1] + ring
                    del unused[i]
                    progress = True
                    break
                if close_enough(ring[0], seg[0]):
                    ring = list(reversed(seg[1:])) + ring
                    del unused[i]
                    progress = True
                    break
        if close_enough(ring[0], ring[-1]) and len(ring) >= 4:
            rings.append(ring)
        elif len(ring) >= 3:
            if not close_enough(ring[0], ring[-1]):
                ring.append(ring[0])
            rings.append(ring)
    return rings


def outline_polygon(elements: list[dict], osm: str) -> Polygon | None:
    typ, _, id_s = osm.partition("/")
    oid = int(id_s)
    nodes_by_id = {e["id"]: e for e in elements if e.get("type") == "node"}
    ways_by_id = {e["id"]: e for e in elements if e.get("type") == "way"}
    rels_by_id = {e["id"]: e for e in elements if e.get("type") == "relation"}

    if typ == "way":
        way = ways_by_id.get(oid)
        if not way:
            return None
        ring = way_ring(nodes_by_id, way)
        return polygon_from_coords(ring) if ring else None

    rel = rels_by_id.get(oid)
    if not rel:
        return None

    outer_segs: list[list[tuple[float, float]]] = []
    inner_segs: list[list[tuple[float, float]]] = []
    for mem in rel.get("members") or []:
        if mem.get("type") != "way":
            continue
        way = ways_by_id.get(mem.get("ref"))
        if not way:
            continue
        coords = way_coords(nodes_by_id, way)
        if not coords:
            continue
        role = mem.get("role") or "outer"
        if role == "inner":
            inner_segs.append(coords)
        else:
            outer_segs.append(coords)

    if not outer_segs:
        # Building relations that list part ways only.
        for mem in rel.get("members") or []:
            if mem.get("type") != "way":
                continue
            way = ways_by_id.get(mem.get("ref"))
            if not way:
                continue
            tags = way.get("tags") or {}
            if "building" not in tags and "building:part" not in tags:
                continue
            coords = way_coords(nodes_by_id, way)
            if coords:
                outer_segs.append(coords)

    polys: list[Polygon] = []
    for ring in assemble_rings(outer_segs):
        poly = polygon_from_coords(ring)
        if poly:
            polys.append(poly)
    if not polys:
        return None
    outline = unary_union(polys)
    if isinstance(outline, MultiPolygon):
        outline = max(outline.geoms, key=lambda g: g.area)
    if not isinstance(outline, Polygon):
        return None
    for ring in assemble_rings(inner_segs):
        hole = polygon_from_coords(ring)
        if hole and outline.contains(hole.centroid):
            outline = outline.difference(hole)
            if isinstance(outline, MultiPolygon):
                outline = max(outline.geoms, key=lambda g: g.area)
    return outline if isinstance(outline, Polygon) else None


def part_height_range(tags: dict[str, str], default_h: float) -> tuple[float, float]:
    levels = parse_length_m(tags.get("building:levels"), None)
    min_levels = parse_length_m(tags.get("building:min_level"), None)
    height = parse_length_m(tags.get("height"), None)
    min_height = parse_length_m(tags.get("min_height"), None)
    if height is None and levels is not None:
        height = levels * LEVEL_HEIGHT_M
    if min_height is None and min_levels is not None:
        min_height = min_levels * LEVEL_HEIGHT_M
    # Roof multipolygons often only carry layer / level (Sydney Opera shells).
    if height is None or min_height is None:
        layer = parse_length_m(tags.get("layer"), None)
        level = parse_length_m(tags.get("level"), None)
        band = layer if layer is not None else level
        if band is not None and (tags.get("building:part") in ("roof", "yes") or tags.get("building") == "roof"):
            base = max(0.0, float(band)) * 8.0
            if min_height is None:
                min_height = base
            if height is None:
                height = base + max(12.0, default_h * 0.2)
    if height is None:
        height = default_h
    if min_height is None:
        min_height = 0.0
    if height < min_height + 1.0:
        height = min_height + max(1.0, default_h * 0.05)
    return min_height, height


def triangulate_polygon(poly: Polygon) -> list[tuple[tuple[float, float], tuple[float, float], tuple[float, float]]]:
    tris: list[tuple[tuple[float, float], tuple[float, float], tuple[float, float]]] = []

    def add_poly(p: Polygon) -> None:
        # shapely 2: use earcut via triangulate? Prefer simple exterior fan after buffer(0) if convex-ish.
        # Use shapely's oriented exterior + ear clipping via `shapely.ops.triangulate` is Delaunay of points, not polygon.
        # Implement ear clipping on exterior; ignore holes for mesh volume walls (holes rare in building:parts).
        coords = list(p.exterior.coords)[:-1]
        if len(coords) < 3:
            return
        ears = earclip(coords)
        tris.extend(ears)
        for interior in p.interiors:
            # Skip holes in triangulation of top/bottom; walls still use exterior only.
            _ = interior

    if isinstance(poly, MultiPolygon):
        for g in poly.geoms:
            add_poly(g)
    else:
        add_poly(poly)
    return tris


def earclip(coords: list[tuple[float, float]]) -> list[tuple[tuple[float, float], tuple[float, float], tuple[float, float]]]:
    pts = list(coords)
    if len(pts) < 3:
        return []
    # Ensure CCW
    area = 0.0
    for i in range(len(pts)):
        x1, y1 = pts[i]
        x2, y2 = pts[(i + 1) % len(pts)]
        area += x1 * y2 - x2 * y1
    if area < 0:
        pts.reverse()

    def is_ear(i: int, verts: list[tuple[float, float]]) -> bool:
        n = len(verts)
        prev_p, curr, next_p = verts[(i - 1) % n], verts[i], verts[(i + 1) % n]
        # Convex ear?
        cross = (curr[0] - prev_p[0]) * (next_p[1] - prev_p[1]) - (curr[1] - prev_p[1]) * (next_p[0] - prev_p[0])
        if cross <= 1e-18:
            return False
        tri = Polygon([prev_p, curr, next_p])
        for j, p in enumerate(verts):
            if j in ((i - 1) % n, i, (i + 1) % n):
                continue
            if tri.contains(Point(p)) or tri.touches(Point(p)) and Point(p).distance(tri.exterior) > 1e-12:
                if tri.contains(Point(p)):
                    return False
        return True

    verts = pts[:]
    out: list[tuple[tuple[float, float], tuple[float, float], tuple[float, float]]] = []
    guard = 0
    while len(verts) > 3 and guard < 10000:
        guard += 1
        ear_found = False
        for i in range(len(verts)):
            if is_ear(i, verts):
                n = len(verts)
                out.append((verts[(i - 1) % n], verts[i], verts[(i + 1) % n]))
                del verts[i]
                ear_found = True
                break
        if not ear_found:
            # Degenerate: fan from first vertex
            for i in range(1, len(verts) - 1):
                out.append((verts[0], verts[i], verts[i + 1]))
            return out
    if len(verts) == 3:
        out.append((verts[0], verts[1], verts[2]))
    return out


def add_triangle(
    verts: list[Vertex],
    indices: list[int],
    a: tuple[float, float, float],
    b: tuple[float, float, float],
    c: tuple[float, float, float],
    color: tuple[float, float, float],
    flip: bool = False,
) -> None:
    ax, ay, az = a
    bx, by, bz = b
    cx, cy, cz = c
    ux, uy, uz = bx - ax, by - ay, bz - az
    vx, vy, vz = cx - ax, cy - ay, cz - az
    nx = uy * vz - uz * vy
    ny = uz * vx - ux * vz
    nz = ux * vy - uy * vx
    ln = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    nx, ny, nz = nx / ln, ny / ln, nz / ln
    if flip:
        nx, ny, nz = -nx, -ny, -nz
        b, c = c, b
    base = len(verts)
    for p in (a, b, c):
        verts.append(Vertex(p[0], p[1], p[2], nx, ny, nz, color[0], color[1], color[2]))
    indices.extend([base, base + 1, base + 2])


def extrude_part(
    poly: Polygon,
    lat0: float,
    lon0: float,
    z0: float,
    z1: float,
    color: tuple[float, float, float],
    roof_shape: str,
    verts: list[Vertex],
    indices: list[int],
) -> None:
    # Convert lon/lat polygon to local ENU meters.
    def to_en(lon: float, lat: float) -> tuple[float, float]:
        return lonlat_to_enu(lat0, lon0, lat, lon)

    ring = [to_en(lon, lat) for lon, lat in list(poly.exterior.coords)[:-1]]
    if len(ring) < 3:
        return
    # Walls
    wall = tuple(min(1.0, c * 0.92) for c in color)
    for i in range(len(ring)):
        x0, y0 = ring[i]
        x1, y1 = ring[(i + 1) % len(ring)]
        add_triangle(verts, indices, (x0, y0, z0), (x1, y1, z0), (x1, y1, z1), wall)
        add_triangle(verts, indices, (x0, y0, z0), (x1, y1, z1), (x0, y0, z1), wall)

    # Top / roof
    cx = sum(p[0] for p in ring) / len(ring)
    cy = sum(p[1] for p in ring) / len(ring)
    shape = (roof_shape or "flat").lower()
    if shape in ("pyramidal", "pyramid", "onion", "dome"):
        apex_z = z1
        if shape in ("onion", "dome"):
            # Extra height for dome/onion silhouette.
            span = max(math.hypot(p[0] - cx, p[1] - cy) for p in ring)
            apex_z = z1 + max(2.0, min(span * 0.55, (z1 - z0) * 0.45 + 4.0))
        roof_c = tuple(min(1.0, c * 1.05) for c in color)
        for i in range(len(ring)):
            x0, y0 = ring[i]
            x1, y1 = ring[(i + 1) % len(ring)]
            add_triangle(verts, indices, (x0, y0, z1), (x1, y1, z1), (cx, cy, apex_z), roof_c)
        # Optional mid ring for dome bulge
        if shape in ("onion", "dome") and len(ring) >= 6:
            mid_z = z1 + (apex_z - z1) * 0.45
            scale = 1.12
            mid = [((p[0] - cx) * scale + cx, (p[1] - cy) * scale + cy) for p in ring]
            for i in range(len(ring)):
                add_triangle(
                    verts,
                    indices,
                    (ring[i][0], ring[i][1], z1),
                    (ring[(i + 1) % len(ring)][0], ring[(i + 1) % len(ring)][1], z1),
                    (mid[(i + 1) % len(ring)][0], mid[(i + 1) % len(ring)][1], mid_z),
                    roof_c,
                )
                add_triangle(
                    verts,
                    indices,
                    (ring[i][0], ring[i][1], z1),
                    (mid[(i + 1) % len(ring)][0], mid[(i + 1) % len(ring)][1], mid_z),
                    (mid[i][0], mid[i][1], mid_z),
                    roof_c,
                )
                add_triangle(
                    verts,
                    indices,
                    (mid[i][0], mid[i][1], mid_z),
                    (mid[(i + 1) % len(ring)][0], mid[(i + 1) % len(ring)][1], mid_z),
                    (cx, cy, apex_z),
                    roof_c,
                )
    else:
        # Flat roof from triangulated footprint
        en_poly = Polygon(ring)
        if not en_poly.is_valid:
            en_poly = en_poly.buffer(0)
        if isinstance(en_poly, MultiPolygon):
            geoms = list(en_poly.geoms)
        else:
            geoms = [en_poly]
        for g in geoms:
            if not isinstance(g, Polygon) or g.is_empty:
                continue
            for a, b, c in triangulate_polygon(g):
                add_triangle(
                    verts,
                    indices,
                    (a[0], a[1], z1),
                    (b[0], b[1], z1),
                    (c[0], c[1], z1),
                    color,
                )


def is_underground(tags: dict[str, str]) -> bool:
    layer = tags.get("layer")
    if layer is not None:
        try:
            if int(layer) < 0:
                return True
        except ValueError:
            pass
    return tags.get("location") in ("underground", "underwater")


def select_parts(elements: list[dict], outline: Polygon, osm: str, default_h: float) -> list[tuple[dict, Polygon]]:
    typ, _, id_s = osm.partition("/")
    oid = int(id_s)
    nodes_by_id = {e["id"]: e for e in elements if e.get("type") == "node"}
    ways = [e for e in elements if e.get("type") == "way"]
    rels = [e for e in elements if e.get("type") == "relation"]
    selected: list[tuple[dict, Polygon]] = []
    outline_buf = outline.buffer(1e-6)

    for way in ways:
        tags = way.get("tags") or {}
        is_part = "building:part" in tags
        is_building = "building" in tags
        is_tower = tags.get("man_made") == "tower"
        if not (is_part or is_building or is_tower):
            continue
        ring = way_ring(nodes_by_id, way)
        if not ring:
            continue
        poly = polygon_from_coords(ring)
        if not poly:
            continue
        # Keep parts whose centroid lies in the outline (slight buffer for numeric noise).
        # Do not use bare intersects: adjacent neighbouring buildings would leak in.
        if not outline_buf.contains(poly.centroid):
            if not (typ == "way" and way.get("id") == oid):
                continue
        if is_underground(tags):
            continue
        selected.append((way, poly))

    # Multipolygon building:part relations (Sydney Opera shells, etc.).
    for rel in rels:
        tags = rel.get("tags") or {}
        if "building:part" not in tags and tags.get("building") not in ("roof",):
            continue
        if is_underground(tags):
            continue
        if rel.get("id") == oid:
            continue
        poly = outline_polygon(elements, f"relation/{rel['id']}")
        if not poly:
            continue
        if not outline_buf.contains(poly.centroid):
            continue
        selected.append((rel, poly))

    parts = [(w, p) for w, p in selected if "building:part" in (w.get("tags") or {})]
    if parts:
        # Simple 3D Buildings: when parts exist, do not extrude the outline building.
        filtered = []
        for w, p in parts:
            # Drop tiny decorative scraps.
            if p.area < 1e-14:
                continue
            filtered.append((w, p))
        return filtered

    # No parts: use outline / buildings inside outline.
    out = []
    for w, p in selected:
        tags = w.get("tags") or {}
        if typ == "way" and w.get("id") == oid:
            out.append((w, p))
        elif "building" in tags or tags.get("man_made") == "tower":
            if outline_buf.contains(p.centroid):
                out.append((w, p))
    if not out and typ == "relation":
        # Extrude the outline polygon itself with relation-ish defaults.
        dummy = {"id": oid, "tags": {"building": "yes", "height": str(default_h)}}
        out.append((dummy, outline))
    return out


def build_landmark_mesh(meta: dict[str, Any], elements: list[dict]) -> tuple[list[Vertex], list[int], dict[str, Any]]:
    outline = outline_polygon(elements, meta["osm"])
    if outline is None:
        raise RuntimeError(f"no outline polygon for {meta['id']} ({meta['osm']})")

    parts = select_parts(elements, outline, meta["osm"], meta["default_height_m"])
    if not parts:
        # Last resort: extrude outline
        parts = [({"tags": {"building": "yes", "height": str(meta["default_height_m"])}}, outline)]

    lat0, lon0 = meta["lat"], meta["lon"]
    verts: list[Vertex] = []
    indices: list[int] = []
    fallback = (0.72, 0.74, 0.78)
    for way, poly in parts:
        tags = way.get("tags") or {}
        z0, z1 = part_height_range(tags, meta["default_height_m"])
        # Ignore absurdly tall decorative spikes beyond landmark default * 1.05 unless tagged height.
        if z1 > meta["default_height_m"] * 1.15 and "height" not in tags:
            z1 = meta["default_height_m"]
        color = parse_colour(tags, fallback)
        roof = tags.get("roof:shape") or ("pyramidal" if meta["id"] == "louvre_pyramid" else "flat")
        if roof in ("round", "circular", "spherical", "many"):
            roof = "dome"
        if meta["id"] in ("taj_mahal", "st_basils") and (
            tags.get("building:part") in ("yes", "tower", "cupola") or "dome" in (tags.get("roof:shape") or "")
        ):
            if tags.get("roof:shape") in (None, "flat") and z1 > 20:
                roof = "onion"
        if meta["id"] == "sydney_opera" and tags.get("building:part") == "roof":
            roof = "dome"
        extrude_part(poly, lat0, lon0, z0, z1, color, roof, verts, indices)

    stats = {
        "parts": len(parts),
        "vertices": len(verts),
        "triangles": len(indices) // 3,
    }
    return verts, indices, stats


def write_meshes_bin(path: Path, landmarks_out: list[dict[str, Any]]) -> None:
    # Layout:
    # magic[4] version u16 landmark_count u16
    # then for each landmark:
    #   id_len u16, id bytes
    #   name_len u16, name bytes
    #   osm_len u16, osm bytes
    #   lat f64, lon f64, ground_m f32, view_alt_m f32
    #   vertex_count u32, index_count u32
    #   vertices: 9 * f32 each (x y z nx ny nz r g b)
    #   indices: u32 each
    with path.open("wb") as f:
        f.write(MAGIC)
        f.write(struct.pack("<HH", VERSION, len(landmarks_out)))
        for lm in landmarks_out:
            for field in ("id", "name", "osm"):
                raw = lm[field].encode("ascii")
                f.write(struct.pack("<H", len(raw)))
                f.write(raw)
            f.write(struct.pack("<ddff", lm["lat"], lm["lon"], lm["ground_m"], lm["view_alt_m"]))
            verts: list[Vertex] = lm["_verts"]
            indices: list[int] = lm["_indices"]
            f.write(struct.pack("<II", len(verts), len(indices)))
            for v in verts:
                f.write(struct.pack("<9f", v.x, v.y, v.z, v.nx, v.ny, v.nz, v.r, v.g, v.b))
            for i in indices:
                f.write(struct.pack("<I", i))


def write_readme(path: Path, catalog: dict[str, Any]) -> None:
    lines = [
        "# OSM 3D buildings (experimental)",
        "",
        "Curated OpenStreetMap Simple 3D Buildings footprints (`building` / `building:part`) extruded for the globe viewer.",
        "",
        "## Attribution",
        "",
        "Map data (c) [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, [ODbL](https://opendatacommons.org/licenses/odbl/).",
        "",
        "## Files",
        "",
        "| File           | Role                                      |",
        "| -------------- | ----------------------------------------- |",
        "| `catalog.json` | Landmark list for the ImGui fly-to UI     |",
        "| `meshes.bin`   | Packed ENU meshes (little-endian `FSBM`1) |",
        "| `README.md`    | This file                                 |",
        "",
        "## Regenerate",
        "",
        "```bash",
        "pip install shapely",
        "python3 scripts/fetch_osm_buildings.py",
        "```",
        "",
        "Optional: reuse a previous OSM map.json cache directory:",
        "",
        "```bash",
        "python3 scripts/fetch_osm_buildings.py --from-cache /tmp/osm_fetch",
        "```",
        "",
        "## Landmarks",
        "",
        "| Id | Name | OSM | Why |",
        "| -- | ---- | --- | --- |",
    ]
    for lm in catalog["landmarks"]:
        lines.append(f"| `{lm['id']}` | {lm['name']} | {lm['osm']} | {lm['why']} |")
    lines.append("")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--from-cache", type=Path, default=None, help="Directory of <id>.json OSM extracts")
    ap.add_argument("--out", type=Path, default=OUT_DIR)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    landmarks_out: list[dict[str, Any]] = []
    for meta in LANDMARKS:
        cache_path = None
        if args.from_cache:
            # Accept either our probe format or a raw map.json wrapped file.
            cand = args.from_cache / f"{meta['id']}.json"
            if cand.exists():
                cache_path = cand

        print(f"[{meta['id']}] loading...", flush=True)
        if cache_path:
            with cache_path.open(encoding="utf-8") as f:
                payload = json.load(f)
            elements = payload.get("elements") or payload
            if isinstance(elements, dict):
                elements = elements.get("elements", [])
        else:
            payload = fetch_map_json(meta["lat"], meta["lon"], meta["bbox_d"])
            elements = payload.get("elements", [])
            # Also write cache next to out for reuse
            cache_dir = args.out / "_cache"
            cache_dir.mkdir(exist_ok=True)
            with (cache_dir / f"{meta['id']}.json").open("w", encoding="utf-8") as f:
                json.dump({"landmark": meta["id"], "osm": meta["osm"], "elements": elements}, f)

        try:
            verts, indices, stats = build_landmark_mesh(meta, elements)
        except Exception as exc:  # noqa: BLE001
            print(f"  FAIL {meta['id']}: {exc}", flush=True)
            continue
        if not indices:
            print(f"  FAIL {meta['id']}: empty mesh", flush=True)
            continue
        print(
            f"  OK parts={stats['parts']} verts={stats['vertices']} tris={stats['triangles']}",
            flush=True,
        )
        landmarks_out.append(
            {
                **meta,
                "parts": stats["parts"],
                "vertices": stats["vertices"],
                "triangles": stats["triangles"],
                "_verts": verts,
                "_indices": indices,
            }
        )
        time.sleep(0.05)

    if not landmarks_out:
        print("No landmarks baked.", file=sys.stderr)
        return 1

    catalog = {
        "attribution": "(c) OpenStreetMap contributors",
        "attribution_url": "https://www.openstreetmap.org/copyright",
        "license": "ODbL",
        "mesh_file": "meshes.bin",
        "landmarks": [
            {
                "id": lm["id"],
                "name": lm["name"],
                "osm": lm["osm"],
                "lat": lm["lat"],
                "lon": lm["lon"],
                "ground_m": lm["ground_m"],
                "view_alt_m": lm["view_alt_m"],
                "parts": lm["parts"],
                "vertices": lm["vertices"],
                "triangles": lm["triangles"],
                "why": lm["why"],
            }
            for lm in landmarks_out
        ],
    }
    (args.out / "catalog.json").write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    write_meshes_bin(args.out / "meshes.bin", landmarks_out)
    write_readme(args.out / "README.md", catalog)
    print(f"Wrote {len(landmarks_out)} landmarks to {args.out}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
