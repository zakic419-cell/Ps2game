/* SCRATCH MINI ENGINE (NO SAVE) - PS2 gsKit + libpad
   Left stick / D-Pad moves virtual cursor, CROSS (X) clicks/selects.
   Everything lives in RAM and resets on reboot. */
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

#define MAX_BLOCKS   16
#define ARENA_X1     230.0f
#define ARENA_Y1     76.0f
#define ARENA_X2     616.0f
#define ARENA_Y2     412.0f

enum {
    BLK_MOVE_RX = 0,  /* +10 X */
    BLK_MOVE_LX,      /* -10 X */
    BLK_MOVE_DY,      /* +10 Y */
    BLK_MOVE_UY,      /* -10 Y */
    BLK_BOUNCE,       /* bounce on arena edges */
    BLK_COUNT
};

enum { SCR_HOME = 0, SCR_EDITOR };

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));

static int screen = SCR_HOME;
static float curX = 320.0f;
static float curY = 224.0f;

/* Sprite state (in RAM only) */
static float spX = 415.0f;
static float spY = 235.0f;
static float spVx = 2.0f;
static float spVy = 1.5f;
static int spSize = 20;

/* Program blocks in RAM only */
static int prog[MAX_BLOCKS];
static int progLen = 0;
static int running = 0;
static int pc = 0;
static int stepTick = 0;

/* ---------- 2.5D / Box / Font Helpers ---------- */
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

/* Extruded 2.5D block for depth feel */
static void block25D(float x, float y, float w, float h, float lift, int r, int g, int b)
{
    box(x + 2.0f, y + 3.0f, w, h, 4, 4, 14);
    box(x, y, w, h, r * 55 / 100, g * 55 / 100, b * 55 / 100);
    box(x, y - lift, w, h, r, g, b);
    box(x, y - lift, w, 2.0f, r + 35, g + 35, b + 35);
}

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

static const char *blkLabel(int id)
{
    switch (id) {
        case BLK_MOVE_RX: return "MOVE +10 X";
        case BLK_MOVE_LX: return "MOVE -10 X";
        case BLK_MOVE_DY: return "MOVE +10 Y";
        case BLK_MOVE_UY: return "MOVE -10 Y";
        case BLK_BOUNCE:  return "BOUNCE EDGE";
        default:          return "BLOCK";
    }
}

static void blkColor(int id, int *r, int *g, int *b)
{
    switch (id) {
        case BLK_MOVE_RX:
        case BLK_MOVE_LX:
        case BLK_MOVE_DY:
        case BLK_MOVE_UY: *r = 60;  *g = 150; *b = 255; break;
        case BLK_BOUNCE:  *r = 220; *g = 110; *b = 255; break;
        default:          *r = 120; *g = 120; *b = 120; break;
    }
}

/* ---------- Project & VM Logic ---------- */
static void resetNewProject(void)
{
    spX = (ARENA_X1 + ARENA_X2) * 0.5f - (float)spSize * 0.5f;
    spY = (ARENA_Y1 + ARENA_Y2) * 0.5f - (float)spSize * 0.5f;
    spVx = 2.0f;
    spVy = 1.5f;
    progLen = 0;
    running = 0;
    pc = 0;
    stepTick = 0;
}

static void addBlock(int blkId)
{
    if (progLen < MAX_BLOCKS) {
        prog[progLen++] = blkId;
    }
}

static void execOneBlock(int blkId)
{
    if (blkId == BLK_MOVE_RX) {
        spX += 10.0f;
        spVx = 2.0f;
    } else if (blkId == BLK_MOVE_LX) {
        spX -= 10.0f;
        spVx = -2.0f;
    } else if (blkId == BLK_MOVE_DY) {
        spY += 10.0f;
        spVy = 2.0f;
    } else if (blkId == BLK_MOVE_UY) {
        spY -= 10.0f;
        spVy = -2.0f;
    } else if (blkId == BLK_BOUNCE) {
        if (spX < ARENA_X1) { spX = ARENA_X1; spVx = -spVx; }
        if (spX > ARENA_X2 - (float)spSize) { spX = ARENA_X2 - (float)spSize; spVx = -spVx; }
        if (spY < ARENA_Y1) { spY = ARENA_Y1; spVy = -spVy; }
        if (spY > ARENA_Y2 - (float)spSize) { spY = ARENA_Y2 - (float)spSize; spVy = -spVy; }
    }
}

