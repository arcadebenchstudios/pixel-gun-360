#!/usr/bin/env python3
"""Upgraded asset converter for Pixel Gun 3D 2.7/2.8 -> Xbox 360 big-endian packs.

Produces in build/data/:
  manifest.bin   (PGMF) - 11 original maps, 14 weapons, 7 enemies
  audio.bin      (PGAU) - 32 original audio clips (11,025 Hz mono s16 BE PCM)
  ui.bin         (PGUI) - 33 original UI/loading/HUD/weapon-icon textures
  weapons.bin    (PGW2) - 14 real weapons (6 PG3D-2.7 + 8 classic OBJ weapons) + real .anim motion tracks
  enemies.bin    (PGE2) - 7 XZ-centered articulated enemies + real .anim clips + 25 skins + real Player model rig!
  level_0..10.bin(PGL2) - 11 real original maps (8 PG3D-2.7 + 3 PG3D-2.8) + baked .exr lightmaps & UV2!
"""
import argparse
import importlib.util
import math
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
# Load existing core YAML/mesh/texture helpers cleanly from pg3d_convert.py before upgrading
_CONV_PATH = ROOT / "tools" / "pg3d_convert.py"
_spec = importlib.util.spec_from_file_location("pg3d_base", _CONV_PATH)
base = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(base)

ASSETS = base.ASSETS
ASSETS_28 = ROOT / "upstream" / "PG3D-2.8" / "Assets"
EXTRA_WPN = ROOT / "upstream" / "extra_weapons"
OUT = base.OUT

BASE_LEVEL_DEFS = [
    ("Level1_cementery.unity", "CEMETERY",   "level1_background.mp3", 1),
    ("Level2_maze.unity",      "MAZE",       "level2_background.mp3", 2),
    ("Level3_city.unity",      "CITY",       "level3_background.mp3", 3),
    ("level4.unity",           "FOREST",     "level4_background.mp3", 4),
    ("level6.unity",           "HOSPITAL",   "level5_background.mp3", 5),
    ("level1_prison.unity",    "PRISON",     "level6_background.mp3", 6),
    ("Level_Area51.unity",     "AREA 51",    "level7_background.mp3", 7),
    ("Level2.unity",           "FARM",       "level1_background.mp3", 1),
]

EXTRA_28_LEVEL_DEFS = [
    ("Arena.unity",            "ARENA",      "level2_background.mp3", 2),
    ("Gluk.unity",             "GLUK",       "level4_background.mp3", 4),
    ("level_jail_2.unity",     "PRISON 2",   "level6_background.mp3", 6),
]

def _resolve_assets_dir(p: Path) -> Path:
    """Accept either a PG3D project root containing Assets/ or the Assets/ directory itself."""
    if (p / "Assets").is_dir():
        return (p / "Assets").resolve()
    return p.resolve()

def _has_pg28(path: Path) -> bool:
    if not path or not path.is_dir():
        return False
    return any((path / "Scenes" / sf).is_file() or list(path.rglob(sf)) for sf, _, _, _ in EXTRA_28_LEVEL_DEFS[:1])

def _has_extra_weapons(path: Path) -> bool:
    if not path or not path.is_dir():
        return False
    return all((path / obj_f).is_file() and (path / tex_f).is_file() for _, _, obj_f, tex_f, *_ in EXTRA_WEAPONS)

# 8 Extra Classic Weapons from harunuysali07/pixel-gun-3d-assets (in upstream/extra_weapons/)
EXTRA_WEAPONS = [
    # (disp, tag, obj, tex, icon, is_serial, is_melee, init_ammo, clip, max_ammo, dmg, range, spd, shoot_len, rel_len, sfx_shoot_hint)
    ("AK-47",        "AK47Weapon",     "ak47.obj",    "ak47.png",    "ak47_icon.png",    1, 0,  60,  30, 120,  42, 100.0, 0.95, 0.11, 1.25, "m249_shot.wav"),
    ("MP5",          "MP5Weapon",      "mp5.obj",     "mp5.png",     "glock_icon.png",   1, 0,  64,  32, 128,  30,  90.0, 1.05, 0.09, 1.15, "uzi_shot.wav"),
    ("DESERT EAGLE", "EagleWeapon",    "eagle.obj",   "eagle.png",   "glock_icon.png",   0, 0,  21,   7,  49,  85, 100.0, 1.00, 0.28, 1.20, "colt_shot.wav"),
    ("COMBAT KNIFE", "KnifeWeapon",    "knife.obj",   "knife.png",   "knife_icon.png",   1, 1,   0,   0,   0, 110,   3.2, 1.22, 0.22, 0.60, "pickaxe.wav"),
    ("MINIGUN",      "MinigunWeapon",  "minigun.obj", "minigun.png", "minigun_icon.png", 1, 0, 100, 100, 200,  38,  95.0, 0.68, 0.08, 1.65, "m249_shot.wav"),
    ("RAILGUN",      "RailgunWeapon",  "railgun.obj", "railgun.png", "spas_icon.png",    0, 0,  10,   5,  25, 220, 140.0, 0.90, 0.72, 1.45, "shotgun_shot.wav"),
    ("GLOCK 18",     "GlockWeapon",    "glock.obj",   "glock.png",   "glock_icon.png",   1, 0,  40,  20, 100,  34,  85.0, 1.05, 0.10, 1.10, "pistol_shot.wav"),
    ("M16 RIFLE",    "M16Weapon",      "m16.obj",     "m16.png",     "m16_icon.png",     1, 0,  60,  30, 120,  46, 110.0, 0.96, 0.11, 1.20, "m249_shot.wav"),
]

# ---------- Helpers ----------

def index_guids_dir(assets_dir: Path):
    gm = {}
    for mp in assets_dir.rglob("*.meta"):
        try:
            head = mp.read_text(errors="ignore")[:200]
            m = re.search(r"guid:\s*([0-9a-f]{32})", head)
            if m:
                gm[m.group(1)] = mp.with_suffix("")
        except Exception:
            pass
    return gm

