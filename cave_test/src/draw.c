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
static const char flame_vs[] = {
#embed "flame.vs"
, 0 };
static const char flame_fs[] = {
#embed "flame.fs"
, 0 };

// A quad in world space with corners o, o+u, o+v, o+u+v. Normal = u x v. uv.y = 0 at o+v (the top).
static Mesh quad_mesh(Vector3 o, Vector3 u, Vector3 v) {
    Mesh m = { 0 };
    m.vertexCount = 4;
    m.triangleCount = 2;
    m.vertices  = MemAlloc(4 * 3 * sizeof(float));
    m.texcoords = MemAlloc(4 * 2 * sizeof(float));
    m.normals   = MemAlloc(4 * 3 * sizeof(float));
    m.indices   = MemAlloc(6 * sizeof(unsigned short));
    Vector3 p[4] = { o, Vector3Add(o, u), Vector3Add(Vector3Add(o, u), v), Vector3Add(o, v) };
    float tc[8] = { 0, 1,  1, 1,  1, 0,  0, 0 };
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

static Model lit_model(Scene *s, Mesh mesh) {
    Model m = LoadModelFromMesh(mesh);
    m.materials[0].shader = s->gpu.lit;
    m.materials[0].maps[MATERIAL_MAP_ALBEDO].texture = s->letters.mask;   // every lit surface reads the occluder mask
    return m;
}

void init_gpu(Scene *s) {
    Gpu *G = &s->gpu;
    const Room *R = &s->room;
    const Letters *L = &s->letters;
    G->lit = LoadShaderFromMemory(lit_vs, lit_fs);
    G->flame = LoadShaderFromMemory(flame_vs, flame_fs);
    G->loc_albedo     = GetShaderLocation(G->lit, "u_albedo");
    G->loc_light      = GetShaderLocation(G->lit, "u_light");
    G->loc_flame_half = GetShaderLocation(G->lit, "u_flame_half");
    G->loc_light_col  = GetShaderLocation(G->lit, "u_light_col");
    G->loc_occ        = GetShaderLocation(G->lit, "u_occ");
    G->loc_occ_z      = GetShaderLocation(G->lit, "u_occ_z");
    G->loc_self       = GetShaderLocation(G->lit, "u_self");
    G->loc_ambient    = GetShaderLocation(G->lit, "u_ambient");
    G->loc_exposure   = GetShaderLocation(G->lit, "u_exposure");
    G->loc_rock       = GetShaderLocation(G->lit, "u_rock");
    G->loc_f_time     = GetShaderLocation(G->flame, "u_time");
    G->loc_f_level    = GetShaderLocation(G->flame, "u_level");

    G->wall    = lit_model(s, quad_mesh((Vector3){ -0.5f * R->wall_w, 0, 0 }, (Vector3){ R->wall_w, 0, 0 }, (Vector3){ 0, R->wall_h, 0 }));
    G->floor   = lit_model(s, quad_mesh((Vector3){ -0.5f * R->wall_w, 0, R->floor_d }, (Vector3){ R->wall_w, 0, 0 }, (Vector3){ 0, 0, -R->floor_d }));
    G->letters = lit_model(s, quad_mesh((Vector3){ L->x0, 0, L->occ_z }, (Vector3){ L->w, 0, 0 }, (Vector3){ 0, L->h, 0 }));

    Image dot = GenImageGradientRadial(32, 32, 0.0f, WHITE, BLANK);
    G->spark = LoadTextureFromImage(dot);
    UnloadImage(dot);
    Image vig = GenImageGradientRadial(256, 256, 0.35f, (Color){ 0, 0, 0, 0 }, (Color){ 0, 0, 0, 235 });
    G->vignette = LoadTextureFromImage(vig);
    SetTextureFilter(G->vignette, TEXTURE_FILTER_BILINEAR);
    UnloadImage(vig);
}

static void set_f(Shader sh, int loc, float v) { SetShaderValue(sh, loc, &v, SHADER_UNIFORM_FLOAT); }
static void set_v3(Shader sh, int loc, Vector3 v) { SetShaderValue(sh, loc, &v, SHADER_UNIFORM_VEC3); }

static void draw_lit(const Gpu *G, Model m, Vector3 albedo, float self, float rock) {
    set_v3(G->lit, G->loc_albedo, albedo);
    set_f(G->lit, G->loc_self, self);
    set_f(G->lit, G->loc_rock, rock);
    DrawModel(m, (Vector3){ 0, 0, 0 }, 1.0f, WHITE);
}

// The flame quad turns about y to face the camera; its base sits on the fire bed.
static void draw_flame(const Scene *s, const Light *light, Camera3D cam) {
    const Fire *f = &s->fire;
    const Gpu *G = &s->gpu;
    Vector3 to_cam = Vector3Subtract(cam.position, f->base);
    to_cam.y = 0;
    to_cam = Vector3Normalize(to_cam);
    Vector3 right = { to_cam.z, 0, -to_cam.x };
    float hw = 0.5f * f->flame_size.x, h = f->flame_size.y;
    Vector3 b = { f->base.x, f->base.y + 0.02f, f->base.z };
    Vector3 p0 = Vector3Add(b, Vector3Scale(right, -hw));
    Vector3 p1 = Vector3Add(b, Vector3Scale(right, hw));
    float t = (float)f->t, lv = light->level;
    SetShaderValue(G->flame, G->loc_f_time, &t, SHADER_UNIFORM_FLOAT);
    SetShaderValue(G->flame, G->loc_f_level, &lv, SHADER_UNIFORM_FLOAT);
    BeginShaderMode(G->flame);
    rlBegin(RL_QUADS);
        rlColor4ub(255, 255, 255, 255);
        rlTexCoord2f(0, 0); rlVertex3f(p0.x, p0.y, p0.z);
        rlTexCoord2f(1, 0); rlVertex3f(p1.x, p1.y, p1.z);
        rlTexCoord2f(1, 1); rlVertex3f(p1.x, p1.y + h, p1.z);
        rlTexCoord2f(0, 1); rlVertex3f(p0.x, p0.y + h, p0.z);
    rlEnd();
    EndShaderMode();
}

static void draw_logs(const Fire *f) {
    Color wood = { 20, 12, 8, 255 }, ember = { 70, 18, 5, 255 };
    Vector3 c = f->base;
    for (int i = 0; i < 3; i++) {
        float a = (float)i * (2.0f * PI / 3.0f) + 0.4f;
        Vector3 dir = { cosf(a), 0, sinf(a) };
        Vector3 out = Vector3Add(c, (Vector3){ dir.x * 0.42f, 0.05f, dir.z * 0.42f });
        Vector3 in = Vector3Add(c, (Vector3){ dir.x * 0.04f, 0.14f, dir.z * 0.04f });
        DrawCylinderEx(out, in, 0.06f, 0.05f, 8, wood);
    }
    DrawCylinderEx((Vector3){ c.x, c.y, c.z }, (Vector3){ c.x, c.y + 0.03f, c.z }, 0.3f, 0.26f, 16, ember);
}

static void draw_embers(const Embers *e, Camera3D cam, Texture2D spark) {
    for (int i = 0; i < MAX_EMBERS; i++) {
        if (e->life[i] <= 0.0f) continue;
        float k = Clamp(e->life[i] / e->lifetime, 0.0f, 1.0f);
        Color c = { 255, (unsigned char)(90 + 120 * k), (unsigned char)(30 * k), (unsigned char)(255 * k) };
        DrawBillboard(cam, spark, e->pos[i], e->size * (0.6f + k), c);
    }
}

void draw_frame(const Scene *s, float alpha) {
    const Gpu *G = &s->gpu;
    const View *v = &s->view;
    const Letters *L = &s->letters;
    const Room *R = &s->room;
    const Fire *f = &s->fire;

    Light light = {
        .pos = Vector3Lerp(f->prev.pos, f->now.pos, alpha),
        .color = Vector3Lerp(f->prev.color, f->now.color, alpha),
        .level = Lerp(f->prev.level, f->now.level, alpha),
    };
    Vector2 off = Vector2Lerp(v->off_prev, v->off, alpha);
    Camera3D cam = {
        .position = { v->eye.x + off.x, v->eye.y + off.y, v->eye.z },
        .target = v->target,
        .up = { 0, 1, 0 },
        .fovy = v->fovy,
        .projection = CAMERA_PERSPECTIVE,
    };

    float occ[4] = { L->x0, 0.0f, L->w, L->h };
    SetShaderValue(G->lit, G->loc_occ, occ, SHADER_UNIFORM_VEC4);
    set_f(G->lit, G->loc_occ_z, L->occ_z);
    set_v3(G->lit, G->loc_light, light.pos);
    SetShaderValue(G->lit, G->loc_flame_half, &f->flame_half, SHADER_UNIFORM_VEC2);
    set_v3(G->lit, G->loc_light_col, light.color);
    set_v3(G->lit, G->loc_ambient, R->ambient);
    set_f(G->lit, G->loc_exposure, R->exposure);

    BeginDrawing();
    ClearBackground((Color){ 3, 2, 2, 255 });
    BeginMode3D(cam);
        draw_lit(G, G->wall, R->wall_albedo, 0.0f, 0.035f);
        draw_lit(G, G->floor, R->floor_albedo, 0.0f, 0.05f);
        draw_lit(G, G->letters, L->albedo, 1.0f, 0.06f);
        draw_logs(f);
        rlDrawRenderBatchActive();
        rlDisableDepthMask();
        BeginBlendMode(BLEND_ADDITIVE);
            draw_flame(s, &light, cam);
            draw_embers(&s->embers, cam, G->spark);
            rlDrawRenderBatchActive();
        EndBlendMode();
        rlEnableDepthMask();
    EndMode3D();
    // Vignette: black, alpha rising to the edges, stretched past the corners.
    float w = (float)s->input.width, h = (float)s->input.height;
    DrawTexturePro(G->vignette, (Rectangle){ 0, 0, 256, 256 }, (Rectangle){ -0.2f * w, -0.25f * h, 1.4f * w, 1.5f * h }, (Vector2){ 0, 0 }, 0.0f, WHITE);
    EndDrawing();
}
