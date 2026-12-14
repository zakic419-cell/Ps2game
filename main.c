/* PAST SELF 2.5D - an original PS2 game with fake-3D graphics & 2-pad DualShock co-op.
   Every orb you take creates a ghost that replays how you got it. */
#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <iopcontrol.h>
#include <loadfile.h>
#include <libpad.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <stdio.h>
#include <stdlib.h>

#define MAXG          24
#define TAPE          600          /* 10 seconds per orb at 60fps */
#define SIZE          14
#define SPEED         3.5f
#define DASH_MULT     2.35f
#define DASH_DUR      10
#define DASH_CD       180          /* 3s */
#define WARP_CD       300          /* 5s */
#define FREEZE_DUR    150          /* 2.5s */
#define FREEZE_CD     420          /* 7s */
#define PULSE_CD      240          /* 4s */
#define PULSE_DUR     14
#define COMBO_WIN     240          /* 4s */
#define AX1           20
#define AY1           68
#define AX2           620
#define AY2           428

typedef struct { short x, y; } Pt;
typedef struct { Pt p[TAPE]; int len, age; } Ghost;

static Ghost ghost[MAXG];
static Pt tape[TAPE];
static int tapeLen, score, best, combo, comboT;
static int safeT, warpT, dashT, dashActiveT;
static int freezeT, freezeActiveT, pulseT, pulseActiveT;
static int p2Active, p2SafeT, p2WarpT, p2DashT, p2DashActiveT;
static int orbCount, bonusOrb, state, ticks;
static float px, py, p2x, p2y;
static int ox, oy;
enum { TITLE, PLAY, PAUSED, OVER };

static GSGLOBAL *gs;
static char padBuf1[256] __attribute__((aligned(64)));
static char padBuf2[256] __attribute__((aligned(64)));

/* ---------- 2.5D perspective projection & drawing ---------- */
static void project25D(float lx, float ly, float *sx, float *sy, float *scale)
{
    float nx = (lx - 320.0f) / 300.0f;
    float ny = (ly - (float)AY1) / (float)(AY2 - AY1);
    float persp = 0.66f + 0.34f * ny;
    *scale = persp;
    *sx = 320.0f + nx * 295.0f * persp;
    *sy = 108.0f + ny * 305.0f;
}

static int clampC(int v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return v;
}

static void box(float x, float y, float w, float h, int r, int g, int b)
{
    float k = (float)gs->Height / 448.0f;
    if (w < 0.0f) w = 0.0f;
    if (h < 0.0f) h = 0.0f;
    gsKit_prim_sprite(gs, x, y * k, x + w, (y + h) * k, 1,
                      GS_SETREG_RGBAQ(clampC(r), clampC(g), clampC(b), 0x80, 0));
}

static void block3D(float lx, float ly, float w, float h, float height3D,
                    float floatZ, int r, int g, int b)
{
    float sx, sy, sc;
    float sw, sh, sh3d, sfloat;
    project25D(lx + w * 0.5f, ly + h * 0.5f, &sx, &sy, &sc);

    sw = w * sc;
    sh = h * sc * 0.78f;
    sh3d = height3D * sc;
    sfloat = floatZ * sc;

    sx -= sw * 0.5f;
    sy -= sh * 0.5f;

    /* ground shadow */
    box(sx + 2.0f * sc, sy + 3.0f * sc, sw, sh, 4, 4, 14);

    /* extruded front/side depth wall */
    box(sx, sy - sfloat, sw, sh, r * 55 / 100, g * 55 / 100, b * 55 / 100);

    /* lit top face */
    box(sx, sy - sh3d - sfloat, sw, sh, r, g, b);

    /* top highlight edge */
    box(sx, sy - sh3d - sfloat, sw, 2.0f * sc, r + 35, g + 35, b + 35);
}

/* 3x5 font, one octal digit per row */
static const unsigned short AZ[26] = {
    025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,
    055655,044447,057755,065555,025552,065644,025563,065655,034216,072222,
    055557,055552,055775,055255,055222,071247 };
static const unsigned short NUM[10] = {
    075557,026227,071747,071717,055711,074717,074757,071111,075757,075717 };

