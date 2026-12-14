/* PAST SELF - an original PS2 game.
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

#define MAXG   24
#define TAPE   600          /* 10 seconds per orb */
#define SIZE   14
#define SPEED  3.4f
#define AX1 20
#define AY1 60
#define AX2 620
#define AY2 428

typedef struct { short x, y; } Pt;
typedef struct { Pt p[TAPE]; int len, age; } Ghost;

static Ghost ghost[MAXG];
static Pt tape[TAPE];
static int tapeLen, score, best, safeT, warpT, state, ticks;
static float px, py;
static int ox, oy;
enum { TITLE, PLAY, OVER };

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));

/* ---------- drawing (logical screen is 640x448) ---------- */
static void box(float x, float y, float w, float h, int r, int g, int b)
{
    float k = gs->Height / 448.0f;
    gsKit_prim_sprite(gs, x, y * k, x + w, (y + h) * k, 1,
                      GS_SETREG_RGBAQ(r, g, b, 0x80, 0));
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
    for (; *t; t++, x += 4 * s) {
        int bits = 0, i;
        if (*t >= 'A' && *t <= 'Z') bits = AZ[*t - 'A'];
        else if (*t >= '0' && *t <= '9') bits = NUM[*t - '0'];
        for (i = 0; i < 15; i++)
            if (bits & (1 << (14 - i)))
                box(x + (i % 3) * s, y + (i / 3) * s, s, s, r, g, b);
    }
}

static void center(float y, float s, const char *t, int r, int g, int b)
{
    int n = 0;
    while (t[n]) n++;
    text(320 - (n * 4 - 1) * s / 2, y, s, t, r, g, b);
}

/* ---------- game ---------- */
static void placeOrb(void)
{
    do {
        ox = AX1 + 10 + rand() % (AX2 - AX1 - 30);
        oy = AY1 + 10 + rand() % (AY2 - AY1 - 30);
    } while (abs(ox - (int)px) + abs(oy - (int)py) < 200);
}

static void newGame(void)
{
    srand(ticks);
    px = 313; py = 237;
    score = tapeLen = warpT = 0;
    safeT = 60;
    placeOrb();
    state = PLAY;
}

static int ghostCount(void) { return score < MAXG ? score : MAXG; }

/* ghosts walk their path forwards, then backwards, forever */
static Pt ghostPos(const Ghost *g)
{
    int i = 0;
    if (g->len > 1) {
        int period = 2 * (g->len - 1);
        i = g->age % period;
        if (i >= g->len) i = period - i;
    }
    return g->p[i];
}

static void die(void)
{
    if (score > best) best = score;
    state = OVER;
}

static void update(float dx, float dy, int warp)
{
    int i;
    if (dx != 0 && dy != 0) { dx *= 0.7071f; dy *= 0.7071f; }
    px += dx * SPEED;
    py += dy * SPEED;
    if (px < AX1) px = AX1;
    if (py < AY1) py = AY1;
    if (px > AX2 - SIZE) px = AX2 - SIZE;
    if (py > AY2 - SIZE) py = AY2 - SIZE;

    for (i = 0; i < ghostCount(); i++) ghost[i].age++;
    if (safeT) safeT--;
    if (warpT) warpT--;

    if (warp && !warpT && score) {          /* jump to newest ghost */
        Pt p = ghostPos(&ghost[(score - 1) % MAXG]);
        px = p.x; py = p.y;
        safeT = 60;
        warpT = 300;
    }

    if (tapeLen >= TAPE) { die(); return; } /* time ran out */
    tape[tapeLen].x = (short)px;
    tape[tapeLen].y = (short)py;
    tapeLen++;

    if (abs((int)px + 7 - (ox + 5)) < 12 && abs((int)py + 7 - (oy + 5)) < 12) {
        Ghost *g = &ghost[score % MAXG];
        for (i = 0; i < tapeLen; i++) g->p[i] = tape[i];
        g->len = tapeLen;
        g->age = 0;
        score++;
        tapeLen = 0;
        safeT = 60;
        placeOrb();
    }

    if (!safeT)
        for (i = 0; i < ghostCount(); i++) {
            Pt p = ghostPos(&ghost[i]);
            if (abs(p.x - (int)px) < 11 && abs(p.y - (int)py) < 11) { die(); return; }
        }
}