def parse_mesh_with_uv1(mesh_path: Path, file_id: int = 0):
    """Wraps base.parse_mesh and also extracts UV2 (channel 4) for baked lightmaps."""
    m = base.parse_mesh(mesh_path, file_id)
    if not m:
        return None
    if "uv1" in m:
        return m
    if mesh_path is None or not mesh_path.is_file():
        m["uv1"] = [(v[6], v[7]) for v in m["verts"]]
        return m
    t = mesh_path.read_text(errors="replace")
    if not t.startswith("%YAML"):
        m["uv1"] = [(v[6], v[7]) for v in m["verts"]]
        return m
    m_vc = re.search(r"m_VertexData:\s*\n\s*m_CurrentChannels:\s*(\d+)\s*\n\s*m_VertexCount:\s*(\d+)", t)
    if not m_vc or int(m_vc.group(2)) == 0:
        m["uv1"] = [(v[6], v[7]) for v in m["verts"]]
        return m
    vc = int(m_vc.group(2))
    vd_start = m_vc.start()
    ch_sec = re.search(r"m_Channels:\s*\n((?:\s*-\s*stream:.*?\n\s*dimension:\s*\d+\s*\n)+)", t[vd_start:], re.S)
    channels = []
    if ch_sec:
        for cm in re.finditer(r"stream:\s*(\d+)\s*\n\s*offset:\s*(\d+)\s*\n\s*format:\s*(\d+)\s*\n\s*dimension:\s*(\d+)", ch_sec.group(1)):
            channels.append((int(cm.group(1)), int(cm.group(2)), int(cm.group(3)), int(cm.group(4))))
    st_sec = re.search(r"m_Streams:\s*\n((?:\s*-\s*channelMask:.*?\n\s*frequency:\s*\d+\s*\n)+)", t[vd_start:], re.S)
    streams = []
    if st_sec:
        for sm in re.finditer(r"channelMask:\s*(\d+)\s*\n\s*offset:\s*(\d+)\s*\n\s*stride:\s*(\d+)", st_sec.group(1)):
            streams.append((int(sm.group(1)), int(sm.group(2)), int(sm.group(3))))
    m_data = re.search(r"_typelessdata:\s*([0-9a-fA-F]*)", t[vd_start:])
    if not m_data or not m_data.group(1) or len(channels) <= 4:
        m["uv1"] = [(v[6], v[7]) for v in m["verts"]]
        return m
    vbytes = bytes.fromhex(m_data.group(1))
    if not streams:
        s0 = len(vbytes) // vc if vc > 0 else 0
        streams = [(0, 0, s0)]
    sidx, off, fmt, dim = channels[4]
    if dim < 2 or sidx >= len(streams) or streams[sidx][2] == 0:
        m["uv1"] = [(v[6], v[7]) for v in m["verts"]]
        return m
    _, s_off, s_stride = streams[sidx]
    uv1 = []
    for vi in range(vc):
        pos = s_off + vi * s_stride + off
        if fmt == 0 and pos + 8 <= len(vbytes):
            uv1.append(struct.unpack_from("<2f", vbytes, pos))
        elif fmt == 1 and pos + 4 <= len(vbytes):
            uv1.append(struct.unpack_from("<2e", vbytes, pos))
        else:
            uv1.append((m["verts"][vi][6], m["verts"][vi][7]))
    m["uv1"] = uv1
    return m

def parse_lighting_data(scene_dir: Path):
    """Extracts {renderer_fileID: (lm_idx, sx, sy, ox, oy)} from Unity 2017 LightingData.asset."""
    ld_path = scene_dir / "LightingData.asset"
    if not ld_path.is_file():
        return {}
    d = ld_path.read_bytes()
    out = {}
    for o in range(12000, min(len(d) - 100, 32000), 4):
        n, = struct.unpack_from("<i", d, o)
        if 4 <= n <= 1200 and o + 4 + n * 80 + 4 <= len(d):
            ok = 0
            for k in range(min(6, n)):
                vals = struct.unpack_from("<iq 4f 4f HH 4f 4f", d, o + 4 + k * 80)
                if vals[10] in (0, 1, 2, 3, 4, 5, 65535) and -2.0 <= vals[12] <= 4.0 and -2.0 <= vals[13] <= 4.0:
                    ok += 1
            if ok >= min(5, n):
                p2 = o + 4 + n * 80
                ids_n, = struct.unpack_from("<i", d, p2)
                if ids_n == n and p2 + 4 + ids_n * 16 <= len(d):
                    for k in range(n):
                        vals = struct.unpack_from("<iq 4f 4f HH 4f 4f", d, o + 4 + k * 80)
                        fid, _ = struct.unpack_from("<qq", d, p2 + 4 + k * 16)
                        if vals[10] < 16:
                            out[fid] = (vals[10], vals[12], vals[13], vals[14], vals[15])
                    return out
    return {}

def load_exr_lightmap_argb(exr_path: Path, size=256):
    """Decodes Unity EXR lightmap via ffmpeg -> tone-mapped sRGB ARGB BE bytes."""
    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tf:
        tmp = Path(tf.name)
    try:
        subprocess.run(
            ["ffmpeg", "-y", "-loglevel", "error", "-i", str(exr_path), "-vf", f"scale={size}:{size}", str(tmp)],
            check=True,
        )
        im = Image.open(tmp).convert("RGBA")
        # Gentle lift so Unity HDR baked shadows stay crisp & readable without pitch black corners
        px_in = im.getdata()
        buf = bytearray(size * size * 4)
        for i, (r, g, b, _) in enumerate(px_in):
            # Lift HDR baked shadows cleanly so Unity 2x lightmap brightness matches classic mobile PG3D!
            r2 = min(255, int(pow(r / 255.0, 0.52) * 190 + 68))
            g2 = min(255, int(pow(g / 255.0, 0.52) * 190 + 68))
            b2 = min(255, int(pow(b / 255.0, 0.52) * 190 + 68))
            struct.pack_into(">I", buf, i * 4, (255 << 24) | (r2 << 16) | (g2 << 8) | b2)
        return size, size, bytes(buf)
    finally:
        if tmp.exists():
            tmp.unlink()

def parse_hierarchy_with_fids(path: Path, gmap):
    """Augments base.parse_hierarchy with MeshRenderer fileID mapping for lightmaps."""
    sc = base.parse_hierarchy(path, gmap)
    t = path.read_text(errors="replace")
    mr_fids = {}
    for m in re.finditer(r"--- !u!23 &(\d+)\s*\n(.*?)(?=\n--- !u!|\Z)", t, re.S):
        fid = int(m.group(1))
        go_m = re.search(r"m_GameObject:\s*\{fileID:\s*(\d+)\}", m.group(2))
        if go_m:
            mr_fids[int(go_m.group(1))] = fid
    sc["mr_fids"] = mr_fids
    return sc

def parse_anim_clip(anim_path: Path):
    """Parses uncompressed Unity YAML AnimationClip into {path: {pos: [(t,x,y,z)], rot: [(t,x,y,z,w)]}} + duration."""
    if not anim_path or not anim_path.is_file():
        return 0.0, {}
    t = anim_path.read_text(errors="replace")
    dur = 0.0
    tracks = {}

    def ensure(p):
        if p not in tracks:
            tracks[p] = {"pos": [], "rot": []}
        return tracks[p]

    # Rotation curves
    rm = re.search(r"m_RotationCurves:\s*\n(.*?)(?=\n  m_CompressedRotationCurves:|\n  m_EulerCurves:|\n  m_PositionCurves:)", t, re.S)
    if rm and rm.group(1).strip() != "[]":
        for blk in re.split(r"\n  - curve:\n", "\n" + rm.group(1))[1:]:
            pm = re.search(r"path:\s*(.*)", blk)
            path_s = pm.group(1).strip() if pm else ""
            tr = ensure(path_s)
            for km in re.finditer(r"time:\s*([-+0-9.eE]+)\s*\n\s*value:\s*\{x:\s*([-+0-9.eE]+),\s*y:\s*([-+0-9.eE]+),\s*z:\s*([-+0-9.eE]+),\s*w:\s*([-+0-9.eE]+)\}", blk):
                tt, x, y, z, w = map(float, km.groups())
                if tt > dur: dur = tt
                tr["rot"].append((tt, x, y, z, w))

    # Position curves
    pm_sec = re.search(r"m_PositionCurves:\s*\n(.*?)(?=\n  m_ScaleCurves:|\n  m_FloatCurves:|\n  m_PPtrCurves:)", t, re.S)
    if pm_sec and pm_sec.group(1).strip() != "[]":
        for blk in re.split(r"\n  - curve:\n", "\n" + pm_sec.group(1))[1:]:
            pm = re.search(r"path:\s*(.*)", blk)
            path_s = pm.group(1).strip() if pm else ""
            tr = ensure(path_s)
            for km in re.finditer(r"time:\s*([-+0-9.eE]+)\s*\n\s*value:\s*\{x:\s*([-+0-9.eE]+),\s*y:\s*([-+0-9.eE]+),\s*z:\s*([-+0-9.eE]+)\}", blk):
                tt, x, y, z = map(float, km.groups())
                if tt > dur: dur = tt
                tr["pos"].append((tt, x, y, z))

    return max(dur, 0.05), tracks

