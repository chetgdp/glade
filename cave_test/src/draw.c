// draw.c
// the GPU side: meshes and shaders at startup, then the Scene turned into pixels each frame.
#include "game.h"
#include <string.h>

// GLSL ES 3.00 sources, compiled in with #embed (build.sh: --embed-dir=src/shaders).
static const char lit_vs[]   = {
#embed "lit.vs"
, 0 };
static const char lit_fs[]   = {
#embed "lit.fs"
, 0 };

// A quad in world space with corners o, o+u, o+v, o+u+v. Normal = u x v.
static Mesh quad_mesh(Vector3 o, Vector3 u, Vector3 v) {
    Mesh m = { 0 };
    m.vertexCount = 4;
    m.triangleCount = 2;
    m.vertices  = MemAlloc(4 * 3 * sizeof(float));
    m.texcoords = MemAlloc(4 * 2 * sizeof(float));
    m.normals   = MemAlloc(4 * 3 * sizeof(float));
    m.indices   = MemAlloc(6 * sizeof(unsigned short));
    Vector3 p[4] = { o, Vector3Add(o, u), Vector3Add(Vector3Add(o, u), v), Vector3Add(o, v) };
    float tc[8] = { 0, 0,  1, 0,  1, 1,  0, 1 };
    Vector3 n = Vector3Normalize(Vector3CrossProduct(u, v));
    for (int i = 0; i < 4; i++) {
        memcpy(&m.vertices[i * 3], &p[i], sizeof(Vector3));
        memcpy(&m.normals[i * 3], &n, sizeof(Vector3));
    }
    memcpy(m.texcoords, tc, sizeof tc);
    unsigned short idx[6] = { 0, 1, 2, 0, 2, 3 };
    memcpy(m.indices, idx, sizeof idx);
    UploadMesh(&m, false);
    return m;
}

void init_gpu(Scene *s) {
    Gpu *G = &s->gpu;
    const Room *R = &s->room;
    G->lit = LoadShaderFromMemory(lit_vs, lit_fs);
    G->loc_light       = GetShaderLocation(G->lit, "u_light");
    G->loc_flame_half  = GetShaderLocation(G->lit, "u_flame_half");
    G->loc_light_col   = GetShaderLocation(G->lit, "u_light_col");
    G->loc_occ         = GetShaderLocation(G->lit, "u_occ");
    G->loc_occ_z       = GetShaderLocation(G->lit, "u_occ_z");
    G->loc_ambient     = GetShaderLocation(G->lit, "u_ambient");
    G->loc_exposure    = GetShaderLocation(G->lit, "u_exposure");
    G->loc_rock_lo     = GetShaderLocation(G->lit, "u_rock_lo");
    G->loc_rock_hi     = GetShaderLocation(G->lit, "u_rock_hi");
    G->loc_rock_p      = GetShaderLocation(G->lit, "u_rock_p");
    G->loc_floor_albedo = GetShaderLocation(G->lit, "u_floor_albedo");

    G->wall  = LoadModelFromMesh(quad_mesh((Vector3){ -0.5f * R->wall_w, 0, 0 }, (Vector3){ R->wall_w, 0, 0 }, (Vector3){ 0, R->wall_h, 0 }));
    G->floor = LoadModelFromMesh(quad_mesh((Vector3){ -0.5f * R->wall_w, 0, R->floor_d }, (Vector3){ R->wall_w, 0, 0 }, (Vector3){ 0, 0, -R->floor_d }));
    G->wall.materials[0].shader = G->floor.materials[0].shader = G->lit;

    // Screen-space shapes: a vignette (clear centre, black edges) and a soft dark blob for a head.
    Image vig = GenImageGradientRadial(256, 256, 0.35f, (Color){ 0, 0, 0, 0 }, (Color){ 0, 0, 0, 235 });
    G->vignette = LoadTextureFromImage(vig);
    SetTextureFilter(G->vignette, TEXTURE_FILTER_BILINEAR);
    UnloadImage(vig);
    Image head = GenImageGradientRadial(128, 128, 0.55f, (Color){ 4, 2, 2, 255 }, (Color){ 4, 2, 2, 0 });
    G->head = LoadTextureFromImage(head);
    SetTextureFilter(G->head, TEXTURE_FILTER_BILINEAR);
    UnloadImage(head);
}

static void set_v3(Shader sh, int loc, Vector3 v) { SetShaderValue(sh, loc, &v, SHADER_UNIFORM_VEC3); }