static void text(float x, float y, float s, const char *t, int r, int g, int b)
{
    for (; *t; t++, x += 4.0f * s) {
        int bits = 0, i;
        if (*t >= 'A' && *t <= 'Z') bits = AZ[*t - 'A'];
        else if (*t >= '0' && *t <= '9') bits = NUM[*t - '0'];
        for (i = 0; i < 15; i++)
            if (bits & (1 << (14 - i)))
                box(x + (float)(i % 3) * s, y + (float)(i / 3) * s, s, s, r, g, b);
    }
}

static void center(float y, float s, const char *t, int r, int g, int b)
{
    int n = 0;
    while (t[n]) n++;
    text(320.0f - ((float)n * 4.0f - 1.0f) * s / 2.0f, y, s, t, r, g, b);
}

/* ---------- game ---------- */
static void placeOrb(void)
{
    int guard = 0;
    orbCount++;
    bonusOrb = (orbCount % 3 == 0) ? 1 : 0;
    do {
        ox = AX1 + 10 + rand() % (AX2 - AX1 - 30);
        oy = AY1 + 10 + rand() % (AY2 - AY1 - 30);
        guard++;
    } while (guard < 64 && (abs(ox - (int)px) + abs(oy - (int)py) < 200));
}

static void newGame(void)
{
    int i;
    srand((unsigned int)(ticks ? ticks : 1));
    px = 313.0f;
    py = 240.0f;
    p2x = 340.0f;
    p2y = 240.0f;
    score = tapeLen = warpT = dashT = dashActiveT = 0;
    freezeT = freezeActiveT = pulseT = pulseActiveT = 0;
    p2SafeT = p2WarpT = p2DashT = p2DashActiveT = 0;
    combo = comboT = orbCount = bonusOrb = 0;
    safeT = 60;
    for (i = 0; i < MAXG; i++) {
        ghost[i].len = 0;
        ghost[i].age = 0;
    }
    placeOrb();
    state = PLAY;
}

static int ghostCount(void)
{
    return score < MAXG ? score : MAXG;
}

static Pt ghostPos(const Ghost *g)
{
    Pt out = { 0, 0 };
    if (!g || g->len <= 0) return out;
    if (g->len == 1) return g->p[0];
    {
        int period = 2 * (g->len - 1);
        int i = g->age % period;
        if (i >= g->len) i = period - i;
        return g->p[i];
    }
}

static void die(void)
{
    if (score > best) best = score;
    dashActiveT = 0;
    p2DashActiveT = 0;
    freezeActiveT = 0;
    pulseActiveT = 0;
    combo = 0;
    comboT = 0;
    state = OVER;
}