def load_obj_weapon(obj_path: Path, tex_path: Path):
    """Loads OBJ weapon, auto-centers at (0,0,0), auto-rotates longest axis along +Z (barrel forward)."""
    txt = obj_path.read_text(errors="ignore")
    pos_l, uv_l, nrm_l = [], [], []
    faces = []
    for line in txt.splitlines():
        if line.startswith("v "):
            pos_l.append(tuple(map(float, line.split()[1:4])))
        elif line.startswith("vt "):
            p = line.split()
            uv_l.append((float(p[1]), float(p[2])))
        elif line.startswith("vn "):
            nrm_l.append(tuple(map(float, line.split()[1:4])))
        elif line.startswith("f "):
            toks = line.split()[1:]
            idx = []
            for tk in toks:
                sp = tk.split("/")
                vi = int(sp[0]); vi = (len(pos_l) + vi) if vi < 0 else (vi - 1)
                if len(sp) > 1 and sp[1]:
                    ti = int(sp[1]); ti = (len(uv_l) + ti) if ti < 0 else (ti - 1)
                else:
                    ti = 0
                if len(sp) > 2 and sp[2]:
                    ni = int(sp[2]); ni = (len(nrm_l) + ni) if ni < 0 else (ni - 1)
                else:
                    ni = -1
                idx.append((vi, ti, ni))
            for k in range(1, len(idx) - 1):
                faces.append((idx[0], idx[k], idx[k + 1]))

    xs = [p[0] for p in pos_l]; ys = [p[1] for p in pos_l]; zs = [p[2] for p in pos_l]
    cx, cy, cz = (min(xs)+max(xs))*0.5, (min(ys)+max(ys))*0.5, (min(zs)+max(zs))*0.5
    sx, sy, sz = max(xs)-min(xs), max(ys)-min(ys), max(zs)-min(zs)

    # Rotate so the longest weapon axis aligns with +Z (barrel forward), keeping thin axis as X (width)!
    def orient(p):
        x, y, z = p[0] - cx, p[1] - cy, p[2] - cz
        if sy >= sx and sy >= sz:
            # OBJ Y = barrel -> rotate +90° around X so barrel = +Z
            return (x, z, -y)
        elif sx >= sy and sx >= sz:
            # OBJ X = barrel; make the wider of (sy, sz) be vertical Y (gun profile height)!
            if sz > sy:
                return (y, z, x)
            return (z, y, x)
        return (x, y, z)

    verts, inds = [], []
    remap = {}
    for tri in faces:
        for vi, ti, ni in tri:
            key = (vi, ti, ni)
            if key not in remap:
                ox, oy, oz = orient(pos_l[vi])
                u, v = uv_l[ti] if 0 <= ti < len(uv_l) else (0.0, 0.0)
                nx, ny, nz = nrm_l[ni] if 0 <= ni < len(nrm_l) else (0.0, 1.0, 0.0)
                shade = 0.72 + 0.28 * max(0.0, ny * 0.75 + nz * 0.45 + nx * 0.3)
                remap[key] = len(verts)
                verts.append((ox, oy, oz, shade, shade, shade, 1.0, u, 1.0 - v))
            inds.append(remap[key])

    # Force alpha=255 on weapon diffuse textures (some PG3D maps like Desert Eagle store specular in alpha!)
    tw, th, tpx = base.load_texture_argb(tex_path, max_w=128, max_h=128)
    opaque = bytearray(tpx)
    for k in range(0, len(opaque), 4):
        opaque[k] = 255
    textures = [(tw, th, bytes(opaque))]
    batches = {0: (verts, inds)}
    return textures, batches

def pack_anim_clip(dur: float, tracks: dict, part_names: list):
    """Packs compact binary anim clip targeting indices in part_names."""
    matched = []
    for pi, pname in enumerate(part_names):
        tr = tracks.get(pname)
        if not tr:
            # Also match suffix if path prefix differs
            for k, v in tracks.items():
                if k == pname or k.endswith("/" + pname):
                    tr = v
                    break
        if tr and (tr["pos"] or tr["rot"]):
            matched.append((pi, tr["pos"][:24], tr["rot"][:24]))
    out = struct.pack(">fI", dur, len(matched))
    for pi, pos_k, rot_k in matched:
        out += struct.pack(">III", pi, len(pos_k), len(rot_k))
        for tt, x, y, z in pos_k:
            out += struct.pack(">4f", tt, x, y, z)
        for tt, x, y, z, w in rot_k:
            out += struct.pack(">5f", tt, x, y, z, w)
    return out

