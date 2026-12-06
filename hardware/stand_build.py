import math, numpy as np, trimesh
from manifold3d import Manifold, CrossSection
# ---- parameters (mm) — measure board and adjust ----
board_t   = 14.0   # thickest point of board near bottom edge (front glass to tallest back part)
clear     = 1.0
lean      = 15.0   # degrees back from vertical
st_w      = 170.0  # stand width (narrower than ~180 board so board width needn't be exact)
base_d    = 95.0
base_h    = 10.0
corner_r  = 8.0
lip_t, lip_h   = 4.0, 9.0     # front lip; keep below screen's bottom bezel (~10 mm)
rest_t, rest_h = 5.0, 82.0
win_margin, win_bot, win_top = 22.0, 16.0, 68.0
y0 = 14.0
def box(x,y,z): return Manifold.cube([x,y,z])
base = Manifold.extrude(CrossSection.square([st_w-2*corner_r, base_d-2*corner_r]).translate([corner_r,corner_r]).offset(corner_r, join_type=CrossSection.JoinType.Round if hasattr(CrossSection,'JoinType') else None) if False else CrossSection.square([st_w, base_d]), base_h)
# rounded base
cs = CrossSection.square([st_w-2*corner_r, base_d-2*corner_r]).translate([corner_r,corner_r])
try:
    from manifold3d import JoinType
    cs = cs.offset(corner_r, JoinType.Round, 2, 64)
except Exception as e:
    cs = cs.offset(corner_r, 'Round')
base = Manifold.extrude(cs, base_h)
def tilted(part, ypos):
    # part built at y=0..t, z=0..h ; rotate back about x then place
    return part.rotate([-lean,0,0]).translate([0, ypos, base_h-2])
lip  = tilted(box(st_w, lip_t, lip_h+2), y0)
slot = lip_t + board_t + clear
# place rest so that, in rotated frame, it sits slot behind lip front face
rest_local = box(st_w, rest_t, rest_h+2).translate([0, slot, 0])
win = box(st_w-2*win_margin, rest_t+2, win_top-win_bot).translate([win_margin, slot-1, win_bot])
rest_local = rest_local - win
rest = rest_local.rotate([-lean,0,0]).translate([0, y0, base_h-2])
stand = base + lip + rest
# clip anything below z=0
stand = stand ^ box(st_w, base_d+50, 200)
# shallow channel on base top for board bottom edge so it can't slide
# feet recesses
for fx in (18, st_w-18):
    for fy in (15, base_d-15):
        stand = stand - Manifold.cylinder(1.2, 6, 6, 48).translate([fx, fy, -0.2])
m = stand.to_mesh()
mesh = trimesh.Trimesh(m.vert_properties[:, :3], m.tri_verts)
mesh.export('F1 Display Stand.stl')
print(mesh.is_watertight, mesh.bounds)