static void update(float dx, float dy, float p2dx, float p2dy,
                   int warp, int dash, int freeze, int pulse,
                   int p2warp, int p2dash, int p2freeze, int p2pulse)
{
    int i;
    float spd = SPEED + (combo > 1 ? (float)(combo - 1) * 0.14f : 0.0f);
    float p2spd = SPEED + (combo > 1 ? (float)(combo - 1) * 0.14f : 0.0f);

    if (dx != 0.0f && dy != 0.0f) {
        dx *= 0.7071f;
        dy *= 0.7071f;
    }
    if (p2dx != 0.0f && p2dy != 0.0f) {
        p2dx *= 0.7071f;
        p2dy *= 0.7071f;
    }

    if (dash && !dashT && !dashActiveT) {
        dashActiveT = DASH_DUR;
        dashT = DASH_CD;
    }
    if (p2Active && p2dash && !p2DashT && !p2DashActiveT) {
        p2DashActiveT = DASH_DUR;
        p2DashT = DASH_CD;
    }

    if ((freeze || (p2Active && p2freeze)) && !freezeT && !freezeActiveT) {
        freezeActiveT = FREEZE_DUR;
        freezeT = FREEZE_CD;
    }

    if ((pulse || (p2Active && p2pulse)) && !pulseT && !pulseActiveT) {
        pulseActiveT = PULSE_DUR;
        pulseT = PULSE_CD;
        if (safeT < 15) safeT = 15;
        if (p2Active && p2SafeT < 15) p2SafeT = 15;
    }

    if (dashActiveT > 0) {
        spd *= DASH_MULT;
        dashActiveT--;
        if (dx == 0.0f && dy == 0.0f) dx = 1.0f;
    }
    if (p2Active && p2DashActiveT > 0) {
        p2spd *= DASH_MULT;
        p2DashActiveT--;
        if (p2dx == 0.0f && p2dy == 0.0f) p2dx = -1.0f;
    }

    px += dx * spd;
    py += dy * spd;
    if (px < (float)AX1) px = (float)AX1;
    if (py < (float)AY1) py = (float)AY1;
    if (px > (float)(AX2 - SIZE)) px = (float)(AX2 - SIZE);
    if (py > (float)(AY2 - SIZE)) py = (float)(AY2 - SIZE);

    if (p2Active) {
        p2x += p2dx * p2spd;
        p2y += p2dy * p2spd;
        if (p2x < (float)AX1) p2x = (float)AX1;
        if (p2y < (float)AY1) p2y = (float)AY1;
        if (p2x > (float)(AX2 - SIZE)) p2x = (float)(AX2 - SIZE);
        if (p2y > (float)(AY2 - SIZE)) p2y = (float)(AY2 - SIZE);
    }

    if (freezeActiveT > 0) {
        freezeActiveT--;
    } else {
        for (i = 0; i < ghostCount(); i++) ghost[i].age++;
    }

    if (pulseActiveT > 0) {
        pulseActiveT--;
        for (i = 0; i < ghostCount(); i++) {
            Pt p = ghostPos(&ghost[i]);
            int hitP1 = (abs((int)p.x - (int)px) < 58 && abs((int)p.y - (int)py) < 58);
            int hitP2 = p2Active && (abs((int)p.x - (int)p2x) < 58 && abs((int)p.y - (int)p2y) < 58);
            if ((hitP1 || hitP2) && ghost[i].len > 1) {
                int period = 2 * (ghost[i].len - 1);
                ghost[i].age = (ghost[i].age + 5) % period;
            }
        }
    }

    if (safeT > 0) safeT--;
    if (p2SafeT > 0) p2SafeT--;
    if (warpT > 0) warpT--;
    if (p2WarpT > 0) p2WarpT--;
    if (dashT > 0) dashT--;
    if (p2DashT > 0) p2DashT--;
    if (freezeT > 0) freezeT--;
    if (pulseT > 0) pulseT--;
    if (comboT > 0) {
        comboT--;
        if (comboT == 0) combo = 0;
    }

    if (warp && !warpT && score > 0) {
        Pt p = ghostPos(&ghost[(score - 1) % MAXG]);
        px = (float)p.x;
        py = (float)p.y;
        safeT = 60;
        warpT = WARP_CD;
    }
    if (p2Active && p2warp && !p2WarpT && score > 0) {
        Pt p = ghostPos(&ghost[(score - 1) % MAXG]);
        p2x = (float)p.x;
        p2y = (float)p.y;
        p2SafeT = 60;
        p2WarpT = WARP_CD;
    }

    if (tapeLen >= TAPE) {
        die();
        return;
    }
    tape[tapeLen].x = (short)px;
    tape[tapeLen].y = (short)py;
    tapeLen++;

    if ((abs((int)px + 7 - (ox + 5)) < 12 && abs((int)py + 7 - (oy + 5)) < 12) ||
        (p2Active && abs((int)p2x + 7 - (ox + 5)) < 12 && abs((int)p2y + 7 - (oy + 5)) < 12)) {
        Ghost *g = &ghost[score % MAXG];
        int pts;
        for (i = 0; i < tapeLen; i++) g->p[i] = tape[i];
        g->len = tapeLen;
        g->age = 0;

        combo++;
        if (combo > 5) combo = 5;
        comboT = COMBO_WIN;
        pts = combo * (bonusOrb ? 2 : 1);
        score += pts;

        tapeLen -= (combo * 25) + (bonusOrb ? 60 : 0);
        if (tapeLen < 0) tapeLen = 0;

        safeT = 45;
        if (p2Active) p2SafeT = 45;
        placeOrb();
    }

    if (!safeT && !dashActiveT) {
        for (i = 0; i < ghostCount(); i++) {
            Pt p = ghostPos(&ghost[i]);
            if (abs((int)p.x - (int)px) < 11 && abs((int)p.y - (int)py) < 11) {
                die();
                return;
            }
        }
    }

    if (p2Active && !p2SafeT && !p2DashActiveT) {
        for (i = 0; i < ghostCount(); i++) {
            Pt p = ghostPos(&ghost[i]);
            if (abs((int)p.x - (int)p2x) < 11 && abs((int)p.y - (int)p2y) < 11) {
                die();
                return;
            }
        }
    }
}