def extract_articulated_rig(prefab_path: Path, gmap, override_tex: Path = None):
    """Extracts XZ-centered articulated part tree (local space meshes + parent indices + rest TRS) for real .anim playback!"""
    sc = base.parse_hierarchy(prefab_path, gmap)
    tex_map = {}
    textures = []

    def get_tex(tpath):
        tp = override_tex if override_tex else tpath
        key = str(tp) if tp else "__white__"
        if key not in tex_map:
            tex_map[key] = len(textures)
            if tp and tp.is_file():
                textures.append(base.load_texture_argb(tp, max_w=64, max_h=64))
            else:
                textures.append((4, 4, struct.pack(">16I", *([0xFFFFFFFF]*16))))
        return tex_map[key]

    # Collect mesh-bearing GameObjects & their transform ancestry
    parts_raw = []
    tid_to_pidx = {}
    # Sort so parents appear before children
    def depth(tid):
        d = 0
        seen = set()
        while tid in sc["transforms"] and tid not in seen:
            seen.add(tid)
            par = sc["transforms"][tid]["parent"]
            if par == 0 or par not in sc["transforms"]: break
            tid = par; d += 1
        return d

    # Include every transform whose subtree contains a MeshFilter (so Body001 root stays as parent!)
    keep_tids = set()
    for go_id in sc["mfs"]:
        if go_id in sc["mrs"] and sc["mrs"][go_id]["enabled"]:
            tid = sc["go_to_tid"].get(go_id)
            while tid and tid in sc["transforms"]:
                keep_tids.add(tid)
                tid = sc["transforms"][tid]["parent"]

    ordered_tids = sorted(keep_tids, key=depth)
    # Compute full path strings matching Unity .anim `path:` (relative to prefab root or Enemy child!)
    def build_path(tid):
        names = []
        cur = tid
        while cur and cur in sc["transforms"]:
            go = sc["gos"].get(sc["transforms"][cur]["go"])
            if go: names.append(go["name"])
            cur = sc["transforms"][cur]["parent"]
        names.reverse()
        return "/".join(names)

    # First pass: compute world-space XZ center & min_y of the whole prefab to FIX the 13.5m–81.5m lever arm bug!
    min_x, max_x = 1e9, -1e9
    min_y, max_y = 1e9, -1e9
    min_z, max_z = 1e9, -1e9
    for go_id, mf in sc["mfs"].items():
        if go_id not in sc["mrs"] or not sc["mrs"][go_id]["enabled"]: continue
        mesh = base.parse_mesh(mf[0], mf[1])
        if not mesh: continue
        wm = sc["world_mat"](sc["go_to_tid"][go_id])
        for v in mesh["verts"]:
            wx, wy, wz = base.xform_pt(wm, (v[0], v[1], v[2]))
            if wx < min_x: min_x = wx
            if wx > max_x: max_x = wx
            if wy < min_y: min_y = wy
            if wy > max_y: max_y = wy
            if wz < min_z: min_z = wz
            if wz > max_z: max_z = wz
    cx = (min_x + max_x) * 0.5 if min_x < 1e8 else 0.0
    cz = (min_z + max_z) * 0.5 if min_z < 1e8 else 0.0
    by = min_y if min_y < 1e8 else 0.0
    height = max(0.8, max_y - min_y) if min_y < 1e8 else 1.8

    # Build parts with root offset subtracted so the whole model stands centered on (0, 0, 0)!
    parts = []
    part_names = []
    for tid in ordered_tids:
        tr = sc["transforms"][tid]
        go_id = tr["go"]
        go_name = sc["gos"].get(go_id, {}).get("name", "")
        par = tr["parent"]
        pidx = tid_to_pidx.get(par, -1)
        pos = tr["pos"]
        rot = tr["rot"]
        scl = tr["scale"]
        if pidx == -1:
            # Zero out root world offset completely (mesh verts are re-centered below via root shift)!
            pos = (0.0, 0.0, 0.0)
        # Note: if top-level child of the zeroed root holds the big baked offset (like Zomb1/Enemy1/Body001),
        # subtract it once in world space via inverse parent, OR simpler: flatten into 1 level of Body+Limbs directly!
        batches = {}
        if go_id in sc["mfs"] and go_id in sc["mrs"] and sc["mrs"][go_id]["enabled"]:
            mesh = base.parse_mesh(sc["mfs"][go_id][0], sc["mfs"][go_id][1])
            mats = sc["mrs"][go_id]["mats"]
            if mesh:
                for si, inds in enumerate(mesh["submeshes"]):
                    mat_p = mats[si] if si < len(mats) else (mats[0] if mats else None)
                    mat = base.parse_material(mat_p, gmap) if mat_p else {"tex": None, "color": (1,1,1,1), "uv_scale": (1,1), "uv_offset": (0,0)}
                    t_idx = get_tex(mat["tex"])
                    if t_idx not in batches: batches[t_idx] = ([], [])
                    bv, bi = batches[t_idx]
                    us, vs = mat["uv_scale"]; uo, vo = mat["uv_offset"]
                    remap = {}
                    for ii in inds:
                        if ii >= len(mesh["verts"]): continue
                        if ii not in remap:
                            vx, vy, vz, nx, ny, nz, u, v = mesh["verts"][ii]
                            shade = 0.72 + 0.28 * max(0.0, nx * 0.35 + ny * 0.78 + nz * 0.45)
                            remap[ii] = len(bv)
                            bv.append((vx, vy, vz, shade, shade, shade, 1.0, u * us + uo, 1.0 - (v * vs + vo)))
                        bi.append(remap[ii])
        # Compute stripped path (drop prefab root + EnemyX wrapper so it matches .anim `Body001/Head001`!)
        full_p = build_path(tid)
        # Keep short name for matching
        tid_to_pidx[tid] = len(parts)
        parts.append({"name": go_name, "full_path": full_p, "parent": pidx, "pos": pos, "rot": rot, "scale": scl, "batches": batches})
        part_names.append(go_name)

    # Compute exact shift needed to place root mesh center at (0, 0, 0) feet-grounded:
    # For Enemy1..8, the baked offset lives on the EnemyX transform (depth 1). Reset root's children shift!
    # We store root_offset = (-cx, -by, -cz) directly so the runtime evaluates exact world TRS then shifts by root_offset!
    # Wait: even simpler! Verify by computing rest-pose world pos of part 0 and applying root_offset = (-cx, -by, -cz) in render!
    return textures, parts, part_names, height, (-cx, -by, -cz)

def pack_rig_and_clips(textures, parts, part_names, root_off, clips_spec):
    out = base.pack_tex_list(textures)
    out += struct.pack(">3fI", root_off[0], root_off[1], root_off[2], len(parts))
    for pt in parts:
        nb = pt["name"].encode("ascii")[:31].ljust(32, b"\0")
        out += struct.pack(">32si3f4f3f", nb, pt["parent"],
                           pt["pos"][0], pt["pos"][1], pt["pos"][2],
                           pt["rot"][0], pt["rot"][1], pt["rot"][2], pt["rot"][3],
                           pt["scale"][0], pt["scale"][1], pt["scale"][2])
        out += base.pack_batches(pt["batches"])
    out += struct.pack(">I", len(clips_spec))
    for cname, dur, tracks in clips_spec:
        out += pack_anim_clip(dur, tracks, part_names)
    return out

# ---------- Upgraded UI Pack (25 original + 6 extra weapon icons) ----------

def build_ui_v2(use_extra_weapons=True):
    items = list(base.UI_TEXTURES)
    extra_icons = [
        ("wpn_7",  EXTRA_WPN / "ak47_icon.png"),
        ("wpn_8",  EXTRA_WPN / "glock_icon.png"),
        ("wpn_9",  EXTRA_WPN / "glock_icon.png"),
        ("wpn_10", EXTRA_WPN / "knife_icon.png"),
        ("wpn_11", EXTRA_WPN / "minigun_icon.png"),
        ("wpn_12", EXTRA_WPN / "spas_icon.png"),
        ("wpn_13", EXTRA_WPN / "glock_icon.png"),
        ("wpn_14", EXTRA_WPN / "m16_icon.png"),
    ] if use_extra_weapons else []
    out = struct.pack(">4sI", b"PGUI", len(items) + len(extra_icons))
    for key, rel, mw, mh in items:
        w, h, px = base.load_texture_argb(ASSETS / rel, max_w=mw, max_h=mh)
        out += struct.pack(">32sIII", key.encode("ascii")[:31].ljust(32, b"\0"), w, h, len(px)) + px
    for key, path in extra_icons:
        w, h, px = base.load_texture_argb(path, max_w=128, max_h=64)
        out += struct.pack(">32sIII", key.encode("ascii")[:31].ljust(32, b"\0"), w, h, len(px)) + px
    (OUT / "ui.bin").write_bytes(out)
    print(f"ui.bin: {len(items)+len(extra_icons)} UI textures, {len(out)/1024/1024:.2f} MB")

# ---------- Upgraded Weapons Pack (PGW2: 6 base or 14 total weapons!) ----------

