/* SCRATCH MINI ENGINE v2 (NO SAVE) - PS2 gsKit + libpad
   Left stick / D-Pad moves virtual cursor, CROSS (X) clicks/selects.
   Includes Scratch-like motion/sensing/control blocks, joystick-driven sprite motion,
   and full-screen stage mode. Everything lives in RAM and resets on reboot. */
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

#define MAX_BLOCKS   20
#define BASE_AX1     230.0f
#define BASE_AY1     76.0f
#define BASE_AX2     616.0f
#define BASE_AY2     412.0f

enum {
    BLK_MOVE_RX = 0,   /* change X by +10 */
    BLK_MOVE_LX,       /* change X by -10 */
    BLK_MOVE_DY,       /* change Y by +10 */
    BLK_MOVE_UY,       /* change Y by -10 */
    BLK_STICK_STEP,    /* move sprite by joystick/dpad every tick */
    BLK_BOUNCE,        /* if on edge, bounce */
    BLK_IF_X_PRESSED,  /* if X held, step forward */
    BLK_IF_SQ_PRESSED, /* if SQUARE held, step faster */
    BLK_WAIT_SHORT,    /* wait short frames */
    BLK_COUNT
};

enum { SCR_HOME = 0, SCR_EDITOR };

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));

static int screen = SCR_HOME;
static float curX = 320.0f;
static float curY = 224.0f;

/* Live analog/digital pad state for Scratch sensing blocks */
static float stickX = 0.0f;
static float stickY = 0.0f;
static int btnXHeld = 0;
static int btnSqHeld = 0;
static int btnTriHeld = 0;
static int btnCirHeld = 0;

/* Sprite state (in RAM only) */
static float spX = 415.0f;
static float spY = 235.0f;
static float spVx = 2.5f;
static float spVy = 2.0f;
static int spSize = 20;
static int spVisible = 1;

/* Full-screen stage toggle */
static int fullScreenStage = 0;

/* Program blocks in RAM only */
static int prog[MAX_BLOCKS];
static int progLen = 0;
static int running = 0;
static int pc = 0;
static int stepTick = 0;
static int waitFrames = 0;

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

/* ---------- Active Stage Bounds (Normal vs Full-Screen) ---------- */
static void getStageRect(float *x1, float *y1, float *x2, float *y2)
{
    if (fullScreenStage) {
        *x1 = 12.0f;
        *y1 = 56.0f;
        *x2 = 628.0f;
        *y2 = 434.0f;
    } else {
        *x1 = BASE_AX1;
        *y1 = BASE_AY1;
        *x2 = BASE_AX2;
        *y2 = BASE_AY2;
    }
}

static void clampSpriteToStage(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    if (spX < x1) spX = x1;
    if (spY < y1) spY = y1;
    if (spX > x2 - (float)spSize) spX = x2 - (float)spSize;
    if (spY > y2 - (float)spSize) spY = y2 - (float)spSize;
}

/* ---------- Scratch-like Basic API Functions ---------- */
static void spChangeX(float dx)
{
    spX += dx;
    if (dx > 0.0f) spVx = 2.5f;
    else if (dx < 0.0f) spVx = -2.5f;
    clampSpriteToStage();
}

static void spChangeY(float dy)
{
    spY += dy;
    if (dy > 0.0f) spVy = 2.0f;
    else if (dy < 0.0f) spVy = -2.0f;
    clampSpriteToStage();
}

static void spMoveByStick(float speed)
{
    float mx = stickX;
    float my = stickY;
    if (mx != 0.0f && my != 0.0f) {
        mx *= 0.7071f;
        my *= 0.7071f;
    }
    if (mx != 0.0f) spVx = (mx > 0.0f) ? speed : -speed;
    if (my != 0.0f) spVy = (my > 0.0f) ? speed : -speed;
    spX += mx * speed;
    spY += my * speed;
    clampSpriteToStage();
}

