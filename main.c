/* SCRATCH MINI ENGINE v14 MULTI-OBJECT CREATOR - PS2 gsKit + libpad
   - Create & draw multiple independent objects (Sprites), name each object, set its Type
     (PLAYER, ENEMY, COIN, WALL, NPC, GOAL), configure its settings, and give EACH object
     its own independent block script!
   - Left Analog Stick moves virtual cursor; X selects/clicks; TRIANGLE undoes/pops last block.
   - D-Pad navigates palette; L1/R1 switch block pages; L2/R2 switch active Object! */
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

#define MAX_OBJECTS  6
#define MAX_BLOCKS   36
#define MAX_TRAIL    32
#define MAX_CLONES   8
#define MAX_SPR_PIX  64
#define MAX_CANVAS   256
#define BASE_AX1     232.0f
#define BASE_AY1     76.0f
#define BASE_AX2     616.0f
#define BASE_AY2     412.0f
#define PAGE_SIZE    16
#define SAVE_MAGIC   0x53435234u /* "SCR4" */

enum {
    OBJ_PLAYER = 0,
    OBJ_ENEMY,
    OBJ_COIN,
    OBJ_WALL,
    OBJ_NPC,
    OBJ_GOAL,
    OBJ_TYPE_COUNT
};

enum {
    /* PAGE 1 (0..15): MOTION (Blue) */
    BLK_MOVE_10 = 0,     /* MOVE 10 */
    BLK_MOVE_BACK,       /* MOVE -10 */
    BLK_DASH_24,         /* DASH 24 */
    BLK_TURN_CW,         /* TURN R 90 */
    BLK_TURN_CCW,        /* TURN L 90 */
    BLK_POINT_R,         /* POINT RIGHT */
    BLK_POINT_L,         /* POINT LEFT */
    BLK_POINT_U,         /* POINT UP */
    BLK_POINT_D,         /* POINT DOWN */
    BLK_POINT_CURSOR,    /* POINT CUR */
    BLK_GOTO_CENTER,     /* GO CENTER */
    BLK_GOTO_RAND,       /* GO RANDOM */
    BLK_GOTO_CURSOR,     /* GO CURSOR */
    BLK_CHANGE_X,        /* CHG X +12 */
    BLK_CHANGE_Y,        /* CHG Y +12 */
    BLK_BOUNCE_EDGE,     /* EDGE BOUNCE */

    /* PAGE 2 (16..31): MORE MOTION + LOOKS (Blue & Purple) */
    BLK_POINT_PLAYER,    /* POINT HERO */
    BLK_CHASE_PLAYER,    /* CHASE HERO */
    BLK_STEP_BIG,        /* STEP 36 */
    BLK_SAY_HELLO,       /* SAY HELLO */
    BLK_SAY_SCORE,       /* SAY SCORE */
    BLK_SAY_EVENT,       /* SAY NAME */
    BLK_SAY_CLEAR,       /* CLEAR SAY */
    BLK_NEXT_COSTUME,    /* NEXT COST */
    BLK_PREV_COSTUME,    /* PREV COST */
    BLK_NEXT_COLOR,      /* CHG COLOR */
    BLK_RAND_COLOR,      /* RAND COLOR */
    BLK_SIZE_UP,         /* SIZE +4 */
    BLK_SIZE_DOWN,       /* SIZE -4 */
    BLK_SIZE_100,        /* SIZE 100% */
    BLK_SHOW,            /* SHOW */
    BLK_HIDE,            /* HIDE */

    /* PAGE 3 (32..47): LOOKS + PEN/FX + EVENTS (Purple, Teal, Gold) */
    BLK_TOGGLE_VIS,      /* SHOW/HIDE */
    BLK_PEN_DOWN,        /* PEN DOWN */
    BLK_PEN_UP,          /* PEN UP */
    BLK_PEN_CLEAR,       /* ERASE ALL */
    BLK_STAMP,           /* STAMP */
    BLK_FX_FLASH,        /* FX FLASH */
    BLK_FX_SHAKE,        /* FX SHAKE */
    BLK_IF_X,            /* WHEN X */
    BLK_IF_SQ,           /* WHEN SQ */
    BLK_IF_TRI,          /* WHEN TRI */
    BLK_IF_CIR,          /* WHEN CIR */
    BLK_IF_L1,           /* WHEN L1 */
    BLK_IF_R1,           /* WHEN R1 */
    BLK_IF_UP,           /* WHEN UP */
    BLK_IF_DOWN,         /* WHEN DOWN */
    BLK_STICK_CTRL,      /* STICK MOVE */

    /* PAGE 4 (48..63): EVENTS + CONTROL + LOOPS + SENSING/VARS */
    BLK_IF_LEFT,         /* WHEN LEFT */
    BLK_IF_RIGHT,        /* WHEN RIGHT */
    BLK_BROADCAST,       /* BROADCAST */
    BLK_IF_COND,         /* IF <COND> */
    BLK_WAIT_6F,         /* WAIT 0.1S */
    BLK_WAIT_20F,        /* WAIT 0.3S */
    BLK_WAIT_60F,        /* WAIT 1.0S */
    BLK_REPEAT_3,        /* REPEAT 3 */
    BLK_REPEAT_5,        /* REPEAT 5 */
    BLK_SPIN_4,          /* SPIN 4X */
    BLK_CLONE_BURST,     /* CREATE CLONE */
    BLK_VAR_INC,         /* SCORE +1 */
    BLK_VAR_ADD5,        /* SCORE +5 */
    BLK_VAR_DEC,         /* SCORE -1 */
    BLK_VAR_ZERO,        /* SET SCORE 0 */
    BLK_STOP_ALL,        /* STOP ALL */

    BLK_COUNT
};

enum {
    COND_EDGE = 0,       /* TOUCHING EDGE */
    COND_CURSOR,         /* TOUCHING CUR */
    COND_DRAW,           /* TOUCHING DRAW */
    COND_PLAYER,         /* TOUCH HERO */
    COND_ENEMY,          /* TOUCH ENEMY */
    COND_COIN,           /* TOUCH COIN */
    COND_WALL,           /* TOUCH WALL */
    COND_GOAL,           /* TOUCH GOAL */
    COND_ANY_OBJ,        /* TOUCH ANY OBJ */
    COND_EDGE_L,         /* LEFT EDGE */
    COND_EDGE_R,         /* RIGHT EDGE */
    COND_SIZE_BIG,       /* SIZE >= 32 */
    COND_HIDDEN,         /* IS HIDDEN */
    COND_SCORE_5,        /* SCORE >= 5 */
    COND_SCORE_10,       /* SCORE >= 10 */
    COND_TIMER_3,        /* TIMER >= 3S */
    COND_STICK_MOVED,    /* STICK ACTIVE */
    COND_COUNT
};

enum {
    ACT_MOVE_10 = 0,
    ACT_MOVE_BACK,
    ACT_DASH_24,
    ACT_TURN_CW,
    ACT_TURN_CCW,
    ACT_POINT_CURSOR,
    ACT_POINT_PLAYER,
    ACT_CHG_X12,
    ACT_CHG_Y12,
    ACT_GOTO_CENTER,
    ACT_GOTO_RAND,
    ACT_GOTO_CURSOR,
    ACT_NEXT_COSTUME,
    ACT_NEXT_COLOR,
    ACT_RAND_COLOR,
    ACT_SIZE_UP,
    ACT_SIZE_DOWN,
    ACT_SIZE_100,
    ACT_SHOW,
    ACT_HIDE,
    ACT_TOGGLE_VIS,
    ACT_SAY_HELLO,
    ACT_SAY_SCORE,
    ACT_STAMP,
    ACT_FX_FLASH,
    ACT_FX_SHAKE,
    ACT_VAR_INC,
    ACT_VAR_ADD5,
    ACT_VAR_DEC,
    ACT_VAR_ZERO,
    ACT_CLONE_BURST,
    ACT_STOP_ALL,
    ACT_COUNT
};

enum { SCR_HOME = 0, SCR_EDITOR };
enum { PICK_NONE = 0, PICK_BTN_ACT, PICK_IF_COND, PICK_IF_ACT, PICK_OBJ_SET };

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
    float dx, dy; /* normalized -0.5 .. +0.5 inside object bounding box */
    int colorIdx;
    int active;
} SpritePixel;

typedef struct {
    int active;
    char name[14];
    int objType;
    float x, y;
    float prevX, prevY;
    int dir;       /* 0=R, 1=D, 2=L, 3=U */
    int costume;   /* 0..3 preset, 4=CUSTOM DRAWN */
    int size;
    int visible;
    int colorIdx;
    int speed;     /* 1..6 */
    int autoRule;  /* 1=type default interaction active, 0=manual blocks only */
    int sayMode;
    int sayTimer;
    int lastTrackedColor;
    int customPixCount;
    SpritePixel customPix[MAX_SPR_PIX];
    ProgNode prog[MAX_BLOCKS];
    int progLen;
    int pc;
    int stepTick;
    int waitFrames;
} GameObject;