def build_weapons_v2(gmap, audio_map, use_extra_weapons=True):
    extras = EXTRA_WEAPONS if use_extra_weapons else []
    total_w = len(base.WEAPON_FILES) + len(extras)
    out = struct.pack(">4sI", b"PGW2", total_w)

    nice_names = {
        "FirstPistol": "PIXEL GUN", "FirstShotgun": "SHOTGUN", "UziWeapon": "UZI",
        "Colt45Weapon": "COLT .45", "M249MachinegunWeapon": "M249", "MinersWeapon": "PICKAXE",
    }

    for wi, wf in enumerate(base.WEAPON_FILES):
        wp = ASSETS / "Resources" / "Weapons" / wf
        t = wp.read_text(errors="replace")
        tag = re.search(r"m_TagString:\s*(\S+)", t).group(1)
        gf = lambda pat, d=0.0: float(re.search(pat, t).group(1)) if re.search(pat, t) else d
        gi = lambda pat, d=0: int(re.search(pat, t).group(1)) if re.search(pat, t) else d
        def gwav(field):
            m = re.search(rf"{field}:\s*\{{fileID:\s*\d+,\s*guid:\s*([0-9a-f]{{32}})", t)
            return audio_map.get(gmap[m.group(1)].name, -1) if (m and m.group(1) in gmap) else -1

        is_serial = gi(r"isSerialShooting:\s*(\d+)")
        is_melee  = gi(r"isMelee:\s*(\d+)")
        init_ammo = gi(r"InitialAmmo:\s*(\d+)")
        clip_sz   = gi(r"ammoInClip:\s*(\d+)")
        max_ammo  = gi(r"maxAmmo:\s*(\d+)")
        damage    = gi(r"damage:\s*(\d+)", 50)
        prob      = gi(r"Probability:\s*(\d+)", 1)
        w_range   = gf(r"range:\s*([-+0-9.eE]+)", 100.0)
        spd_mod   = gf(r"speedModifier:\s*([-+0-9.eE]+)", 1.0)
        dr_m = re.search(r"DamageRange:\s*\{([^}]+)\}", t)
        dr_x = float(re.search(r"x:\s*([-+0-9.eE]+)", dr_m.group(1)).group(1)) if dr_m else -15.0
        dr_y = float(re.search(r"y:\s*([-+0-9.eE]+)", dr_m.group(1)).group(1)) if dr_m else 15.0
        gp_m = re.search(r"gunPosition:\s*\{([^}]+)\}", t)
        gun_pos = base.parse_vec3(gp_m.group(1) if gp_m else None, (0.0, -1.7, 0.13))

        sfx_shoot, sfx_reload, sfx_empty = gwav("shoot"), gwav("reload"), gwav("empty")
        shoot_len, reload_len = (0.12 if is_serial else 0.25), 1.2
        shoot_anim_p = reload_anim_p = None
        for g in set(re.findall(r"guid:\s*([0-9a-f]{32})", t)):
            ap = gmap.get(g)
            if ap and ap.suffix == ".anim":
                if ap.stem.lower() == "shoot":
                    shoot_len = base.parse_anim_length(ap, shoot_len); shoot_anim_p = ap
                elif ap.stem.lower() == "reload":
                    reload_len = base.parse_anim_length(ap, reload_len); reload_anim_p = ap

        # Extract real .anim root curve (shoot kick / reload dip) so viewmodels play real PG3D-2.7 animation clips!
        _, st = parse_anim_clip(shoot_anim_p)
        _, rt = parse_anim_clip(reload_anim_p)
        def pick_pos(tracks):
            for pref in ("player", "FPS_PLAYER_Arm_right", "Arm_right"):
                for k, v in tracks.items():
                    if v["pos"] and pref in k:
                        return v["pos"][:16]
            for v in tracks.values():
                if v["pos"]:
                    return v["pos"][:16]
            return []
        sh_keys = pick_pos(st)
        rl_keys = pick_pos(rt)

        textures, batches = base.flatten_prefab_meshes(wp, gmap, max_tex=128)
        disp = nice_names.get(tag, tag).encode("ascii")[:31].ljust(32, b"\0")
        tag_b = tag.encode("ascii")[:31].ljust(32, b"\0")
        out += struct.pack(
            ">32s32s10i7f2f",
            disp, tag_b,
            is_serial, is_melee, init_ammo, clip_sz, max_ammo, damage, prob,
            sfx_shoot, sfx_reload, sfx_empty,
            w_range, spd_mod, dr_x, dr_y, gun_pos[0], gun_pos[1], gun_pos[2],
            shoot_len, reload_len,
        )
        out += struct.pack(">II", len(sh_keys), len(rl_keys))
        for tt, x, y, z in sh_keys: out += struct.pack(">4f", tt, x, y, z)
        for tt, x, y, z in rl_keys: out += struct.pack(">4f", tt, x, y, z)
        out += base.pack_tex_list(textures) + base.pack_batches(batches)
        print(f"  weapon[{wi:2d}] {nice_names.get(tag,tag):14s} dmg={damage:3d} clip={clip_sz:3d}/{max_ammo:3d} shoot={shoot_len:.2f}s rel={reload_len:.2f}s animKeys=({len(sh_keys)},{len(rl_keys)})")

    for ei, (disp, tag, obj_f, tex_f, _, is_ser, is_mel, ia, cs, ma, dmg, wr, spd, sl, rl, sfx_name) in enumerate(extras):
        wi = len(base.WEAPON_FILES) + ei
        textures, batches = load_obj_weapon(EXTRA_WPN / obj_f, EXTRA_WPN / tex_f)
        sfx_sh = audio_map.get(sfx_name, audio_map.get("pistol_shot.wav", 0))
        sfx_rl = audio_map.get("reload.wav", -1)
        sfx_em = audio_map.get("empty.wav", -1)
        out += struct.pack(
            ">32s32s10i7f2f",
            disp.encode("ascii")[:31].ljust(32, b"\0"),
            tag.encode("ascii")[:31].ljust(32, b"\0"),
            is_ser, is_mel, ia, cs, ma, dmg, 2,
            sfx_sh, sfx_rl, sfx_em,
            wr, spd, -5.0, 5.0, 0.0, -1.7, 0.13,
            sl, rl,
        )
        out += struct.pack(">II", 0, 0)
        out += base.pack_tex_list(textures) + base.pack_batches(batches)
        print(f"  weapon[{wi:2d}] {disp:14s} dmg={dmg:3d} clip={cs:3d}/{ma:3d} (EXTRA OBJ: {obj_f})")

    (OUT / "weapons.bin").write_bytes(out)
    print(f"weapons.bin (PGW2): {total_w} weapons, {len(out)/1024/1024:.2f} MB")

# ---------- Upgraded Enemies + Player Rig Pack (PGE2: XZ-centered + articulated parts + real .anim clips!) ----------

