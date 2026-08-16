"""Build AmigaOS .info icons (DiskObject) from scratch.

Only what RandomSounds needs: a two-image tool icon and a drawer icon, both
2 bitplanes (the standard 4-colour Workbench icon), plus tooltypes.

Icon file layout (all big-endian):
    DiskObject       78 bytes  (do_Magic 0xE310 .. do_StackSize)
    DrawerData       56 bytes  (only when do_DrawerData != 0)
    Image + planes             (only when gg_GadgetRender != 0)
    Image + planes             (only when gg_SelectRender != 0)
    DefaultTool      4+n       (only when do_DefaultTool != 0)
    ToolTypes        4 + n*(4+len)
    DrawerData2      6 bytes   (OS2.x drawer flags/viewmodes)
"""

import struct

WB_DISKMAGIC = 0xE310
WB_DISKVERSION = 1

WBDISK, WBDRAWER, WBTOOL, WBPROJECT, WBGARBAGE = 1, 2, 3, 4, 5

GFLG_GADGIMAGE = 0x0004
GFLG_GADGHIMAGE = 0x0002        # highlight by swapping in SelectRender
GTYP_BOOLGADGET = 0x0001
GACT_RELVERIFY = 0x0001
GACT_IMMEDIATE = 0x0002

# Workbench default 4-colour palette, as indices used below.
GREY, BLACK, WHITE, BLUE = 0, 1, 2, 3


def _planes(pixels, w, h, depth=2):
    """pixels: list of rows, each a list of colour indices. -> bitplane bytes."""
    words = (w + 15) // 16
    out = bytearray()
    for p in range(depth):
        for y in range(h):
            row = pixels[y]
            for wi in range(words):
                v = 0
                for bit in range(16):
                    x = wi * 16 + bit
                    c = row[x] if x < w else 0
                    if (c >> p) & 1:
                        v |= 1 << (15 - bit)
                out += struct.pack(">H", v)
    return bytes(out)


def _image(w, h, pixels, depth=2):
    """struct Image (20 bytes) followed by its plane data."""
    hdr = struct.pack(">hhhhh", 0, 0, w, h, depth)      # Left,Top,Width,Height,Depth
    hdr += struct.pack(">IBBI", 1, 0x03, 0x00, 0)        # ImageData ptr, PlanePick, PlaneOnOff, Next
    return hdr + _planes(pixels, w, h, depth)


def _gadget(w, h, two_images):
    flags = GFLG_GADGIMAGE | (GFLG_GADGHIMAGE if two_images else 0)
    return struct.pack(
        ">IhhhhHHHIIIIIhI",
        0,                      # NextGadget
        0, 0,                   # LeftEdge, TopEdge
        w, h,                   # Width, Height
        flags,                  # Flags
        GACT_RELVERIFY | GACT_IMMEDIATE,
        GTYP_BOOLGADGET,
        1,                      # GadgetRender  (non-zero = "an image follows")
        1 if two_images else 0,  # SelectRender
        0, 0, 0,                # GadgetText, MutualExclude, SpecialInfo
        0,                      # GadgetID
        0,                      # UserData
    )


def _bstr(s):
    b = s.encode("latin-1") + b"\0"
    return struct.pack(">I", len(b)) + b


def build_icon(icon_type, w, h, normal, selected=None, tooltypes=None,
               stack=4096, default_tool=None, drawer=False):
    tooltypes = tooltypes or []
    two = selected is not None

    out = bytearray()
    out += struct.pack(">HH", WB_DISKMAGIC, WB_DISKVERSION)
    out += _gadget(w, h, two)
    out += struct.pack(">BB", icon_type, 0)
    out += struct.pack(">I", 1 if default_tool else 0)
    out += struct.pack(">I", 1 if tooltypes else 0)
    out += struct.pack(">II", 0x80000000, 0x80000000)   # CurrentX/Y = NO_ICON_POSITION
    out += struct.pack(">I", 1 if drawer else 0)
    out += struct.pack(">I", 0)                          # ToolWindow
    out += struct.pack(">I", stack)
    assert len(out) == 78, len(out)

    if drawer:
        # struct DrawerData = struct NewWindow (48) + dd_CurrentX/Y (8)
        dd = struct.pack(
            ">hhhhBBIIIIIIIhhHHH",
            40, 40, 300, 120,       # LeftEdge, TopEdge, Width, Height
            0, 1,                   # DetailPen, BlockPen
            0,                      # IDCMPFlags
            0x0004 | 0x0008 | 0x0010 | 0x0200 | 0x1000,   # SIZE/DRAG/DEPTH/ACTIVATE/GIMMEZEROZERO
            0, 0, 0, 0, 0,          # FirstGadget, CheckMark, Title, Screen, BitMap
            90, 40,                 # MinWidth, MinHeight
            640, 200,               # MaxWidth, MaxHeight
            1,                      # Type = WBENCHSCREEN
        )
        assert len(dd) == 48, len(dd)
        out += dd + struct.pack(">ii", 0, 0)

    out += _image(w, h, normal)
    if two:
        out += _image(w, h, selected)

    if default_tool:
        out += _bstr(default_tool)

    if tooltypes:
        out += struct.pack(">I", (len(tooltypes) + 1) * 4)
        for t in tooltypes:
            out += _bstr(t)

    if drawer:
        out += struct.pack(">IH", 0, 0)        # DrawerData2: flags, viewmodes

    return bytes(out)


# ---------------------------------------------------------------- artwork --

W, H = 52, 23


def _blank(fill=GREY):
    return [[fill] * W for _ in range(H)]


def _box(px, col_border, col_fill):
    for y in range(H):
        for x in range(W):
            edge = x in (0, W - 1) or y in (0, H - 1)
            px[y][x] = col_border if edge else col_fill
    # knock the corners off so it reads as a rounded plate
    for (x, y) in ((0, 0), (W - 1, 0), (0, H - 1), (W - 1, H - 1)):
        px[y][x] = GREY


def _speaker(px, col):
    """A small speaker cone on the left half."""
    for y in range(9, 14):                      # the box part
        for x in range(8, 12):
            px[y][x] = col
    for i in range(9):                          # the flared cone
        y0, y1 = 11 - i // 2 - 2, 11 + i // 2 + 2
        x = 12 + i // 2
        for y in range(max(1, y0), min(H - 1, y1 + 1)):
            px[y][x] = col


def _waves(px, col):
    """Three arcs radiating to the right."""
    for r, x0 in ((4, 21), (7, 24), (10, 27)):
        for y in range(-r + 1, r):
            # bulge to the right, so the arcs open away from the cone: ")))"
            d = int(round((r * r - y * y) ** 0.5))
            x, yy = x0 + d, 11 + y
            if 1 <= yy < H - 1 and 1 <= x < W - 1:
                px[yy][x] = col


def tool_images():
    normal = _blank()
    _box(normal, BLACK, WHITE)
    _speaker(normal, BLACK)
    _waves(normal, BLUE)

    selected = _blank()
    _box(selected, BLACK, BLUE)
    _speaker(selected, WHITE)
    _waves(selected, WHITE)
    return normal, selected


def drawer_images():
    def draw(fill, ink):
        px = _blank()
        _box(px, BLACK, fill)
        for y in range(4, 8):                   # drawer handle
            for x in range(18, 34):
                px[y][x] = ink
        for y in range(11, H - 4):              # drawer front
            for x in range(6, W - 6):
                px[y][x] = ink if (y in (11, H - 5) or x in (6, W - 7)) else fill
        return px

    return draw(WHITE, BLACK), draw(BLUE, WHITE)