typedef struct {
    unsigned int magic;
    int objCount;
    int activeObj;
    GameObject objs[MAX_OBJECTS];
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

/* Multi-Object World */
static GameObject objs[MAX_OBJECTS];
static int objCount = 1;
static int activeObj = 0;
static int evalObjIdx = 0;

static const char *OBJ_TYPE_NAMES[OBJ_TYPE_COUNT] = {
    "PLAYER", "ENEMY", "COIN", "WALL", "NPC", "GOAL"
};

static const char *PRESET_OBJ_NAMES[] = {
    "HERO", "ENEMY", "COIN", "WALL", "BOSS", "STAR",
    "BALL", "CAR", "DOOR", "GUARD", "SLIME", "KEY",
    "SHIP", "BOT", "GEM", "TARGET"
};
#define PRESET_NAME_COUNT 16
static int objNameIdx[MAX_OBJECTS];

/* Global Variables, Timer, Pen & FX */
static int varScore = 0;
static int timerFrames = 0;
static int penDown = 0;
static int flashFrames = 0;
static int shakeFrames = 0;
static int fullScreenStage = 0;
static int winBannerTimer = 0;

/* Status feedback & RAM fallback slot */
static char statusMsg[36] = "";
static int statusTimer = 0;
static SaveBlob ramBackup;
static int hasRamBackup = 0;

static TrailPoint trail[MAX_TRAIL];
static int trailHead = 0;
static CloneParticle clones[MAX_CLONES];
static CanvasDot canvasDots[MAX_CANVAS];
static int canvasHead = 0;
static int canvasCount = 0;
static int drawMode = 0;
static int eraserMode = 0;
static int drawColorIdx = 0;
static int brushSize = 6;

static int running = 0;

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

/* ---------- Stage, Canvas & Custom Object Baking ---------- */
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

static void recordPenStampFor(int idx, int forceStamp)
{
    GameObject *o = &objs[idx];
    if (!penDown && !forceStamp) return;
    trail[trailHead].x = o->x;
    trail[trailHead].y = o->y;
    trail[trailHead].colorIdx = o->colorIdx;
    trail[trailHead].size = forceStamp ? o->size : 6;
    trail[trailHead].costume = forceStamp ? (o->costume % 4) : 0;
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
    if (x < x1 || x > x2 || y < y1 || y > y2 - 34.0f) return;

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

static void clampObjToStage(int idx)
{
    float x1, y1, x2, y2;
    GameObject *o = &objs[idx];
    if (o->size < 10) o->size = 10;
    if (o->size > 68) o->size = 68;
    getStageRect(&x1, &y1, &x2, &y2);
    if (o->x < x1) o->x = x1;
    if (o->y < y1) o->y = y1;
    if (o->x > x2 - (float)o->size) o->x = x2 - (float)o->size;
    if (o->y > y2 - (float)o->size) o->y = y2 - (float)o->size;
}

/* Bake freehand canvas dots into an Object's custom pixel sprite! */
static int bakeCanvasIntoObject(int idx, int moveObjToDrawingCenter)
{
    float minX = 9999.0f, minY = 9999.0f, maxX = -9999.0f, maxY = -9999.0f;
    int found = 0, i, step = 1, outN = 0;
    GameObject *o = &objs[idx];

    for (i = 0; i < MAX_CANVAS; i++) {
        if (canvasDots[i].active) {
            float half = (float)canvasDots[i].size * 0.5f;
            if (canvasDots[i].x - half < minX) minX = canvasDots[i].x - half;
            if (canvasDots[i].y - half < minY) minY = canvasDots[i].y - half;
            if (canvasDots[i].x + half > maxX) maxX = canvasDots[i].x + half;
            if (canvasDots[i].y + half > maxY) maxY = canvasDots[i].y + half;
            found++;
        }
    }
    if (found == 0) return 0;

    float w = maxX - minX;
    float h = maxY - minY;
    float span = (w > h) ? w : h;
    if (span < 12.0f) span = 12.0f;

    if (found > MAX_SPR_PIX) {
        step = (found + MAX_SPR_PIX - 1) / MAX_SPR_PIX;
    }

    int seen = 0;
    for (i = 0; i < MAX_CANVAS && outN < MAX_SPR_PIX; i++) {
        if (canvasDots[i].active) {
            if ((seen % step) == 0) {
                o->customPix[outN].dx = (canvasDots[i].x - minX) / span;
                o->customPix[outN].dy = (canvasDots[i].y - minY) / span;
                o->customPix[outN].colorIdx = canvasDots[i].colorIdx;
                o->customPix[outN].active = 1;
                outN++;
            }
            seen++;
        }
    }
    o->customPixCount = outN;
    o->costume = 4; /* Custom drawn sprite */
    if (moveObjToDrawingCenter) {
        int newSz = (int)span;
        if (newSz < 16) newSz = 16;
        if (newSz > 56) newSz = 56;
        o->size = newSz;
        o->x = minX;
        o->y = minY;
        clampObjToStage(idx);
    }
    return outN;
}

static void initObjectDefaults(int idx, const char *name, int objType, int colorIdx, float x, float y)
{
    GameObject *o = &objs[idx];
    memset(o, 0, sizeof(GameObject));
    o->active = 1;
    snprintf(o->name, sizeof(o->name), "%s", name);
    o->objType = objType;
    o->x = x;
    o->y = y;
    o->prevX = x;
    o->prevY = y;
    o->dir = 0;
    o->costume = (objType == OBJ_COIN) ? 1 : (objType == OBJ_WALL ? 2 : (objType == OBJ_GOAL ? 3 : 0));
    o->size = (objType == OBJ_COIN) ? 16 : 22;
    o->visible = 1;
    o->colorIdx = colorIdx % 6;
    o->speed = 3;
    o->autoRule = 1;
    o->lastTrackedColor = o->colorIdx;
    clampObjToStage(idx);
}

static int createNewObjectFromCanvasOrPreset(void)
{
    int slot = -1, i;
    float x1, y1, x2, y2;
    for (i = 0; i < MAX_OBJECTS; i++) {
        if (!objs[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        setStatus("MAX 6 OBJECTS!", 80);
        return -1;
    }

    getStageRect(&x1, &y1, &x2, &y2);
    int namePick = (slot < PRESET_NAME_COUNT) ? slot : 0;
    objNameIdx[slot] = namePick;
    int defType = (slot == 1) ? OBJ_ENEMY : ((slot == 2) ? OBJ_COIN : OBJ_NPC);
    initObjectDefaults(slot, PRESET_OBJ_NAMES[namePick], defType, slot,
                       x1 + 40.0f + (float)(slot * 32), y1 + 44.0f + (float)(slot * 24));

    if (bakeCanvasIntoObject(slot, 1) > 0) {
        clearCanvasStrokes();
        drawMode = 0;
        setStatus("NEW DRAWN OBJ!", 85);
    } else {
        setStatus("NEW OBJECT ADDED", 85);
    }

    if (slot >= objCount) objCount = slot + 1;
    activeObj = slot;
    return slot;
}

/* ---------- Object Actions & Physics ---------- */
static int objectsOverlap(int a, int b)
{
    GameObject *oa = &objs[a];
    GameObject *ob = &objs[b];
    if (!oa->active || !ob->active || !oa->visible || !ob->visible) return 0;
    return (oa->x < ob->x + (float)ob->size &&
            oa->x + (float)oa->size > ob->x &&
            oa->y < ob->y + (float)ob->size &&
            oa->y + (float)oa->size > ob->y) ? 1 : 0;
}

static void resolveWallCollisions(int idx)
{
    int i;
    GameObject *o = &objs[idx];
    if (o->objType == OBJ_WALL) return;
    for (i = 0; i < MAX_OBJECTS; i++) {
        if (i != idx && objs[i].active && objs[i].visible && objs[i].objType == OBJ_WALL) {
            if (objectsOverlap(idx, i)) {
                o->x = o->prevX;
                o->y = o->prevY;
                return;
            }
        }
    }
}

static void objChangeX(int idx, float dx)
{
    GameObject *o = &objs[idx];
    o->prevX = o->x;
    o->prevY = o->y;
    o->x += dx;
    if (dx > 0.0f) o->dir = 0;
    else if (dx < 0.0f) o->dir = 2;
    clampObjToStage(idx);
    resolveWallCollisions(idx);
    if (idx == 0) recordPenStampFor(idx, 0);
}

static void objChangeY(int idx, float dy)
{
    GameObject *o = &objs[idx];
    o->prevX = o->x;
    o->prevY = o->y;
    o->y += dy;
    if (dy > 0.0f) o->dir = 1;
    else if (dy < 0.0f) o->dir = 3;
    clampObjToStage(idx);
    resolveWallCollisions(idx);
    if (idx == 0) recordPenStampFor(idx, 0);
}

static void objMoveByStick(int idx)
{
    GameObject *o = &objs[idx];
    float mx = stickX;
    float my = stickY;
    float spd = (float)o->speed + 0.6f;
    if (mx != 0.0f && my != 0.0f) {
        mx *= 0.7071f;
        my *= 0.7071f;
    }
    o->prevX = o->x;
    o->prevY = o->y;
    o->x += mx * spd;
    o->y += my * spd;
    clampObjToStage(idx);
    resolveWallCollisions(idx);
    if (idx == 0 && (mx != 0.0f || my != 0.0f)) recordPenStampFor(idx, 0);
}

static void objStepDirection(int idx, float dist)
{
    GameObject *o = &objs[idx];
    int d = o->dir % 4;
    if (d < 0) d += 4;
    o->prevX = o->x;
    o->prevY = o->y;
    if (d == 0) o->x += dist;
    else if (d == 1) o->y += dist;
    else if (d == 2) o->x -= dist;
    else o->y -= dist;
    clampObjToStage(idx);
    resolveWallCollisions(idx);
    if (idx == 0) recordPenStampFor(idx, 0);
}

static void objPointTowardsCursor(int idx)
{
    GameObject *o = &objs[idx];
    float dx = curX - (o->x + (float)o->size * 0.5f);
    float dy = curY - (o->y + (float)o->size * 0.5f);
    if (dx * dx >= dy * dy) o->dir = (dx >= 0.0f) ? 0 : 2;
    else o->dir = (dy >= 0.0f) ? 1 : 3;
}

static void objPointTowardsPlayer(int idx)
{
    GameObject *o = &objs[idx];
    GameObject *p = &objs[0];
    float dx = (p->x + (float)p->size * 0.5f) - (o->x + (float)o->size * 0.5f);
    float dy = (p->y + (float)p->size * 0.5f) - (o->y + (float)o->size * 0.5f);
    if (dx * dx >= dy * dy) o->dir = (dx >= 0.0f) ? 0 : 2;
    else o->dir = (dy >= 0.0f) ? 1 : 3;
}

static void objGoCenter(int idx)
{
    float x1, y1, x2, y2;
    GameObject *o = &objs[idx];
    getStageRect(&x1, &y1, &x2, &y2);
    o->x = (x1 + x2) * 0.5f - (float)o->size * 0.5f;
    o->y = (y1 + y2) * 0.5f - (float)o->size * 0.5f;
    clampObjToStage(idx);
}

static void objGoRandom(int idx)
{
    float x1, y1, x2, y2;
    int spanX, spanY;
    GameObject *o = &objs[idx];
    getStageRect(&x1, &y1, &x2, &y2);
    spanX = (int)(x2 - x1) - o->size;
    spanY = (int)(y2 - y1) - o->size;
    if (spanX < 1) spanX = 1;
    if (spanY < 1) spanY = 1;
    o->x = x1 + (float)nextRand(spanX);
    o->y = y1 + (float)nextRand(spanY);
    clampObjToStage(idx);
}

static void objGoCursor(int idx)
{
    GameObject *o = &objs[idx];
    o->x = curX - (float)o->size * 0.5f;
    o->y = curY - (float)o->size * 0.5f;
    clampObjToStage(idx);
}

static void objIfOnEdgeBounce(int idx)
{
    float x1, y1, x2, y2;
    GameObject *o = &objs[idx];
    getStageRect(&x1, &y1, &x2, &y2);
    if (o->x <= x1) {
        o->x = x1;
        if (o->dir == 2) o->dir = 0;
    } else if (o->x >= x2 - (float)o->size) {
        o->x = x2 - (float)o->size;
        if (o->dir == 0) o->dir = 2;
    }
    if (o->y <= y1) {
        o->y = y1;
        if (o->dir == 3) o->dir = 1;
    } else if (o->y >= y2 - (float)o->size) {
        o->y = y2 - (float)o->size;
        if (o->dir == 1) o->dir = 3;
    }
}

static void spawnCloneBurstFor(int idx)
{
    int i;
    GameObject *o = &objs[idx];
    float dirs[4][2] = {{3.0f, 0.0f}, {-3.0f, 0.0f}, {0.0f, 3.0f}, {0.0f, -3.0f}};
    for (i = 0; i < 4; i++) {
        int slot = nextRand(MAX_CLONES);
        clones[slot].x = o->x + (float)o->size * 0.25f;
        clones[slot].y = o->y + (float)o->size * 0.25f;
        clones[slot].vx = dirs[i][0];
        clones[slot].vy = dirs[i][1];
        clones[slot].colorIdx = (o->colorIdx + i) % 6;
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

static int objTouchingCanvas(int idx)
{
    int i;
    GameObject *o = &objs[idx];
    float x1 = o->x - 2.0f;
    float y1 = o->y - 2.0f;
    float x2 = o->x + (float)o->size + 2.0f;
    float y2 = o->y + (float)o->size + 2.0f;
    if (!o->visible) return 0;
    for (i = 0; i < MAX_CANVAS; i++) {
        if (canvasDots[i].active) {
            float half = (float)canvasDots[i].size * 0.5f;
            float dx1 = canvasDots[i].x - half;
            float dy1 = canvasDots[i].y - half;
            float dx2 = canvasDots[i].x + half;
            float dy2 = canvasDots[i].y + half;
            if (dx2 >= x1 && dx1 <= x2 && dy2 >= y1 && dy1 <= y2) return 1;
        }
    }
    return 0;
}

static int objTouchingType(int idx, int targetType)
{
    int i;
    for (i = 0; i < MAX_OBJECTS; i++) {
        if (i != idx && objs[i].active && objs[i].visible) {
            if (targetType < 0 || objs[i].objType == targetType) {
                if (objectsOverlap(idx, i)) return 1;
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
        case BLK_IF_UP:    *outMask = PAD_UP;       return 1;
        case BLK_IF_DOWN:  *outMask = PAD_DOWN;     return 1;
        case BLK_IF_LEFT:  *outMask = PAD_LEFT;     return 1;
        case BLK_IF_RIGHT: *outMask = PAD_RIGHT;    return 1;
        default:           *outMask = 0;            return 0;
    }
}

static int evalConditionFor(int idx, int condId)
{
    float x1, y1, x2, y2;
    GameObject *o = &objs[idx];
    getStageRect(&x1, &y1, &x2, &y2);
    switch (condId) {
        case COND_EDGE:
            return (o->x <= x1 + 1.5f || o->x >= x2 - (float)o->size - 1.5f ||
                    o->y <= y1 + 1.5f || o->y >= y2 - (float)o->size - 1.5f) ? 1 : 0;
        case COND_CURSOR:
            return (curX + 10.0f >= o->x && curX <= o->x + (float)o->size &&
                    curY + 10.0f >= o->y && curY <= o->y + (float)o->size) ? 1 : 0;
        case COND_DRAW:        return objTouchingCanvas(idx);
        case COND_PLAYER:      return (idx != 0 && objectsOverlap(idx, 0)) ? 1 : 0;
        case COND_ENEMY:       return objTouchingType(idx, OBJ_ENEMY);
        case COND_COIN:        return objTouchingType(idx, OBJ_COIN);
        case COND_WALL:        return objTouchingType(idx, OBJ_WALL);
        case COND_GOAL:        return objTouchingType(idx, OBJ_GOAL);
        case COND_ANY_OBJ:     return objTouchingType(idx, -1);
        case COND_EDGE_L:      return (o->x <= x1 + 1.5f) ? 1 : 0;
        case COND_EDGE_R:      return (o->x >= x2 - (float)o->size - 1.5f) ? 1 : 0;
        case COND_SIZE_BIG:    return (o->size >= 32) ? 1 : 0;
        case COND_HIDDEN:      return (!o->visible) ? 1 : 0;
        case COND_SCORE_5:     return (varScore >= 5) ? 1 : 0;
        case COND_SCORE_10:    return (varScore >= 10) ? 1 : 0;
        case COND_TIMER_3:     return (timerFrames >= 180) ? 1 : 0;
        case COND_STICK_MOVED: return (stickX != 0.0f || stickY != 0.0f) ? 1 : 0;
        default:               return 0;
    }
}

static void execSubActionFor(int idx, int actId)
{
    GameObject *o = &objs[idx];
    switch (actId) {
        case ACT_MOVE_10:      objStepDirection(idx, 10.0f); break;
        case ACT_MOVE_BACK:    objStepDirection(idx, -10.0f); break;
        case ACT_DASH_24:      objStepDirection(idx, 24.0f); break;
        case ACT_TURN_CW:      o->dir = (o->dir + 1) % 4; break;
        case ACT_TURN_CCW:     o->dir = (o->dir + 3) % 4; break;
        case ACT_POINT_CURSOR: objPointTowardsCursor(idx); break;
        case ACT_POINT_PLAYER: objPointTowardsPlayer(idx); break;
        case ACT_CHG_X12:      objChangeX(idx, 12.0f); break;
        case ACT_CHG_Y12:      objChangeY(idx, 12.0f); break;
        case ACT_GOTO_CENTER:  objGoCenter(idx); break;
        case ACT_GOTO_RAND:    objGoRandom(idx); break;
        case ACT_GOTO_CURSOR:  objGoCursor(idx); break;
        case ACT_NEXT_COSTUME: o->costume = (o->costume + 1) % (o->customPixCount > 0 ? 5 : 4); break;
        case ACT_NEXT_COLOR:   o->colorIdx = (o->colorIdx + 1) % 6; break;
        case ACT_RAND_COLOR:   o->colorIdx = nextRand(6); break;
        case ACT_SIZE_UP:      o->size += 4; clampObjToStage(idx); break;
        case ACT_SIZE_DOWN:    o->size -= 4; clampObjToStage(idx); break;
        case ACT_SIZE_100:     o->size = 22; clampObjToStage(idx); break;
        case ACT_SHOW:         o->visible = 1; break;
        case ACT_HIDE:         o->visible = 0; break;
        case ACT_TOGGLE_VIS:   o->visible = !o->visible; break;
        case ACT_SAY_HELLO:    o->sayMode = 1; o->sayTimer = 60; break;
        case ACT_SAY_SCORE:    o->sayMode = 2; o->sayTimer = 60; break;
        case ACT_STAMP:        recordPenStampFor(idx, 1); break;
        case ACT_FX_FLASH:     flashFrames = 6; break;
        case ACT_FX_SHAKE:     shakeFrames = 10; break;
        case ACT_VAR_INC:      varScore++; break;
        case ACT_VAR_ADD5:     varScore += 5; break;
        case ACT_VAR_DEC:      varScore--; break;
        case ACT_VAR_ZERO:     varScore = 0; break;
        case ACT_CLONE_BURST:  spawnCloneBurstFor(idx); break;
        case ACT_STOP_ALL:     running = 0; break;
        default: break;
    }
}

/* ---------- Labels & Colors ---------- */
static const char *condLabel(int condId)
{
    switch (condId) {
        case COND_EDGE:        return "TOUCHING EDGE";
        case COND_CURSOR:      return "TOUCHING CUR";
        case COND_DRAW:        return "TOUCHING DRAW";
        case COND_PLAYER:      return "TOUCH HERO";
        case COND_ENEMY:       return "TOUCH ENEMY";
        case COND_COIN:        return "TOUCH COIN";
        case COND_WALL:        return "TOUCH WALL";
        case COND_GOAL:        return "TOUCH GOAL";
        case COND_ANY_OBJ:     return "TOUCH ANY OBJ";
        case COND_EDGE_L:      return "LEFT EDGE";
        case COND_EDGE_R:      return "RIGHT EDGE";
        case COND_SIZE_BIG:    return "SIZE >= 32";
        case COND_HIDDEN:      return "IS HIDDEN";
        case COND_SCORE_5:     return "SCORE >= 5";
        case COND_SCORE_10:    return "SCORE >= 10";
        case COND_TIMER_3:     return "TIMER >= 3S";
        case COND_STICK_MOVED: return "STICK ACTIVE";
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
        case ACT_POINT_PLAYER: return "POINT HERO";
        case ACT_CHG_X12:      return "CHG X +12";
        case ACT_CHG_Y12:      return "CHG Y +12";
        case ACT_GOTO_CENTER:  return "GO CENTER";
        case ACT_GOTO_RAND:    return "GO RANDOM";
        case ACT_GOTO_CURSOR:  return "GO CURSOR";
        case ACT_NEXT_COSTUME: return "NEXT COST";
        case ACT_NEXT_COLOR:   return "CHG COLOR";
        case ACT_RAND_COLOR:   return "RAND COLOR";
        case ACT_SIZE_UP:      return "SIZE +4";
        case ACT_SIZE_DOWN:    return "SIZE -4";
        case ACT_SIZE_100:     return "SIZE 100%";
        case ACT_SHOW:         return "SHOW";
        case ACT_HIDE:         return "HIDE";
        case ACT_TOGGLE_VIS:   return "SHOW/HIDE";
        case ACT_SAY_HELLO:    return "SAY HELLO";
        case ACT_SAY_SCORE:    return "SAY SCORE";
        case ACT_STAMP:        return "STAMP";
        case ACT_FX_FLASH:     return "FX FLASH";
        case ACT_FX_SHAKE:     return "FX SHAKE";
        case ACT_VAR_INC:      return "SCORE +1";
        case ACT_VAR_ADD5:     return "SCORE +5";
        case ACT_VAR_DEC:      return "SCORE -1";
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
        case BLK_POINT_R:      return "POINT RIGHT";
        case BLK_POINT_L:      return "POINT LEFT";
        case BLK_POINT_U:      return "POINT UP";
        case BLK_POINT_D:      return "POINT DOWN";
        case BLK_POINT_CURSOR: return "POINT CUR";
        case BLK_GOTO_CENTER:  return "GO CENTER";
        case BLK_GOTO_RAND:    return "GO RANDOM";
        case BLK_GOTO_CURSOR:  return "GO CURSOR";
        case BLK_CHANGE_X:     return "CHG X +12";
        case BLK_CHANGE_Y:     return "CHG Y +12";
        case BLK_BOUNCE_EDGE:  return "EDGE BOUNCE";

        case BLK_POINT_PLAYER: return "POINT HERO";
        case BLK_CHASE_PLAYER: return "CHASE HERO";
        case BLK_STEP_BIG:     return "STEP 36";
        case BLK_SAY_HELLO:    return "SAY HELLO";
        case BLK_SAY_SCORE:    return "SAY SCORE";
        case BLK_SAY_EVENT:    return "SAY NAME";
        case BLK_SAY_CLEAR:    return "CLEAR SAY";
        case BLK_NEXT_COSTUME: return "NEXT COST";
        case BLK_PREV_COSTUME: return "PREV COST";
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
        case BLK_IF_UP:        return "WHEN UP";
        case BLK_IF_DOWN:      return "WHEN DOWN";
        case BLK_STICK_CTRL:   return "STICK MOVE";

        case BLK_IF_LEFT:      return "WHEN LEFT";
        case BLK_IF_RIGHT:     return "WHEN RIGHT";
        case BLK_BROADCAST:    return "BROADCAST";
        case BLK_IF_COND:      return "IF <COND>";
        case BLK_WAIT_6F:      return "WAIT 0.1S";
        case BLK_WAIT_20F:     return "WAIT 0.3S";
        case BLK_WAIT_60F:     return "WAIT 1.0S";
        case BLK_REPEAT_3:     return "REPEAT 3";
        case BLK_REPEAT_5:     return "REPEAT 5";
        case BLK_SPIN_4:       return "SPIN 4X";
        case BLK_CLONE_BURST:  return "CREATE CLONE";
        case BLK_VAR_INC:      return "SCORE +1";
        case BLK_VAR_ADD5:     return "SCORE +5";
        case BLK_VAR_DEC:      return "SCORE -1";
        case BLK_VAR_ZERO:     return "SET SCORE 0";
        case BLK_STOP_ALL:     return "STOP ALL";
        default:               return "BLOCK";
    }
}

static const char *blkHelpLine1(int id)
{
    switch (id) {
        case BLK_POINT_PLAYER: return "FACES HERO OBJECT (OBJ 1)";
        case BLK_CHASE_PLAYER: return "TURNS AND MOVES TOWARD HERO";
        case BLK_SAY_EVENT:    return "SPEAKS THIS OBJECTS NAME";
        case BLK_IF_COND:      return "CHECKS TOUCH/OBJ/SCORE/EDGE";
        case BLK_STICK_CTRL:   return "MOVES THIS OBJECT BY STICK";
        case BLK_CLONE_BURST:  return "SPAWNS PARTICLES FROM OBJ";
        default:               return "APPLIES TO SELECTED OBJECT";
    }
}

static const char *blkHelpLine2(int id)
{
    (void)id;
    return "L2/R2 SWITCH OBJ  SET CONFIGURES";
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
    if (id <= BLK_STEP_BIG) {
        *r = 55; *g = 145; *b = 250;
    } else if (id <= BLK_TOGGLE_VIS) {
        *r = 155; *g = 85; *b = 245;
    } else if (id <= BLK_FX_SHAKE) {
        *r = 35; *g = 185; *b = 145;
    } else if (id <= BLK_BROADCAST && id != BLK_STICK_CTRL) {
        *r = 235; *g = 185; *b = 35;
    } else if (id == BLK_STICK_CTRL) {
        *r = 235; *g = 185; *b = 35;
    } else if (id >= BLK_VAR_INC && id <= BLK_VAR_ZERO) {
        *r = 45; *g = 175; *b = 95;
    } else {
        *r = 225; *g = 125; *b = 35;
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

/* ---------- Save / Load ---------- */
static SaveBlob saveBuf __attribute__((aligned(64)));
static SaveBlob loadBuf __attribute__((aligned(64)));

static void packSaveBlob(SaveBlob *b)
{
    int i;
    memset(b, 0, sizeof(SaveBlob));
    b->magic = SAVE_MAGIC;
    b->objCount = objCount;
    b->activeObj = activeObj;
    for (i = 0; i < MAX_OBJECTS; i++) b->objs[i] = objs[i];
    b->varScore = varScore;
    b->timerFrames = timerFrames;
    b->penDown = penDown;
    b->canvasCount = (canvasCount > MAX_CANVAS) ? MAX_CANVAS : canvasCount;
    for (i = 0; i < MAX_CANVAS; i++) b->canvas[i] = canvasDots[i];
}

static int applySaveBlob(const SaveBlob *b)
{
    int i;
    if (!b || b->magic != SAVE_MAGIC) return 0;
    if (b->objCount < 1 || b->objCount > MAX_OBJECTS) return 0;
    objCount = b->objCount;
    activeObj = (b->activeObj >= 0 && b->activeObj < objCount) ? b->activeObj : 0;
    for (i = 0; i < MAX_OBJECTS; i++) {
        objs[i] = b->objs[i];
        objs[i].pc = 0;
        objs[i].stepTick = 0;
        objs[i].waitFrames = 0;
        objs[i].sayMode = 0;
        objs[i].sayTimer = 0;
        if (objs[i].active) clampObjToStage(i);
    }
    varScore = b->varScore;
    timerFrames = b->timerFrames;
    penDown = b->penDown ? 1 : 0;
    running = 0;
    clearPenTrail();
    clearCanvasStrokes();
    for (i = 0; i < MAX_CANVAS; i++) {
        canvasDots[i] = b->canvas[i];
        if (canvasDots[i].active) {
            canvasCount++;
            canvasHead = (i + 1) % MAX_CANVAS;
        }
    }
    for (i = 0; i < MAX_CLONES; i++) clones[i].life = 0;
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
    mcOpen(0, 0, "/SCRATCH_MINI/PROJ1.SAV", 0x0202);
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
    mcOpen(0, 0, "/SCRATCH_MINI/PROJ1.SAV", 0x0001);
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
    if (saveToMc(&saveBuf)) setStatus("SAVED TO MC0", 90);
    else if (saveToUsb(&saveBuf)) setStatus("SAVED TO USB", 90);
    else setStatus("SAVED IN RAM", 90);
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

/* ---------- Project & Multi-Object VM Execution ---------- */
static void resetNewProject(void)
{
    int i;
    float x1, y1, x2, y2;
    for (i = 0; i < MAX_OBJECTS; i++) {
        memset(&objs[i], 0, sizeof(GameObject));
        objNameIdx[i] = i % PRESET_NAME_COUNT;
    }
    getStageRect(&x1, &y1, &x2, &y2);
    initObjectDefaults(0, "HERO", OBJ_PLAYER, 0, (x1 + x2) * 0.5f - 11.0f, (y1 + y2) * 0.5f - 11.0f);
    objCount = 1;
    activeObj = 0;

    varScore = 0;
    timerFrames = 0;
    penDown = 0;
    flashFrames = 0;
    shakeFrames = 0;
    winBannerTimer = 0;
    helpOpen = 0;
    clearPenTrail();
    clearCanvasStrokes();
    drawMode = 0;
    eraserMode = 0;
    for (i = 0; i < MAX_CLONES; i++) clones[i].life = 0;
    running = 0;
    pickerMode = PICK_NONE;
    palettePage = 0;
}

static void pushNodeToActive(ProgNode node)
{
    GameObject *o = &objs[activeObj];
    if (o->progLen < MAX_BLOCKS) {
        o->prog[o->progLen++] = node;
    }
}

static void addSimpleBlock(int blkId)
{
    ProgNode n;
    n.blkId = blkId;
    n.triggerMask = 0;
    n.actId = ACT_MOVE_10;
    n.condId = COND_EDGE;
    pushNodeToActive(n);
}

static void undoLastBlock(void)
{
    GameObject *o = &objs[activeObj];
    if (pickerMode != PICK_NONE) {
        pickerMode = PICK_NONE;
        return;
    }
    if (o->progLen > 0) {
        o->progLen--;
        if (o->pc >= o->progLen) o->pc = 0;
    }
}

static void execNodeFor(int idx, const ProgNode *n)
{
    GameObject *o = &objs[idx];
    int id = n->blkId;
    int trigMask = 0;
    if (isButtonTriggerBlk(id, &trigMask)) {
        if ((heldButtons & (u32)trigMask) != 0) {
            execSubActionFor(idx, n->actId);
            objIfOnEdgeBounce(idx);
        }
        return;
    }

    switch (id) {
        case BLK_MOVE_10:      objStepDirection(idx, 10.0f); break;
        case BLK_MOVE_BACK:    objStepDirection(idx, -10.0f); break;
        case BLK_DASH_24:      objStepDirection(idx, 24.0f); break;
        case BLK_STEP_BIG:     objStepDirection(idx, 36.0f); break;
        case BLK_TURN_CW:      o->dir = (o->dir + 1) % 4; break;
        case BLK_TURN_CCW:     o->dir = (o->dir + 3) % 4; break;
        case BLK_POINT_R:      o->dir = 0; break;
        case BLK_POINT_L:      o->dir = 2; break;
        case BLK_POINT_U:      o->dir = 3; break;
        case BLK_POINT_D:      o->dir = 1; break;
        case BLK_POINT_CURSOR: objPointTowardsCursor(idx); break;
        case BLK_POINT_PLAYER: objPointTowardsPlayer(idx); break;
        case BLK_CHASE_PLAYER: objPointTowardsPlayer(idx); objStepDirection(idx, (float)o->speed * 2.5f); break;
        case BLK_GOTO_CENTER:  objGoCenter(idx); break;
        case BLK_GOTO_RAND:    objGoRandom(idx); break;
        case BLK_GOTO_CURSOR:  objGoCursor(idx); break;
        case BLK_CHANGE_X:     objChangeX(idx, 12.0f); break;
        case BLK_CHANGE_Y:     objChangeY(idx, 12.0f); break;
        case BLK_BOUNCE_EDGE:  objIfOnEdgeBounce(idx); break;

        case BLK_SAY_HELLO:    o->sayMode = 1; o->sayTimer = 60; break;
        case BLK_SAY_SCORE:    o->sayMode = 2; o->sayTimer = 60; break;
        case BLK_SAY_EVENT:    o->sayMode = 3; o->sayTimer = 60; break;
        case BLK_SAY_CLEAR:    o->sayMode = 0; o->sayTimer = 0; break;
        case BLK_NEXT_COSTUME: o->costume = (o->costume + 1) % (o->customPixCount > 0 ? 5 : 4); break;
        case BLK_PREV_COSTUME: o->costume = (o->costume + 3) % 4; break;
        case BLK_NEXT_COLOR:   o->colorIdx = (o->colorIdx + 1) % 6; break;
        case BLK_RAND_COLOR:   o->colorIdx = nextRand(6); break;
        case BLK_SIZE_UP:      o->size += 4; clampObjToStage(idx); break;
        case BLK_SIZE_DOWN:    o->size -= 4; clampObjToStage(idx); break;
        case BLK_SIZE_100:     o->size = 22; clampObjToStage(idx); break;
        case BLK_SHOW:         o->visible = 1; break;
        case BLK_HIDE:         o->visible = 0; break;
        case BLK_TOGGLE_VIS:   o->visible = !o->visible; break;

        case BLK_PEN_DOWN:     penDown = 1; recordPenStampFor(idx, 0); break;
        case BLK_PEN_UP:       penDown = 0; break;
        case BLK_PEN_CLEAR:    clearPenTrail(); break;
        case BLK_STAMP:        recordPenStampFor(idx, 1); break;
        case BLK_FX_FLASH:     flashFrames = 6; break;
        case BLK_FX_SHAKE:     shakeFrames = 10; break;

        case BLK_STICK_CTRL:   objMoveByStick(idx); break;
        case BLK_BROADCAST:    o->sayMode = 3; o->sayTimer = 45; o->colorIdx = (o->colorIdx + 1) % 6; break;

        case BLK_IF_COND:
            if (evalConditionFor(idx, n->condId)) {
                execSubActionFor(idx, n->actId);
                objIfOnEdgeBounce(idx);
            }
            break;
        case BLK_WAIT_6F:      o->waitFrames = 6; break;
        case BLK_WAIT_20F:     o->waitFrames = 20; break;
        case BLK_WAIT_60F:     o->waitFrames = 60; break;
        case BLK_REPEAT_3: {
            int r;
            for (r = 0; r < 3; r++) {
                objStepDirection(idx, 6.0f);
                objIfOnEdgeBounce(idx);
            }
            break;
        }
        case BLK_REPEAT_5: {
            int r;
            for (r = 0; r < 5; r++) {
                objStepDirection(idx, 7.0f);
                objIfOnEdgeBounce(idx);
            }
            break;
        }
        case BLK_SPIN_4: {
            int r;
            for (r = 0; r < 4; r++) {
                o->dir = (o->dir + 1) % 4;
                objStepDirection(idx, 6.0f);
                objIfOnEdgeBounce(idx);
            }
            break;
        }
        case BLK_CLONE_BURST:  spawnCloneBurstFor(idx); break;
        case BLK_VAR_INC:      varScore++; break;
        case BLK_VAR_ADD5:     varScore += 5; break;
        case BLK_VAR_DEC:      varScore--; break;
        case BLK_VAR_ZERO:     varScore = 0; break;
        case BLK_STOP_ALL:     running = 0; break;
        default: break;
    }
}

/* Built-in smart type behaviors when autoRule is enabled */
static void runTypeAutoInteractions(void)
{
    int i;
    if (!objs[0].active || !objs[0].visible) return;
    for (i = 1; i < MAX_OBJECTS; i++) {
        if (!objs[i].active || !objs[i].visible || !objs[i].autoRule) continue;
        if (objectsOverlap(0, i)) {
            if (objs[i].objType == OBJ_COIN) {
                varScore += 1;
                flashFrames = 3;
                objGoRandom(i);
                setStatus("+1 COIN!", 45);
            } else if (objs[i].objType == OBJ_ENEMY) {
                if (varScore > 0) varScore--;
                shakeFrames = 10;
                objGoCenter(0);
                setStatus("HIT ENEMY!", 55);
            } else if (objs[i].objType == OBJ_GOAL) {
                varScore += 10;
                winBannerTimer = 90;
                flashFrames = 8;
                objGoRandom(i);
                setStatus("GOAL +10!", 70);
            }
        }
    }
}

static void stepVM(void)
{
    int i, anyBlocks = 0;
    if (statusTimer > 0) statusTimer--;
    if (flashFrames > 0) flashFrames--;
    if (shakeFrames > 0) shakeFrames--;
    if (winBannerTimer > 0) winBannerTimer--;

    for (i = 0; i < MAX_OBJECTS; i++) {
        if (objs[i].active && objs[i].sayTimer > 0) {
            objs[i].sayTimer--;
            if (objs[i].sayTimer == 0) objs[i].sayMode = 0;
        }
        if (objs[i].active && objs[i].progLen > 0) anyBlocks = 1;
    }
    updateClones();

    if (!running) return;
    if (!anyBlocks && objCount <= 1) {
        running = 0;
        return;
    }

    timerFrames++;
    for (i = 0; i < MAX_OBJECTS; i++) {
        GameObject *o = &objs[i];
        if (!o->active || o->progLen <= 0) continue;
        if (o->waitFrames > 0) {
            o->waitFrames--;
            continue;
        }
        o->stepTick++;
        if (o->stepTick >= 4) {
            o->stepTick = 0;
            if (o->pc >= o->progLen) o->pc = 0;
            evalObjIdx = i;
            execNodeFor(i, &o->prog[o->pc]);
            o->pc++;
            if (o->pc >= o->progLen) o->pc = 0;
        }
    }
    runTypeAutoInteractions();
}

/* ---------- Navigation & Clicks ---------- */
static int hitRect(float x, float y, float w, float h)
{
    return (curX >= x && curX <= x + w && curY >= y && curY <= y + h);
}

static void toggleFullScreenStage(void)
{
    int i;
    fullScreenStage = !fullScreenStage;
    if (fullScreenStage) helpOpen = 0;
    for (i = 0; i < MAX_OBJECTS; i++) {
        if (objs[i].active) clampObjToStage(i);
    }
}

static void toggleRunState(void)
{
    int i;
    running = !running;
    if (running) {
        for (i = 0; i < MAX_OBJECTS; i++) {
            objs[i].pc = 0;
            objs[i].stepTick = 0;
            objs[i].waitFrames = 0;
        }
    }
}

static void cycleActiveObject(int dir)
{
    if (objCount <= 1) return;
    activeObj = (activeObj + dir + objCount) % objCount;
    while (!objs[activeObj].active) {
        activeObj = (activeObj + dir + objCount) % objCount;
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

static void handlePickerClick(void)
{
    int i;
    if (hitRect(468.0f, 76.0f, 120.0f, 28.0f)) {
        pickerMode = PICK_NONE;
        return;
    }

    if (pickerMode == PICK_OBJ_SET) {
        GameObject *o = &objs[activeObj];
        /* 1) Cycle Object Name */
        if (hitRect(48.0f, 124.0f, 255.0f, 36.0f)) {
            objNameIdx[activeObj] = (objNameIdx[activeObj] + 1) % PRESET_NAME_COUNT;
            snprintf(o->name, sizeof(o->name), "%s", PRESET_OBJ_NAMES[objNameIdx[activeObj]]);
            return;
        }
        /* 2) Cycle Object Type */
        if (hitRect(324.0f, 124.0f, 255.0f, 36.0f)) {
            o->objType = (o->objType + 1) % OBJ_TYPE_COUNT;
            return;
        }
        /* 3) Cycle Object Color */
        if (hitRect(48.0f, 174.0f, 255.0f, 36.0f)) {
            o->colorIdx = (o->colorIdx + 1) % 6;
            return;
        }
        /* 4) Cycle Object Size */
        if (hitRect(324.0f, 174.0f, 255.0f, 36.0f)) {
            o->size = (o->size >= 44) ? 14 : (o->size + 6);
            clampObjToStage(activeObj);
            return;
        }
        /* 5) Cycle Object Speed */
        if (hitRect(48.0f, 224.0f, 255.0f, 36.0f)) {
            o->speed = (o->speed >= 6) ? 1 : (o->speed + 1);
            return;
        }
        /* 6) Toggle Type Auto-Rule */
        if (hitRect(324.0f, 224.0f, 255.0f, 36.0f)) {
            o->autoRule = !o->autoRule;
            return;
        }
        /* 7) Bake Current Canvas Drawing into THIS Object */
        if (hitRect(48.0f, 276.0f, 255.0f, 36.0f)) {
            if (bakeCanvasIntoObject(activeObj, 0) > 0) {
                clearCanvasStrokes();
                setStatus("APPLIED DRAWING!", 70);
            } else {
                setStatus("DRAW FIRST IN DRW", 70);
            }
            return;
        }
        /* 8) Quick Preset AI Blocks for this Object */
        if (hitRect(324.0f, 276.0f, 255.0f, 36.0f)) {
            o->progLen = 0;
            if (o->objType == OBJ_PLAYER) {
                addSimpleBlock(BLK_STICK_CTRL);
            } else if (o->objType == OBJ_ENEMY) {
                addSimpleBlock(BLK_CHASE_PLAYER);
                addSimpleBlock(BLK_BOUNCE_EDGE);
            } else if (o->objType == OBJ_COIN || o->objType == OBJ_GOAL) {
                addSimpleBlock(BLK_TURN_CW);
                addSimpleBlock(BLK_NEXT_COLOR);
            } else {
                addSimpleBlock(BLK_MOVE_10);
                addSimpleBlock(BLK_BOUNCE_EDGE);
            }
            setStatus("PRESET BLOCKS SET", 70);
            return;
        }
        /* 9) Add Another New Object (+NEW OBJ) */
        if (hitRect(48.0f, 330.0f, 255.0f, 40.0f)) {
            createNewObjectFromCanvasOrPreset();
            return;
        }
        /* 10) Delete Active Object (if activeObj > 0) */
        if (hitRect(324.0f, 330.0f, 255.0f, 40.0f)) {
            if (activeObj > 0) {
                int j;
                for (j = activeObj; j < objCount - 1; j++) {
                    objs[j] = objs[j + 1];
                    objNameIdx[j] = objNameIdx[j + 1];
                }
                objCount--;
                memset(&objs[objCount], 0, sizeof(GameObject));
                if (activeObj >= objCount) activeObj = objCount - 1;
                setStatus("OBJECT REMOVED", 70);
            } else {
                setStatus("CANNOT DEL HERO", 70);
            }
            return;
        }
        return;
    }

    if (pickerMode == PICK_IF_COND) {
        for (i = 0; i < COND_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 38.0f + (float)col * 284.0f;
            float py = 112.0f + (float)row * 34.0f;
            if (hitRect(px, py, 268.0f, 28.0f)) {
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
            float px = 38.0f + (float)col * 284.0f;
            float py = 110.0f + (float)row * 19.5f;
            if (hitRect(px, py, 268.0f, 16.0f)) {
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
                pushNodeToActive(n);
                pickerMode = PICK_NONE;
                return;
            }
        }
    }
}

static void handleClick(void)
{
    if (screen == SCR_HOME) {
        if (hitRect(180.0f, 196.0f, 280.0f, 48.0f)) {
            fullScreenStage = 0;
            resetNewProject();
            setStatus("NEW PROJECT", 70);
            screen = SCR_EDITOR;
        } else if (hitRect(180.0f, 258.0f, 280.0f, 48.0f)) {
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

        /* RUN / STOP */
        if (hitRect(14.0f, 16.0f, 88.0f, 34.0f)) {
            toggleRunState();
            return;
        }

        /* CLR */
        if (hitRect(106.0f, 16.0f, 46.0f, 34.0f) && !fullScreenStage) {
            objs[activeObj].progLen = 0;
            running = 0;
            objs[activeObj].pc = 0;
            objs[activeObj].waitFrames = 0;
            clearPenTrail();
            return;
        }

        /* DRW (Canvas Draw Mode) */
        if (hitRect(156.0f, 16.0f, 46.0f, 34.0f)) {
            drawMode = !drawMode;
            if (drawMode) helpOpen = 0;
            setStatus(drawMode ? "DRAW ON" : "DRAW OFF", 60);
            return;
        }

        /* SET (Object Settings & Custom Object Creator) */
        if (hitRect(206.0f, 16.0f, 52.0f, 34.0f)) {
            pickerMode = PICK_OBJ_SET;
            return;
        }

        /* SAVE */
        if (hitRect(262.0f, 16.0f, 64.0f, 34.0f)) {
            saveProject();
            return;
        }

        /* HELP */
        if (hitRect(330.0f, 16.0f, 64.0f, 34.0f)) {
            helpOpen = !helpOpen;
            return;
        }

        /* FULLSCREEN */
        if (hitRect(398.0f, 16.0f, 114.0f, 34.0f)) {
            toggleFullScreenStage();
            return;
        }

        /* BACK */
        if (hitRect(518.0f, 16.0f, 102.0f, 34.0f)) {
            running = 0;
            helpOpen = 0;
            fullScreenStage = 0;
            screen = SCR_HOME;
            return;
        }

        /* Draw Mode bottom toolbar inside stage */
        if (drawMode) {
            float sx1, sy1, sx2, sy2;
            getStageRect(&sx1, &sy1, &sx2, &sy2);
            if (hitRect(sx1 + 6.0f, sy2 - 30.0f, 68.0f, 22.0f)) {
                eraserMode = 0;
                drawColorIdx = (drawColorIdx + 1) % 6;
                return;
            }
            if (hitRect(sx1 + 78.0f, sy2 - 30.0f, 74.0f, 22.0f)) {
                eraserMode = !eraserMode;
                return;
            }
            if (hitRect(sx1 + 156.0f, sy2 - 30.0f, 118.0f, 22.0f)) {
                createNewObjectFromCanvasOrPreset();
                return;
            }
            if (hitRect(sx1 + 278.0f, sy2 - 30.0f, 98.0f, 22.0f)) {
                clearCanvasStrokes();
                setStatus("CANVAS CLEARED", 60);
                return;
            }
        }

        if (fullScreenStage) return;

        /* Object Switcher Tabs at top of left panel (y = 57..71) */
        if (hitRect(14.0f, 57.0f, 134.0f, 14.0f)) {
            cycleActiveObject(1);
            return;
        }
        if (hitRect(152.0f, 57.0f, 64.0f, 14.0f)) {
            createNewObjectFromCanvasOrPreset();
            return;
        }

        /* Page switch button */
        if (hitRect(154.0f, 75.0f, 62.0f, 13.0f)) {
            cyclePalettePage(1);
            return;
        }

        /* Block Palette Clicks */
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
                float by = 91.0f + (float)row * 19.5f;
                if (by + 15.0f < 252.0f && hitRect(bx, by, 98.0f, 15.0f)) {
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

            /* Active Object's Script List Click to Remove */
            GameObject *o = &objs[activeObj];
            for (i = 0; i < o->progLen; i++) {
                float sy = 268.0f + (float)i * 10.5f;
                if (sy + 8.5f < 434.0f && hitRect(14.0f, sy, 202.0f, 8.5f)) {
                    int j;
                    for (j = i; j < o->progLen - 1; j++) o->prog[j] = o->prog[j + 1];
                    o->progLen--;
                    if (o->pc >= o->progLen) o->pc = 0;
                    return;
                }
            }
        }
    }
}

/* ---------- Drawing ---------- */
static void drawObjectVisual(const GameObject *o)
{
    int sr, sg, sb;
    float sz = (float)o->size;
    spriteColor(o->colorIdx, &sr, &sg, &sb);

    if (o->costume == 4 && o->customPixCount > 0) {
        int i;
        float pSz = sz * 0.24f;
        if (pSz < 4.0f) pSz = 4.0f;
        for (i = 0; i < o->customPixCount; i++) {
            if (o->customPix[i].active) {
                int pr, pg, pb;
                spriteColor(o->customPix[i].colorIdx, &pr, &pg, &pb);
                float px = o->x + o->customPix[i].dx * (sz - pSz);
                float py = o->y + o->customPix[i].dy * (sz - pSz);
                block25D(px, py, pSz, pSz, 3.0f, pr, pg, pb);
            }
        }
        return;
    }

    if (o->costume == 0) {
        block25D(o->x, o->y, sz, sz, 6.0f, sr, sg, sb);
    } else if (o->costume == 1) {
        float q = sz * 0.25f;
        block25D(o->x + q, o->y, sz * 0.5f, sz, 5.0f, sr, sg, sb);
        block25D(o->x, o->y + q, sz, sz * 0.5f, 5.0f, sr + 25, sg + 25, sb + 25);
    } else if (o->costume == 2) {
        float t = sz * 0.34f;
        block25D(o->x + t, o->y, t, sz, 5.0f, sr, sg, sb);
        block25D(o->x, o->y + t, sz, t, 5.0f, sr, sg, sb);
    } else {
        block25D(o->x, o->y + sz * 0.2f, sz * 0.7f, sz * 0.6f, 6.0f, sr, sg, sb);
        block25D(o->x + sz * 0.55f, o->y + sz * 0.32f, sz * 0.45f, sz * 0.36f, 6.0f, 255, 240, 120);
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
    center(102.0f, 2.7f, "DRAW OBJECTS  NAME & SET TYPE", 235, 242, 255);
    center(126.0f, 2.5f, "EACH OBJECT HAS ITS OWN BLOCKS", 170, 245, 210);
    center(150.0f, 2.4f, "L2/R2 SWITCH OBJ  SET CONFIGURES", 255, 215, 110);

    block25D(180.0f, 196.0f, 280.0f, 48.0f, hovNew ? 5.0f : 3.5f,
             hovNew ? 90 : 45, hovNew ? 210 : 140, hovNew ? 130 : 230);
    center(210.0f, 4.6f, "NEW PROJECT", 255, 255, 255);

    block25D(180.0f, 258.0f, 280.0f, 48.0f, hovLoad ? 5.0f : 3.5f,
             hovLoad ? 240 : 195, hovLoad ? 175 : 125, hovLoad ? 55 : 35);
    center(272.0f, 4.6f, "LOAD PROJECT", 255, 255, 255);

    if (statusTimer > 0) center(336.0f, 2.6f, statusMsg, 145, 245, 185);
}

static void drawPickerOverlay(void)
{
    int i;
    box(24.0f, 64.0f, 592.0f, 366.0f, 18, 22, 42);
    box(24.0f, 64.0f, 592.0f, 4.0f, 90, 210, 255);

    if (pickerMode == PICK_OBJ_SET) {
        GameObject *o = &objs[activeObj];
        char hdr[48], b1[40], b2[40], b3[40], b4[40], b5[40], b6[40];
        snprintf(hdr, sizeof(hdr), "OBJECT %d SETTINGS: %s", activeObj + 1, o->name);
        text(42.0f, 80.0f, 2.5f, hdr, 120, 235, 255);

        box(468.0f, 76.0f, 120.0f, 28.0f, 55, 175, 110);
        text(496.0f, 84.0f, 2.5f, "DONE", 255, 255, 255);

        snprintf(b1, sizeof(b1), "NAME: %s", o->name);
        snprintf(b2, sizeof(b2), "TYPE: %s", OBJ_TYPE_NAMES[o->objType]);
        snprintf(b3, sizeof(b3), "COLOR: %d", o->colorIdx + 1);
        snprintf(b4, sizeof(b4), "SIZE: %d", o->size);
        snprintf(b5, sizeof(b5), "SPEED: %d", o->speed);
        snprintf(b6, sizeof(b6), "AUTO RULE: %s", o->autoRule ? "ON" : "OFF");

        block25D(48.0f, 124.0f, 255.0f, 34.0f, 3.0f, 55, 135, 225);
        text(62.0f, 134.0f, 2.3f, b1, 255, 255, 255);

        block25D(324.0f, 124.0f, 255.0f, 34.0f, 3.0f, 165, 85, 235);
        text(338.0f, 134.0f, 2.3f, b2, 255, 255, 255);

        block25D(48.0f, 174.0f, 255.0f, 34.0f, 3.0f, 45, 175, 145);
        text(62.0f, 184.0f, 2.3f, b3, 255, 255, 255);

        block25D(324.0f, 174.0f, 255.0f, 34.0f, 3.0f, 65, 125, 195);
        text(338.0f, 184.0f, 2.3f, b4, 255, 255, 255);

        block25D(48.0f, 224.0f, 255.0f, 34.0f, 3.0f, 215, 155, 45);
        text(62.0f, 234.0f, 2.3f, b5, 255, 255, 255);

        block25D(324.0f, 224.0f, 255.0f, 34.0f, 3.0f, 65, 175, 95);
        text(338.0f, 234.0f, 2.3f, b6, 255, 255, 255);

        block25D(48.0f, 276.0f, 255.0f, 34.0f, 3.0f, 45, 165, 195);
        text(58.0f, 286.0f, 2.15f, "USE CANVAS DRAWING", 255, 255, 255);

        block25D(324.0f, 276.0f, 255.0f, 34.0f, 3.0f, 225, 125, 45);
        text(334.0f, 286.0f, 2.15f, "GIVE PRESET BLOCKS", 255, 255, 255);

        block25D(48.0f, 330.0f, 255.0f, 38.0f, 3.0f, 55, 195, 115);
        text(66.0f, 342.0f, 2.35f, "+ CREATE NEW OBJ", 255, 255, 255);

        block25D(324.0f, 330.0f, 255.0f, 38.0f, 3.0f, 195, 65, 75);
        text(348.0f, 342.0f, 2.35f, "DELETE THIS OBJ", 255, 255, 255);

        text(48.0f, 392.0f, 2.15f, "CLOSE SETTINGS TO ADD CUSTOM BLOCKS FOR THIS OBJ", 255, 230, 120);
        return;
    }

    if (pickerMode == PICK_BTN_ACT) {
        char hdr[48];
        snprintf(hdr, sizeof(hdr), "[%s] %s DO WHAT", objs[activeObj].name, blkLabel(pendingTriggerBlk));
        text(42.0f, 80.0f, 2.4f, hdr, 120, 235, 255);
    } else if (pickerMode == PICK_IF_COND) {
        char hdr[48];
        snprintf(hdr, sizeof(hdr), "[%s] IF WHAT HAPPENS", objs[activeObj].name);
        text(42.0f, 80.0f, 2.4f, hdr, 255, 215, 75);
    } else if (pickerMode == PICK_IF_ACT) {
        char hdr[48];
        snprintf(hdr, sizeof(hdr), "[%s] THEN DO WHAT", objs[activeObj].name);
        text(42.0f, 80.0f, 2.4f, hdr, 140, 245, 160);
    }

    box(468.0f, 76.0f, 120.0f, 28.0f, 195, 65, 80);
    text(488.0f, 84.0f, 2.5f, "CANCEL", 255, 255, 255);

    if (pickerMode == PICK_IF_COND) {
        for (i = 0; i < COND_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 38.0f + (float)col * 284.0f;
            float py = 112.0f + (float)row * 34.0f;
            int hov = hitRect(px, py, 268.0f, 28.0f);
            block25D(px, py, 268.0f, 26.0f, hov ? 3.5f : 2.0f,
                     hov ? 245 : 215, hov ? 195 : 165, hov ? 55 : 35);
            text(px + 10.0f, py + 6.0f, 2.15f, condLabel(i), 255, 255, 255);
        }
    } else {
        for (i = 0; i < ACT_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 38.0f + (float)col * 284.0f;
            float py = 110.0f + (float)row * 19.5f;
            int hov = hitRect(px, py, 268.0f, 16.0f);
            int r = 65, g = 145, b = 245;
            if (i >= ACT_NEXT_COSTUME && i <= ACT_TOGGLE_VIS) { r = 155; g = 85; b = 245; }
            else if (i >= ACT_VAR_INC && i <= ACT_VAR_ZERO) { r = 45; g = 175; b = 95; }
            else if (i >= ACT_SAY_HELLO) { r = 225; g = 135; b = 35; }
            block25D(px, py, 268.0f, 15.0f, hov ? 2.0f : 1.0f,
                     hov ? r + 35 : r, hov ? g + 35 : g, hov ? b + 35 : b);
            text(px + 10.0f, py + 2.5f, 1.6f, actLabel(i), 255, 255, 255);
        }
    }
}

static void drawEditor(void)
{
    float x1, y1, x2, y2;
    char hud[64];
    int i;
    GameObject *curObj = &objs[activeObj];
    getStageRect(&x1, &y1, &x2, &y2);

    /* Top Bar Panel */
    box(10.0f, 12.0f, 616.0f, 40.0f, 16, 21, 38);

    box(14.0f, 16.0f, 88.0f, 34.0f, running ? 220 : 50, running ? 80 : 185, 95);
    text(28.0f, 26.0f, 2.9f, running ? "STOP" : "RUN", 255, 255, 255);

    if (!fullScreenStage) {
        box(106.0f, 16.0f, 46.0f, 34.0f, 175, 95, 45);
        text(110.0f, 26.0f, 2.15f, "CLR", 255, 255, 255);
    } else {
        snprintf(hud, sizeof(hud), "SCR:%d", varScore);
        text(106.0f, 26.0f, 2.15f, hud, 255, 220, 100);
    }

    box(156.0f, 16.0f, 46.0f, 34.0f, drawMode ? 45 : 85, drawMode ? 190 : 75, drawMode ? 120 : 145);
    text(160.0f, 26.0f, 2.15f, "DRW", 255, 255, 255);

    box(206.0f, 16.0f, 52.0f, 34.0f, 155, 85, 225);
    text(212.0f, 26.0f, 2.15f, "SET", 255, 255, 255);

    box(262.0f, 16.0f, 64.0f, 34.0f, 55, 145, 215);
    text(268.0f, 26.0f, 2.25f, "SAVE", 255, 255, 255);

    box(330.0f, 16.0f, 64.0f, 34.0f, helpOpen ? 225 : 55, helpOpen ? 175 : 105, helpOpen ? 45 : 175);
    text(336.0f, 26.0f, 2.25f, "HELP", 255, 255, 255);

    box(398.0f, 16.0f, 114.0f, 34.0f, fullScreenStage ? 55 : 70, fullScreenStage ? 165 : 115, fullScreenStage ? 135 : 195);
    text(406.0f, 26.0f, 2.25f, fullScreenStage ? "EXIT FULL" : "FULLSCREEN", 255, 255, 255);

    box(518.0f, 16.0f, 102.0f, 34.0f, 80, 80, 118);
    text(540.0f, 26.0f, 3.0f, "BACK", 255, 255, 255);

    if (!fullScreenStage) {
        int startIdx = palettePage * PAGE_SIZE;
        int endIdx = startIdx + PAGE_SIZE;
        char objTag[24], pgTag[16], scrHdr[32];
        if (endIdx > BLK_COUNT) endIdx = BLK_COUNT;

        box(10.0f, 56.0f, 212.0f, 382.0f, 15, 20, 36);

        /* Active Object Switcher & "+OBJ" button */
        snprintf(objTag, sizeof(objTag), "O%d:%s", activeObj + 1, curObj->name);
        box(14.0f, 57.0f, 134.0f, 14.0f, 135, 75, 205);
        text(18.0f, 59.0f, 1.65f, objTag, 255, 255, 255);

        box(152.0f, 57.0f, 64.0f, 14.0f, 45, 175, 115);
        text(158.0f, 59.0f, 1.65f, "+OBJ", 255, 255, 255);

        /* Block Palette Header */
        text(14.0f, 75.0f, 1.8f, "BLOCKS (L1/R1)", 180, 220, 255);
        snprintf(pgTag, sizeof(pgTag), "P%d/%d", palettePage + 1, totalPages());
        box(154.0f, 75.0f, 62.0f, 13.0f, 65, 105, 175);
        text(161.0f, 77.0f, 1.6f, pgTag, 255, 255, 150);

        for (i = startIdx; i < endIdx; i++) {
            int localIdx = i - startIdx;
            int col = (localIdx < 8) ? 0 : 1;
            int row = (col == 0) ? localIdx : (localIdx - 8);
            float bx = (col == 0) ? 14.0f : 118.0f;
            float by = 91.0f + (float)row * 19.5f;
            float bw = 98.0f;
            int r, g, b;
            int hov = hitRect(bx, by, bw, 15.0f);
            int sel = (i == selectedBlk);
            if (by + 15.0f >= 252.0f) continue;
            blkColor(i, &r, &g, &b);
            if (sel) box(bx - 2.0f, by - 1.0f, bw + 4.0f, 17.0f, 255, 245, 130);
            block25D(bx, by, bw, 14.0f, (hov || sel) ? 2.5f : 1.5f,
                     (hov || sel) ? r + 35 : r, (hov || sel) ? g + 35 : g, (hov || sel) ? b + 35 : b);
            text(bx + 4.0f, by + 3.5f, 1.45f, blkLabel(i), 255, 255, 255);
        }

        box(14.0f, 249.0f, 202.0f, 2.0f, 60, 80, 120);
        snprintf(scrHdr, sizeof(scrHdr), "%s BLOCKS (%s)", curObj->name, OBJ_TYPE_NAMES[curObj->objType]);
        text(14.0f, 254.0f, 1.7f, scrHdr, 255, 220, 95);

        for (i = 0; i < curObj->progLen; i++) {
            float sy = 268.0f + (float)i * 10.5f;
            char lineBuf[56];
            int r, g, b;
            if (sy + 8.5f >= 434.0f) break;
            blkColor(curObj->prog[i].blkId, &r, &g, &b);
            if (running && i == (curObj->pc > 0 ? curObj->pc - 1 : 0)) {
                box(12.0f, sy - 1.0f, 206.0f, 10.5f, 255, 240, 110);
            }
            box(14.0f, sy, 202.0f, 8.5f, r, g, b);
            nodeDisplayText(&curObj->prog[i], lineBuf, sizeof(lineBuf));
            text(18.0f, sy + 1.5f, 1.35f, lineBuf, 255, 255, 255);
        }
    }

    /* Stage Box */
    box(x1 - 3.0f, y1 - 3.0f, x2 - x1 + 6.0f, y2 - y1 + 6.0f, 52, 66, 112);
    if (flashFrames > 0) box(x1, y1, x2 - x1, y2 - y1, 105, 125, 180);
    else box(x1, y1, x2 - x1, y2 - y1, 13, 17, 32);

    if (drawMode) {
        snprintf(hud, sizeof(hud), "DRAW OBJ -> CLICK MAKE OBJ");
    } else if (statusTimer > 0) {
        snprintf(hud, sizeof(hud), "SCR:%d  %s", varScore, statusMsg);
    } else {
        snprintf(hud, sizeof(hud), "SCR:%d  T:%dS  OBJS:%d", varScore, timerFrames / 60, objCount);
    }
    text(x1 + 8.0f, y1 + 8.0f, 2.2f, hud, drawMode ? 130 : 145, drawMode ? 245 : 210, drawMode ? 185 : 240);

    /* Freehand Canvas Strokes */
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
            box(trail[i].x + 6.0f, trail[i].y + 6.0f, 6.0f, 6.0f, tr, tg, tb);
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

    /* All Active Objects on Stage */
    for (i = 0; i < MAX_OBJECTS; i++) {
        if (objs[i].active && objs[i].visible) {
            if (i == activeObj && !running) {
                box(objs[i].x - 3.0f, objs[i].y - 3.0f, (float)objs[i].size + 6.0f, (float)objs[i].size + 6.0f, 255, 235, 110);
            }
            drawObjectVisual(&objs[i]);

            if (objs[i].sayMode != 0) {
                char sayBuf[24];
                float bx = objs[i].x;
                float by = objs[i].y - 24.0f;
                if (by < y1 + 4.0f) by = objs[i].y + (float)objs[i].size + 4.0f;
                if (objs[i].sayMode == 1) snprintf(sayBuf, sizeof(sayBuf), "HELLO!");
                else if (objs[i].sayMode == 2) snprintf(sayBuf, sizeof(sayBuf), "SCR:%d", varScore);
                else snprintf(sayBuf, sizeof(sayBuf), "%s", objs[i].name);
                box(bx - 2.0f, by - 2.0f, 76.0f, 18.0f, 245, 245, 255);
                text(bx + 3.0f, by + 2.0f, 2.1f, sayBuf, 20, 30, 60);
            }
        }
    }

    if (winBannerTimer > 0) {
        center(190.0f, 4.5f, "STAGE CLEAR!", 110, 255, 160);
    }

    if (drawMode && pickerMode == PICK_NONE) {
        int cr, cg, cb;
        spriteColor(drawColorIdx, &cr, &cg, &cb);
        box(x1 + 6.0f, y2 - 30.0f, 68.0f, 22.0f, cr, cg, cb);
        text(x1 + 12.0f, y2 - 25.0f, 2.15f, "COLOR", 10, 15, 25);

        box(x1 + 78.0f, y2 - 30.0f, 74.0f, 22.0f, eraserMode ? 220 : 55, eraserMode ? 75 : 95, eraserMode ? 85 : 155);
        text(x1 + 84.0f, y2 - 25.0f, 2.15f, eraserMode ? "ERASE" : "BRUSH", 255, 255, 255);

        box(x1 + 156.0f, y2 - 30.0f, 118.0f, 22.0f, 45, 185, 110);
        text(x1 + 164.0f, y2 - 25.0f, 2.15f, "MAKE OBJ", 255, 255, 255);

        box(x1 + 278.0f, y2 - 30.0f, 98.0f, 22.0f, 175, 65, 65);
        text(x1 + 292.0f, y2 - 25.0f, 2.15f, "WIPE", 255, 255, 255);
    }

    if (helpOpen && pickerMode == PICK_NONE) {
        float cw = (x2 - x1) - 24.0f;
        float cx = x1 + 12.0f;
        float cy = y2 - 74.0f;
        box(cx - 2.0f, cy - 2.0f, cw + 4.0f, 64.0f, 255, 220, 95);
        box(cx, cy, cw, 60.0f, 16, 22, 42);
        text(cx + 8.0f, cy + 10.0f, 2.15f, "1. DRW -> DRAW -> MAKE OBJ", 255, 235, 120);
        text(cx + 8.0f, cy + 32.0f, 2.15f, "2. SET -> NAME/TYPE  3. ADD BLOCKS", 155, 245, 185);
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
            if (hit & PAD_L2) cycleActiveObject(-1);
            if (hit & PAD_R2) cycleActiveObject(1);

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