static void spIfOnEdgeBounce(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    if (spX <= x1) {
        spX = x1;
        if (spVx < 0.0f) spVx = -spVx;
    } else if (spX >= x2 - (float)spSize) {
        spX = x2 - (float)spSize;
        if (spVx > 0.0f) spVx = -spVx;
    }
    if (spY <= y1) {
        spY = y1;
        if (spVy < 0.0f) spVy = -spVy;
    } else if (spY >= y2 - (float)spSize) {
        spY = y2 - (float)spSize;
        if (spVy > 0.0f) spVy = -spVy;
    }
}

static int isKeyPressed(int buttonMask)
{
    if (buttonMask == PAD_CROSS) return btnXHeld;
    if (buttonMask == PAD_SQUARE) return btnSqHeld;
    if (buttonMask == PAD_TRIANGLE) return btnTriHeld;
    if (buttonMask == PAD_CIRCLE) return btnCirHeld;
    return 0;
}

/* ---------- Blocks Metadata & VM Execution ---------- */
static const char *blkLabel(int id)
{
    switch (id) {
        case BLK_MOVE_RX:       return "X +10";
        case BLK_MOVE_LX:       return "X -10";
        case BLK_MOVE_DY:       return "Y +10";
        case BLK_MOVE_UY:       return "Y -10";
        case BLK_STICK_STEP:    return "STICK MOVE";
        case BLK_BOUNCE:        return "BOUNCE EDGE";
        case BLK_IF_X_PRESSED:  return "IF X STEP";
        case BLK_IF_SQ_PRESSED: return "IF SQ BOOST";
        case BLK_WAIT_SHORT:    return "WAIT 6F";
        default:                return "BLOCK";
    }
}

static void blkColor(int id, int *r, int *g, int *b)
{
    switch (id) {
        case BLK_MOVE_RX:
        case BLK_MOVE_LX:
        case BLK_MOVE_DY:
        case BLK_MOVE_UY:
        case BLK_STICK_STEP:
        case BLK_BOUNCE:        *r = 60;  *g = 150; *b = 255; break;
        case BLK_IF_X_PRESSED:
        case BLK_IF_SQ_PRESSED: *r = 225; *g = 150; *b = 45;  break;
        case BLK_WAIT_SHORT:    *r = 210; *g = 110; *b = 60;  break;
        default:                *r = 120; *g = 120; *b = 120; break;
    }
}

static void resetNewProject(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    spX = (x1 + x2) * 0.5f - (float)spSize * 0.5f;
    spY = (y1 + y2) * 0.5f - (float)spSize * 0.5f;
    spVx = 2.5f;
    spVy = 2.0f;
    spVisible = 1;
    progLen = 0;
    running = 0;
    pc = 0;
    stepTick = 0;
    waitFrames = 0;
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
        spChangeX(10.0f);
    } else if (blkId == BLK_MOVE_LX) {
        spChangeX(-10.0f);
    } else if (blkId == BLK_MOVE_DY) {
        spChangeY(10.0f);
    } else if (blkId == BLK_MOVE_UY) {
        spChangeY(-10.0f);
    } else if (blkId == BLK_STICK_STEP) {
        spMoveByStick(3.2f);
    } else if (blkId == BLK_BOUNCE) {
        spIfOnEdgeBounce();
    } else if (blkId == BLK_IF_X_PRESSED) {
        if (isKeyPressed(PAD_CROSS)) {
            spX += spVx * 2.0f;
            spY += spVy * 2.0f;
            clampSpriteToStage();
        }
    } else if (blkId == BLK_IF_SQ_PRESSED) {
        if (isKeyPressed(PAD_SQUARE)) {
            spMoveByStick(6.0f);
            spIfOnEdgeBounce();
        }
    } else if (blkId == BLK_WAIT_SHORT) {
        waitFrames = 6;
    }
}