def build_enemies_v2(gmap, audio_map):
    skins = []
    for lv in range(1, 8):
        sdir = ASSETS / "Resources" / "skins" / f"level{lv}"
        if not sdir.is_dir(): continue
        for sp in sorted(sdir.glob("*.png")):
            w, h, px = base.load_texture_argb(sp, max_w=64, max_h=64)
            skins.append((sp.stem, lv, w, h, px))

    out = struct.pack(">4sII", b"PGE2", len(base.ENEMY_FILES), len(skins))
    player_rig_blob = b""

    for ei, ef in enumerate(base.ENEMY_FILES):
        ep = ASSETS / "GameObject" / ef
        t = ep.read_text(errors="replace")
        gf = lambda pat, d=0.0: float(re.search(pat, t).group(1)) if re.search(pat, t) else d
        gi = lambda pat, d=0: int(re.search(pat, t).group(1)) if re.search(pat, t) else d
        def gwav(field):
            m = re.search(rf"{field}:\s*\{{fileID:\s*\d+,\s*guid:\s*([0-9a-f]{{32}})", t)
            return audio_map.get(gmap[m.group(1)].name, -1) if (m and m.group(1) in gmap) else -1

        hp = gf(r"health:\s*([-+0-9.eE]+)", 100.0)
        spd_walk = gf(r"notAttackingSpeed:\s*([-+0-9.eE]+)", 1.0)
        spd_atk  = gf(r"attackingSpeed:\s*([-+0-9.eE]+)", 1.5)
        atk_dist = gf(r"attackDistance:\s*([-+0-9.eE]+)", 3.0)
        t_hit    = gf(r"timeToHit:\s*([-+0-9.eE]+)", 2.0)
        det_rad  = gf(r"detectRadius:\s*([-+0-9.eE]+)", 17.0)
        dmg      = gi(r"damagePerHit:\s*(\d+)", 1)
        score    = gi(r"scorePerKill:\s*(\d+)", 50)
        sfx_hurt, sfx_voice, sfx_bite, sfx_death = gwav("hurt"), gwav("voice"), gwav("bite"), gwav("death")

        sc = base.parse_hierarchy(ep, gmap)
        model_name = ef.replace(".prefab", "")
        for go in sc["gos"].values():
            if go["name"].startswith("Enemy") and go["name"] != ef.replace(".prefab", ""):
                model_name = go["name"]; break

        # Parse real Unity .anim clips referenced by this enemy prefab!
        walk_p = atk_p = dead_p = None
        for g in set(re.findall(r"guid:\s*([0-9a-f]{32})", t)):
            ap = gmap.get(g)
            if ap and ap.suffix == ".anim":
                nm = ap.stem.lower()
                if "walk" in nm: walk_p = ap
                elif "attack" in nm: atk_p = ap
                elif "dead" in nm: dead_p = ap
        # Fallback to PG3D-2.7 root Zombie_*.anim
        if not walk_p and (ASSETS / "AnimationClip/0/Zombie_Walk.anim").is_file():
            walk_p = ASSETS / "AnimationClip/0/Zombie_Walk.anim"
        if not atk_p and (ASSETS / "AnimationClip/0/Zombie_Attack.anim").is_file():
            atk_p = ASSETS / "AnimationClip/0/Zombie_Attack.anim"
        if not dead_p and (ASSETS / "AnimationClip/0/Zombie_Dead.anim").is_file():
            dead_p = ASSETS / "AnimationClip/0/Zombie_Dead.anim"

        clips = [
            ("walk", *parse_anim_clip(walk_p)),
            ("attack", *parse_anim_clip(atk_p)),
            ("dead", *parse_anim_clip(dead_p)),
        ]

        textures, parts, pnames, height, root_off = extract_articulated_rig(ep, gmap)
        out += struct.pack(">32s32s7f6i",
                           model_name.encode("ascii")[:31].ljust(32, b"\0"),
                           ef.encode("ascii")[:31].ljust(32, b"\0"),
                           hp, spd_walk, spd_atk, atk_dist, t_hit, det_rad, height,
                           dmg, score, sfx_hurt, sfx_voice, sfx_bite, sfx_death)
        out += pack_rig_and_clips(textures, parts, pnames, root_off, clips)
        print(f"  enemy[{ei}] {model_name:8s} parts={len(parts)} h={height:.2f} rootOff=({root_off[0]:.2f},{root_off[1]:.2f},{root_off[2]:.2f}) clips={[(c[0], round(c[1],2)) for c in clips]}")

        # Reuse Zomb1's real 6-part PG3D character rig with real Texture2D/player.png for the Player model!
        if ei == 0:
            ptex, pparts, ppnames, pheight, proff = extract_articulated_rig(ep, gmap, override_tex=ASSETS / "Texture2D" / "player.png")
            player_rig_blob = pack_rig_and_clips(ptex, pparts, ppnames, proff, clips)
            print(f"  player_rig (real player.png skin): parts={len(pparts)} h={pheight:.2f}")

    for sname, lv, w, h, px in skins:
        out += struct.pack(">32sIIII", sname.encode("ascii")[:31].ljust(32, b"\0"), lv, w, h, len(px)) + px

    out += player_rig_blob
    (OUT / "enemies.bin").write_bytes(out)
    print(f"enemies.bin (PGE2): {len(base.ENEMY_FILES)} enemies + real player rig + {len(skins)} skins, {len(out)/1024/1024:.2f} MB")

# ---------- Upgraded Level Pack (PGL2: baked .exr lightmaps + UV2!) ----------

def pack_level_batches(batches):
    chunks = []
    for (tidx, lmidx) in sorted(batches.keys()):
        bverts, binds = batches[(tidx, lmidx)]
        if not binds: continue
        if len(bverts) <= 60000 and len(binds) <= 60000:
            chunks.append((tidx, lmidx, bverts, binds))
        else:
            for start in range(0, len(binds), 45000):
                sub_i = binds[start:start+45000]
                rm, nv, ni = {}, [], []
                for oi in sub_i:
                    if oi not in rm:
                        rm[oi] = len(nv); nv.append(bverts[oi])
                    ni.append(rm[oi])
                chunks.append((tidx, lmidx, nv, ni))
    out = struct.pack(">I", len(chunks))
    for tidx, lmidx, bverts, binds in chunks:
        out += struct.pack(">IiII", tidx, lmidx, len(bverts), len(binds))
        vb = bytearray(len(bverts) * 44)
        for i, v in enumerate(bverts):
            struct.pack_into(">11f", vb, i * 44, *v)
        out += vb
        out += struct.pack(f">{len(binds)}H", *binds)
    return out

