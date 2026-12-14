/* SCRATCH MINI ENGINE v7 (NO SAVE) - PS2 gsKit + libpad
   Everything lives in RAM and resets on reboot.
   - Left Analog Stick moves virtual cursor; X selects/clicks; TRIANGLE undoes/pops last block.
   - D-Pad (Up/Down/Left/Right) cycles/selects blocks & moves across columns.
   - START runs/stops script; SELECT toggles Fullscreen Stage.
   - Clean blocks: IF X menu, IF condition + sub-block, END block. */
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

#define MAX_BLOCKS   24
#define BASE_AX1     230.0f
#define BASE_AY1     76.0f
#define BASE_AX2     616.0f
#define BASE_AY2     412.0f

enum {
    /* Motion blocks (Blue) */
    BLK_MOVE_RX = 0,     /* X + 10 */
    BLK_MOVE_LX,         /* X - 10 */
    BLK_MOVE_DY,         /* Y + 10 */
    BLK_MOVE_UY,         /* Y - 10 */
    BLK_STICK_STEP,      /* STICK MOVE */
    BLK_BOUNCE,          /* BOUNCE EDGE */
    BLK_GOTO_CENTER,     /* GO CENTER */
    BLK_RAND_POS,        /* RANDOM POS */
    BLK_STEP_DIR,        /* STEP DIR */
    BLK_TURN_CW,         /* TURN CW */

    /* Looks blocks (Purple) */
    BLK_NEXT_COLOR,      /* NEXT COLOR */
    BLK_GROW_SIZE,       /* SIZE + 4 */
    BLK_SHRINK_SIZE,     /* SIZE - 4 */
    BLK_TOGGLE_VIS,      /* SHOW/HIDE */

    /* Control / Condition / End blocks (Yellow / Gold) */
    BLK_IF_X,            /* IF X -> opens action picker for X */
    BLK_IF_COND,         /* IF -> opens condition picker + action picker */
    BLK_END,             /* END -> marks end of conditional / loop segment */
    BLK_WAIT_SHORT,      /* WAIT 6F */
    BLK_WAIT_LONG,       /* WAIT 18F */
    BLK_REPEAT_BOOST,    /* REPEAT 3X */
    BLK_REPEAT_SPIN,     /* SPIN 4X */
    BLK_SET_X_LEFT,      /* GO LEFT */
    BLK_SET_X_RIGHT,     /* GO RIGHT */
    BLK_SET_Y_TOP,       /* GO TOP */
    BLK_SET_Y_BOT,       /* GO BOTTOM */
    BLK_SIZE_RESET,      /* SIZE 20 */
    BLK_SHOW_SPRITE,     /* SHOW */
    BLK_HIDE_SPRITE,     /* HIDE */
    BLK_COUNT_STEP,      /* CNT + 1 STEP */

    BLK_COUNT
};

enum {
    COND_EDGE = 0,       /* touching stage box edge */
    COND_COLOR_CHG,      /* sprite color changed since last check */
    COND_SIZE_BIG,       /* sprite size >= 32 */
    COND_HIDDEN,         /* sprite is hidden */
    COND_COUNT
};

enum {
    ACT_MOVE_RX = 0,
    ACT_MOVE_LX,
    ACT_MOVE_DY,
    ACT_MOVE_UY,
    ACT_STEP_DIR,
    ACT_TURN_CW,
    ACT_NEXT_COLOR,
    ACT_GROW_SIZE,
    ACT_SHRINK_SIZE,
    ACT_GOTO_CENTER,
    ACT_RAND_POS,
    ACT_BOUNCE,
    ACT_COUNT
};

enum { SCR_HOME = 0, SCR_EDITOR };

/* Picker overlay modes:
   0 = none
   1 = IF X action picker
   2 = IF condition picker (then transitions to mode 3)
   3 = IF condition action picker */
enum { PICK_NONE = 0, PICK_IF_X_ACT, PICK_IF_COND, PICK_IF_ACT };

typedef struct {
    int blkId;
    int actId;   /* used when blkId == BLK_IF_X or BLK_IF_COND */
    int condId;  /* used when blkId == BLK_IF_COND */
} ProgNode;

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));

static int screen = SCR_HOME;
static int pickerMode = PICK_NONE;
static int pendingCond = COND_EDGE;
static float curX = 320.0f;
static float curY = 224.0f;