static void draw(void)
{
    char s[32];
    int i;
    gsKit_clear(gs, GS_SETREG_RGBAQ(8, 8, 24, 0x80, 0));

    if (state == TITLE) {
        center(70, 14, "PAST SELF", 80, 220, 255);
        center(190, 4, "GRAB THE ORB BEFORE THE BAR EMPTIES", 255, 255, 255);
        center(225, 4, "EVERY ORB BRINGS BACK YOUR OLD PATH", 255, 90, 160);
        center(260, 4, "DO NOT TOUCH YOUR PAST SELVES", 255, 90, 160);
        center(295, 4, "X  WARP TO YOUR NEWEST GHOST", 255, 210, 60);
        center(370, 6, "PRESS START", 255, 255, 255);
        return;
    }

    box(AX1 - 4, AY1 - 4, AX2 - AX1 + 8, 4, 60, 60, 120);
    box(AX1 - 4, AY2, AX2 - AX1 + 8, 4, 60, 60, 120);
    box(AX1 - 4, AY1, 4, AY2 - AY1, 60, 60, 120);
    box(AX2, AY1, 4, AY2 - AY1, 60, 60, 120);

    for (i = 0; i < ghostCount(); i++) {
        Pt p = ghostPos(&ghost[i]);
        int newest = (i == (score - 1) % MAXG);
        box(p.x, p.y, SIZE, SIZE, 200, newest ? 150 : 40, newest ? 60 : 120);
        box(p.x + 3, p.y + 4, 3, 3, 0, 0, 0);
        box(p.x + 8, p.y + 4, 3, 3, 0, 0, 0);
    }

    box(ox, oy, 10, 10, 255, 230, 60);
    box(ox + 3, oy + 3, 4, 4, 255, 255, 255);

    if (!safeT || (safeT / 4) % 2)
        box(px, py, SIZE, SIZE, 80, 220, 255);
    else
        box(px + 4, py + 4, SIZE - 8, SIZE - 8, 80, 220, 255);

    snprintf(s, sizeof s, "SCORE %d", score);
    text(20, 14, 4, s, 255, 255, 255);
    snprintf(s, sizeof s, "BEST %d", best);
    text(500, 14, 4, s, 160, 160, 160);
    text(230, 14, 4, "WARP", warpT || !score ? 80 : 255,
         warpT || !score ? 80 : 210, 60);
    box(310, 18, (300 - warpT) * 100 / 300, 10, 255, 210, 60);
    box(20, 44, (TAPE - tapeLen) * 600 / TAPE, 6,
        tapeLen > TAPE - 180 ? 255 : 80, tapeLen > TAPE - 180 ? 60 : 220, 120);

    if (state == OVER) {
        box(150, 160, 340, 130, 0, 0, 0);
        center(180, 8, "GAME OVER", 255, 90, 160);
        center(250, 4, "PRESS START", 255, 255, 255);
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
    (void)argc; (void)argv;
    initSystem();

    for (;;) {
        u32 down = 0, hit;
        float dx = 0, dy = 0;
        int st = padGetState(0, 0);

        if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) {
            if (!analogAsked) {
                padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_UNLOCK);
                analogAsked = 1;
            } else if (padRead(0, 0, &b) != 0) {
                down = 0xffff ^ b.btns;
                if ((b.mode >> 4) == 0x7) {          /* left stick */
                    if (b.ljoy_h < 64) dx = -1;
                    if (b.ljoy_h > 192) dx = 1;
                    if (b.ljoy_v < 64) dy = -1;
                    if (b.ljoy_v > 192) dy = 1;
                }
                if (down & PAD_LEFT) dx = -1;
                if (down & PAD_RIGHT) dx = 1;
                if (down & PAD_UP) dy = -1;
                if (down & PAD_DOWN) dy = 1;
            }
        }
        hit = down & ~old;
        old = down;
        ticks++;

        if (state == PLAY) update(dx, dy, (hit & PAD_CROSS) != 0);
        else if (hit & PAD_START) newGame();

        draw();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