def build_level_v2(lvl_idx, assets_dir, scene_file, disp_name, music_name, skin_level, gmap, audio_map):
    sp = assets_dir / "Sourсe" / "Scenes" / scene_file
    sc = parse_hierarchy_with_fids(sp, gmap)
    txt = sp.read_text(errors="replace")
    zc_m = re.search(r"zombiePrefabs:\n((?:  - \{fileID:[^\n]+\n)+)", txt)
    z_indices = []
    if zc_m:
        for gm in re.finditer(r"guid:\s*([0-9a-f]{32})", zc_m.group(1)):
            p = gmap.get(gm.group(1))
            if p and p.name in base.ENEMY_FILES:
                z_indices.append(base.ENEMY_FILES.index(p.name))
    while len(z_indices) < 3: z_indices.append(0)
    z_indices = z_indices[:3]

    # Load baked EXR lightmaps + LightingData renderer mapping!
    scene_dir = sp.with_suffix("")
    lm_map = parse_lighting_data(scene_dir)
    lightmaps = []
    for k in range(6):
        exr = scene_dir / f"Lightmap-{k}_comp_light.exr"
        if exr.is_file():
            try:
                lightmaps.append(load_exr_lightmap_argb(exr, size=256))
            except Exception as e:
                print(f"    WARN exr {exr.name}: {e}")
                break
        else:
            break

    player_spawn = (0.0, 2.0, 0.0); player_yaw = 0.0
    portal_pos = (0.0, 1.0, 0.0); portal_valid = 0
    enemy_zones, bonus_zones, colliders = [], [], []
    for go_id, go in sc["gos"].items():
        tid = sc["go_to_tid"].get(go_id)
        if not tid: continue
        wm = sc["world_mat"](tid)
        pos = (wm[12], wm[13], wm[14])
        if go["tag"] == "Player":
            player_spawn = pos
            fwd = base.xform_dir(wm, (0.0, 0.0, 1.0))
            player_yaw = math.atan2(fwd[0], fwd[2])
        elif go["tag"] == "Portal":
            portal_pos = pos; portal_valid = 1
        elif go["tag"] == "EnemyCreationZone":
            bc = sc["bcols"].get(go_id)
            if bc:
                sc_s = (max(0.1, math.sqrt(wm[0]**2+wm[1]**2+wm[2]**2)),
                        max(0.1, math.sqrt(wm[4]**2+wm[5]**2+wm[6]**2)),
                        max(0.1, math.sqrt(wm[8]**2+wm[9]**2+wm[10]**2)))
                w, d = bc["size"][0]*sc_s[0], bc["size"][2]*sc_s[2]
                c = base.xform_pt(wm, bc["center"])
                enemy_zones.append((c[0]-w*0.5, c[1], c[2]-d*0.5, w, d))
            else:
                enemy_zones.append((pos[0]-2.5, pos[1], pos[2]-2.5, 5.0, 5.0))
        elif go["tag"] == "BonusCreationZone":
            bc = sc["bcols"].get(go_id)
            if bc:
                sc_s = (max(0.1, math.sqrt(wm[0]**2+wm[1]**2+wm[2]**2)),
                        max(0.1, math.sqrt(wm[4]**2+wm[5]**2+wm[6]**2)),
                        max(0.1, math.sqrt(wm[8]**2+wm[9]**2+wm[10]**2)))
                w, d = bc["size"][0]*sc_s[0], bc["size"][2]*sc_s[2]
                c = base.xform_pt(wm, bc["center"])
                bonus_zones.append((c[0]-w*0.5, c[1], c[2]-d*0.5, w, d))
        if go_id in sc["bcols"] and sc["bcols"][go_id]["enabled"] and not sc["bcols"][go_id]["trigger"]:
            if go["tag"] not in ("Player", "EnemyCreationZone", "BonusCreationZone", "Portal"):
                bc = sc["bcols"][go_id]
                hs = (bc["size"][0]*0.5, bc["size"][1]*0.5, bc["size"][2]*0.5)
                pts = [base.xform_pt(wm, (bc["center"][0]+sx, bc["center"][1]+sy, bc["center"][2]+sz))
                       for sx in (-hs[0], hs[0]) for sy in (-hs[1], hs[1]) for sz in (-hs[2], hs[2])]
                colliders.append((min(p[0] for p in pts), min(p[1] for p in pts), min(p[2] for p in pts),
                                  max(p[0] for p in pts), max(p[1] for p in pts), max(p[2] for p in pts)))

    rs = sc["render_settings"]
    amb = rs["ambient"]
    sun_dir = (0.35, 0.80, 0.45)
    for lt in sc["lights"]:
        if lt["type"] == 1 and lt["go"] in sc["go_to_tid"]:
            d = base.xform_dir(sc["world_mat"](sc["go_to_tid"][lt["go"]]), (0.0, 0.0, -1.0))
            sun_dir = (d[0], max(0.2, d[1]), d[2]); break

    tex_map, textures, batches = {}, [], {}
    def get_tex(tpath):
        key = str(tpath) if tpath else "__white__"
        if key not in tex_map:
            tex_map[key] = len(textures)
            textures.append(base.load_texture_argb(tpath, max_w=128, max_h=128) if (tpath and tpath.is_file())
                            else (4, 4, struct.pack(">16I", *([0xFFFFFFFF]*16))))
        return tex_map[key]

    skip_tags = {"Player", "PlayerGun", "MainCamera", "EnemyCreationZone", "BonusCreationZone", "Portal"}
    col_tris = []
    scene_min, scene_max = [1e9, 1e9, 1e9], [-1e9, -1e9, -1e9]
    tri_total = 0
    lm_used_count = 0

    for go_id, mf in sc["mfs"].items():
        go = sc["gos"].get(go_id)
        if not go or go["tag"] in skip_tags or not sc["is_active"](go_id): continue
        mr = sc["mrs"].get(go_id)
        if not mr or not mr["enabled"]: continue
        mesh = parse_mesh_with_uv1(mf[0], mf[1])
        if not mesh: continue
        wm = sc["world_mat"](sc["go_to_tid"][go_id]) if go_id in sc["go_to_tid"] else base.mat_id()
        mats = mr["mats"]
        add_col = (go_id in sc["mcols"] and sc["mcols"][go_id]["enabled"])

        # Lightmap lookup by MeshRenderer fileID
        mr_fid = sc["mr_fids"].get(go_id, -1)
        lm_info = lm_map.get(mr_fid)
        if lm_info and lm_info[0] < len(lightmaps):
            lm_idx, lm_sx, lm_sy, lm_ox, lm_oy = lm_info
            lm_used_count += 1
        else:
            lm_idx, lm_sx, lm_sy, lm_ox, lm_oy = -1, 1.0, 1.0, 0.0, 0.0

        uv1_arr = mesh.get("uv1", [])
        for si, inds in enumerate(mesh["submeshes"]):
            mat_p = mats[si] if si < len(mats) else (mats[0] if mats else None)
            mat = base.parse_material(mat_p, gmap) if mat_p else {"tex": None, "color": (1,1,1,1), "uv_scale": (1,1), "uv_offset": (0,0)}
            t_idx = get_tex(mat["tex"])
            bkey = (t_idx, lm_idx)
            if bkey not in batches: batches[bkey] = ([], [])
            bverts, binds = batches[bkey]
            cr, cg, cb, ca = mat["color"]
            br, bg, bb = min(1.0, cr*1.25), min(1.0, cg*1.25), min(1.0, cb*1.25)
            us, vs = mat["uv_scale"]; uo, vo = mat["uv_offset"]
            remap, wpts = {}, {}
            for ii in inds:
                if ii >= len(mesh["verts"]): continue
                if ii not in remap:
                    vx, vy, vz, nx, ny, nz, u, v = mesh["verts"][ii]
                    wx, wy, wz = base.xform_pt(wm, (vx, vy, vz))
                    wnx, wny, wnz = base.xform_dir(wm, (nx, ny, nz))
                    for a, val in enumerate((wx, wy, wz)):
                        if val < scene_min[a]: scene_min[a] = val
                        if val > scene_max[a]: scene_max[a] = val
                    if lm_idx >= 0:
                        # Lightmapped: keep vertex color neutral so baked EXR drives lighting faithfully!
                        lr, lg, lb = br, bg, bb
                    else:
                        ndotl = max(0.0, wnx*sun_dir[0]+wny*sun_dir[1]+wnz*sun_dir[2])
                        lr = min(1.0, max(0.45, amb[0]+0.55*ndotl+0.22)*br)
                        lg = min(1.0, max(0.45, amb[1]+0.55*ndotl+0.22)*bg)
                        lb = min(1.0, max(0.45, amb[2]+0.55*ndotl+0.22)*bb)
                    fu, fv = u * us + uo, 1.0 - (v * vs + vo)
                    if lm_idx >= 0 and ii < len(uv1_arr):
                        u1, v1 = uv1_arr[ii]
                        fu2, fv2 = u1 * lm_sx + lm_ox, 1.0 - (v1 * lm_sy + lm_oy)
                    else:
                        fu2, fv2 = 0.0, 0.0
                    remap[ii] = len(bverts); wpts[ii] = (wx, wy, wz)
                    bverts.append((wx, wy, wz, lr, lg, lb, ca, fu, fv, fu2, fv2))
                binds.append(remap[ii])
            if add_col and len(col_tris) < 32000:
                for k in range(0, len(inds) - 2, 3):
                    a, b, c = inds[k], inds[k+1], inds[k+2]
                    if a in wpts and b in wpts and c in wpts:
                        col_tris.append((wpts[a], wpts[b], wpts[c]))
            tri_total += len(inds) // 3

    if scene_min[0] > scene_max[0]: scene_min, scene_max = [-20, 0, -20], [20, 10, 20]
    if not enemy_zones: enemy_zones.append((player_spawn[0]-12.0, player_spawn[1], player_spawn[2]-12.0, 24.0, 24.0))
    if not bonus_zones: bonus_zones = list(enemy_zones)

    music_id = audio_map.get(music_name, -1)
    hdr = struct.pack(
        ">4s32siiiii3f4f3f3f4f3i",
        b"PGL2",
        disp_name.encode("ascii")[:31].ljust(32, b"\0"),
        skin_level, music_id, portal_valid,
        rs["fog"], len(enemy_zones),
        player_spawn[0], player_spawn[1], player_spawn[2],
        player_yaw, portal_pos[0], portal_pos[1], portal_pos[2],
        rs["fog_color"][0], rs["fog_color"][1], rs["fog_color"][2],
        rs["ambient"][0], rs["ambient"][1], rs["ambient"][2],
        rs["fog_start"], max(rs["fog_end"], rs["fog_start"]+1.0), scene_min[1], scene_max[1],
        z_indices[0], z_indices[1], z_indices[2],
    )
    hdr += struct.pack(">6f", scene_min[0], scene_min[1], scene_min[2], scene_max[0], scene_max[1], scene_max[2])
    for ez in enemy_zones: hdr += struct.pack(">5f", *ez)
    hdr += struct.pack(">I", len(bonus_zones))
    for bz in bonus_zones: hdr += struct.pack(">5f", *bz)
    hdr += struct.pack(">I", len(colliders))
    for col in colliders: hdr += struct.pack(">6f", *col)
    hdr += struct.pack(">I", len(col_tris))
    for p0, p1, p2 in col_tris:
        hdr += struct.pack(">9f", p0[0],p0[1],p0[2], p1[0],p1[1],p1[2], p2[0],p2[1],p2[2])

    lm_blob = base.pack_tex_list(lightmaps)
    tex_blob = base.pack_tex_list(textures)
    mesh_blob = pack_level_batches(batches)
    (OUT / f"level_{lvl_idx}.bin").write_bytes(hdr + lm_blob + tex_blob + mesh_blob)
    print(f"  level_{lvl_idx:2d}.bin ({disp_name:10s}) tex={len(textures):2d} lm={len(lightmaps)}({lm_used_count:3d} objs) tris={tri_total:6d} zones={len(enemy_zones):2d} size={(len(hdr)+len(lm_blob)+len(tex_blob)+len(mesh_blob))/1024/1024:.2f} MB")