/* Analog stick state */
static float stickX = 0.0f;
static float stickY = 0.0f;
static int btnXHeld = 0;
static int btnSqHeld = 0;
static int btnTriHeld = 0;
static int btnCirHeld = 0;

/* Block palette navigation & RNG */
static int selectedBlk = 0;
static int rngSeed = 1337;

/* Sprite state (in RAM only) */
static float spX = 415.0f;
static float spY = 235.0f;
static float spVx = 2.5f;
static float spVy = 2.0f;
static float spDir = 0.0f; /* 0=right, 1=down, 2=left, 3=up */
static int spSize = 20;
static int spVisible = 1;
static int spColorIdx = 0;
static int lastTrackedColor = 0;
static int varCounter = 0;

/* Full-screen stage toggle */
static int fullScreenStage = 0;

/* Program blocks in RAM only */
static ProgNode prog[MAX_BLOCKS];
static int progLen = 0;
static int running = 0;
static int pc = 0;
static int stepTick = 0;
static int waitFrames = 0;

/* ---------- Simple Deterministic Pseudo-Random ---------- */
static int nextRand(int maxVal)
{
    if (maxVal <= 0) return 0;
    rngSeed = (rngSeed * 1103515245 + 12345) & 0x7fffffff;
    return (rngSeed >> 8) % maxVal;
}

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
        for (i = 0; i < 15; i++)
            if (bits & (1 << (14 - i)))
                box(x + (float)(i % 3) * s, y + (float)(i / 3) * s, s + 0.35f, s + 0.35f, r, g, b);
    }
}

static void text(float x, float y, float s, const char *t, int r, int g, int b)
{
    float scale = (s < 2.2f) ? 2.2f : s;
    drawGlyphRaw(x - 1.0f, y, scale, t, 5, 6, 12);
    drawGlyphRaw(x + 1.0f, y, scale, t, 5, 6, 12);
    drawGlyphRaw(x, y - 1.0f, scale, t, 5, 6, 12);
    drawGlyphRaw(x, y + 1.0f, scale, t, 5, 6, 12);
    drawGlyphRaw(x, y, scale, t, r, g, b);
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
    if (spSize < 10) spSize = 10;
    if (spSize > 64) spSize = 64;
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
    if (dx > 0.0f) { spVx = 2.5f; spDir = 0.0f; }
    else if (dx < 0.0f) { spVx = -2.5f; spDir = 2.0f; }
    clampSpriteToStage();
}

static void spChangeY(float dy)
{
    spY += dy;
    if (dy > 0.0f) { spVy = 2.0f; spDir = 1.0f; }
    else if (dy < 0.0f) { spVy = -2.0f; spDir = 3.0f; }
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

static void spStepDirection(float dist)
{
    int d = ((int)spDir) % 4;
    if (d < 0) d += 4;
    if (d == 0) { spX += dist; spVx = 2.5f; }
    else if (d == 1) { spY += dist; spVy = 2.0f; }
    else if (d == 2) { spX -= dist; spVx = -2.5f; }
    else { spY -= dist; spVy = -2.0f; }
    clampSpriteToStage();
}

static void spTurnCW(void)
{
    int d = (((int)spDir) + 1) % 4;
    spDir = (float)d;
}

static void spGoCenter(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    spX = (x1 + x2) * 0.5f - (float)spSize * 0.5f;
    spY = (y1 + y2) * 0.5f - (float)spSize * 0.5f;
    clampSpriteToStage();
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
}

static void spNextColor(void)
{
    spColorIdx = (spColorIdx + 1) % 5;
}

static void spChangeSize(int delta)
{
    spSize += delta;
    clampSpriteToStage();
}

static void spToggleVisible(void)
{
    spVisible = !spVisible;
}

static void spSetVisible(int vis)
{
    spVisible = vis ? 1 : 0;
}

static void spSetSize(int sz)
{
    spSize = sz;
    clampSpriteToStage();
}

static void spSetEdgePos(int side)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    if (side == 0) spX = x1 + 4.0f;
    else if (side == 1) spX = x2 - (float)spSize - 4.0f;
    else if (side == 2) spY = y1 + 4.0f;
    else if (side == 3) spY = y2 - (float)spSize - 4.0f;
    clampSpriteToStage();
}

