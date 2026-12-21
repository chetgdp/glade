// kunai.h
// The kunai's mesh, shared by the draw (knife.c) and the CPU preview (measurement/knife).
// Local frame, metres: +z runs to the tip, x spans the blade's width (edge to edge), y its
// thickness (ridge to ridge). z = 0 is the middle of the wrapped grip.
#ifndef KUNAI_H
#define KUNAI_H

// Material slots, one per face.
enum { KUNAI_BLADE, KUNAI_CORD, KUNAI_STEEL, KUNAI_MATERIALS };

// One triangle: corners a, b, c and the material slot. Corners wind counter-clockwise seen from outside.
typedef struct { float p[3][3]; unsigned char mat; } KunaiTri;

#define KUNAI_L 0.326f        // [chosen] m: tip to back of ring; leaves 0.076 m behind the grip point, past the fist's back (0.074 m)
#define KUNAI_HALF_T 0.0075f       // [chosen] steel plate half thickness / L (about 4.9 mm thick)
// Ring and collar, from kunai.svg (L_svg 1134 px, back of ring x = 31, centre line y = 120).
#define KUNAI_RING_U 0.0785f  // [doc] ring centre
#define KUNAI_RING_OUT 0.0785f // [doc] outer radius (89 px)
#define KUNAI_RING_IN 0.0529f // [doc] hole radius (60 px)
#define KUNAI_COLLAR_0 0.145f // [doc] collar start (x 196)
#define KUNAI_COLLAR_1 0.158f // [doc] collar end, where the wrap starts
#define KUNAI_COLLAR_W 0.032f // [doc] collar half width (36 px)
// Grip.
#define KUNAI_GRIP_0 0.158f   // [doc] wrap start (x 210)
#define KUNAI_GRIP_1 0.387f   // [doc] wrap end, the blade's heel (x 470)
#define KUNAI_GRIP_W 0.0370f  // [doc] wrap half width in the blade plane
#define KUNAI_GRIP_T 0.018f   // [chosen] wrap half thickness across the blade plane: a slim flattened wrap
#define KUNAI_GRIP_CHAMFER 0.35f // [chosen] chamfer of the wrap's section, as a share of its half thickness
// Blade.
#define KUNAI_HEEL_W 0.0370f  // [doc] blade half width at the heel
#define KUNAI_APEX_U 0.727f   // [doc] where the two grind lines meet on the centre line (x 855)
// The solid the view model's fingers close on (player_rig.c): the ring as the pommel box, no guard.
#define KUNAI_POMMEL_W KUNAI_RING_OUT
#define KUNAI_POMMEL_T KUNAI_HALF_T
#define KUNAI_GUARD_1 KUNAI_GRIP_1
#define KUNAI_GUARD_W KUNAI_HEEL_W
#define KUNAI_GUARD_T KUNAI_HALF_T
#define KUNAI_EDGE_HULL { { 0.387f, 0.0370f }, { 0.460f, 0.0653f }, { 0.560f, 0.0603f }, { 0.727f, 0.0428f }, { 0.865f, 0.0229f }, { 1.0f, 0.0f } }

#define KUNAI_MAX_TRIS 512
int kunai_mesh(KunaiTri *out);   // writes the mesh, returns its triangle count
float kunai_tip_z(void);         // local z of the tip

#endif
