/* SCRATCH MINI ENGINE v12 SAVE & LOAD + HOME MENU - PS2 gsKit + libpad
   - Home screen has TWO choices: NEW PROJECT and LOAD PROJECT.
   - Save & Load project blocks, sprite state, score & timer to memory card (mc0:/SCRATCH_MINI/PROJ1.SAV)
     or USB mass storage (mass:/SCRATCH_MINI/PROJ1.SAV) with fallback to RAM slot if no media is ready.
   - Left Analog Stick moves virtual cursor; X selects/clicks; TRIANGLE undoes/pops last block.
   - D-Pad (Up/Down/Left/Right) navigates palette & pages; L1/R1 switch category pages directly.
   - HELP button in editor toggles an instant block guide card explaining the selected/hovered block. */
#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <iopcontrol.h>
#include <loadfile.h>
#include <libpad.h>
#include <libmc.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>

#define MAX_BLOCKS   48
#define MAX_TRAIL    32
#define MAX_CLONES   8
#define BASE_AX1     232.0f
#define BASE_AY1     76.0f
#define BASE_AX2     616.0f
#define BASE_AY2     412.0f
#define PAGE_SIZE    16
#define MAX_CANVAS   256
#define SAVE_MAGIC_V1 0x53435231u /* "SCR1" */
#define SAVE_MAGIC    0x53435232u /* "SCR2" */

enum {
    /* 1) MOTION (Blue) */
    BLK_MOVE_10 = 0,     /* MOVE 10 */
    BLK_MOVE_BACK,       /* MOVE -10 */
    BLK_DASH_24,         /* DASH 24 */
    BLK_TURN_CW,         /* TURN R 90 */
    BLK_TURN_CCW,        /* TURN L 90 */
    BLK_POINT_R,         /* POINT 0 */
    BLK_POINT_U,         /* POINT UP */
    BLK_POINT_CURSOR,    /* POINT CUR */
    BLK_GOTO_CENTER,     /* GO CENTER */
    BLK_GOTO_RAND,       /* GO RANDOM */
    BLK_GOTO_CURSOR,     /* GO CURSOR */
    BLK_CHANGE_X,        /* CHG X +10 */
    BLK_CHANGE_Y,        /* CHG Y +10 */
    BLK_SET_X0,          /* SET X 0 */
    BLK_SET_Y0,          /* SET Y 0 */
    BLK_BOUNCE_EDGE,     /* EDGE BOUNCE */

    /* 2) LOOKS (Purple) */
    BLK_SAY_HELLO,       /* SAY HELLO */
    BLK_SAY_SCORE,       /* SAY SCORE */
    BLK_SAY_CLEAR,       /* CLEAR SAY */
    BLK_NEXT_COSTUME,    /* NEXT COST */
    BLK_NEXT_COLOR,      /* CHG COLOR */
    BLK_RAND_COLOR,      /* RAND COLOR */
    BLK_SIZE_UP,         /* SIZE +4 */
    BLK_SIZE_DOWN,       /* SIZE -4 */
    BLK_SIZE_100,        /* SIZE 100% */
    BLK_SHOW,            /* SHOW */
    BLK_HIDE,            /* HIDE */
    BLK_TOGGLE_VIS,      /* SHOW/HIDE */

    /* 3) PEN & FX (Teal / Pink) */
    BLK_PEN_DOWN,        /* PEN DOWN */
    BLK_PEN_UP,          /* PEN UP */
    BLK_PEN_CLEAR,       /* ERASE ALL */
    BLK_STAMP,           /* STAMP */
    BLK_FX_FLASH,        /* FX FLASH */
    BLK_FX_SHAKE,        /* FX SHAKE */

    /* 4) EVENTS & DUALSHOCK BUTTONS (Gold) */
    BLK_IF_X,            /* WHEN X */
    BLK_IF_SQ,           /* WHEN SQ */
    BLK_IF_TRI,          /* WHEN TRI */
    BLK_IF_CIR,          /* WHEN CIR */
    BLK_IF_L1,           /* WHEN L1 */
    BLK_IF_R1,           /* WHEN R1 */
    BLK_IF_L2,           /* WHEN L2 */
    BLK_IF_R2,           /* WHEN R2 */
    BLK_IF_UP,           /* WHEN UP */
    BLK_IF_DOWN,         /* WHEN DOWN */
    BLK_IF_LEFT,         /* WHEN LEFT */
    BLK_IF_RIGHT,        /* WHEN RIGHT */
    BLK_STICK_CTRL,      /* STICK MOVE */
    BLK_BROADCAST,       /* BROADCAST */

    /* 5) CONTROL, SENSING, OPERATORS & VARIABLES (Orange / Green) */
    BLK_IF_COND,         /* IF <COND> */
    BLK_END,             /* END */
    BLK_WAIT_6F,         /* WAIT 0.1S */
    BLK_WAIT_20F,        /* WAIT 0.3S */
    BLK_REPEAT_3,        /* REPEAT 3 */
    BLK_SPIN_4,          /* SPIN 4X */
    BLK_CLONE_BURST,     /* CREATE CLONE */
    BLK_VAR_INC,         /* SCORE +1 */
    BLK_VAR_DEC,         /* SCORE -1 */
    BLK_VAR_ZERO,        /* SET SCORE 0 */
    BLK_TIMER_RESET,     /* RESET TIMER */
    BLK_STOP_ALL,        /* STOP ALL */

    BLK_COUNT
};

enum {
    COND_EDGE = 0,       /* TOUCHING EDGE */
    COND_CURSOR,         /* TOUCHING CURSOR */
    COND_COLOR_CHG,      /* COLOR CHANGED */
    COND_SIZE_BIG,       /* SIZE >= 32 */
    COND_SIZE_SMALL,     /* SIZE <= 14 */
    COND_HIDDEN,         /* IS HIDDEN */
    COND_SCORE_5,        /* SCORE >= 5 */
    COND_SCORE_EVEN,     /* SCORE EVEN */
    COND_TIMER_3,        /* TIMER >= 3S */
    COND_STICK_MOVED,    /* STICK ACTIVE */
    COND_CANVAS,         /* TOUCHING DRAW */
    COND_COUNT
};

enum {
    ACT_MOVE_10 = 0,
    ACT_MOVE_BACK,
    ACT_DASH_24,
    ACT_TURN_CW,
    ACT_TURN_CCW,
    ACT_POINT_CURSOR,
    ACT_NEXT_COSTUME,
    ACT_NEXT_COLOR,
    ACT_RAND_COLOR,
    ACT_SIZE_UP,
    ACT_SIZE_DOWN,
    ACT_SIZE_100,
    ACT_TOGGLE_VIS,
    ACT_GOTO_CENTER,
    ACT_GOTO_RAND,
    ACT_GOTO_CURSOR,
    ACT_STAMP,
    ACT_FX_SHAKE,
    ACT_VAR_INC,
    ACT_VAR_ZERO,
    ACT_CLONE_BURST,
    ACT_STOP_ALL,
    ACT_COUNT
};

enum { SCR_HOME = 0, SCR_EDITOR };
enum { PICK_NONE = 0, PICK_BTN_ACT, PICK_IF_COND, PICK_IF_ACT };

typedef struct {
    int blkId;
    int triggerMask;
    int condId;
    int actId;
} ProgNode;

typedef struct {
    float x, y;
    int colorIdx;
    int size;
    int active;
} CanvasDot;

typedef struct {
    unsigned int magic;
    int progLen;
    ProgNode prog[MAX_BLOCKS];
    float spX;
    float spY;
    int spDir;
    int spCostume;
    int spSize;
    int spVisible;
    int spColorIdx;
    int varScore;
    int timerFrames;
    int penDown;
    int canvasCount;
    CanvasDot canvas[MAX_CANVAS];
} SaveBlob;

typedef struct {
    float x, y;
    int colorIdx;
    int size;
    int costume;
    int active;
} TrailPoint;

typedef struct {
    float x, y, vx, vy;
    int colorIdx;
    int life;
} CloneParticle;

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));
static int mcReady = 0;

static int screen = SCR_HOME;
static int pickerMode = PICK_NONE;
static int helpOpen = 0;
static int pendingTriggerBlk = BLK_IF_X;
static int pendingTriggerMask = PAD_CROSS;
static int pendingCond = COND_EDGE;
static int palettePage = 0;

static float curX = 320.0f;
static float curY = 224.0f;

static float stickX = 0.0f;
static float stickY = 0.0f;
static u32 heldButtons = 0;

static int selectedBlk = 0;
static int rngSeed = 4242;

/* Sprite state */
static float spX = 415.0f;
static float spY = 235.0f;
static float spVx = 2.5f;
static float spVy = 2.0f;
static int spDir = 0;      /* 0=right, 1=down, 2=left, 3=up */
static int spCostume = 0;  /* 0=box, 1=diamond, 2=cross, 3=ship */
static int spSize = 20;
static int spVisible = 1;
static int spColorIdx = 0;
static int lastTrackedColor = 0;

/* Scratch Variables, Timer, Say Bubble, Pen & FX */
static int varScore = 0;
static int timerFrames = 0;
static int sayMode = 0;    /* 0=none, 1=HELLO, 2=SCORE, 3=EVENT! */
static int sayTimer = 0;
static int penDown = 0;
static int flashFrames = 0;
static int shakeFrames = 0;
static int fullScreenStage = 0;

/* Status feedback & RAM fallback slot */
static char statusMsg[32] = "";
static int statusTimer = 0;
static SaveBlob ramBackup;
static int hasRamBackup = 0;

static TrailPoint trail[MAX_TRAIL];
static int trailHead = 0;
static CloneParticle clones[MAX_CLONES];
static CanvasDot canvasDots[MAX_CANVAS];
static int canvasHead = 0;
static int canvasCount = 0;
static int drawMode = 0;      /* 0=normal editor/stage, 1=freehand canvas draw mode */
static int eraserMode = 0;    /* 0=brush, 1=eraser */
static int drawColorIdx = 0;  /* 0..5 */
static int brushSize = 6;     /* 4..14 */