static void stepVM(void)
{
    if (!running || progLen <= 0) {
        running = 0;
        return;
    }
    stepTick++;
    if (stepTick >= 6) {
        stepTick = 0;
        if (pc >= progLen) pc = 0;
        execOneBlock(prog[pc]);
        pc++;
        if (pc >= progLen) pc = 0;
    }
}

/* ---------- UI Hit Testing & Click Handling ---------- */
static int hitRect(float x, float y, float w, float h)
{
    return (curX >= x && curX <= x + w && curY >= y && curY <= y + h);
}

static void handleClick(void)
{
    if (screen == SCR_HOME) {
        /* NEW PROJECT button */
        if (hitRect(180.0f, 200.0f, 280.0f, 54.0f)) {
            resetNewProject();
            screen = SCR_EDITOR;
        }
        return;
    }

    if (screen == SCR_EDITOR) {
        int i;
        /* Palette blocks (left column) */
        for (i = 0; i < BLK_COUNT; i++) {
            float by = 76.0f + (float)i * 34.0f;
            if (hitRect(16.0f, by, 196.0f, 26.0f)) {
                addBlock(i);
                return;
            }
        }

        /* Script stack list (click a block in stack to remove it) */
        for (i = 0; i < progLen; i++) {
            float sy = 258.0f + (float)i * 16.0f;
            if (sy + 14.0f < 432.0f && hitRect(16.0f, sy, 196.0f, 14.0f)) {
                int j;
                for (j = i; j < progLen - 1; j++) prog[j] = prog[j + 1];
                progLen--;
                if (pc >= progLen) pc = 0;
                return;
            }
        }

        /* Top bar controls: RUN/STOP, CLEAR, BACK */
        if (hitRect(16.0f, 16.0f, 110.0f, 34.0f)) {
            running = !running;
            if (running && progLen > 0) pc = 0;
            return;
        }
        if (hitRect(136.0f, 16.0f, 110.0f, 34.0f)) {
            progLen = 0;
            running = 0;
            pc = 0;
            return;
        }
        if (hitRect(516.0f, 16.0f, 100.0f, 34.0f)) {
            running = 0;
            screen = SCR_HOME;
            return;
        }
    }
}

/* ---------- Drawing ---------- */
static void drawCursor(void)
{
    int overClick = 0;
    if (screen == SCR_HOME && hitRect(180.0f, 200.0f, 280.0f, 54.0f)) {
        overClick = 1;
    } else if (screen == SCR_EDITOR) {
        int i;
        if (hitRect(16.0f, 16.0f, 110.0f, 34.0f) ||
            hitRect(136.0f, 16.0f, 110.0f, 34.0f) ||
            hitRect(516.0f, 16.0f, 100.0f, 34.0f)) overClick = 1;
        for (i = 0; i < BLK_COUNT; i++) {
            if (hitRect(16.0f, 76.0f + (float)i * 34.0f, 196.0f, 26.0f)) overClick = 1;
        }
    }

    /* Cursor pointer */
    box(curX + 2.0f, curY + 2.0f, 12.0f, 12.0f, 0, 0, 0);
    box(curX, curY, 12.0f, 12.0f, overClick ? 120 : 255, 255, overClick ? 140 : 80);
    box(curX + 3.0f, curY + 3.0f, 6.0f, 6.0f, 20, 20, 30);
}

static void drawHome(void)
{
    int hov = hitRect(180.0f, 200.0f, 280.0f, 54.0f);
    center(72.0f, 10.0f, "SCRATCH MINI", 80, 220, 255);
    center(125.0f, 3.5f, "STICK OR DPAD MOVE   X SELECT", 190, 205, 230);
    center(152.0f, 3.0f, "NO SAVE MODE  RESETS ON REBOOT", 255, 130, 150);

    /* NEW PROJECT button */
    block25D(180.0f, 200.0f, 280.0f, 54.0f, hov ? 6.0f : 4.0f,
             hov ? 90 : 45, hov ? 210 : 140, hov ? 130 : 230);
    center(217.0f, 5.0f, "NEW PROJECT", 255, 255, 255);
}