// The letter mask for this frame: only the lines that fall inside the window.
// Clear is 0 (open); white is solid. The mask is the window, so its edge clips lines for free.
void draw_mask(const Scene *s, float scroll) {
    const Page *P = &s->page;
    BeginTextureMode(P->mask);
    ClearBackground((Color){ 0, 0, 0, 0 });
    float em = P->px_em;
    float top = scroll - P->lead_em, bottom = top + P->win_em;   // article em at the window's top and bottom
    for (int i = 0; i < P->count; i++) {
        const Line *L = &P->lines[i];
        if (L->y > bottom) break;
        if (L->y + 2.5f * P->line_h < top) continue;
        int title = L->kind == LINE_TITLE;
        float size = (title ? P->title_em : L->kind == LINE_SUBTITLE ? P->subtitle_em : 1.0f) * em;
        Vector2 at = { (P->pad_em + L->x) * em, (L->y - top) * em };
        DrawTextEx(title ? P->title : P->body, P->buf + L->off, at, size, 0.0f, WHITE);
    }
    EndTextureMode();
}

static void draw_wall(const Scene *s, Model m, Vector3 floor_albedo, Vector4 rp) {
    const Gpu *G = &s->gpu;
    set_v3(G->lit, G->loc_floor_albedo, floor_albedo);
    SetShaderValue(G->lit, G->loc_rock_p, &rp, SHADER_UNIFORM_VEC4);
    m.materials[0].maps[MATERIAL_MAP_ALBEDO].texture = s->page.mask.texture;   // the mask is rebuilt on resize
    DrawModel(m, (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
}

static void draw_heads(const Scene *s) {
    const Heads *H = &s->heads;
    float w = (float)s->input.width, h = (float)s->input.height;
    Color tint = { 255, 255, 255, (unsigned char)(255.0f * H->alpha) };
    Texture2D t = s->gpu.head;
    for (int i = 0; i < H->count; i++) {
        Vector2 half = { H->size[i].x * h, H->size[i].y * h };
        Rectangle dst = { H->at[i].x * w - half.x, H->at[i].y * h - half.y, 2.0f * half.x, 2.0f * half.y };
        DrawTexturePro(t, (Rectangle){ 0, 0, (float)t.width, (float)t.height }, dst, (Vector2){ 0, 0 }, 0.0f, tint);
    }
}

void draw_frame(const Scene *s, float alpha) {
    const Gpu *G = &s->gpu;
    const View *v = &s->view;
    const Page *P = &s->page;
    const Room *R = &s->room;
    const Fire *f = &s->fire;

    Light light = {
        .pos = Vector3Lerp(f->prev.pos, f->now.pos, alpha),
        .color = Vector3Lerp(f->prev.color, f->now.color, alpha),
    };
    Vector2 off = Vector2Lerp(v->off_prev, v->off, alpha);
    Camera3D cam = {
        .position = { v->eye.x + off.x, v->eye.y + off.y, v->eye.z },
        .target = v->target,
        .up = { 0, 1, 0 },
        .fovy = v->fovy,
        .projection = CAMERA_PERSPECTIVE,
    };

    draw_mask(s, Lerp(s->scroll.prev, s->scroll.pos, alpha));

    float occ[4] = { P->x0, P->y0, P->w, P->h };
    SetShaderValue(G->lit, G->loc_occ, occ, SHADER_UNIFORM_VEC4);
    SetShaderValue(G->lit, G->loc_occ_z, &P->occ_z, SHADER_UNIFORM_FLOAT);
    set_v3(G->lit, G->loc_light, light.pos);
    SetShaderValue(G->lit, G->loc_flame_half, &f->flame_half, SHADER_UNIFORM_VEC2);
    set_v3(G->lit, G->loc_light_col, light.color);
    set_v3(G->lit, G->loc_ambient, R->ambient);
    SetShaderValue(G->lit, G->loc_exposure, &R->exposure, SHADER_UNIFORM_FLOAT);
    set_v3(G->lit, G->loc_rock_lo, R->rock_lo);
    set_v3(G->lit, G->loc_rock_hi, R->rock_hi);

    BeginDrawing();
    ClearBackground((Color){ 3, 2, 2, 255 });
    BeginMode3D(cam);
        draw_wall(s, G->wall, R->floor_albedo, (Vector4){ R->rock_scale, R->rock_bump, R->rock_cavity, R->strata });
        draw_wall(s, G->floor, R->floor_albedo, (Vector4){ 0, 0, 0, -R->floor_rock });
    EndMode3D();
    draw_heads(s);
    // Vignette: black, alpha rising to the edges, stretched past the corners.
    float w = (float)s->input.width, h = (float)s->input.height;
    DrawTexturePro(G->vignette, (Rectangle){ 0, 0, 256, 256 }, (Rectangle){ -0.2f * w, -0.25f * h, 1.4f * w, 1.5f * h }, (Vector2){ 0, 0 }, 0.0f, WHITE);
    EndDrawing();
}