static int spTouchingStageEdge(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);
    if (spX <= x1 + 1.0f || spX >= x2 - (float)spSize - 1.0f) return 1;
    if (spY <= y1 + 1.0f || spY >= y2 - (float)spSize - 1.0f) return 1;
    return 0;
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

static int evalCondition(int condId)
{
    if (condId == COND_EDGE) {
        return spTouchingStageEdge();
    } else if (condId == COND_COLOR_CHG) {
        if (spColorIdx != lastTrackedColor) {
            lastTrackedColor = spColorIdx;
            return 1;
        }
        return 0;
    } else if (condId == COND_SIZE_BIG) {
        return (spSize >= 32) ? 1 : 0;
    } else if (condId == COND_HIDDEN) {
        return (!spVisible) ? 1 : 0;
    }
    return 0;
}

static void execSubAction(int actId)
{
    switch (actId) {
        case ACT_MOVE_RX:     spChangeX(10.0f); break;
        case ACT_MOVE_LX:     spChangeX(-10.0f); break;
        case ACT_MOVE_DY:     spChangeY(10.0f); break;
        case ACT_MOVE_UY:     spChangeY(-10.0f); break;
        case ACT_STEP_DIR:    spStepDirection(12.0f); break;
        case ACT_TURN_CW:     spTurnCW(); break;
        case ACT_NEXT_COLOR:  spNextColor(); break;
        case ACT_GROW_SIZE:   spChangeSize(4); break;
        case ACT_SHRINK_SIZE: spChangeSize(-4); break;
        case ACT_GOTO_CENTER: spGoCenter(); break;
        case ACT_RAND_POS:    spGoRandom(); break;
        case ACT_BOUNCE:      spIfOnEdgeBounce(); break;
        default: break;
    }
}

/* ---------- Labels & Colors ---------- */
static const char *condLabel(int condId)
{
    switch (condId) {
        case COND_EDGE:      return "EDGE TOUCH";
        case COND_COLOR_CHG: return "COLOR CHANGED";
        case COND_SIZE_BIG:  return "SIZE 32+";
        case COND_HIDDEN:    return "IS HIDDEN";
        default:             return "COND";
    }
}

static const char *actLabel(int actId)
{
    switch (actId) {
        case ACT_MOVE_RX:     return "X + 10";
        case ACT_MOVE_LX:     return "X - 10";
        case ACT_MOVE_DY:     return "Y + 10";
        case ACT_MOVE_UY:     return "Y - 10";
        case ACT_STEP_DIR:    return "STEP DIR";
        case ACT_TURN_CW:     return "TURN CW";
        case ACT_NEXT_COLOR:  return "NEXT COLOR";
        case ACT_GROW_SIZE:   return "SIZE + 4";
        case ACT_SHRINK_SIZE: return "SIZE - 4";
        case ACT_GOTO_CENTER: return "GO CENTER";
        case ACT_RAND_POS:    return "RANDOM POS";
        case ACT_BOUNCE:      return "BOUNCE EDGE";
        default:              return "ACTION";
    }
}

static const char *blkLabel(int id)
{
    switch (id) {
        case BLK_MOVE_RX:     return "X + 10";
        case BLK_MOVE_LX:     return "X - 10";
        case BLK_MOVE_DY:     return "Y + 10";
        case BLK_MOVE_UY:     return "Y - 10";
        case BLK_STICK_STEP:  return "STICK MOVE";
        case BLK_BOUNCE:      return "BOUNCE EDGE";
        case BLK_GOTO_CENTER: return "GO CENTER";
        case BLK_RAND_POS:    return "RANDOM POS";
        case BLK_STEP_DIR:    return "STEP DIR";
        case BLK_TURN_CW:     return "TURN CW";
        case BLK_NEXT_COLOR:  return "NEXT COLOR";
        case BLK_GROW_SIZE:   return "SIZE + 4";
        case BLK_SHRINK_SIZE: return "SIZE - 4";
        case BLK_TOGGLE_VIS:  return "SHOW/HIDE";
        case BLK_IF_X:        return "IF X";
        case BLK_IF_COND:     return "IF";
        case BLK_END:         return "END";
        case BLK_WAIT_SHORT:  return "WAIT 6F";
        case BLK_WAIT_LONG:   return "WAIT 18F";
        case BLK_REPEAT_BOOST:return "REPEAT 3X";
        case BLK_REPEAT_SPIN: return "SPIN 4X";
        case BLK_SET_X_LEFT:  return "GO LEFT";
        case BLK_SET_X_RIGHT: return "GO RIGHT";
        case BLK_SET_Y_TOP:   return "GO TOP";
        case BLK_SET_Y_BOT:   return "GO BOTTOM";
        case BLK_SIZE_RESET:  return "SIZE 20";
        case BLK_SHOW_SPRITE: return "SHOW";
        case BLK_HIDE_SPRITE: return "HIDE";
        case BLK_COUNT_STEP:  return "CNT + 1 STEP";
        default:              return "BLOCK";
    }
}