static void drawEditor(void)
{
    int i;

    /* Top control bar */
    box(16.0f, 16.0f, 110.0f, 34.0f, running ? 220 : 50, running ? 80 : 185, 95);
    text(36.0f, 26.0f, 3.5f, running ? "STOP" : "RUN", 255, 255, 255);

    box(136.0f, 16.0f, 110.0f, 34.0f, 170, 95, 45);
    text(154.0f, 26.0f, 3.5f, "CLEAR", 255, 255, 255);

    text(264.0f, 26.0f, 3.0f, "NO SAVE", 255, 140, 150);

    box(516.0f, 16.0f, 100.0f, 34.0f, 75, 75, 110);
    text(538.0f, 26.0f, 3.5f, "BACK", 255, 255, 255);

    /* Block Palette (X clicks to add) */
    text(16.0f, 60.0f, 2.5f, "BLOCKS (X TO ADD)", 170, 210, 255);
    for (i = 0; i < BLK_COUNT; i++) {
        float by = 76.0f + (float)i * 34.0f;
        int r, g, b;
        int hov = hitRect(16.0f, by, 196.0f, 26.0f);
        blkColor(i, &r, &g, &b);
        block25D(16.0f, by, 196.0f, 26.0f, hov ? 4.0f : 2.0f,
                 hov ? r + 30 : r, hov ? g + 30 : g, hov ? b + 30 : b);
        text(24.0f, by + 8.0f, 2.5f, blkLabel(i), 255, 255, 255);
    }

    /* Active Script Stack */
    text(16.0f, 244.0f, 2.5f, "SCRIPT (X TO REMOVE)", 255, 215, 90);
    for (i = 0; i < progLen; i++) {
        float sy = 258.0f + (float)i * 16.0f;
        int r, g, b;
        if (sy + 14.0f >= 432.0f) break;
        blkColor(prog[i], &r, &g, &b);
        if (running && i == (pc > 0 ? pc - 1 : 0)) {
            box(13.0f, sy - 1.0f, 202.0f, 15.0f, 255, 240, 110);
        }
        box(16.0f, sy, 196.0f, 13.0f, r, g, b);
        text(22.0f, sy + 3.0f, 2.0f, blkLabel(prog[i]), 255, 255, 255);
    }

    /* Stage / Arena */
    box(ARENA_X1 - 3.0f, ARENA_Y1 - 3.0f,
        ARENA_X2 - ARENA_X1 + 6.0f, ARENA_Y2 - ARENA_Y1 + 6.0f, 45, 55, 95);
    box(ARENA_X1, ARENA_Y1,
        ARENA_X2 - ARENA_X1, ARENA_Y2 - ARENA_Y1, 14, 18, 34);
    text(ARENA_X1 + 8.0f, ARENA_Y1 + 8.0f, 2.5f, "STAGE", 120, 150, 190);

    /* Sprite in 2.5D style */
    block25D(spX, spY, (float)spSize, (float)spSize, 6.0f, 80, 225, 255);
}

static void draw(void)
{
    gsKit_clear(gs, GS_SETREG_RGBAQ(8, 10, 22, 0x80, 0));
    if (screen == SCR_HOME) drawHome();
    else drawEditor();
    drawCursor();
}

/* ---------- PS2 System & DualShock Input ---------- */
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
    padPortOpen(0, 0, padBuf);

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

int main(int argc, char *argv[])
{
    struct padButtonStatus b;
    u32 old = 0;
    int analogAsked = 0;
    (void)argc;
    (void)argv;
    initSystem();

    for (;;) {
        u32 down = 0, hit;
        float vx = 0.0f, vy = 0.0f;
        int st = padGetState(0, 0);

        if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) {
            if (!analogAsked) {
                padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
                analogAsked = 1;
            } else if (padRead(0, 0, &b) != 0) {
                down = 0xffffu ^ b.btns;
                if ((b.mode >> 4) == 0x7) {
                    if (b.ljoy_h < 64) vx = -1.0f;
                    else if (b.ljoy_h > 192) vx = 1.0f;
                    if (b.ljoy_v < 64) vy = -1.0f;
                    else if (b.ljoy_v > 192) vy = 1.0f;
                }
                if (down & PAD_LEFT) vx = -1.0f;
                if (down & PAD_RIGHT) vx = 1.0f;
                if (down & PAD_UP) vy = -1.0f;
                if (down & PAD_DOWN) vy = 1.0f;
            }
        }

        hit = down & ~old;
        old = down;

        curX += vx * 4.5f;
        curY += vy * 4.5f;
        if (curX < 4.0f) curX = 4.0f;
        if (curX > 624.0f) curX = 624.0f;
        if (curY < 4.0f) curY = 4.0f;
        if (curY > 432.0f) curY = 432.0f;

        if (hit & PAD_CROSS) {
            handleClick();
        }

        if (screen == SCR_EDITOR) {
            stepVM();
        }

        draw();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
