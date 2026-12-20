// kunai.h
// The kunai's mesh, shared by the draw (knife.c) and the CPU preview (measurement/knife).
// Local frame, metres: +z runs to the tip, x spans the blade's width (edge to edge), y its
// thickness (spine ridge to spine ridge). z = 0 is the middle of the wrapped grip.
#ifndef KUNAI_H
#define KUNAI_H

// Material slots, one per face.
enum { KUNAI_BLADE_FLAT, KUNAI_BLADE_BEVEL, KUNAI_CORD, KUNAI_STEEL, KUNAI_MATERIALS };

// One triangle: corners a, b, c and the material slot. Corners wind counter-clockwise seen from outside.
typedef struct { float p[3][3]; unsigned char mat; } KunaiTri;

#define KUNAI_MAX_TRIS 512
int kunai_mesh(KunaiTri *out);   // writes the mesh, returns its triangle count
float kunai_tip_z(void);         // local z of the tip

#endif