/* Program blocks in RAM */
static ProgNode prog[MAX_BLOCKS];
static int progLen = 0;
static int running = 0;
static int pc = 0;
static int stepTick = 0;
static int waitFrames = 0;

/* ---------- Helpers ---------- */
static void setStatus(const char *msg, int frames)
{
    snprintf(statusMsg, sizeof(statusMsg), "%s", msg);
    statusTimer = frames;
}

static int nextRand(int maxVal)
{
    if (maxVal <= 0) return 0;
    rngSeed = (rngSeed * 1103515245 + 12345) & 0x7fffffff;
    return (rngSeed >> 8) % maxVal;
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

static void drawGlyphRaw(float x, float y, float s, const char *t, int r, int g, int b)
{
    for (; *t; t++, x += 4.2f * s) {
        int bits = 0, i;
        if (*t >= 'A' && *t <= 'Z') bits = AZ[*t - 'A'];
        else if (*t >= '0' && *t <= '9') bits = NUM[*t - '0'];
        else if (*t == '-') bits = 000700;
        else if (*t == '+') bits = 027200;
        else if (*t == ':') bits = 002020;
        else if (*t == '/') bits = 011244;
        else if (*t == '>') bits = 042124;
        else if (*t == '<') bits = 012421;
        else if (*t == '=') bits = 007070;
        else if (*t == '%') bits = 051245;
        else if (*t == '!') bits = 022202;
        for (i = 0; i < 15; i++)
            if (bits & (1 << (14 - i)))
                box(x + (float)(i % 3) * s, y + (float)(i / 3) * s, s + 0.35f, s + 0.35f, r, g, b);
    }
}

static void text(float x, float y, float s, const char *t, int r, int g, int b)
{
    float scale = (s < 2.15f) ? 2.15f : s;
    drawGlyphRaw(x - 1.0f, y, scale, t, 4, 6, 12);
    drawGlyphRaw(x + 1.0f, y, scale, t, 4, 6, 12);
    drawGlyphRaw(x, y - 1.0f, scale, t, 4, 6, 12);
    drawGlyphRaw(x, y + 1.0f, scale, t, 4, 6, 12);
    drawGlyphRaw(x, y, scale, t, r, g, b);
}

static void center(float y, float s, const char *t, int r, int g, int b)
{
    int n = 0;
    while (t[n]) n++;
    text(320.0f - ((float)n * 4.0f - 1.0f) * s / 2.0f, y, s, t, r, g, b);
}

/* ---------- Stage & Pen Helpers ---------- */
static void getStageRect(float *x1, float *y1, float *x2, float *y2)
{
    float sx = 0.0f, sy = 0.0f;
    if (shakeFrames > 0) {
        sx = (shakeFrames % 2 == 0) ? 4.0f : -4.0f;
        sy = ((shakeFrames / 2) % 2 == 0) ? 3.0f : -3.0f;
    }
    if (fullScreenStage) {
        *x1 = 12.0f + sx;
        *y1 = 56.0f + sy;
        *x2 = 628.0f + sx;
        *y2 = 434.0f + sy;
    } else {
        *x1 = BASE_AX1 + sx;
        *y1 = BASE_AY1 + sy;
        *x2 = BASE_AX2 + sx;
        *y2 = BASE_AY2 + sy;
    }
}

static void recordPenStamp(int forceStamp)
{
    if (!penDown && !forceStamp) return;
    trail[trailHead].x = spX;
    trail[trailHead].y = spY;
    trail[trailHead].colorIdx = spColorIdx;
    trail[trailHead].size = forceStamp ? spSize : 6;
    trail[trailHead].costume = forceStamp ? spCostume : 0;
    trail[trailHead].active = 1;
    trailHead = (trailHead + 1) % MAX_TRAIL;
}

static void clearPenTrail(void)
{
    int i;
    for (i = 0; i < MAX_TRAIL; i++) trail[i].active = 0;
    trailHead = 0;
}

static void clearCanvasStrokes(void)
{
    int i;
    for (i = 0; i < MAX_CANVAS; i++) canvasDots[i].active = 0;
    canvasHead = 0;
    canvasCount = 0;
}

static void paintCanvasAt(float x, float y, int erase)
{
    float x1, y1, x2, y2;
    int i;
    getStageRect(&x1, &y1, &x2, &y2);
    if (x < x1 || x > x2 || y < y1 || y > y2) return;

    if (erase) {
        float rad = (float)(brushSize + 6);
        for (i = 0; i < MAX_CANVAS; i++) {
            if (canvasDots[i].active) {
                float dx = canvasDots[i].x - x;
                float dy = canvasDots[i].y - y;
                if (dx * dx + dy * dy <= rad * rad) {
                    canvasDots[i].active = 0;
                }
            }
        }
        return;
    }

    canvasDots[canvasHead].x = x;
    canvasDots[canvasHead].y = y;
    canvasDots[canvasHead].colorIdx = drawColorIdx;
    canvasDots[canvasHead].size = brushSize;
    canvasDots[canvasHead].active = 1;
    canvasHead = (canvasHead + 1) % MAX_CANVAS;
    if (canvasCount < MAX_CANVAS) canvasCount++;
}

static void clampSpriteToStage(void)
{
    float x1, y1, x2, y2;
    if (spSize < 10) spSize = 10;
    if (spSize > 64) spSize = 64;
    getStageRect(&x1, &y1, &x2, &y2);
    if (spX < x1) spX = x1;
    if (spY < y1) spY = y1;
    if (spX > x2 - (float)spSize) spX = x2 - (float)spSize;
    if (spY > y2 - (float)spSize) spY = y2 - (float)spSize;
}

/* ---------- Scratch API Actions ---------- */
static void spChangeX(float dx)
{
    spX += dx;
    if (dx > 0.0f) { spVx = 2.5f; spDir = 0; }
    else if (dx < 0.0f) { spVx = -2.5f; spDir = 2; }
    clampSpriteToStage();
    recordPenStamp(0);
}

static void spChangeY(float dy)
{
    spY += dy;
    if (dy > 0.0f) { spVy = 2.0f; spDir = 1; }
    else if (dy < 0.0f) { spVy = -2.0f; spDir = 3; }
    clampSpriteToStage();
    recordPenStamp(0);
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
    if (mx != 0.0f || my != 0.0f) recordPenStamp(0);
}

static void spStepDirection(float dist)
{
    int d = spDir % 4;
    if (d < 0) d += 4;
    if (d == 0) { spX += dist; spVx = 2.5f; }
    else if (d == 1) { spY += dist; spVy = 2.0f; }
    else if (d == 2) { spX -= dist; spVx = -2.5f; }
    else { spY -= dist; spVy = -2.0f; }
    clampSpriteToStage();
    recordPenStamp(0);
}

static void spTurnCW(void) { spDir = (spDir + 1) % 4; }
static void spTurnCCW(void) { spDir = (spDir + 3) % 4; }

static void spPointTowardsCursor(void)
{
    float dx = curX - (spX + (float)spSize * 0.5f);
    float dy = curY - (spY + (float)spSize * 0.5f);
    if (dx * dx >= dy * dy) spDir = (dx >= 0.0f) ? 0 : 2;
    else spDir = (dy >= 0.0f) ? 1 : 3;
}

static void spGoCenter(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    spX = (x1 + x2) * 0.5f - (float)spSize * 0.5f;
    spY = (y1 + y2) * 0.5f - (float)spSize * 0.5f;
    clampSpriteToStage();
    recordPenStamp(0);
}

static void spGoRandom(void)
{
    float x1, y1, x2, y2;
    int spanX, spanY;
    getStageRect(&x1, &y1, &x2, &y2);
    spanX = (int)(x2 - x1) - spSize;
    spanY = (int)(y2 - y1) - spSize;
    if (spanX < 1) spanX = 1;
    if (spanY < 1) spanY = 1;
    spX = x1 + (float)nextRand(spanX);
    spY = y1 + (float)nextRand(spanY);
    clampSpriteToStage();
    recordPenStamp(0);
}

static void spGoCursor(void)
{
    spX = curX - (float)spSize * 0.5f;
    spY = curY - (float)spSize * 0.5f;
    clampSpriteToStage();
    recordPenStamp(0);
}

static void spNextColor(void) { spColorIdx = (spColorIdx + 1) % 6; }

static void spRandColor(void)
{
    int n = nextRand(6);
    if (n == spColorIdx) n = (spColorIdx + 1) % 6;
    spColorIdx = n;
}

static void spChangeSize(int delta)
{
    spSize += delta;
    clampSpriteToStage();
}

static void spSetSize(int sz)
{
    spSize = sz;
    clampSpriteToStage();
}

static void spIfOnEdgeBounce(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    if (spX <= x1) {
        spX = x1;
        if (spDir == 2) spDir = 0;
        if (spVx < 0.0f) spVx = -spVx;
    } else if (spX >= x2 - (float)spSize) {
        spX = x2 - (float)spSize;
        if (spDir == 0) spDir = 2;
        if (spVx > 0.0f) spVx = -spVx;
    }
    if (spY <= y1) {
        spY = y1;
        if (spDir == 3) spDir = 1;
        if (spVy < 0.0f) spVy = -spVy;
    } else if (spY >= y2 - (float)spSize) {
        spY = y2 - (float)spSize;
        if (spDir == 1) spDir = 3;
        if (spVy > 0.0f) spVy = -spVy;
    }
}

static void spawnCloneBurst(void)
{
    int i;
    float dirs[4][2] = {{3.0f, 0.0f}, {-3.0f, 0.0f}, {0.0f, 3.0f}, {0.0f, -3.0f}};
    for (i = 0; i < 4; i++) {
        int slot = nextRand(MAX_CLONES);
        clones[slot].x = spX + (float)spSize * 0.25f;
        clones[slot].y = spY + (float)spSize * 0.25f;
        clones[slot].vx = dirs[i][0];
        clones[slot].vy = dirs[i][1];
        clones[slot].colorIdx = (spColorIdx + i) % 6;
        clones[slot].life = 28;
    }
}

static void updateClones(void)
{
    float x1, y1, x2, y2;
    int i;
    getStageRect(&x1, &y1, &x2, &y2);
    for (i = 0; i < MAX_CLONES; i++) {
        if (clones[i].life > 0) {
            clones[i].x += clones[i].vx;
            clones[i].y += clones[i].vy;
            clones[i].life--;
            if (clones[i].x < x1 || clones[i].x > x2 - 8.0f) clones[i].vx = -clones[i].vx;
            if (clones[i].y < y1 || clones[i].y > y2 - 8.0f) clones[i].vy = -clones[i].vy;
        }
    }
}

static int spTouchingStageEdge(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    if (spX <= x1 + 1.0f || spX >= x2 - (float)spSize - 1.0f) return 1;
    if (spY <= y1 + 1.0f || spY >= y2 - (float)spSize - 1.0f) return 1;
    return 0;
}

static int spTouchingCursor(void)
{
    return (curX + 10.0f >= spX && curX <= spX + (float)spSize &&
            curY + 10.0f >= spY && curY <= spY + (float)spSize) ? 1 : 0;
}

static int spTouchingCanvas(void)
{
    int i;
    float x1 = spX - 2.0f;
    float y1 = spY - 2.0f;
    float x2 = spX + (float)spSize + 2.0f;
    float y2 = spY + (float)spSize + 2.0f;
    if (!spVisible) return 0;
    for (i = 0; i < MAX_CANVAS; i++) {
        if (canvasDots[i].active) {
            float half = (float)canvasDots[i].size * 0.5f;
            float dx1 = canvasDots[i].x - half;
            float dy1 = canvasDots[i].y - half;
            float dx2 = canvasDots[i].x + half;
            float dy2 = canvasDots[i].y + half;
            if (dx2 >= x1 && dx1 <= x2 && dy2 >= y1 && dy1 <= y2) {
                return 1;
            }
        }
    }
    return 0;
}

static int isButtonTriggerBlk(int blkId, int *outMask)
{
    switch (blkId) {
        case BLK_IF_X:     *outMask = PAD_CROSS;    return 1;
        case BLK_IF_SQ:    *outMask = PAD_SQUARE;   return 1;
        case BLK_IF_TRI:   *outMask = PAD_TRIANGLE; return 1;
        case BLK_IF_CIR:   *outMask = PAD_CIRCLE;   return 1;
        case BLK_IF_L1:    *outMask = PAD_L1;       return 1;
        case BLK_IF_R1:    *outMask = PAD_R1;       return 1;
        case BLK_IF_L2:    *outMask = PAD_L2;       return 1;
        case BLK_IF_R2:    *outMask = PAD_R2;       return 1;
        case BLK_IF_UP:    *outMask = PAD_UP;       return 1;
        case BLK_IF_DOWN:  *outMask = PAD_DOWN;     return 1;
        case BLK_IF_LEFT:  *outMask = PAD_LEFT;     return 1;
        case BLK_IF_RIGHT: *outMask = PAD_RIGHT;    return 1;
        default:           *outMask = 0;            return 0;
    }
}

static int evalCondition(int condId)
{
    switch (condId) {
        case COND_EDGE:        return spTouchingStageEdge();
        case COND_CURSOR:      return spTouchingCursor();
        case COND_COLOR_CHG:
            if (spColorIdx != lastTrackedColor) {
                lastTrackedColor = spColorIdx;
                return 1;
            }
            return 0;
        case COND_SIZE_BIG:    return (spSize >= 32) ? 1 : 0;
        case COND_SIZE_SMALL:  return (spSize <= 14) ? 1 : 0;
        case COND_HIDDEN:      return (!spVisible) ? 1 : 0;
        case COND_SCORE_5:     return (varScore >= 5) ? 1 : 0;
        case COND_SCORE_EVEN:  return ((varScore % 2) == 0) ? 1 : 0;
        case COND_TIMER_3:     return (timerFrames >= 180) ? 1 : 0;
        case COND_STICK_MOVED: return (stickX != 0.0f || stickY != 0.0f) ? 1 : 0;
        case COND_CANVAS:      return spTouchingCanvas();
        default:               return 0;
    }
}

static void execSubAction(int actId)
{
    switch (actId) {
        case ACT_MOVE_10:      spStepDirection(10.0f); break;
        case ACT_MOVE_BACK:    spStepDirection(-10.0f); break;
        case ACT_DASH_24:      spStepDirection(24.0f); break;
        case ACT_TURN_CW:      spTurnCW(); break;
        case ACT_TURN_CCW:     spTurnCCW(); break;
        case ACT_POINT_CURSOR: spPointTowardsCursor(); break;
        case ACT_NEXT_COSTUME: spCostume = (spCostume + 1) % 4; break;
        case ACT_NEXT_COLOR:   spNextColor(); break;
        case ACT_RAND_COLOR:   spRandColor(); break;
        case ACT_SIZE_UP:      spChangeSize(4); break;
        case ACT_SIZE_DOWN:    spChangeSize(-4); break;
        case ACT_SIZE_100:     spSetSize(20); break;
        case ACT_TOGGLE_VIS:   spVisible = !spVisible; break;
        case ACT_GOTO_CENTER:  spGoCenter(); break;
        case ACT_GOTO_RAND:    spGoRandom(); break;
        case ACT_GOTO_CURSOR:  spGoCursor(); break;
        case ACT_STAMP:        recordPenStamp(1); break;
        case ACT_FX_SHAKE:     shakeFrames = 10; break;
        case ACT_VAR_INC:      varScore++; break;
        case ACT_VAR_ZERO:     varScore = 0; break;
        case ACT_CLONE_BURST:  spawnCloneBurst(); break;
        case ACT_STOP_ALL:     running = 0; break;
        default: break;
    }
}

/* ---------- Labels, Help Text & Scratch Palette Colors ---------- */
static const char *condLabel(int condId)
{
    switch (condId) {
        case COND_EDGE:        return "TOUCHING EDGE";
        case COND_CURSOR:      return "TOUCHING CUR";
        case COND_COLOR_CHG:   return "COLOR CHANGED";
        case COND_SIZE_BIG:    return "SIZE >= 32";
        case COND_SIZE_SMALL:  return "SIZE <= 14";
        case COND_HIDDEN:      return "IS HIDDEN";
        case COND_SCORE_5:     return "SCORE >= 5";
        case COND_SCORE_EVEN:  return "SCORE EVEN";
        case COND_TIMER_3:     return "TIMER >= 3S";
        case COND_STICK_MOVED: return "STICK ACTIVE";
        case COND_CANVAS:      return "TOUCHING DRAW";
        default:               return "COND";
    }
}

static const char *actLabel(int actId)
{
    switch (actId) {
        case ACT_MOVE_10:      return "MOVE 10";
        case ACT_MOVE_BACK:    return "MOVE -10";
        case ACT_DASH_24:      return "DASH 24";
        case ACT_TURN_CW:      return "TURN R 90";
        case ACT_TURN_CCW:     return "TURN L 90";
        case ACT_POINT_CURSOR: return "POINT CUR";
        case ACT_NEXT_COSTUME: return "NEXT COST";
        case ACT_NEXT_COLOR:   return "CHG COLOR";
        case ACT_RAND_COLOR:   return "RAND COLOR";
        case ACT_SIZE_UP:      return "SIZE +4";
        case ACT_SIZE_DOWN:    return "SIZE -4";
        case ACT_SIZE_100:     return "SIZE 100%";
        case ACT_TOGGLE_VIS:   return "SHOW/HIDE";
        case ACT_GOTO_CENTER:  return "GO CENTER";
        case ACT_GOTO_RAND:    return "GO RANDOM";
        case ACT_GOTO_CURSOR:  return "GO CURSOR";
        case ACT_STAMP:        return "STAMP";
        case ACT_FX_SHAKE:     return "FX SHAKE";
        case ACT_VAR_INC:      return "SCORE +1";
        case ACT_VAR_ZERO:     return "SET SCORE 0";
        case ACT_CLONE_BURST:  return "CREATE CLONE";
        case ACT_STOP_ALL:     return "STOP ALL";
        default:               return "ACTION";
    }
}

static const char *blkLabel(int id)
{
    switch (id) {
        case BLK_MOVE_10:      return "MOVE 10";
        case BLK_MOVE_BACK:    return "MOVE -10";
        case BLK_DASH_24:      return "DASH 24";
        case BLK_TURN_CW:      return "TURN R 90";
        case BLK_TURN_CCW:     return "TURN L 90";
        case BLK_POINT_R:      return "POINT 0";
        case BLK_POINT_U:      return "POINT UP";
        case BLK_POINT_CURSOR: return "POINT CUR";
        case BLK_GOTO_CENTER:  return "GO CENTER";
        case BLK_GOTO_RAND:    return "GO RANDOM";
        case BLK_GOTO_CURSOR:  return "GO CURSOR";
        case BLK_CHANGE_X:     return "CHG X +10";
        case BLK_CHANGE_Y:     return "CHG Y +10";
        case BLK_SET_X0:       return "SET X 0";
        case BLK_SET_Y0:       return "SET Y 0";
        case BLK_BOUNCE_EDGE:  return "EDGE BOUNCE";

        case BLK_SAY_HELLO:    return "SAY HELLO";
        case BLK_SAY_SCORE:    return "SAY SCORE";
        case BLK_SAY_CLEAR:    return "CLEAR SAY";
        case BLK_NEXT_COSTUME: return "NEXT COST";
        case BLK_NEXT_COLOR:   return "CHG COLOR";
        case BLK_RAND_COLOR:   return "RAND COLOR";
        case BLK_SIZE_UP:      return "SIZE +4";
        case BLK_SIZE_DOWN:    return "SIZE -4";
        case BLK_SIZE_100:     return "SIZE 100%";
        case BLK_SHOW:         return "SHOW";
        case BLK_HIDE:         return "HIDE";
        case BLK_TOGGLE_VIS:   return "SHOW/HIDE";

        case BLK_PEN_DOWN:     return "PEN DOWN";
        case BLK_PEN_UP:       return "PEN UP";
        case BLK_PEN_CLEAR:    return "ERASE ALL";
        case BLK_STAMP:        return "STAMP";
        case BLK_FX_FLASH:     return "FX FLASH";
        case BLK_FX_SHAKE:     return "FX SHAKE";

        case BLK_IF_X:         return "WHEN X";
        case BLK_IF_SQ:        return "WHEN SQ";
        case BLK_IF_TRI:       return "WHEN TRI";
        case BLK_IF_CIR:       return "WHEN CIR";
        case BLK_IF_L1:        return "WHEN L1";
        case BLK_IF_R1:        return "WHEN R1";
        case BLK_IF_L2:        return "WHEN L2";
        case BLK_IF_R2:        return "WHEN R2";
        case BLK_IF_UP:        return "WHEN UP";
        case BLK_IF_DOWN:      return "WHEN DOWN";
        case BLK_IF_LEFT:      return "WHEN LEFT";
        case BLK_IF_RIGHT:     return "WHEN RIGHT";
        case BLK_STICK_CTRL:   return "STICK MOVE";
        case BLK_BROADCAST:    return "BROADCAST";

        case BLK_IF_COND:      return "IF <COND>";
        case BLK_END:          return "END";
        case BLK_WAIT_6F:      return "WAIT 0.1S";
        case BLK_WAIT_20F:     return "WAIT 0.3S";
        case BLK_REPEAT_3:     return "REPEAT 3";
        case BLK_SPIN_4:       return "SPIN 4X";
        case BLK_CLONE_BURST:  return "CREATE CLONE";
        case BLK_VAR_INC:      return "SCORE +1";
        case BLK_VAR_DEC:      return "SCORE -1";
        case BLK_VAR_ZERO:     return "SET SCORE 0";
        case BLK_TIMER_RESET:  return "RESET TIMER";
        case BLK_STOP_ALL:     return "STOP ALL";
        default:               return "BLOCK";
    }
}

static const char *blkHelpLine1(int id)
{
    switch (id) {
        case BLK_MOVE_10:      return "STEPS 10 PX IN FACING DIR";
        case BLK_MOVE_BACK:    return "STEPS 10 PX BACKWARD";
        case BLK_DASH_24:      return "FAST 24 PX JUMP FORWARD";
        case BLK_TURN_CW:      return "ROTATES DIR CLOCKWISE";
        case BLK_TURN_CCW:     return "ROTATES DIR COUNTER CW";
        case BLK_POINT_R:      return "FACES RIGHT DIRECTION";
        case BLK_POINT_U:      return "FACES UP DIRECTION";
        case BLK_POINT_CURSOR: return "FACES CURSOR POSITION";
        case BLK_GOTO_CENTER:  return "MOVES TO STAGE CENTER";
        case BLK_GOTO_RAND:    return "JUMPS TO RANDOM STAGE SPOT";
        case BLK_GOTO_CURSOR:  return "JUMPS TO CURSOR SPOT";
        case BLK_CHANGE_X:     return "ADDS +10 TO HORIZONTAL X";
        case BLK_CHANGE_Y:     return "ADDS +10 TO VERTICAL Y";
        case BLK_SET_X0:       return "RESETS SPRITE TO CENTER";
        case BLK_SET_Y0:       return "RESETS SPRITE TO CENTER";
        case BLK_BOUNCE_EDGE:  return "TURNS BACK AT STAGE WALL";

        case BLK_SAY_HELLO:    return "SHOWS HELLO BUBBLE";
        case BLK_SAY_SCORE:    return "SHOWS CURRENT SCORE BUBBLE";
        case BLK_SAY_CLEAR:    return "HIDES SPEECH BUBBLE";
        case BLK_NEXT_COSTUME: return "SWITCHES SPRITE SHAPE";
        case BLK_NEXT_COLOR:   return "CYCLES NEXT SPRITE COLOR";
        case BLK_RAND_COLOR:   return "PICKS RANDOM SPRITE COLOR";
        case BLK_SIZE_UP:      return "MAKES SPRITE BIGGER +4";
        case BLK_SIZE_DOWN:    return "MAKES SPRITE SMALLER -4";
        case BLK_SIZE_100:     return "RESETS SIZE TO 20";
        case BLK_SHOW:         return "MAKES SPRITE VISIBLE";
        case BLK_HIDE:         return "MAKES SPRITE INVISIBLE";
        case BLK_TOGGLE_VIS:   return "FLIPS SHOW OR HIDE";

        case BLK_PEN_DOWN:     return "DRAWS TRAIL WHEN MOVING";
        case BLK_PEN_UP:       return "STOPS DRAWING TRAIL";
        case BLK_PEN_CLEAR:    return "ERASES ALL PEN STAMPS";
        case BLK_STAMP:        return "PRINTS COPY ON STAGE";
        case BLK_FX_FLASH:     return "BRIEF STAGE LIGHT FLASH";
        case BLK_FX_SHAKE:     return "SHAKES STAGE BOX BRIEFLY";

        case BLK_IF_X:         return "RUNS ACTION IF X HELD";
        case BLK_IF_SQ:        return "RUNS ACTION IF SQUARE HELD";
        case BLK_IF_TRI:       return "RUNS ACTION IF TRI HELD";
        case BLK_IF_CIR:       return "RUNS ACTION IF CIRCLE HELD";
        case BLK_IF_L1:        return "RUNS ACTION IF L1 HELD";
        case BLK_IF_R1:        return "RUNS ACTION IF R1 HELD";
        case BLK_IF_L2:        return "RUNS ACTION IF L2 HELD";
        case BLK_IF_R2:        return "RUNS ACTION IF R2 HELD";
        case BLK_IF_UP:        return "RUNS ACTION IF DPAD UP HELD";
        case BLK_IF_DOWN:      return "RUNS ACTION IF DPAD DN HELD";
        case BLK_IF_LEFT:      return "RUNS ACTION IF DPAD LT HELD";
        case BLK_IF_RIGHT:     return "RUNS ACTION IF DPAD RT HELD";
        case BLK_STICK_CTRL:   return "MOVES WITH ANALOG STICK";
        case BLK_BROADCAST:    return "SENDS EVENT + CHANGES COLOR";

        case BLK_IF_COND:      return "CHECKS COND THEN RUNS ACT";
        case BLK_END:          return "END MARKER FOR BLOCK GROUP";
        case BLK_WAIT_6F:      return "PAUSES SCRIPT 6 FRAMES";
        case BLK_WAIT_20F:     return "PAUSES SCRIPT 20 FRAMES";
        case BLK_REPEAT_3:     return "REPEATS 3 STEP BURSTS";
        case BLK_SPIN_4:       return "TURNS AND STEPS 4 TIMES";
        case BLK_CLONE_BURST:  return "SPAWNS MINI CLONE PARTICLES";
        case BLK_VAR_INC:      return "ADDS 1 TO SCORE VARIABLE";
        case BLK_VAR_DEC:      return "SUBTRACTS 1 FROM SCORE";
        case BLK_VAR_ZERO:     return "RESETS SCORE TO ZERO";
        case BLK_TIMER_RESET:  return "RESETS STAGE TIMER TO 0";
        case BLK_STOP_ALL:     return "STOPS RUNNING SCRIPT";
        default:               return "PROGRAM BLOCK";
    }
}

static const char *blkHelpLine2(int id)
{
    if (id >= BLK_IF_X && id <= BLK_IF_RIGHT)
        return "TIP: PRESS X TO PICK ACTION";
    if (id == BLK_IF_COND)
        return "TIP: PICK CONDITION THEN ACTION";
    if (id == BLK_PEN_DOWN || id == BLK_STAMP)
        return "TIP: USE ERASE ALL TO CLEAN";
    if (id == BLK_VAR_INC || id == BLK_VAR_DEC || id == BLK_VAR_ZERO)
        return "TIP: WATCH SCR IN TOP BAR";
    return "TIP: X ADDS  TRI UNDOS LAST";
}

static void nodeDisplayText(const ProgNode *n, char *buf, int cap)
{
    int dummyMask = 0;
    if (isButtonTriggerBlk(n->blkId, &dummyMask)) {
        snprintf(buf, cap, "%s > %s", blkLabel(n->blkId), actLabel(n->actId));
    } else if (n->blkId == BLK_IF_COND) {
        snprintf(buf, cap, "IF %s > %s", condLabel(n->condId), actLabel(n->actId));
    } else {
        snprintf(buf, cap, "%s", blkLabel(n->blkId));
    }
}

static void blkColor(int id, int *r, int *g, int *b)
{
    if (id <= BLK_BOUNCE_EDGE) {
        *r = 55; *g = 145; *b = 250;
    } else if (id <= BLK_TOGGLE_VIS) {
        *r = 155; *g = 85; *b = 245;
    } else if (id <= BLK_FX_SHAKE) {
        *r = 35; *g = 185; *b = 145;
    } else if (id <= BLK_BROADCAST) {
        *r = 235; *g = 185; *b = 35;
    } else if (id <= BLK_CLONE_BURST) {
        *r = 235; *g = 145; *b = 35;
    } else {
        *r = 225; *g = 105; *b = 35;
    }
}

static void spriteColor(int idx, int *r, int *g, int *b)
{
    switch (idx % 6) {
        case 0:  *r = 80;  *g = 225; *b = 255; break;
        case 1:  *r = 255; *g = 110; *b = 140; break;
        case 2:  *r = 120; *g = 240; *b = 140; break;
        case 3:  *r = 255; *g = 210; *b = 80;  break;
        case 4:  *r = 210; *g = 140; *b = 255; break;
        default: *r = 255; *g = 145; *b = 70;  break;
    }
}

/* ---------- Save / Load (Memory Card / USB + RAM Fallback) ---------- */
static SaveBlob saveBuf __attribute__((aligned(64)));
static SaveBlob loadBuf __attribute__((aligned(64)));

static void packSaveBlob(SaveBlob *b)
{
    int i;
    memset(b, 0, sizeof(SaveBlob));
    b->magic = SAVE_MAGIC;
    b->progLen = progLen;
    for (i = 0; i < progLen && i < MAX_BLOCKS; i++) {
        b->prog[i] = prog[i];
    }
    b->spX = spX;
    b->spY = spY;
    b->spDir = spDir;
    b->spCostume = spCostume;
    b->spSize = spSize;
    b->spVisible = spVisible;
    b->spColorIdx = spColorIdx;
    b->varScore = varScore;
    b->timerFrames = timerFrames;
    b->penDown = penDown;
    b->canvasCount = (canvasCount > MAX_CANVAS) ? MAX_CANVAS : canvasCount;
    for (i = 0; i < MAX_CANVAS; i++) {
        b->canvas[i] = canvasDots[i];
    }
}

static int applySaveBlob(const SaveBlob *b)
{
    int i;
    if (!b || (b->magic != SAVE_MAGIC && b->magic != SAVE_MAGIC_V1)) return 0;
    if (b->progLen < 0 || b->progLen > MAX_BLOCKS) return 0;

    progLen = b->progLen;
    for (i = 0; i < progLen; i++) {
        prog[i] = b->prog[i];
    }
    spX = b->spX;
    spY = b->spY;
    spDir = b->spDir % 4;
    if (spDir < 0) spDir += 4;
    spCostume = b->spCostume % 4;
    if (spCostume < 0) spCostume += 4;
    spSize = b->spSize;
    spVisible = b->spVisible ? 1 : 0;
    spColorIdx = b->spColorIdx % 6;
    if (spColorIdx < 0) spColorIdx += 6;
    lastTrackedColor = spColorIdx;
    varScore = b->varScore;
    timerFrames = b->timerFrames;
    penDown = b->penDown ? 1 : 0;
    running = 0;
    pc = 0;
    stepTick = 0;
    waitFrames = 0;
    sayMode = 0;
    sayTimer = 0;
    clearPenTrail();
    clearCanvasStrokes();
    if (b->magic == SAVE_MAGIC) {
        canvasCount = 0;
        canvasHead = 0;
        for (i = 0; i < MAX_CANVAS; i++) {
            canvasDots[i] = b->canvas[i];
            if (canvasDots[i].active) {
                canvasCount++;
                canvasHead = (i + 1) % MAX_CANVAS;
            }
        }
    }
    for (i = 0; i < MAX_CLONES; i++) clones[i].life = 0;
    clampSpriteToStage();
    return 1;
}

static int saveToMc(const SaveBlob *b)
{
    int fd = -1, ret = 0, w = 0;
    if (!mcReady) return 0;

    mcMkDir(0, 0, "/SCRATCH_MINI");
    mcSync(0, NULL, &ret);

    mcDelete(0, 0, "/SCRATCH_MINI/PROJ1.SAV");
    mcSync(0, NULL, &ret);

    mcOpen(0, 0, "/SCRATCH_MINI/PROJ1.SAV", 0x0202); /* O_RDWR | O_CREAT */
    mcSync(0, NULL, &fd);
    if (fd < 0) return 0;

    mcWrite(fd, (void *)b, (int)sizeof(SaveBlob));
    mcSync(0, NULL, &w);

    mcClose(fd);
    mcSync(0, NULL, &ret);

    return (w == (int)sizeof(SaveBlob)) ? 1 : 0;
}

static int loadFromMc(SaveBlob *b)
{
    int fd = -1, ret = 0, r = 0;
    if (!mcReady) return 0;

    mcOpen(0, 0, "/SCRATCH_MINI/PROJ1.SAV", 0x0001); /* O_RDONLY */
    mcSync(0, NULL, &fd);
    if (fd < 0) return 0;

    mcRead(fd, (void *)b, (int)sizeof(SaveBlob));
    mcSync(0, NULL, &r);

    mcClose(fd);
    mcSync(0, NULL, &ret);

    return (r == (int)sizeof(SaveBlob) && b->magic == SAVE_MAGIC) ? 1 : 0;
}

static int saveToUsb(const SaveBlob *b)
{
    FILE *f;
    mkdir("mass:/SCRATCH_MINI", 0777);
    f = fopen("mass:/SCRATCH_MINI/PROJ1.SAV", "wb");
    if (!f) return 0;
    if (fwrite(b, 1, sizeof(SaveBlob), f) != sizeof(SaveBlob)) {
        fclose(f);
        return 0;
    }
    fclose(f);
    return 1;
}

static int loadFromUsb(SaveBlob *b)
{
    FILE *f;
    size_t r;
    f = fopen("mass:/SCRATCH_MINI/PROJ1.SAV", "rb");
    if (!f) return 0;
    r = fread(b, 1, sizeof(SaveBlob), f);
    fclose(f);
    return (r == sizeof(SaveBlob) && b->magic == SAVE_MAGIC) ? 1 : 0;
}

static void saveProject(void)
{
    packSaveBlob(&saveBuf);
    ramBackup = saveBuf;
    hasRamBackup = 1;

    if (saveToMc(&saveBuf)) {
        setStatus("SAVED TO MC0", 90);
    } else if (saveToUsb(&saveBuf)) {
        setStatus("SAVED TO USB", 90);
    } else {
        setStatus("SAVED IN RAM", 90);
    }
}

static int loadProject(void)
{
    memset(&loadBuf, 0, sizeof(SaveBlob));
    if (loadFromMc(&loadBuf) && applySaveBlob(&loadBuf)) {
        setStatus("LOADED FROM MC0", 90);
        return 1;
    }
    if (loadFromUsb(&loadBuf) && applySaveBlob(&loadBuf)) {
        setStatus("LOADED FROM USB", 90);
        return 1;
    }
    if (hasRamBackup && applySaveBlob(&ramBackup)) {
        setStatus("LOADED FROM RAM", 90);
        return 1;
    }
    setStatus("NO SAVE FOUND", 90);
    return 0;
}

/* ---------- Project & VM Execution ---------- */
static void resetNewProject(void)
{
    int i;
    spSize = 20;
    spVisible = 1;
    spCostume = 0;
    spColorIdx = 0;
    lastTrackedColor = 0;
    spDir = 0;
    varScore = 0;
    timerFrames = 0;
    sayMode = 0;
    sayTimer = 0;
    penDown = 0;
    flashFrames = 0;
    shakeFrames = 0;
    helpOpen = 0;
    spVx = 2.5f;
    spVy = 2.0f;
    clearPenTrail();
    clearCanvasStrokes();
    drawMode = 0;
    eraserMode = 0;
    for (i = 0; i < MAX_CLONES; i++) clones[i].life = 0;
    spGoCenter();
    progLen = 0;
    running = 0;
    pc = 0;
    stepTick = 0;
    waitFrames = 0;
    pickerMode = PICK_NONE;
    palettePage = 0;
}

static void pushNode(ProgNode node)
{
    if (progLen < MAX_BLOCKS) {
        prog[progLen++] = node;
    }
}

static void addSimpleBlock(int blkId)
{
    ProgNode n;
    n.blkId = blkId;
    n.triggerMask = 0;
    n.actId = ACT_MOVE_10;
    n.condId = COND_EDGE;
    pushNode(n);
}

static void undoLastBlock(void)
{
    if (pickerMode != PICK_NONE) {
        pickerMode = PICK_NONE;
        return;
    }
    if (progLen > 0) {
        progLen--;
        if (pc >= progLen) pc = 0;
    }
}

static void execNode(const ProgNode *n)
{
    int id = n->blkId;
    int trigMask = 0;
    if (isButtonTriggerBlk(id, &trigMask)) {
        if ((heldButtons & (u32)trigMask) != 0) {
            execSubAction(n->actId);
            spIfOnEdgeBounce();
        }
        return;
    }

    switch (id) {
        case BLK_MOVE_10:      spStepDirection(10.0f); break;
        case BLK_MOVE_BACK:    spStepDirection(-10.0f); break;
        case BLK_DASH_24:      spStepDirection(24.0f); break;
        case BLK_TURN_CW:      spTurnCW(); break;
        case BLK_TURN_CCW:     spTurnCCW(); break;
        case BLK_POINT_R:      spDir = 0; break;
        case BLK_POINT_U:      spDir = 3; break;
        case BLK_POINT_CURSOR: spPointTowardsCursor(); break;
        case BLK_GOTO_CENTER:  spGoCenter(); break;
        case BLK_GOTO_RAND:    spGoRandom(); break;
        case BLK_GOTO_CURSOR:  spGoCursor(); break;
        case BLK_CHANGE_X:     spChangeX(10.0f); break;
        case BLK_CHANGE_Y:     spChangeY(10.0f); break;
        case BLK_SET_X0:       spGoCenter(); break;
        case BLK_SET_Y0:       spGoCenter(); break;
        case BLK_BOUNCE_EDGE:  spIfOnEdgeBounce(); break;

        case BLK_SAY_HELLO:    sayMode = 1; sayTimer = 60; break;
        case BLK_SAY_SCORE:    sayMode = 2; sayTimer = 60; break;
        case BLK_SAY_CLEAR:    sayMode = 0; sayTimer = 0; break;
        case BLK_NEXT_COSTUME: spCostume = (spCostume + 1) % 4; break;
        case BLK_NEXT_COLOR:   spNextColor(); break;
        case BLK_RAND_COLOR:   spRandColor(); break;
        case BLK_SIZE_UP:      spChangeSize(4); break;
        case BLK_SIZE_DOWN:    spChangeSize(-4); break;
        case BLK_SIZE_100:     spSetSize(20); break;
        case BLK_SHOW:         spVisible = 1; break;
        case BLK_HIDE:         spVisible = 0; break;
        case BLK_TOGGLE_VIS:   spVisible = !spVisible; break;

        case BLK_PEN_DOWN:     penDown = 1; recordPenStamp(0); break;
        case BLK_PEN_UP:       penDown = 0; break;
        case BLK_PEN_CLEAR:    clearPenTrail(); break;
        case BLK_STAMP:        recordPenStamp(1); break;
        case BLK_FX_FLASH:     flashFrames = 6; break;
        case BLK_FX_SHAKE:     shakeFrames = 10; break;

        case BLK_STICK_CTRL:   spMoveByStick(3.4f); break;
        case BLK_BROADCAST:    sayMode = 3; sayTimer = 45; spNextColor(); break;

        case BLK_IF_COND:
            if (evalCondition(n->condId)) {
                execSubAction(n->actId);
                spIfOnEdgeBounce();
            }
            break;
        case BLK_END:
            lastTrackedColor = spColorIdx;
            break;
        case BLK_WAIT_6F:      waitFrames = 6; break;
        case BLK_WAIT_20F:     waitFrames = 20; break;
        case BLK_REPEAT_3: {
            int r;
            for (r = 0; r < 3; r++) {
                spStepDirection(6.0f);
                spIfOnEdgeBounce();
            }
            break;
        }
        case BLK_SPIN_4: {
            int r;
            for (r = 0; r < 4; r++) {
                spTurnCW();
                spStepDirection(6.0f);
                spIfOnEdgeBounce();
            }
            break;
        }
        case BLK_CLONE_BURST:  spawnCloneBurst(); break;
        case BLK_VAR_INC:      varScore++; break;
        case BLK_VAR_DEC:      varScore--; break;
        case BLK_VAR_ZERO:     varScore = 0; break;
        case BLK_TIMER_RESET:  timerFrames = 0; break;
        case BLK_STOP_ALL:     running = 0; break;
        default: break;
    }
}

static void stepVM(void)
{
    if (statusTimer > 0) statusTimer--;
    if (flashFrames > 0) flashFrames--;
    if (shakeFrames > 0) shakeFrames--;
    if (sayTimer > 0) {
        sayTimer--;
        if (sayTimer == 0) sayMode = 0;
    }
    updateClones();

    if (!running || progLen <= 0) {
        running = 0;
        return;
    }
    timerFrames++;
    if (waitFrames > 0) {
        waitFrames--;
        return;
    }
    stepTick++;
    if (stepTick >= 4) {
        stepTick = 0;
        if (pc >= progLen) pc = 0;
        execNode(&prog[pc]);
        if (spTouchingCanvas() && flashFrames == 0) {
            flashFrames = 3;
        }
        pc++;
        if (pc >= progLen) pc = 0;
    }
}

/* ---------- UI & Navigation ---------- */
static int hitRect(float x, float y, float w, float h)
{
    return (curX >= x && curX <= x + w && curY >= y && curY <= y + h);
}

static void toggleFullScreenStage(void)
{
    fullScreenStage = !fullScreenStage;
    if (fullScreenStage) helpOpen = 0;
    clampSpriteToStage();
}

static void toggleRunState(void)
{
    running = !running;
    if (running && progLen > 0) {
        pc = 0;
        lastTrackedColor = spColorIdx;
    }
}

static int totalPages(void)
{
    return (BLK_COUNT + PAGE_SIZE - 1) / PAGE_SIZE;
}

static void syncPageWithSelected(void)
{
    int tp = totalPages();
    palettePage = selectedBlk / PAGE_SIZE;
    if (palettePage >= tp) palettePage = tp - 1;
}

static void cyclePalettePage(int dir)
{
    int tp = totalPages();
    palettePage = (palettePage + dir + tp) % tp;
    selectedBlk = palettePage * PAGE_SIZE;
    if (selectedBlk >= BLK_COUNT) selectedBlk = 0;
}

static int getInspectedBlockId(void)
{
    int startIdx = palettePage * PAGE_SIZE;
    int endIdx = startIdx + PAGE_SIZE;
    int i;
    if (endIdx > BLK_COUNT) endIdx = BLK_COUNT;
    for (i = startIdx; i < endIdx; i++) {
        int localIdx = i - startIdx;
        int col = (localIdx < 8) ? 0 : 1;
        int row = (col == 0) ? localIdx : (localIdx - 8);
        float bx = (col == 0) ? 14.0f : 118.0f;
        float by = 73.0f + (float)row * 21.5f;
        if (by + 16.0f < 250.0f && hitRect(bx, by, 98.0f, 16.0f)) {
            return i;
        }
    }
    return selectedBlk;
}

static void handlePickerClick(void)
{
    int i;
    if (hitRect(468.0f, 76.0f, 120.0f, 28.0f)) {
        pickerMode = PICK_NONE;
        return;
    }

    if (pickerMode == PICK_IF_COND) {
        for (i = 0; i < COND_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 118.0f + (float)row * 50.0f;
            if (hitRect(px, py, 260.0f, 38.0f)) {
                pendingCond = i;
                pickerMode = PICK_IF_ACT;
                return;
            }
        }
        return;
    }

    if (pickerMode == PICK_BTN_ACT || pickerMode == PICK_IF_ACT) {
        for (i = 0; i < ACT_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 110.0f + (float)row * 26.0f;
            if (hitRect(px, py, 260.0f, 22.0f)) {
                ProgNode n;
                if (pickerMode == PICK_BTN_ACT) {
                    n.blkId = pendingTriggerBlk;
                    n.triggerMask = pendingTriggerMask;
                    n.condId = COND_EDGE;
                    n.actId = i;
                } else {
                    n.blkId = BLK_IF_COND;
                    n.triggerMask = 0;
                    n.condId = pendingCond;
                    n.actId = i;
                }
                pushNode(n);
                pickerMode = PICK_NONE;
                return;
            }
        }
    }
}

static void handleClick(void)
{
    if (screen == SCR_HOME) {
        /* Option 1: NEW PROJECT */
        if (hitRect(180.0f, 196.0f, 280.0f, 48.0f)) {
            fullScreenStage = 0;
            resetNewProject();
            setStatus("NEW PROJECT", 70);
            screen = SCR_EDITOR;
        }
        /* Option 2: LOAD PROJECT */
        else if (hitRect(180.0f, 258.0f, 280.0f, 48.0f)) {
            fullScreenStage = 0;
            resetNewProject();
            loadProject();
            screen = SCR_EDITOR;
        }
        return;
    }

    if (screen == SCR_EDITOR) {
        if (pickerMode != PICK_NONE) {
            handlePickerClick();
            return;
        }

        /* SAVE button in top bar */
        if (hitRect(236.0f, 16.0f, 80.0f, 34.0f)) {
            saveProject();
            return;
        }

        /* HELP button in top bar */
        if (hitRect(322.0f, 16.0f, 82.0f, 34.0f)) {
            helpOpen = !helpOpen;
            return;
        }

        /* DRAW button in top bar (replaces CLEAR width slightly with compact layout) */
        if (hitRect(132.0f, 16.0f, 56.0f, 34.0f) && !fullScreenStage) {
            progLen = 0;
            running = 0;
            pc = 0;
            waitFrames = 0;
            clearPenTrail();
            return;
        }
        if (hitRect(190.0f, 16.0f, 44.0f, 34.0f)) {
            drawMode = !drawMode;
            if (drawMode) helpOpen = 0;
            setStatus(drawMode ? "DRAW ON" : "DRAW OFF", 60);
            return;
        }

        /* FULLSCREEN button in top bar */
        if (hitRect(410.0f, 16.0f, 102.0f, 34.0f)) {
            toggleFullScreenStage();
            return;
        }

        if (drawMode) {
            float sx1, sy1, sx2, sy2;
            getStageRect(&sx1, &sy1, &sx2, &sy2);
            /* Color swatch button */
            if (hitRect(sx1 + 8.0f, sy2 - 30.0f, 76.0f, 22.0f)) {
                eraserMode = 0;
                drawColorIdx = (drawColorIdx + 1) % 6;
                return;
            }
            /* Eraser toggle button */
            if (hitRect(sx1 + 92.0f, sy2 - 30.0f, 82.0f, 22.0f)) {
                eraserMode = !eraserMode;
                return;
            }
            /* Brush size button */
            if (hitRect(sx1 + 182.0f, sy2 - 30.0f, 78.0f, 22.0f)) {
                brushSize = (brushSize >= 14) ? 4 : (brushSize + 4);
                return;
            }
            /* Clear canvas button */
            if (hitRect(sx1 + 268.0f, sy2 - 30.0f, 96.0f, 22.0f)) {
                clearCanvasStrokes();
                setStatus("CANVAS CLEARED", 60);
                return;
            }
        }

        if (fullScreenStage) {
            if (hitRect(16.0f, 16.0f, 110.0f, 34.0f)) {
                toggleRunState();
                return;
            }
            if (hitRect(518.0f, 16.0f, 102.0f, 34.0f)) {
                running = 0;
                fullScreenStage = 0;
                screen = SCR_HOME;
                return;
            }
            return;
        }

        if (hitRect(154.0f, 57.0f, 62.0f, 13.0f)) {
            cyclePalettePage(1);
            return;
        }

        {
            int startIdx = palettePage * PAGE_SIZE;
            int endIdx = startIdx + PAGE_SIZE;
            int i;
            if (endIdx > BLK_COUNT) endIdx = BLK_COUNT;

            for (i = startIdx; i < endIdx; i++) {
                int localIdx = i - startIdx;
                int col = (localIdx < 8) ? 0 : 1;
                int row = (col == 0) ? localIdx : (localIdx - 8);
                float bx = (col == 0) ? 14.0f : 118.0f;
                float by = 73.0f + (float)row * 21.5f;
                if (by + 16.0f < 250.0f && hitRect(bx, by, 98.0f, 16.0f)) {
                    int trigMask = 0;
                    selectedBlk = i;
                    if (isButtonTriggerBlk(i, &trigMask)) {
                        pendingTriggerBlk = i;
                        pendingTriggerMask = trigMask;
                        pickerMode = PICK_BTN_ACT;
                    } else if (i == BLK_IF_COND) {
                        pickerMode = PICK_IF_COND;
                    } else {
                        addSimpleBlock(i);
                    }
                    return;
                }
            }

            for (i = 0; i < progLen; i++) {
                float sy = 268.0f + (float)i * 10.5f;
                if (sy + 8.5f < 434.0f && hitRect(14.0f, sy, 202.0f, 8.5f)) {
                    int j;
                    for (j = i; j < progLen - 1; j++) prog[j] = prog[j + 1];
                    progLen--;
                    if (pc >= progLen) pc = 0;
                    return;
                }
            }
        }

        if (hitRect(16.0f, 16.0f, 110.0f, 34.0f)) {
            toggleRunState();
            return;
        }

        if (hitRect(518.0f, 16.0f, 102.0f, 34.0f)) {
            running = 0;
            helpOpen = 0;
            screen = SCR_HOME;
            return;
        }
    }
}

/* ---------- Drawing ---------- */
static void drawSpriteShape(float x, float y, float sz, int costume, int r, int g, int b)
{
    if (costume == 0) {
        block25D(x, y, sz, sz, 6.0f, r, g, b);
    } else if (costume == 1) {
        float q = sz * 0.25f;
        block25D(x + q, y, sz * 0.5f, sz, 5.0f, r, g, b);
        block25D(x, y + q, sz, sz * 0.5f, 5.0f, r + 25, g + 25, b + 25);
    } else if (costume == 2) {
        float t = sz * 0.34f;
        block25D(x + t, y, t, sz, 5.0f, r, g, b);
        block25D(x, y + t, sz, t, 5.0f, r, g, b);
    } else {
        block25D(x, y + sz * 0.2f, sz * 0.7f, sz * 0.6f, 6.0f, r, g, b);
        block25D(x + sz * 0.55f, y + sz * 0.32f, sz * 0.45f, sz * 0.36f, 6.0f, 255, 240, 120);
    }
}

static void drawCursor(void)
{
    box(curX + 2.0f, curY + 2.0f, 12.0f, 12.0f, 0, 0, 0);
    box(curX, curY, 12.0f, 12.0f, 255, 110, 110);
    box(curX + 3.0f, curY + 3.0f, 6.0f, 6.0f, 255, 255, 255);
}

static void drawHome(void)
{
    int hovNew = hitRect(180.0f, 196.0f, 280.0f, 48.0f);
    int hovLoad = hitRect(180.0f, 258.0f, 280.0f, 48.0f);

    box(44.0f, 38.0f, 552.0f, 134.0f, 16, 22, 42);
    box(44.0f, 38.0f, 552.0f, 3.0f, 85, 215, 255);

    center(52.0f, 8.8f, "SCRATCH MINI", 95, 235, 255);
    center(102.0f, 2.7f, "STICK CURSOR  X ADD  TRI UNDO", 235, 242, 255);
    center(126.0f, 2.5f, "L1/R1 PAGES  START RUN  SEL FULL", 170, 245, 210);
    center(150.0f, 2.4f, "SAVE BUTTON IN EDITOR  HELP GUIDE", 255, 215, 110);

    block25D(180.0f, 196.0f, 280.0f, 48.0f, hovNew ? 5.0f : 3.5f,
             hovNew ? 90 : 45, hovNew ? 210 : 140, hovNew ? 130 : 230);
    center(210.0f, 4.6f, "NEW PROJECT", 255, 255, 255);

    block25D(180.0f, 258.0f, 280.0f, 48.0f, hovLoad ? 5.0f : 3.5f,
             hovLoad ? 240 : 195, hovLoad ? 175 : 125, hovLoad ? 55 : 35);
    center(272.0f, 4.6f, "LOAD PROJECT", 255, 255, 255);

    if (statusTimer > 0) {
        center(336.0f, 2.6f, statusMsg, 145, 245, 185);
    }
}

static void drawHelpCard(float x1, float y1, float x2, float y2)
{
    int hId = getInspectedBlockId();
    int hr = 65, hg = 145, hb = 245;
    float cw = (x2 - x1) - 24.0f;
    float cx = x1 + 12.0f;
    float cy = y2 - 84.0f;
    char titleBuf[44];

    (void)y1;
    if (cw < 160.0f) cw = 160.0f;
    blkColor(hId, &hr, &hg, &hb);

    box(cx - 2.0f, cy - 2.0f, cw + 4.0f, 74.0f, 255, 220, 95);
    box(cx, cy, cw, 70.0f, 16, 22, 42);
    box(cx, cy, cw, 4.0f, hr, hg, hb);

    snprintf(titleBuf, sizeof(titleBuf), "HELP: %s", blkLabel(hId));
    text(cx + 8.0f, cy + 10.0f, 2.25f, titleBuf, 255, 235, 120);
    text(cx + 8.0f, cy + 32.0f, 2.15f, blkHelpLine1(hId), 240, 248, 255);
    text(cx + 8.0f, cy + 52.0f, 2.15f, blkHelpLine2(hId), 155, 245, 185);
}

static void drawPickerOverlay(void)
{
    int i;
    box(24.0f, 64.0f, 592.0f, 366.0f, 18, 22, 42);
    box(24.0f, 64.0f, 592.0f, 4.0f, 90, 210, 255);

    if (pickerMode == PICK_BTN_ACT) {
        char hdr[40];
        snprintf(hdr, sizeof(hdr), "%s DO WHAT", blkLabel(pendingTriggerBlk));
        text(42.0f, 80.0f, 2.6f, hdr, 120, 235, 255);
    } else if (pickerMode == PICK_IF_COND) {
        text(42.0f, 80.0f, 2.6f, "IF WHAT HAPPENS", 255, 215, 75);
    } else if (pickerMode == PICK_IF_ACT) {
        text(42.0f, 80.0f, 2.6f, "THEN DO WHAT", 140, 245, 160);
    }

    box(468.0f, 76.0f, 120.0f, 28.0f, 195, 65, 80);
    text(488.0f, 84.0f, 2.5f, "CANCEL", 255, 255, 255);

    if (pickerMode == PICK_IF_COND) {
        for (i = 0; i < COND_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 118.0f + (float)row * 50.0f;
            int hov = hitRect(px, py, 260.0f, 38.0f);
            block25D(px, py, 260.0f, 34.0f, hov ? 4.0f : 2.5f,
                     hov ? 245 : 215, hov ? 195 : 165, hov ? 55 : 35);
            text(px + 12.0f, py + 10.0f, 2.3f, condLabel(i), 255, 255, 255);
        }
    } else {
        for (i = 0; i < ACT_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 110.0f + (float)row * 26.0f;
            int hov = hitRect(px, py, 260.0f, 22.0f);
            int r = 65, g = 145, b = 245;
            if (i >= ACT_NEXT_COSTUME && i <= ACT_TOGGLE_VIS) { r = 155; g = 85; b = 245; }
            else if (i >= ACT_STAMP) { r = 225; g = 135; b = 35; }
            block25D(px, py, 260.0f, 18.0f, hov ? 2.5f : 1.5f,
                     hov ? r + 35 : r, hov ? g + 35 : g, hov ? b + 35 : b);
            text(px + 12.0f, py + 4.0f, 2.1f, actLabel(i), 255, 255, 255);
        }
    }
}

static void drawEditor(void)
{
    float x1, y1, x2, y2;
    char hud[64];
    int i;
    getStageRect(&x1, &y1, &x2, &y2);

    /* Top Bar Panel */
    box(10.0f, 12.0f, 616.0f, 40.0f, 16, 21, 38);

    box(16.0f, 16.0f, 110.0f, 34.0f, running ? 220 : 50, running ? 80 : 185, 95);
    text(36.0f, 26.0f, 3.2f, running ? "STOP" : "RUN", 255, 255, 255);

    if (!fullScreenStage) {
        box(132.0f, 16.0f, 56.0f, 34.0f, 175, 95, 45);
        text(136.0f, 26.0f, 2.15f, "CLR", 255, 255, 255);
    } else {
        snprintf(hud, sizeof(hud), "SCR:%d  T:%dS", varScore, timerFrames / 60);
        text(134.0f, 26.0f, 2.15f, hud, 255, 220, 100);
    }
    box(190.0f, 16.0f, 44.0f, 34.0f, drawMode ? 45 : 85, drawMode ? 190 : 75, drawMode ? 120 : 145);
    text(194.0f, 26.0f, 2.15f, "DRW", 255, 255, 255);

    /* SAVE button */
    box(236.0f, 16.0f, 80.0f, 34.0f, 55, 145, 215);
    text(248.0f, 26.0f, 2.5f, "SAVE", 255, 255, 255);

    /* HELP button */
    box(322.0f, 16.0f, 82.0f, 34.0f, helpOpen ? 225 : 55, helpOpen ? 175 : 105, helpOpen ? 45 : 175);
    text(335.0f, 26.0f, 2.5f, "HELP", 255, 255, 255);

    /* FULLSCREEN button */
    box(410.0f, 16.0f, 102.0f, 34.0f, fullScreenStage ? 55 : 70, fullScreenStage ? 165 : 115, fullScreenStage ? 135 : 195);
    text(420.0f, 26.0f, 2.4f, fullScreenStage ? "EXIT FULL" : "FULLSCREEN", 255, 255, 255);

    /* BACK button */
    box(518.0f, 16.0f, 102.0f, 34.0f, 80, 80, 118);
    text(540.0f, 26.0f, 3.2f, "BACK", 255, 255, 255);

    if (!fullScreenStage) {
        int startIdx = palettePage * PAGE_SIZE;
        int endIdx = startIdx + PAGE_SIZE;
        char pgTag[16];
        if (endIdx > BLK_COUNT) endIdx = BLK_COUNT;

        box(10.0f, 56.0f, 212.0f, 382.0f, 15, 20, 36);

        text(14.0f, 58.0f, 1.9f, "BLOCKS (L1/R1)", 180, 220, 255);
        snprintf(pgTag, sizeof(pgTag), "P%d/%d", palettePage + 1, totalPages());
        box(154.0f, 57.0f, 62.0f, 13.0f, 65, 105, 175);
        text(161.0f, 59.0f, 1.6f, pgTag, 255, 255, 150);

        for (i = startIdx; i < endIdx; i++) {
            int localIdx = i - startIdx;
            int col = (localIdx < 8) ? 0 : 1;
            int row = (col == 0) ? localIdx : (localIdx - 8);
            float bx = (col == 0) ? 14.0f : 118.0f;
            float by = 73.0f + (float)row * 21.5f;
            float bw = 98.0f;
            int r, g, b;
            int hov = hitRect(bx, by, bw, 16.0f);
            int sel = (i == selectedBlk);
            if (by + 16.0f >= 250.0f) continue;
            blkColor(i, &r, &g, &b);
            if (sel) {
                box(bx - 2.0f, by - 1.0f, bw + 4.0f, 18.0f, 255, 245, 130);
            }
            block25D(bx, by, bw, 15.0f, (hov || sel) ? 2.5f : 1.5f,
                     (hov || sel) ? r + 35 : r, (hov || sel) ? g + 35 : g, (hov || sel) ? b + 35 : b);
            text(bx + 4.0f, by + 4.0f, 1.5f, blkLabel(i), 255, 255, 255);
        }

        box(14.0f, 248.0f, 202.0f, 2.0f, 60, 80, 120);
        text(14.0f, 253.0f, 1.8f, "SCRIPT (TRI UNDO)", 255, 220, 95);

        for (i = 0; i < progLen; i++) {
            float sy = 268.0f + (float)i * 10.5f;
            char lineBuf[56];
            int r, g, b;
            if (sy + 8.5f >= 434.0f) break;
            blkColor(prog[i].blkId, &r, &g, &b);
            if (running && i == (pc > 0 ? pc - 1 : 0)) {
                box(12.0f, sy - 1.0f, 206.0f, 10.5f, 255, 240, 110);
            }
            box(14.0f, sy, 202.0f, 8.5f, r, g, b);
            nodeDisplayText(&prog[i], lineBuf, sizeof(lineBuf));
            text(18.0f, sy + 1.5f, 1.35f, lineBuf, 255, 255, 255);
        }
    }

    /* Stage Box */
    box(x1 - 3.0f, y1 - 3.0f, x2 - x1 + 6.0f, y2 - y1 + 6.0f, 52, 66, 112);
    if (flashFrames > 0) {
        box(x1, y1, x2 - x1, y2 - y1, 105, 125, 180);
    } else {
        box(x1, y1, x2 - x1, y2 - y1, 13, 17, 32);
    }

    if (drawMode) {
        snprintf(hud, sizeof(hud), "CANVAS MODE  SZ:%d  %s", brushSize, eraserMode ? "ERASE" : "BRUSH");
    } else if (statusTimer > 0) {
        snprintf(hud, sizeof(hud), "SCR:%d  %s", varScore, statusMsg);
    } else {
        snprintf(hud, sizeof(hud), "SCR:%d  T:%dS  PEN:%s", varScore, timerFrames / 60, penDown ? "ON" : "OFF");
    }
    text(x1 + 8.0f, y1 + 8.0f, 2.2f, hud, drawMode ? 130 : 145, drawMode ? 245 : 210, drawMode ? 185 : 240);

    /* Freehand Canvas Strokes (separate from sprite pen) */
    for (i = 0; i < MAX_CANVAS; i++) {
        if (canvasDots[i].active) {
            int dr, dg, db;
            float sz = (float)canvasDots[i].size;
            spriteColor(canvasDots[i].colorIdx, &dr, &dg, &db);
            box(canvasDots[i].x - sz * 0.5f, canvasDots[i].y - sz * 0.5f, sz, sz, dr, dg, db);
        }
    }

    /* Pen Trail & Stamps */
    for (i = 0; i < MAX_TRAIL; i++) {
        if (trail[i].active) {
            int tr, tg, tb;
            spriteColor(trail[i].colorIdx, &tr, &tg, &tb);
            if (trail[i].size <= 8) {
                box(trail[i].x + 6.0f, trail[i].y + 6.0f, 6.0f, 6.0f, tr, tg, tb);
            } else {
                drawSpriteShape(trail[i].x, trail[i].y, (float)trail[i].size,
                                trail[i].costume, tr * 75 / 100, tg * 75 / 100, tb * 75 / 100);
            }
        }
    }

    /* Active Clones */
    for (i = 0; i < MAX_CLONES; i++) {
        if (clones[i].life > 0) {
            int cr, cg, cb;
            spriteColor(clones[i].colorIdx, &cr, &cg, &cb);
            block25D(clones[i].x, clones[i].y, 10.0f, 10.0f, 3.0f, cr, cg, cb);
        }
    }

    /* Main Sprite */
    if (spVisible) {
        int sr, sg, sb;
        spriteColor(spColorIdx, &sr, &sg, &sb);
        drawSpriteShape(spX, spY, (float)spSize, spCostume, sr, sg, sb);

        if (sayMode != 0) {
            char sayBuf[24];
            float bx = spX;
            float by = spY - 24.0f;
            if (by < y1 + 4.0f) by = spY + (float)spSize + 4.0f;
            if (sayMode == 1) snprintf(sayBuf, sizeof(sayBuf), "HELLO!");
            else if (sayMode == 2) snprintf(sayBuf, sizeof(sayBuf), "SCR:%d", varScore);
            else snprintf(sayBuf, sizeof(sayBuf), "EVENT!");
            box(bx - 2.0f, by - 2.0f, 76.0f, 18.0f, 245, 245, 255);
            text(bx + 3.0f, by + 2.0f, 2.1f, sayBuf, 20, 30, 60);
        }
    }

    /* Optional Help Card inside Stage when HELP is active */
    if (drawMode && pickerMode == PICK_NONE) {
        int cr, cg, cb;
        char szLbl[16];
        spriteColor(drawColorIdx, &cr, &cg, &cb);
        box(x1 + 8.0f, y2 - 30.0f, 76.0f, 22.0f, cr, cg, cb);
        text(x1 + 14.0f, y2 - 25.0f, 2.15f, "COLOR", 10, 15, 25);

        box(x1 + 92.0f, y2 - 30.0f, 82.0f, 22.0f, eraserMode ? 220 : 55, eraserMode ? 75 : 95, eraserMode ? 85 : 155);
        text(x1 + 98.0f, y2 - 25.0f, 2.15f, eraserMode ? "ERASING" : "ERASER", 255, 255, 255);

        snprintf(szLbl, sizeof(szLbl), "SZ:%d", brushSize);
        box(x1 + 182.0f, y2 - 30.0f, 78.0f, 22.0f, 65, 85, 135);
        text(x1 + 190.0f, y2 - 25.0f, 2.15f, szLbl, 255, 255, 255);

        box(x1 + 268.0f, y2 - 30.0f, 96.0f, 22.0f, 175, 65, 65);
        text(x1 + 276.0f, y2 - 25.0f, 2.15f, "WIPE", 255, 255, 255);
    }

    if (helpOpen && pickerMode == PICK_NONE) {
        drawHelpCard(x1, y1, x2, y2);
    }

    if (pickerMode != PICK_NONE) {
        drawPickerOverlay();
    }
}

static void draw(void)
{
    gsKit_clear(gs, GS_SETREG_RGBAQ(8, 10, 22, 0x80, 0));
    if (screen == SCR_HOME) drawHome();
    else drawEditor();
    drawCursor();
}

/* ---------- PS2 System, MC & DualShock Input ---------- */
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

    if (SifLoadModule("rom0:MCMAN", 0, NULL) >= 0 &&
        SifLoadModule("rom0:MCSERV", 0, NULL) >= 0) {
        if (mcInit(0) >= 0) {
            int type = 0, freeC = 0, fmt = 0;
            mcGetInfo(0, 0, &type, &freeC, &fmt);
            mcSync(0, NULL, NULL);
            mcReady = 1;
        }
    }

    padInit(0);
    padPortOpen(0, 0, padBuf);

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    if (gs->Height < 448) {
        gs->Width = 640;
        gs->Height = 448;
    }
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
            }
        }

        heldButtons = down;
        hit = down & ~old;
        old = down;

        curX += stickX * 4.5f;
        curY += stickY * 4.5f;
        if (curX < 4.0f) curX = 4.0f;
        if (curX > 624.0f) curX = 624.0f;
        if (curY < 4.0f) curY = 4.0f;
        if (curY > 432.0f) curY = 432.0f;

        if (screen == SCR_EDITOR && !fullScreenStage && pickerMode == PICK_NONE) {
            if (hit & PAD_L1) cyclePalettePage(-1);
            if (hit & PAD_R1) cyclePalettePage(1);

            if (hit & PAD_UP) {
                selectedBlk = (selectedBlk - 1 + BLK_COUNT) % BLK_COUNT;
                syncPageWithSelected();
            }
            if (hit & PAD_DOWN) {
                selectedBlk = (selectedBlk + 1) % BLK_COUNT;
                syncPageWithSelected();
            }
            if (hit & PAD_LEFT) {
                if (selectedBlk >= 8) selectedBlk -= 8;
                else selectedBlk = (selectedBlk - 1 + BLK_COUNT) % BLK_COUNT;
                syncPageWithSelected();
            }
            if (hit & PAD_RIGHT) {
                if (selectedBlk + 8 < BLK_COUNT) selectedBlk += 8;
                else selectedBlk = (selectedBlk + 1) % BLK_COUNT;
                syncPageWithSelected();
            }
        }

        if (hit & PAD_CROSS) {
            handleClick();
        }
        if (screen == SCR_EDITOR && drawMode && (heldButtons & PAD_CROSS)) {
            paintCanvasAt(curX + 6.0f, curY + 6.0f, eraserMode);
        }
        if (screen == SCR_EDITOR && drawMode && (hit & PAD_CIRCLE)) {
            eraserMode = !eraserMode;
        }

        if (screen == SCR_EDITOR && (hit & PAD_TRIANGLE)) {
            undoLastBlock();
        }

        if (hit & PAD_START) {
            if (screen == SCR_HOME) {
                fullScreenStage = 0;
                resetNewProject();
                screen = SCR_EDITOR;
            } else {
                toggleRunState();
            }
        }

        if (screen == SCR_EDITOR && (hit & PAD_SELECT)) {
            toggleFullScreenStage();
        }

        if (screen == SCR_EDITOR && pickerMode == PICK_NONE) {
            stepVM();
        }

        draw();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