static void drawArena25D(void)
{
    int row, col;
    int br = freezeActiveT > 0 ? 45 : 35;
    int bg = freezeActiveT > 0 ? 150 : 40;
    int bb = freezeActiveT > 0 ? 195 : 85;

    for (row = 0; row <= 8; row++) {
        float ly = (float)AY1 + (float)row * (float)(AY2 - AY1) / 8.0f;
        float lx, rx, sy, sc;
        project25D((float)AX1, ly, &lx, &sy, &sc);
        project25D((float)AX2, ly, &rx, &sy, &sc);
        box(lx, sy, rx - lx, (row == 0 || row == 8) ? 3.0f : 1.5f, br, bg, bb);
    }

    for (col = 0; col <= 10; col++) {
        float lx = (float)AX1 + (float)col * (float)(AX2 - AX1) / 10.0f;
        int seg;
        for (seg = 0; seg < 16; seg++) {
            float y0 = (float)AY1 + (float)seg * (float)(AY2 - AY1) / 16.0f;
            float y1 = (float)AY1 + (float)(seg + 1) * (float)(AY2 - AY1) / 16.0f;
            float sx0, sy0, sc0, sx1, sy1, sc1;
            project25D(lx, y0, &sx0, &sy0, &sc0);
            project25D(lx, y1, &sx1, &sy1, &sc1);
            box((sx0 + sx1) * 0.5f, sy0, (col == 0 || col == 10) ? 3.0f : 1.5f,
                sy1 - sy0 + 1.0f, br, bg, bb);
        }
    }

    {
        float lx, rx, sy, sc;
        project25D((float)AX1, (float)AY1, &lx, &sy, &sc);
        project25D((float)AX2, (float)AY1, &rx, &sy, &sc);
        box(lx, sy - 14.0f, rx - lx, 14.0f, br + 25, bg + 30, bb + 45);
    }
}