static void nodeDisplayText(const ProgNode *n, char *buf, int cap)
{
    if (n->blkId == BLK_IF_X) {
        snprintf(buf, cap, "IF X > %s", actLabel(n->actId));
    } else if (n->blkId == BLK_IF_COND) {
        snprintf(buf, cap, "IF %s > %s", condLabel(n->condId), actLabel(n->actId));
    } else {
        snprintf(buf, cap, "%s", blkLabel(n->blkId));
    }
}

static void blkColor(int id, int *r, int *g, int *b)
{
    if (id <= BLK_TURN_CW || (id >= BLK_SET_X_LEFT && id <= BLK_SET_Y_BOT)) {
        /* Blue: Motion */
        *r = 55; *g = 145; *b = 250;
    } else if (id <= BLK_TOGGLE_VIS || id == BLK_SIZE_RESET || id == BLK_SHOW_SPRITE || id == BLK_HIDE_SPRITE) {
        /* Purple: Looks */
        *r = 165; *g = 90; *b = 245;
    } else {
        /* Yellow / Gold: IF X, IF, END, Control */
        *r = 230; *g = 185; *b = 35;
    }
}

static void spriteColor(int idx, int *r, int *g, int *b)
{
    switch (idx % 5) {
        case 0:  *r = 80;  *g = 225; *b = 255; break;
        case 1:  *r = 255; *g = 110; *b = 140; break;
        case 2:  *r = 120; *g = 240; *b = 140; break;
        case 3:  *r = 255; *g = 210; *b = 80;  break;
        default: *r = 210; *g = 140; *b = 255; break;
    }
}