def main(argv=None):
    global ASSETS, ASSETS_28, EXTRA_WPN, OUT
    ap = argparse.ArgumentParser(
        description="Convert user-supplied Pixel Gun 3D 2.7 (+ optional 2.8 / extra weapons) assets into Xbox 360 data packs."
    )
    ap.add_argument("--pg27", type=Path, default=ROOT / "upstream" / "PG3D-2.7" / "Assets",
                    help="Path to PG3D-2.7 root or its Assets/ directory (required).")
    ap.add_argument("--pg28", type=Path, default=ROOT / "upstream" / "PG3D-2.8" / "Assets",
                    help="Optional path to PG3D-2.8 root or its Assets/ directory (adds Arena, Gluk, Prison 2).")
    ap.add_argument("--extra-weapons", type=Path, default=ROOT / "upstream" / "extra_weapons",
                    help="Optional path to extra OBJ weapons pack (adds 8 classic weapons).")
    ap.add_argument("--out", type=Path, default=ROOT / "build" / "data",
                    help="Output directory for generated .bin packs (default: build/data).")
    ap.add_argument("--no-pg28", action="store_true", help="Skip optional PG3D-2.8 maps even if present.")
    ap.add_argument("--no-extra-weapons", action="store_true", help="Skip optional extra weapons even if present.")
    args = ap.parse_args(argv)

    ASSETS = _resolve_assets_dir(args.pg27)
    ASSETS_28 = _resolve_assets_dir(args.pg28)
    EXTRA_WPN = args.extra_weapons.resolve()
    OUT = args.out.resolve()

    # Keep base helper module pointing at the selected directories
    base.ASSETS = ASSETS
    base.OUT = OUT

    if not ASSETS.is_dir() or not (ASSETS / "Resources" / "Weapons").is_dir():
        print(f"ERROR: '{ASSETS}' does not look like a valid PG3D-2.7 Assets/ directory.", file=sys.stderr)
        print("Expected subfolders such as Resources/Weapons/, GameObject/, Texture2D/.", file=sys.stderr)
        sys.exit(2)

    use_pg28 = (not args.no_pg28) and _has_pg28(ASSETS_28)
    use_extra_w = (not args.no_extra_weapons) and _has_extra_weapons(EXTRA_WPN)

    level_defs = [(ASSETS, sf, name, music, slv) for sf, name, music, slv in BASE_LEVEL_DEFS]
    if use_pg28:
        level_defs += [(ASSETS_28, sf, name, music, slv) for sf, name, music, slv in EXTRA_28_LEVEL_DEFS]
    else:
        print("NOTE: Optional PG3D-2.8 assets not found/disabled — building the 8 base PG3D-2.7 maps.")

    if not use_extra_w:
        print("NOTE: Optional extra_weapons pack not found/disabled — building the 6 base PG3D-2.7 weapons.")

    OUT.mkdir(parents=True, exist_ok=True)
    print(f"Output directory: {OUT}")
    print("Indexing PG3D-2.7 GUIDs...")
    gmap27 = base.index_guids()
    print(f"  PG3D-2.7: {len(gmap27)} assets")
    gmap28 = index_guids_dir(ASSETS_28) if use_pg28 else {}
    if use_pg28:
        print(f"  PG3D-2.8: {len(gmap28)} assets")

    audio_map = base.build_audio_pack(gmap27)
    build_ui_v2(use_extra_weapons=use_extra_w)
    build_weapons_v2(gmap27, audio_map, use_extra_weapons=use_extra_w)
    build_enemies_v2(gmap27, audio_map)

    print(f"Converting {len(level_defs)} original scenes with baked EXR lightmaps...")
    for i, (adir, sf, name, music, slv) in enumerate(level_defs):
        gm = gmap27 if adir == ASSETS else gmap28
        build_level_v2(i, adir, sf, name, music, slv, gm, audio_map)

    total_w = len(base.WEAPON_FILES) + (len(EXTRA_WEAPONS) if use_extra_w else 0)
    m = struct.pack(">4sIII", b"PGMF", len(level_defs), total_w, len(base.ENEMY_FILES))
    for i, (_, _, name, music, slv) in enumerate(level_defs):
        m += struct.pack(">32sIII", name.encode("ascii")[:31].ljust(32, b"\0"), i, slv, audio_map.get(music, -1))
    (OUT / "manifest.bin").write_bytes(m)

    total = sum(p.stat().st_size for p in OUT.glob("*.bin"))
    print(f"\nDONE! {len(level_defs)} maps, {total_w} weapons, {len(base.ENEMY_FILES)} animated enemies + player rig ({total/1024/1024:.2f} MB total)")

if __name__ == "__main__":
    main()