static void draw(void)
{
    char s[32];
    int i;
    gsKit_clear(gs, GS_SETREG_RGBAQ(6, 6, 20, 0x80, 0));

    if (state == TITLE) {
        center(44.0f, 13.0f, "PAST SELF 3D", 80, 220, 255);
        center(145.0f, 4.0f, "GRAB ORBS BEFORE THE BAR EMPTIES", 255, 255, 255);
        center(175.0f, 4.0f, "EVERY ORB SPAWNS A 3D GHOST OF YOUR PATH", 255, 90, 160);
        center(205.0f, 4.0f, "X WARP   SQUARE DASH   O PULSE", 255, 210, 60);
        center(235.0f, 4.0f, "TRIANGLE FREEZE   L1 2P PAD   SELECT PAUSE", 120, 240, 255);
        center(265.0f, 4.0f, "2 DUALSHOCK PADS: PORT 1 P1  PORT 2 P2", 120, 255, 140);
        center(348.0f, 6.0f, "PRESS START", 255, 255, 255);
        return;
    }

    drawArena25D();

    for (i = 0; i < ghostCount(); i++) {
        int newest = (i == (score - 1) % MAXG);
        int step;
        for (step = 0; step < ghost[i].len; step += 14) {
            float sx, sy, sc;
            project25D((float)ghost[i].p[step].x + 7.0f,
                       (float)ghost[i].p[step].y + 7.0f, &sx, &sy, &sc);
            box(sx, sy, 3.0f * sc, 2.0f * sc,
                newest ? 110 : 45,
                newest ? 80 : 28,
                newest ? 45 : 80);
        }
    }

    if (pulseActiveT > 0) {
        float rad = (float)((PULSE_DUR - pulseActiveT) * 4 + 12);
        float sx0, sy0, sc0, sx1, sy1, sc1;
        project25D(px + 7.0f - rad, py + 7.0f - rad, &sx0, &sy0, &sc0);
        project25D(px + 7.0f + rad, py + 7.0f + rad, &sx1, &sy1, &sc1);
        box(sx0, sy0, sx1 - sx0, 2.5f, 120, 255, 220);
        box(sx0, sy1, sx1 - sx0, 2.5f, 120, 255, 220);
    }

    {
        int bobStep = (ticks % 40) - 20;
        float bob = (float)(20 - abs(bobStep)) * 0.25f + 4.0f;
        if (bonusOrb) {
            block3D((float)ox - 1.0f, (float)oy - 1.0f, 12.0f, 12.0f, 9.0f, bob, 80, 255, 230);
        } else {
            block3D((float)ox, (float)oy, 10.0f, 10.0f, 8.0f, bob, 255, 225, 60);
        }
    }

    for (i = 0; i < ghostCount(); i++) {
        int newest = (i == (score - 1) % MAXG);
        Pt p = ghostPos(&ghost[i]);
        int gr = freezeActiveT > 0 ? 90 : 215;
        int gg = freezeActiveT > 0 ? 185 : (newest ? 150 : 50);
        int gb = freezeActiveT > 0 ? 255 : (newest ? 65 : 135);
        block3D((float)p.x, (float)p.y, (float)SIZE, (float)SIZE, 12.0f, 0.0f, gr, gg, gb);
    }

    if (dashActiveT > 0) {
        block3D(px - 2.0f, py - 2.0f, (float)SIZE + 4.0f, (float)SIZE + 4.0f,
                16.0f, 2.0f, 130, 255, 200);
    } else if (!safeT || (safeT / 4) % 2) {
        block3D(px, py, (float)SIZE, (float)SIZE, 14.0f, 0.0f, 80, 220, 255);
    } else {
        block3D(px + 3.0f, py + 3.0f, (float)(SIZE - 6), (float)(SIZE - 6),
                10.0f, 0.0f, 80, 220, 255);
    }

    if (p2Active) {
        if (p2DashActiveT > 0) {
            block3D(p2x - 2.0f, p2y - 2.0f, (float)SIZE + 4.0f, (float)SIZE + 4.0f,
                    16.0f, 2.0f, 255, 220, 120);
        } else if (!p2SafeT || (p2SafeT / 4) % 2) {
            block3D(p2x, p2y, (float)SIZE, (float)SIZE, 14.0f, 0.0f, 120, 255, 140);
        } else {
            block3D(p2x + 3.0f, p2y + 3.0f, (float)(SIZE - 6), (float)(SIZE - 6),
                    10.0f, 0.0f, 120, 255, 140);
        }
    }

    snprintf(s, sizeof s, "SCORE %d", score);
    text(20.0f, 10.0f, 3.5f, s, 255, 255, 255);

    if (combo > 1) {
        snprintf(s, sizeof s, "X%d", combo);
        text(155.0f, 10.0f, 3.5f, s, 120, 255, 180);
    }

    text(210.0f, 8.0f, 2.5f, "WRP", (warpT || !score) ? 80 : 255, (warpT || !score) ? 80 : 210, 60);
    box(255.0f, 10.0f, (float)((WARP_CD - warpT) * 70 / WARP_CD), 6.0f, 255, 210, 60);

    text(210.0f, 20.0f, 2.5f, "DSH", dashT ? 80 : 120, dashT ? 80 : 240, dashT ? 80 : 180);
    box(255.0f, 22.0f, (float)((DASH_CD - dashT) * 70 / DASH_CD), 6.0f, 120, 240, 180);

    text(340.0f, 8.0f, 2.5f, "FRZ", freezeT ? 80 : 90, freezeT ? 80 : 200, freezeT ? 80 : 255);
    box(385.0f, 10.0f, (float)((FREEZE_CD - freezeT) * 70 / FREEZE_CD), 6.0f, 90, 200, 255);

    text(340.0f, 20.0f, 2.5f, "PLS", pulseT ? 80 : 120, pulseT ? 80 : 255, pulseT ? 80 : 220);
    box(385.0f, 22.0f, (float)((PULSE_CD - pulseT) * 70 / PULSE_CD), 6.0f, 120, 255, 220);

    if (p2Active) {
        text(462.0f, 24.0f, 2.5f, "P1+P2", 120, 255, 140);
    }

    snprintf(s, sizeof s, "BEST %d", best);
    text(500.0f, 10.0f, 3.5f, s, 160, 160, 160);

    box(20.0f, 48.0f, (float)((TAPE - tapeLen) * 600 / TAPE), 8.0f,
        tapeLen > TAPE - 180 ? 255 : 80,
        tapeLen > TAPE - 180 ? 60 : 220, 120);

    if (state == PAUSED) {
        box(150.0f, 165.0f, 340.0f, 118.0f, 0, 0, 0);
        center(185.0f, 8.0f, "PAUSED", 255, 210, 60);
        center(245.0f, 4.0f, "SELECT RESUME  START RESTART", 255, 255, 255);
    } else if (state == OVER) {
        box(150.0f, 160.0f, 340.0f, 130.0f, 0, 0, 0);
        center(180.0f, 8.0f, "GAME OVER", 255, 90, 160);
        center(250.0f, 4.0f, "PRESS START", 255, 255, 255);
    }
}