static void stepVM(void)
{
    if (!running || progLen <= 0) {
        running = 0;
        return;
    }
    if (waitFrames > 0) {
        waitFrames--;
        return;
    }
    stepTick++;
    if (stepTick >= 4) {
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

static void toggleFullScreenStage(void)
{
    fullScreenStage = !fullScreenStage;
    clampSpriteToStage();
}

static void handleClick(void)
{
    if (screen == SCR_HOME) {
        if (hitRect(180.0f, 200.0f, 280.0f, 54.0f)) {
            fullScreenStage = 0;
            resetNewProject();
            screen = SCR_EDITOR;
        }
        return;
    }

    if (screen == SCR_EDITOR) {
        /* FULL / WIN button in top bar */
        if (hitRect(360.0f, 16.0f, 146.0f, 34.0f)) {
            toggleFullScreenStage();
            return;
        }

        if (fullScreenStage) {
            /* In full-screen stage mode, allow quick RUN/STOP and EXIT FULL */
            if (hitRect(16.0f, 16.0f, 110.0f, 34.0f)) {
                running = !running;
                if (running && progLen > 0) pc = 0;
                return;
            }
            if (hitRect(516.0f, 16.0f, 100.0f, 34.0f)) {
                running = 0;
                fullScreenStage = 0;
                screen = SCR_HOME;
                return;
            }
            return;
        }

        {
            int i;
            for (i = 0; i < BLK_COUNT; i++) {
                float by = 72.0f + (float)i * 21.0f;
                if (hitRect(16.0f, by, 196.0f, 18.0f)) {
                    addBlock(i);
                    return;
                }
            }

            for (i = 0; i < progLen; i++) {
                float sy = 266.0f + (float)i * 15.0f;
                if (sy + 13.0f < 432.0f && hitRect(16.0f, sy, 196.0f, 13.0f)) {
                    int j;
                    for (j = i; j < progLen - 1; j++) prog[j] = prog[j + 1];
                    progLen--;
                    if (pc >= progLen) pc = 0;
                    return;
                }
            }
        }

        if (hitRect(16.0f, 16.0f, 110.0f, 34.0f)) {
            running = !running;
            if (running && progLen > 0) pc = 0;
            return;
        }
        if (hitRect(136.0f, 16.0f, 110.0f, 34.0f)) {
            progLen = 0;
            running = 0;
            pc = 0;
            waitFrames = 0;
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
        if (hitRect(16.0f, 16.0f, 110.0f, 34.0f) ||
            hitRect(360.0f, 16.0f, 146.0f, 34.0f) ||
            hitRect(516.0f, 16.0f, 100.0f, 34.0f)) overClick = 1;
        if (!fullScreenStage) {
            int i;
            if (hitRect(136.0f, 16.0f, 110.0f, 34.0f)) overClick = 1;
            for (i = 0; i < BLK_COUNT; i++) {
                if (hitRect(16.0f, 72.0f + (float)i * 21.0f, 196.0f, 18.0f)) overClick = 1;
            }
        }
    }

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

    block25D(180.0f, 200.0f, 280.0f, 54.0f, hov ? 6.0f : 4.0f,
             hov ? 90 : 45, hov ? 210 : 140, hov ? 130 : 230);
    center(217.0f, 5.0f, "NEW PROJECT", 255, 255, 255);
}

static void drawEditor(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);

    /* Top control bar */
    box(16.0f, 16.0f, 110.0f, 34.0f, running ? 220 : 50, running ? 80 : 185, 95);
    text(36.0f, 26.0f, 3.5f, running ? "STOP" : "RUN", 255, 255, 255);

    if (!fullScreenStage) {
        box(136.0f, 16.0f, 110.0f, 34.0f, 170, 95, 45);
        text(154.0f, 26.0f, 3.5f, "CLEAR", 255, 255, 255);
        text(260.0f, 26.0f, 2.5f, "NO SAVE", 255, 140, 150);
    } else {
        text(142.0f, 26.0f, 2.5f, btnXHeld ? "X:ON" : "X:OFF", 120, 240, 255);
        text(244.0f, 26.0f, 2.5f, btnSqHeld ? "SQ:ON" : "SQ:OFF", 255, 210, 90);
    }

    box(360.0f, 16.0f, 146.0f, 34.0f, fullScreenStage ? 55 : 70, fullScreenStage ? 165 : 115, fullScreenStage ? 135 : 195);
    text(372.0f, 26.0f, 3.0f, fullScreenStage ? "EXIT FULL" : "FULLSCREEN", 255, 255, 255);

    box(516.0f, 16.0f, 100.0f, 34.0f, 75, 75, 110);
    text(538.0f, 26.0f, 3.5f, "BACK", 255, 255, 255);

    if (!fullScreenStage) {
        int i;
        text(16.0f, 56.0f, 2.5f, "BLOCKS (X ADD)", 170, 210, 255);
        for (i = 0; i < BLK_COUNT; i++) {
            float by = 72.0f + (float)i * 21.0f;
            int r, g, b;
            int hov = hitRect(16.0f, by, 196.0f, 18.0f);
            blkColor(i, &r, &g, &b);
            block25D(16.0f, by, 196.0f, 18.0f, hov ? 3.0f : 2.0f,
                     hov ? r + 30 : r, hov ? g + 30 : g, hov ? b + 30 : b);
            text(22.0f, by + 5.0f, 2.0f, blkLabel(i), 255, 255, 255);
        }

        text(16.0f, 264.0f, 2.0f, "SCRIPT (X DEL)", 255, 215, 90);
        for (i = 0; i < progLen; i++) {
            float sy = 266.0f + (float)i * 15.0f;
            int r, g, b;
            if (sy + 13.0f >= 432.0f) break;
            blkColor(prog[i], &r, &g, &b);
            if (running && i == (pc > 0 ? pc - 1 : 0)) {
                box(13.0f, sy - 1.0f, 202.0f, 14.0f, 255, 240, 110);
            }
            box(16.0f, sy, 196.0f, 12.0f, r, g, b);
            text(22.0f, sy + 3.0f, 1.8f, blkLabel(prog[i]), 255, 255, 255);
        }
    }

    /* Stage / Arena */
    box(x1 - 3.0f, y1 - 3.0f, x2 - x1 + 6.0f, y2 - y1 + 6.0f, 45, 55, 95);
    box(x1, y1, x2 - x1, y2 - y1, 14, 18, 34);
    text(x1 + 8.0f, y1 + 8.0f, 2.5f, fullScreenStage ? "FULLSCREEN STAGE" : "STAGE", 120, 150, 190);

    if (spVisible) {
        block25D(spX, spY, (float)spSize, (float)spSize, 6.0f, 80, 225, 255);
    }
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
        int st = padGetState(0, 0);

        stickX = 0.0f;
        stickY = 0.0f;

        if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) {
            if (!analogAsked) {
                padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
                analogAsked = 1;
            } else if (padRead(0, 0, &b) != 0) {
                down = 0xffffu ^ b.btns;
                if ((b.mode >> 4) == 0x7) {
                    if (b.ljoy_h < 64) stickX = -1.0f;
                    else if (b.ljoy_h > 192) stickX = 1.0f;
                    if (b.ljoy_v < 64) stickY = -1.0f;
                    else if (b.ljoy_v > 192) stickY = 1.0f;
                }
                if (down & PAD_LEFT) stickX = -1.0f;
                if (down & PAD_RIGHT) stickX = 1.0f;
                if (down & PAD_UP) stickY = -1.0f;
                if (down & PAD_DOWN) stickY = 1.0f;
            }
        }

        btnXHeld = (down & PAD_CROSS) != 0;
        btnSqHeld = (down & PAD_SQUARE) != 0;
        btnTriHeld = (down & PAD_TRIANGLE) != 0;
        btnCirHeld = (down & PAD_CIRCLE) != 0;

        hit = down & ~old;
        old = down;

        /* Move virtual cursor with stick / d-pad when not running STICK MOVE in fullscreen */
        if (!(running && fullScreenStage)) {
            curX += stickX * 4.5f;
            curY += stickY * 4.5f;
            if (curX < 4.0f) curX = 4.0f;
            if (curX > 624.0f) curX = 624.0f;
            if (curY < 4.0f) curY = 4.0f;
            if (curY > 432.0f) curY = 432.0f;
        }

        if (hit & PAD_CROSS) {
            handleClick();
        }

        /* Quick shortcut: SELECT toggles Fullscreen Stage in editor */
        if (screen == SCR_EDITOR && (hit & PAD_SELECT)) {
            toggleFullScreenStage();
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