/* ---------- Project & VM Execution ---------- */
static void resetNewProject(void)
{
    spSize = 20;
    spVisible = 1;
    spColorIdx = 0;
    lastTrackedColor = 0;
    spDir = 0.0f;
    varCounter = 0;
    spVx = 2.5f;
    spVy = 2.0f;
    spGoCenter();
    progLen = 0;
    running = 0;
    pc = 0;
    stepTick = 0;
    waitFrames = 0;
    pickerMode = PICK_NONE;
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
    n.actId = ACT_STEP_DIR;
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
    if (id == BLK_MOVE_RX) {
        spChangeX(10.0f);
    } else if (id == BLK_MOVE_LX) {
        spChangeX(-10.0f);
    } else if (id == BLK_MOVE_DY) {
        spChangeY(10.0f);
    } else if (id == BLK_MOVE_UY) {
        spChangeY(-10.0f);
    } else if (id == BLK_STICK_STEP) {
        spMoveByStick(3.2f);
    } else if (id == BLK_BOUNCE) {
        spIfOnEdgeBounce();
    } else if (id == BLK_GOTO_CENTER) {
        spGoCenter();
    } else if (id == BLK_RAND_POS) {
        spGoRandom();
    } else if (id == BLK_STEP_DIR) {
        spStepDirection(12.0f);
    } else if (id == BLK_TURN_CW) {
        spTurnCW();
    } else if (id == BLK_NEXT_COLOR) {
        spNextColor();
    } else if (id == BLK_GROW_SIZE) {
        spChangeSize(4);
    } else if (id == BLK_SHRINK_SIZE) {
        spChangeSize(-4);
    } else if (id == BLK_TOGGLE_VIS) {
        spToggleVisible();
    } else if (id == BLK_IF_X) {
        if (btnXHeld) {
            execSubAction(n->actId);
            spIfOnEdgeBounce();
        }
    } else if (id == BLK_IF_COND) {
        if (evalCondition(n->condId)) {
            execSubAction(n->actId);
            spIfOnEdgeBounce();
        }
    } else if (id == BLK_END) {
        /* Clean end marker for current block sequence; loops cleanly on next step */
        lastTrackedColor = spColorIdx;
    } else if (id == BLK_WAIT_SHORT) {
        waitFrames = 6;
    } else if (id == BLK_WAIT_LONG) {
        waitFrames = 18;
    } else if (id == BLK_REPEAT_BOOST) {
        int r;
        for (r = 0; r < 3; r++) {
            spStepDirection(6.0f);
            spIfOnEdgeBounce();
        }
    } else if (id == BLK_REPEAT_SPIN) {
        int r;
        for (r = 0; r < 4; r++) {
            spTurnCW();
            spStepDirection(6.0f);
            spIfOnEdgeBounce();
        }
    } else if (id == BLK_SET_X_LEFT) {
        spSetEdgePos(0);
    } else if (id == BLK_SET_X_RIGHT) {
        spSetEdgePos(1);
    } else if (id == BLK_SET_Y_TOP) {
        spSetEdgePos(2);
    } else if (id == BLK_SET_Y_BOT) {
        spSetEdgePos(3);
    } else if (id == BLK_SIZE_RESET) {
        spSetSize(20);
    } else if (id == BLK_SHOW_SPRITE) {
        spSetVisible(1);
    } else if (id == BLK_HIDE_SPRITE) {
        spSetVisible(0);
    } else if (id == BLK_COUNT_STEP) {
        varCounter++;
        spStepDirection((varCounter % 2 == 0) ? 12.0f : 6.0f);
        spIfOnEdgeBounce();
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
        execNode(&prog[pc]);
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

static void toggleRunState(void)
{
    running = !running;
    if (running && progLen > 0) {
        pc = 0;
        lastTrackedColor = spColorIdx;
    }
}

static void handlePickerClick(void)
{
    int i;
    /* Cancel button */
    if (hitRect(468.0f, 76.0f, 120.0f, 28.0f)) {
        pickerMode = PICK_NONE;
        return;
    }

    if (pickerMode == PICK_IF_COND) {
        for (i = 0; i < COND_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 122.0f + (float)row * 56.0f;
            if (hitRect(px, py, 260.0f, 42.0f)) {
                pendingCond = i;
                pickerMode = PICK_IF_ACT;
                return;
            }
        }
        return;
    }

    if (pickerMode == PICK_IF_X_ACT || pickerMode == PICK_IF_ACT) {
        for (i = 0; i < ACT_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 114.0f + (float)row * 44.0f;
            if (hitRect(px, py, 260.0f, 34.0f)) {
                ProgNode n;
                if (pickerMode == PICK_IF_X_ACT) {
                    n.blkId = BLK_IF_X;
                    n.condId = COND_EDGE;
                    n.actId = i;
                } else {
                    n.blkId = BLK_IF_COND;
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
        if (hitRect(180.0f, 200.0f, 280.0f, 54.0f)) {
            fullScreenStage = 0;
            resetNewProject();
            screen = SCR_EDITOR;
        }
        return;
    }

    if (screen == SCR_EDITOR) {
        if (pickerMode != PICK_NONE) {
            handlePickerClick();
            return;
        }

        if (hitRect(360.0f, 16.0f, 146.0f, 34.0f)) {
            toggleFullScreenStage();
            return;
        }

        if (fullScreenStage) {
            if (hitRect(16.0f, 16.0f, 110.0f, 34.0f)) {
                toggleRunState();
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
                int col = (i < 15) ? 0 : 1;
                int row = (col == 0) ? i : (i - 15);
                float bx = (col == 0) ? 14.0f : 118.0f;
                float by = 66.0f + (float)row * 16.0f;
                if (by + 13.0f < 310.0f && hitRect(bx, by, 98.0f, 13.0f)) {
                    selectedBlk = i;
                    if (i == BLK_IF_X) {
                        pickerMode = PICK_IF_X_ACT;
                    } else if (i == BLK_IF_COND) {
                        pickerMode = PICK_IF_COND;
                    } else {
                        addSimpleBlock(i);
                    }
                    return;
                }
            }

            for (i = 0; i < progLen; i++) {
                float sy = 316.0f + (float)i * 11.0f;
                if (sy + 9.0f < 436.0f && hitRect(14.0f, sy, 202.0f, 9.0f)) {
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
    box(curX + 2.0f, curY + 2.0f, 12.0f, 12.0f, 0, 0, 0);
    box(curX, curY, 12.0f, 12.0f, 255, 95, 95);
    box(curX + 3.0f, curY + 3.0f, 6.0f, 6.0f, 20, 20, 30);
}

static void drawHome(void)
{
    int hov = hitRect(180.0f, 200.0f, 280.0f, 54.0f);
    center(62.0f, 9.5f, "SCRATCH MINI", 90, 230, 255);
    center(116.0f, 3.2f, "STICK CURSOR  X ADD  TRI UNDO", 225, 235, 250);
    center(142.0f, 3.0f, "DPAD BLK/CLR  START RUN  SEL FULL", 170, 240, 205);
    center(166.0f, 2.8f, "NO SAVE MODE  RESETS ON REBOOT", 255, 155, 170);

    block25D(180.0f, 200.0f, 280.0f, 54.0f, hov ? 6.0f : 4.0f,
             hov ? 90 : 45, hov ? 210 : 140, hov ? 130 : 230);
    center(217.0f, 5.0f, "NEW PROJECT", 255, 255, 255);
}

static void drawPickerOverlay(void)
{
    int i;
    box(24.0f, 64.0f, 592.0f, 326.0f, 18, 22, 42);
    box(24.0f, 64.0f, 592.0f, 4.0f, 90, 210, 255);

    if (pickerMode == PICK_IF_X_ACT) {
        text(42.0f, 80.0f, 2.8f, "IF X DO WHAT", 120, 235, 255);
    } else if (pickerMode == PICK_IF_COND) {
        text(42.0f, 80.0f, 2.8f, "IF WHAT HAPPENS", 255, 215, 75);
    } else if (pickerMode == PICK_IF_ACT) {
        text(42.0f, 80.0f, 2.8f, "THEN DO WHAT", 140, 245, 160);
    }

    box(468.0f, 76.0f, 120.0f, 28.0f, 195, 65, 80);
    text(488.0f, 84.0f, 2.5f, "CANCEL", 255, 255, 255);

    if (pickerMode == PICK_IF_COND) {
        for (i = 0; i < COND_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 122.0f + (float)row * 56.0f;
            int hov = hitRect(px, py, 260.0f, 42.0f);
            block25D(px, py, 260.0f, 38.0f, hov ? 4.0f : 2.5f,
                     hov ? 245 : 215, hov ? 195 : 165, hov ? 55 : 35);
            text(px + 12.0f, py + 11.0f, 2.5f, condLabel(i), 255, 255, 255);
        }
    } else {
        for (i = 0; i < ACT_COUNT; i++) {
            int col = i % 2;
            int row = i / 2;
            float px = 42.0f + (float)col * 278.0f;
            float py = 114.0f + (float)row * 44.0f;
            int hov = hitRect(px, py, 260.0f, 34.0f);
            int r, g, b;
            if (i <= ACT_BOUNCE && i != ACT_NEXT_COLOR && i != ACT_GROW_SIZE && i != ACT_SHRINK_SIZE) {
                r = 55; g = 145; b = 250;
            } else {
                r = 165; g = 90; b = 245;
            }
            block25D(px, py, 260.0f, 30.0f, hov ? 3.5f : 2.0f,
                     hov ? r + 35 : r, hov ? g + 35 : g, hov ? b + 35 : b);
            text(px + 12.0f, py + 8.0f, 2.3f, actLabel(i), 255, 255, 255);
        }
    }
}

static void drawEditor(void)
{
    float x1, y1, x2, y2;
    getStageRect(&x1, &y1, &x2, &y2);

    box(16.0f, 16.0f, 110.0f, 34.0f, running ? 220 : 50, running ? 80 : 185, 95);
    text(36.0f, 26.0f, 3.5f, running ? "STOP" : "RUN", 255, 255, 255);

    if (!fullScreenStage) {
        box(136.0f, 16.0f, 110.0f, 34.0f, 170, 95, 45);
        text(154.0f, 26.0f, 3.5f, "CLEAR", 255, 255, 255);
        text(258.0f, 26.0f, 2.2f, "NO SAVE", 255, 140, 150);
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
        text(14.0f, 54.0f, 2.0f, "BLOCKS (DPAD/X)", 170, 210, 255);
        for (i = 0; i < BLK_COUNT; i++) {
            int col = (i < 15) ? 0 : 1;
            int row = (col == 0) ? i : (i - 15);
            float bx = (col == 0) ? 14.0f : 118.0f;
            float by = 66.0f + (float)row * 16.0f;
            float bw = 98.0f;
            int r, g, b;
            int hov = hitRect(bx, by, bw, 13.0f);
            int sel = (i == selectedBlk);
            if (by + 13.0f >= 310.0f) continue;
            blkColor(i, &r, &g, &b);
            if (sel) {
                box(bx - 2.0f, by - 1.0f, bw + 4.0f, 15.0f, 255, 245, 130);
            }
            block25D(bx, by, bw, 12.0f, (hov || sel) ? 2.5f : 1.5f,
                     (hov || sel) ? r + 35 : r, (hov || sel) ? g + 35 : g, (hov || sel) ? b + 35 : b);
            text(bx + 4.0f, by + 3.0f, 1.4f, blkLabel(i), 255, 255, 255);
        }

        text(14.0f, 304.0f, 1.8f, "SCRIPT (TRI UNDO)", 255, 215, 90);
        for (i = 0; i < progLen; i++) {
            float sy = 316.0f + (float)i * 11.0f;
            char lineBuf[48];
            int r, g, b;
            if (sy + 9.0f >= 436.0f) break;
            blkColor(prog[i].blkId, &r, &g, &b);
            if (running && i == (pc > 0 ? pc - 1 : 0)) {
                box(11.0f, sy - 1.0f, 208.0f, 11.0f, 255, 240, 110);
            }
            box(14.0f, sy, 202.0f, 9.0f, r, g, b);
            nodeDisplayText(&prog[i], lineBuf, sizeof(lineBuf));
            text(20.0f, sy + 2.0f, 1.4f, lineBuf, 255, 255, 255);
        }
    }

    box(x1 - 3.0f, y1 - 3.0f, x2 - x1 + 6.0f, y2 - y1 + 6.0f, 45, 55, 95);
    box(x1, y1, x2 - x1, y2 - y1, 14, 18, 34);
    text(x1 + 8.0f, y1 + 8.0f, 2.5f, fullScreenStage ? "FULLSCREEN STAGE" : "STAGE", 120, 150, 190);

    if (spVisible) {
        int sr, sg, sb;
        spriteColor(spColorIdx, &sr, &sg, &sb);
        block25D(spX, spY, (float)spSize, (float)spSize, 6.0f, sr, sg, sb);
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

        btnXHeld = (down & PAD_CROSS) != 0;
        btnSqHeld = (down & PAD_SQUARE) != 0;
        btnTriHeld = (down & PAD_TRIANGLE) != 0;
        btnCirHeld = (down & PAD_CIRCLE) != 0;

        hit = down & ~old;
        old = down;

        curX += stickX * 4.5f;
        curY += stickY * 4.5f;
        if (curX < 4.0f) curX = 4.0f;
        if (curX > 624.0f) curX = 624.0f;
        if (curY < 4.0f) curY = 4.0f;
        if (curY > 432.0f) curY = 432.0f;

        if (screen == SCR_EDITOR && !fullScreenStage && pickerMode == PICK_NONE) {
            if (hit & PAD_UP) {
                selectedBlk = (selectedBlk - 1 + BLK_COUNT) % BLK_COUNT;
            }
            if (hit & PAD_DOWN) {
                selectedBlk = (selectedBlk + 1) % BLK_COUNT;
            }
            if (hit & PAD_LEFT) {
                if (selectedBlk >= 15) selectedBlk -= 15;
                else selectedBlk = (selectedBlk - 1 + BLK_COUNT) % BLK_COUNT;
            }
            if (hit & PAD_RIGHT) {
                if (selectedBlk < 15 && selectedBlk + 15 < BLK_COUNT) selectedBlk += 15;
                else selectedBlk = (selectedBlk + 1) % BLK_COUNT;
            }
        }

        if (hit & PAD_CROSS) {
            handleClick();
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