/* ---------- system ---------- */
static void initSystem(void)
{
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    SifInitRpc(0);
    SifLoadFileInit();

    if (SifLoadModule("rom0:SIO2MAN", 0, NULL) < 0 ||
        SifLoadModule("rom0:PADMAN", 0, NULL) < 0)
        SleepThread();

    padInit(0);
    padPortOpen(0, 0, padBuf1);
    padPortOpen(1, 0, padBuf2);

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
}

static void readPad(int port, int *analogAsked, struct padButtonStatus *b,
                    u32 *down, float *dx, float *dy)
{
    int st = padGetState(port, 0);
    *down = 0;
    *dx = 0.0f;
    *dy = 0.0f;

    if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) {
        if (!(*analogAsked)) {
            padSetMainMode(port, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            *analogAsked = 1;
        } else if (padRead(port, 0, b) != 0) {
            *down = 0xffffu ^ b->btns;
            if ((b->mode >> 4) == 0x7) {
                if (b->ljoy_h < 64) *dx = -1.0f;
                if (b->ljoy_h > 192) *dx = 1.0f;
                if (b->ljoy_v < 64) *dy = -1.0f;
                if (b->ljoy_v > 192) *dy = 1.0f;
            }
            if (*down & PAD_LEFT) *dx = -1.0f;
            if (*down & PAD_RIGHT) *dx = 1.0f;
            if (*down & PAD_UP) *dy = -1.0f;
            if (*down & PAD_DOWN) *dy = 1.0f;
        }
    }
}

int main(int argc, char *argv[])
{
    struct padButtonStatus b1, b2;
    u32 old1 = 0, old2 = 0;
    int analogAsked1 = 0, analogAsked2 = 0;
    (void)argc;
    (void)argv;
    initSystem();

    for (;;) {
        u32 down1 = 0, hit1, down2 = 0, hit2;
        float dx1 = 0.0f, dy1 = 0.0f, dx2 = 0.0f, dy2 = 0.0f;

        readPad(0, &analogAsked1, &b1, &down1, &dx1, &dy1);
        readPad(1, &analogAsked2, &b2, &down2, &dx2, &dy2);

        hit1 = down1 & ~old1;
        hit2 = down2 & ~old2;
        old1 = down1;
        old2 = down2;

        if (state == PLAY) {
            ticks++;
            if ((hit1 & PAD_SELECT) || (hit2 & PAD_SELECT)) {
                state = PAUSED;
            } else {
                if ((hit1 & PAD_L1) || (hit2 & PAD_START)) {
                    p2Active = !p2Active;
                    if (p2Active) {
                        p2x = px + 24.0f;
                        p2y = py;
                        if (p2x > (float)(AX2 - SIZE)) p2x = px - 24.0f;
                        p2SafeT = 60;
                    }
                }
                update(dx1, dy1, dx2, dy2,
                       (hit1 & PAD_CROSS) != 0,
                       (hit1 & PAD_SQUARE) != 0,
                       (hit1 & PAD_TRIANGLE) != 0,
                       (hit1 & PAD_CIRCLE) != 0,
                       (hit2 & PAD_CROSS) != 0,
                       (hit2 & PAD_SQUARE) != 0,
                       (hit2 & PAD_TRIANGLE) != 0,
                       (hit2 & PAD_CIRCLE) != 0);
            }
        } else if (state == PAUSED) {
            if ((hit1 & PAD_SELECT) || (hit2 & PAD_SELECT)) state = PLAY;
            else if ((hit1 & PAD_START) || (hit2 & PAD_START)) newGame();
        } else {
            ticks++;
            if ((hit1 & PAD_START) || (hit2 & PAD_START)) newGame();
        }

        draw();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
