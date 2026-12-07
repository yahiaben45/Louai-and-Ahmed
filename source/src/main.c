#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>
#include <unistd.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <rsx/rsx.h>
#include <io/pad.h>
#include "art.h"
#include "world.h"

#define CB_SIZE   (0x100000)
#define HOST_SIZE (32 * 1024 * 1024)

/* All drawing uses a logical 1280x720 canvas that is scaled to the real TV resolution. */
#define LW 1280
#define LH 720
#define SX(v) ((int)((long)(v) * (long)screen_width / LW))
#define SY(v) ((int)((long)(v) * (long)screen_height / LH))

#define ITEM_MAP  1
#define ITEM_LAMP 2
#define MAX_HEARTS 3

/* ------------------------------------------------------------------ */
/*                              STORY DATA                              */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *label;   /* text shown on the button                  */
    const char *msg;     /* feedback line after choosing              */
    int next;            /* next scene                                */
    int hearts;          /* hearts gained (+) or lost (-)             */
    int give;            /* item given                                */
    int need;            /* item required                             */
    int hero;            /* 0 = anyone, 1 = Ahmed must lead, 2 = Louay */
    int reset;           /* 1 = start a fresh game                    */
} Choice;

typedef struct {
    const char *text;
    int n;
    Choice ch[3];
} Scene;

enum { S_TITLE, S_ATTIC, S_WATERFALL, S_CRYSTAL, S_FORK, S_WINDY, S_GATE,
       S_TUNNEL, S_DRAGON, S_LOCK, S_WIN, S_OVER, S_EXPLORE };

static const Scene SC[] = {
    /* 0 TITLE */
    { "Two best friends. One magic map.\nOne giant adventure!\nHelp Ahmed and Louay find the Lost Treasure!", 1,
      { {"Start the adventure", "Good luck, heroes!", S_ATTIC, 0, 0, 0, 0, 1} } },

    /* 1 ATTIC */
    { "Ahmed and Louay find a glowing map in the attic!\nIt shows a hidden treasure beyond Waterfall Valley.\nWhat do they do first?", 2,
      { {"Grab the map and enter the temple!", "Map collected! The temple awaits!", S_EXPLORE, 0, ITEM_MAP, 0, 0, 0},
        {"Eat snacks first", "Yummy! But the map glows brighter. Hurry!", S_ATTIC, 0, 0, 0, 0, 0} } },

    /* 2 WATERFALL */
    { "Waterfall Valley! The old bridge has 6 safe planks\nand 4 broken planks. Count the good ones!\nHow many safe planks can they step on?", 3,
      { {"4 planks",  "Crack! A broken plank! Ouch! Try again.", S_WATERFALL, -1, 0, 0, 0, 0},
        {"10 planks", "Crack! That is too many! Try again.",     S_WATERFALL, -1, 0, 0, 0, 0},
        {"6 planks",  "Correct! The blue crystal is yours!",  S_EXPLORE,    0, 0, 0, 0, 0} } },

    /* 3 CRYSTAL PATH */
    { "Crystal Path! Louay finds 5 blue crystals.\nAhmed finds 3 more. Together they can build\na magic lamp. How many crystals in total?", 3,
      { {"7 crystals", "Not enough for the lamp. Count again!", S_CRYSTAL, -1, 0, 0, 0, 0},
        {"8 crystals", "Crystal Lamp made! It glows bright blue!", S_EXPLORE,   0, ITEM_LAMP, 0, 0, 0},
        {"9 crystals", "Too many! Count again.",                  S_CRYSTAL, -1, 0, 0, 0, 0} } },

    /* 4 FORK */
    { "The path splits in two!\nLEFT: a windy tunnel. Louay is brave and fast.\nRIGHT: a stone gate. Ahmed loves riddles.", 2,
      { {"Go LEFT to the Windy Hall (Louay must lead)",  "Louay dashes into the wind!",    S_WINDY, 0, 0, 0, 2, 0},
        {"Go RIGHT to the Temple Gate (Ahmed must lead)", "Ahmed studies the stone gate!",  S_GATE,  0, 0, 0, 1, 0} } },

    /* 5 WINDY HALL */
    { "Windy Torch Hall! Whoosh! The wind blows out torches.\n9 torches were burning and 4 blew out.\nHow many torches are still lit?", 3,
      { {"4 torches", "Hmm, count again!",                     S_WINDY,  -1, 0, 0, 0, 0},
        {"6 torches", "Not quite! Count again!",               S_WINDY,  -1, 0, 0, 0, 0},
        {"5 torches", "Right! The torch crystal is yours!",     S_EXPLORE,  0, 0, 0, 0, 0} } },

    /* 6 TEMPLE GATE */
    { "Ancient Temple Gate! A stone tablet says:\nWhich planet is known as the Red Planet?", 3,
      { {"Earth",   "Earth is blue and green. Try again!", S_GATE,   -1, 0, 0, 0, 0},
        {"Mars",    "Correct! The red crystal is yours!",     S_EXPLORE,  0, 0, 0, 0, 0},
        {"Mercury", "Mercury is grey. Try again!",         S_GATE,   -1, 0, 0, 0, 0} } },

    /* 7 DARK TUNNEL */
    { "The golden door opens into a pitch dark tunnel.\nStrange eyes blink in the shadows...\nWhat do they do?", 3,
      { {"Light the Crystal Lamp", "The lamp glows. It was a friendly bat!", S_DRAGON, 0, 0, ITEM_LAMP, 0, 0},
        {"Walk in the dark",       "Bonk! They hit a wall. Ouch!",          S_TUNNEL, -1, 0, 0, 0, 0},
        {"Go back to the temple",  "Back in the temple. The door is still open.", S_EXPLORE,   0, 0, 0, 0, 0} } },

    /* 8 DRAGON */
    { "Treasure Room! A sleepy dragon guards the chest.\nZzz... Zzz...\nHow do they get past it?", 3,
      { {"Tiptoe past it very quietly", "Shhh... The dragon keeps sleeping!",        S_LOCK,   0, 0, 0, 0, 0},
        {"Shout HELLO DRAGON!",         "Achoo! The dragon sneezed and woke up!",    S_DRAGON, -1, 0, 0, 0, 0},
        {"Ahmed sings a lullaby",       "What a sweet song. The dragon sleeps on!",  S_LOCK,   0, 0, 0, 1, 0} } },

    /* 9 MAGIC LOCK */
    { "The chest has a magic lock! Choose the largest\nnumber to open it.", 3,
      { {"21", "Click! The chest opens!",         S_WIN,  0, 0, 0, 0, 0},
        {"15", "The lock shakes. Try again!",     S_LOCK, -1, 0, 0, 0, 0},
        {"18", "The lock shakes. Try again!",     S_LOCK, -1, 0, 0, 0, 0} } },

    /* 10 WIN */
    { "VICTORY! The chest opens and gold sparkles!\nAhmed and Louay share the treasure with friends.\nBest friends always win together!", 1,
      { {"Play again", "A new adventure begins!", S_TITLE, 0, 0, 0, 0, 1} } },

    /* 11 GAME OVER */
    { "Oh no! No hearts left!\nBut real adventurers never give up.\nLet us try again!", 1,
      { {"Try again", "Back to the attic!", S_ATTIC, 0, 0, 0, 0, 1} } }
};

/* ------------------------------------------------------------------ */
/*                          GRAPHICS BASICS                            */
/* ------------------------------------------------------------------ */

static gcmContextData *context = NULL;
static void *host_addr = NULL;
static u32 *fb[2] = {NULL, NULL};
#define RW 640   /* internal 3D resolution */
#define RH 360
static u32 *rbuf = NULL;
static u32 *canvas = NULL;   /* we draw here (normal cached memory), then copy to the screen buffer */
static u32 pitch = 0;
static u32 screen_width = 1280;
static u32 screen_height = 720;
static int cur = 0;
static int running = 1;
static int frame = 0;

static const u8 FONT8X8[128][8] = {
    [' '] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    ['!'] = {0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00},
    ['&'] = {0x38,0x44,0x38,0x76,0x44,0x44,0x3A,0x00},
    ['\'']= {0x18,0x18,0x10,0x00,0x00,0x00,0x00,0x00},
    ['('] = {0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00},
    [')'] = {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00},
    ['+'] = {0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00},
    [','] = {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30},
    ['-'] = {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00},
    ['.'] = {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00},
    ['/'] = {0x06,0x0C,0x18,0x30,0x60,0x40,0x00,0x00},
    ['0'] = {0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00},
    ['1'] = {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00},
    ['2'] = {0x3C,0x66,0x06,0x1C,0x30,0x60,0x7E,0x00},
    ['3'] = {0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00},
    ['4'] = {0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00},
    ['5'] = {0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00},
    ['6'] = {0x3C,0x60,0x7C,0x66,0x66,0x66,0x3C,0x00},
    ['7'] = {0x7E,0x66,0x0C,0x18,0x18,0x18,0x18,0x00},
    ['8'] = {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00},
    ['9'] = {0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00},
    ['='] = {0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00},
    ['|'] = {0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00},
    ['>'] = {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00},
    [':'] = {0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00},
    ['?'] = {0x3C,0x66,0x06,0x1C,0x18,0x00,0x18,0x00},
    ['A'] = {0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00},
    ['B'] = {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00},
    ['C'] = {0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00},
    ['D'] = {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00},
    ['E'] = {0x7E,0x60,0x60,0x7C,0x60,0x60,0x7E,0x00},
    ['F'] = {0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x00},
    ['G'] = {0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00},
    ['H'] = {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00},
    ['I'] = {0x7E,0x18,0x18,0x18,0x18,0x18,0x7E,0x00},
    ['J'] = {0x1E,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00},
    ['K'] = {0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x00},
    ['L'] = {0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00},
    ['M'] = {0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00},
    ['N'] = {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00},
    ['O'] = {0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00},
    ['P'] = {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00},
    ['Q'] = {0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0x00},
    ['R'] = {0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00},
    ['S'] = {0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00},
    ['T'] = {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00},
    ['U'] = {0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00},
    ['V'] = {0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00},
    ['W'] = {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00},
    ['X'] = {0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00},
    ['Y'] = {0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00},
    ['Z'] = {0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00},
    ['a'] = {0x00,0x00,0x3C,0x06,0x3E,0x66,0x3E,0x00},
    ['b'] = {0x60,0x60,0x7C,0x66,0x66,0x66,0x7C,0x00},
    ['c'] = {0x00,0x00,0x3C,0x66,0x60,0x66,0x3C,0x00},
    ['d'] = {0x06,0x06,0x3E,0x66,0x66,0x66,0x3E,0x00},
    ['e'] = {0x00,0x00,0x3C,0x66,0x7E,0x60,0x3C,0x00},
    ['f'] = {0x1C,0x36,0x30,0x7C,0x30,0x30,0x30,0x00},
    ['g'] = {0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x3C},
    ['h'] = {0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x00},
    ['i'] = {0x18,0x00,0x38,0x18,0x18,0x18,0x7E,0x00},
    ['j'] = {0x0C,0x00,0x1C,0x0C,0x0C,0x0C,0x6C,0x38},
    ['k'] = {0x60,0x60,0x66,0x6C,0x78,0x6C,0x66,0x00},
    ['l'] = {0x38,0x18,0x18,0x18,0x18,0x18,0x7E,0x00},
    ['m'] = {0x00,0x00,0x76,0x7F,0x6B,0x63,0x63,0x00},
    ['n'] = {0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x00},
    ['o'] = {0x00,0x00,0x3C,0x66,0x66,0x66,0x3C,0x00},
    ['p'] = {0x00,0x00,0x7C,0x66,0x66,0x7C,0x60,0x60},
    ['q'] = {0x00,0x00,0x3E,0x66,0x66,0x3E,0x06,0x06},
    ['r'] = {0x00,0x00,0x76,0x66,0x60,0x60,0x60,0x00},
    ['s'] = {0x00,0x00,0x3E,0x60,0x3C,0x06,0x7C,0x00},
    ['t'] = {0x30,0x30,0x7C,0x30,0x30,0x36,0x1C,0x00},
    ['u'] = {0x00,0x00,0x66,0x66,0x66,0x66,0x3E,0x00},
    ['v'] = {0x00,0x00,0x66,0x66,0x66,0x3C,0x18,0x00},
    ['w'] = {0x00,0x00,0x63,0x63,0x6B,0x7F,0x36,0x00},
    ['x'] = {0x00,0x00,0x66,0x3C,0x18,0x3C,0x66,0x00},
    ['y'] = {0x00,0x00,0x66,0x66,0x66,0x3E,0x06,0x3C},
    ['z'] = {0x00,0x00,0x7E,0x0C,0x18,0x30,0x7E,0x00}
};



static void draw_rect(u32 *buf, int x, int y, int w, int h, u32 argb) {
    int x0 = SX(x), x1 = SX(x + w), y0 = SY(y), y1 = SY(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)screen_width) x1 = (int)screen_width;
    if (y1 > (int)screen_height) y1 = (int)screen_height;
    for (int py = y0; py < y1; py++) {
        u32 *row = buf + py * (pitch / 4);
        for (int px = x0; px < x1; px++) row[px] = argb;
    }
}

static void draw_disc(u32 *buf, int cx, int cy, int r, u32 argb) {
    for (int dy = -r; dy <= r; dy++) {
        int hw = 0;
        while ((hw + 1) * (hw + 1) + dy * dy <= r * r) hw++;
        draw_rect(buf, cx - hw, cy + dy, 2 * hw + 1, 1, argb);
    }
}

static void draw_diamond(u32 *buf, int cx, int cy, int r, u32 argb) {
    for (int dy = -r; dy <= r; dy++) {
        int hw = r - (dy < 0 ? -dy : dy);
        draw_rect(buf, cx - hw, cy + dy, 2 * hw + 1, 1, argb);
    }
}

static void draw_char(u32 *buf, int x, int y, char ch, int scale, u32 argb) {
    unsigned char uc = (unsigned char)ch;
    if (uc >= 128) uc = '?';
    const u8 *glyph = FONT8X8[uc];
    for (int row = 0; row < 8; row++) {
        u8 bits = glyph[row];
        int col = 0;
        while (col < 8) {
            if (bits & (0x80 >> col)) {
                int start = col;
                while (col < 8 && (bits & (0x80 >> col))) col++;
                draw_rect(buf, x + start * scale, y + row * scale, (col - start) * scale, scale, argb);
            } else {
                col++;
            }
        }
    }
}

static void draw_text_n(u32 *buf, int x, int y, const char *str, int scale, u32 argb, int maxn) {
    int cx = x, cy = y;
    for (int i = 0; str[i] != '\0' && i < maxn; i++) {
        if (str[i] == '\n') { cx = x; cy += 8 * scale + 6; continue; }
        draw_char(buf, cx, cy, str[i], scale, argb);
        cx += 8 * scale + scale;
    }
}

static void draw_text(u32 *buf, int x, int y, const char *str, int scale, u32 argb) {
    draw_text_n(buf, x, y, str, scale, argb, 100000);
}

static void draw_heart(u32 *buf, int x, int y, int s, u32 argb) {
    static const u8 H[6] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            if (H[r] & (0x40 >> c)) draw_rect(buf, x + c * s, y + r * s, s, s, argb);
}

/* ------------------------------------------------------------------ */
/*                    ARTWORK, TINTS AND EFFECTS                       */
/* ------------------------------------------------------------------ */

static void draw_rect_a(u32 *buf, int x, int y, int w, int h, u32 rgb, int a) {
    int x0 = SX(x), x1 = SX(x + w), y0 = SY(y), y1 = SY(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)screen_width) x1 = (int)screen_width;
    if (y1 > (int)screen_height) y1 = (int)screen_height;
    u32 sr = ((rgb >> 16) & 255) * a, sg = ((rgb >> 8) & 255) * a, sb = (rgb & 255) * a;
    u32 ia = 255 - a;
    for (int py = y0; py < y1; py++) {
        u32 *row = buf + py * (pitch / 4);
        for (int px = x0; px < x1; px++) {
            u32 d = row[px];
            u32 r = (sr + ((d >> 16) & 255) * ia) / 255;
            u32 g = (sg + ((d >> 8) & 255) * ia) / 255;
            u32 bl = (sb + (d & 255) * ia) / 255;
            row[px] = 0xFF000000 | (r << 16) | (g << 8) | bl;
        }
    }
}

static void draw_disc_a(u32 *buf, int cx, int cy, int r, u32 rgb, int a) {
    for (int dy = -r; dy <= r; dy++) {
        int hw = 0;
        while ((hw + 1) * (hw + 1) + dy * dy <= r * r) hw++;
        draw_rect_a(buf, cx - hw, cy + dy, 2 * hw + 1, 1, rgb, a);
    }
}

/* scale an RGB888 picture into a logical rectangle */
static void blit_scaled(u32 *buf, const unsigned char *src, int sw, int sh, int dx, int dy, int dw, int dh) {
    static int xm[2048];
    int x0 = SX(dx), x1 = SX(dx + dw), y0 = SY(dy), y1 = SY(dy + dh);
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return;
    if (w > 2048) w = 2048;
    for (int i = 0; i < w; i++) xm[i] = ((i * sw) / w) * 3;
    for (int j = 0; j < h; j++) {
        int py = y0 + j;
        if (py < 0 || py >= (int)screen_height) continue;
        const unsigned char *row = src + ((j * sh) / h) * sw * 3;
        u32 *d = buf + py * (pitch / 4);
        for (int i = 0; i < w; i++) {
            int px = x0 + i;
            if (px < 0 || px >= (int)screen_width) continue;
            const unsigned char *p = row + xm[i];
            d[px] = 0xFF000000 | ((u32)p[0] << 16) | ((u32)p[1] << 8) | p[2];
        }
    }
}

typedef struct { u32 rgb; int alpha; } Tint;

/* colour mood of every scene, laid over the artwork */
static const Tint TINTS[] = {
    {0x000000,   0},  /* title     */
    {0x7A4A20,  70},  /* attic     */
    {0x2A7FD6,  60},  /* waterfall */
    {0x6D28D9,  70},  /* crystal   */
    {0x334155,  90},  /* fork      */
    {0xB45309,  70},  /* windy     */
    {0x475569,  80},  /* gate      */
    {0x000000, 175},  /* tunnel    */
    {0x7F1D1D,  85},  /* dragon    */
    {0xA16207,  70},  /* lock      */
    {0xFACC15,  40},  /* win       */
    {0x450A0A, 150}   /* game over */
};

static void draw_effects(u32 *buf, int id, int has_lamp) {
    int f = frame;
    switch (id) {
    case S_TITLE:
        for (int i = 0; i < 26; i++) {
            int x = 50 + (i * 541) % 1180, y = 90 + (i * 263 + f * (1 + i % 2)) % 300;
            if (((f / 10) + i) % 3) draw_diamond(buf, x, y, 3 + i % 3, 0xFFFDE047);
        }
        break;
    case S_WATERFALL:
        for (int i = 0; i < 44; i++) {
            int x = 40 + (i * 181) % 1200, y = (f * (5 + i % 4) + i * 83) % 620;
            draw_rect(buf, x, y, 3, 14, 0xFFCFE9FF);
        }
        break;
    case S_CRYSTAL:
        for (int i = 0; i < 18; i++) {
            int x = 60 + (i * 337) % 1160, y = 100 + (i * 193) % 300;
            u32 col = (((f / 12) + i) % 2) ? 0xFF38BDF8 : 0xFF86EFAC;
            if (((f / 8) + i) % 4 == 0) col = 0xFFFFFFFF;
            draw_diamond(buf, x, y, 5 + i % 5, col);
        }
        break;
    case S_FORK:
    case S_WINDY:
        for (int i = 0; i < 9; i++) {
            int x = 1260 - ((f * 11 + i * 150) % 1300), y = 100 + i * 34;
            draw_rect(buf, x, y, 60 + (i % 3) * 20, 3, 0xFFE5E7EB);
        }
        break;
    case S_GATE:
        draw_disc(buf, 1090, 130, 14, 0xFF3B82F6);
        draw_disc(buf, 1150, 130, 22, 0xFFDC2626);
        draw_disc(buf, 1205, 130, 9, 0xFF9CA3AF);
        break;
    case S_TUNNEL:
        if (has_lamp) {
            for (int r = 200; r >= 40; r -= 20)
                draw_disc_a(buf, 640, 300, r, 0xFFE9A8, 14);
        }
        for (int i = 0; i < 3; i++) {
            if (((f / 25) + i) % 4 != 0) {
                int x = 90 + i * 40, y = 220 + i * 55;
                draw_rect(buf, x, y, 10, 10, 0xFFFDE047);
                draw_rect(buf, x + 30, y, 10, 10, 0xFFFDE047);
            }
        }
        break;
    case S_DRAGON:
        draw_text(buf, 1010, 190 - (f / 4) % 70, "Z", 4, 0xFFE5E7EB);
        draw_text(buf, 1060, 160 - (f / 5) % 60, "z", 3, 0xFFE5E7EB);
        draw_text(buf, 1100, 135 - (f / 6) % 50, "z", 2, 0xFFE5E7EB);
        break;
    case S_LOCK:
        draw_text(buf, 100 + ((f / 10) % 2) * 4, 140, "21", 4, 0xFFFDE047);
        draw_text(buf, 1040, 120 + ((f / 10) % 2) * 4, "15", 4, 0xFFFDE047);
        draw_text(buf, 1100, 230 + ((f / 12) % 2) * 4, "18", 4, 0xFFFDE047);
        break;
    case S_WIN: {
        static const u32 pal[5] = {0xFFEF4444, 0xFFFACC15, 0xFF38BDF8, 0xFF4ADE80, 0xFFF472B6};
        for (int i = 0; i < 50; i++) {
            int x = 30 + (i * 271 + f * (1 + i % 3)) % 1220;
            int y = (i * 97 + f * (2 + i % 4)) % 640;
            draw_rect(buf, x, y, 8, 8, pal[i % 5]);
        }
        break; }
    default: break;
    }
}

/* name tag + bouncing arrow on a character in the artwork */
static void draw_tag(u32 *buf, int cx, int y, const char *name, int leader) {
    draw_rect_a(buf, cx - 58, y, 116, 28, leader ? 0xEAB308 : 0x0F172A, leader ? 235 : 170);
    draw_text(buf, cx - 45, y + 6, name, 2, leader ? 0xFF0F172A : 0xFFFFFFFF);
    if (leader) {
        int ty = y - 16 + ((frame / 8) % 2) * 4;
        for (int r = 0; r < 6; r++) draw_rect(buf, cx - 10 + r * 2, ty + r * 2, 20 - r * 4, 2, 0xFFFDE047);
    }
}

/* ------------------------------------------------------------------ */
/*                              VIDEO                                  */
/* ------------------------------------------------------------------ */

static void sysutil_cb(u64 status, u64 param, void *usrdata) {
    (void)param; (void)usrdata;
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}

static void wait_flip(void) {
    while (gcmGetFlipStatus() != 0) usleep(200);
    gcmResetFlipStatus();
}

static void present(void) {
    static int first = 1;
    if (!first) wait_flip();   /* make sure the buffer we copy into is not on screen */
    first = 0;
    memcpy(fb[cur], canvas, (size_t)pitch * screen_height);
    if (gcmSetFlip(context, cur) == 0) {
        rsxFlushBuffer(context);
        gcmSetWaitFlip(context);
    }
    cur ^= 1;
}

static int init_video(void) {
    host_addr = memalign(1024 * 1024, HOST_SIZE);
    if (!host_addr) return -1;
    rsxInit(&context, CB_SIZE, HOST_SIZE, host_addr);
    if (!context) return -1;

    videoState state;
    if (videoGetState(0, 0, &state) != 0) return -1;
    videoResolution res;
    if (videoGetResolution(state.displayMode.resolution, &res) != 0) return -1;

    videoConfiguration vcfg;
    memset(&vcfg, 0, sizeof(vcfg));
    vcfg.resolution = state.displayMode.resolution;
    vcfg.format = VIDEO_BUFFER_FORMAT_XRGB;
    vcfg.pitch = res.width * sizeof(u32);
    vcfg.aspect = state.displayMode.aspect;
    if (videoConfigure(0, &vcfg, NULL, 0) != 0) return -1;
    if (videoGetState(0, 0, &state) != 0) return -1;

    screen_width = res.width;
    screen_height = res.height;
    pitch = vcfg.pitch;

    gcmSetFlipMode(GCM_FLIP_VSYNC);
    for (int i = 0; i < 2; i++) {
        fb[i] = (u32 *)rsxMemalign(64, pitch * screen_height);
        if (!fb[i]) return -1;
        u32 offset = 0;
        if (rsxAddressToOffset(fb[i], &offset) != 0) return -1;
        if (gcmSetDisplayBuffer(i, offset, pitch, screen_width, screen_height) != 0) return -1;
        memset(fb[i], 0, (size_t)pitch * screen_height);
    }
    canvas = (u32 *)memalign(128, (size_t)pitch * screen_height);
    if (!canvas) return -1;
    memset(canvas, 0, (size_t)pitch * screen_height);
    rbuf = (u32 *)memalign(128, RW * RH * sizeof(u32));
    if (!rbuf) return -1;
    memset(rbuf, 0, RW * RH * sizeof(u32));
    gcmResetFlipStatus();
    return 0;
}

/* ------------------------------------------------------------------ */
/*                           GAME STATE                                */
/* ------------------------------------------------------------------ */

enum { MODE_STORY, MODE_EXPLORE };

typedef struct {
    int scene;
    int sel;
    int hearts;
    int items;
    int lead;          /* 1 = Ahmed, 2 = Louay */
    int chars;         /* typewriter progress  */
    int msg_good;
    char msg[160];
    int mode;          /* story screen or 3D temple */
    float px, py, pa;  /* position and angle in the temple */
    int solved;        /* bit mask of solved crystal puzzles */
    int station;       /* puzzle currently shown (-1 none)   */
    int door_cd;
} Game;

static void game_reset(Game *g) {
    g->hearts = MAX_HEARTS;
    g->items = 0;
    g->lead = 1;
    g->mode = MODE_STORY;
    g->px = START_X; g->py = START_Y; g->pa = START_A;
    g->solved = 0;
    g->station = -1;
    g->door_cd = 0;
}

static int text_len(const Game *g) { return (int)strlen(SC[g->scene].text); }

static void do_choice(Game *g) {
    const Scene *sc = &SC[g->scene];
    const Choice *c = &sc->ch[g->sel];

    if (c->hero && c->hero != g->lead) {
        snprintf(g->msg, sizeof(g->msg), "This needs %s to lead! Press Square to swap.",
                 c->hero == 1 ? "AHMED" : "LOUAY");
        g->msg_good = 0;
        return;
    }
    if (c->need && !(g->items & c->need)) {
        snprintf(g->msg, sizeof(g->msg), "You are missing an item for that!");
        g->msg_good = 0;
        return;
    }
    if (c->reset) game_reset(g);
    g->hearts += c->hearts;
    if (g->hearts > MAX_HEARTS) g->hearts = MAX_HEARTS;
    g->items |= c->give;
    snprintf(g->msg, sizeof(g->msg), "%s", c->msg);
    g->msg_good = (c->hearts >= 0);

    int next = c->next;
    if (g->hearts <= 0) {
        next = S_OVER;
        snprintf(g->msg, sizeof(g->msg), "The last heart is gone!");
        g->msg_good = 0;
    }
    if (next == S_EXPLORE) {
        g->mode = MODE_EXPLORE;
        if (g->station >= 0) {
            g->solved |= 1 << g->station;
            g->station = -1;
            if (g->solved == 15) {
                snprintf(g->msg, sizeof(g->msg), "All 4 crystals found! Find the golden door!");
                g->msg_good = 1;
            }
        }
    }
    g->scene = next;
    g->sel = 0;
    g->chars = 0;
}

static void render(const Game *g) {
    u32 *buf = canvas;
    const Scene *sc = &SC[g->scene];
    int lead_ahmed = (g->lead == 1);

    /* 1. the world: the artwork fills the screen */
    blit_scaled(buf, ART_BG, ART_BG_W, ART_BG_H, 0, 0, LW, LH);

    /* 2. mood colour + effects */
    {
        Tint t = TINTS[g->scene];
        int a = t.alpha;
        if (g->scene == S_WINDY || g->scene == S_DRAGON) a += ((frame / 10) % 2) ? 12 : 0;
        if (a > 0) draw_rect_a(buf, 0, 0, LW, LH, t.rgb, a);
    }
    draw_effects(buf, g->scene, (g->items & ITEM_LAMP) != 0);

    /* 3. header */
    draw_rect_a(buf, 30, 12, 1220, 50, 0x0A1D2B, 185);
    draw_rect(buf, 30, 62, 1220, 3, 0xFFEAB308);
    draw_text(buf, 50, 24, "AHMED & LOUAY: THE LOST TREASURE", 3, 0xFFFACC15);
    for (int i = 0; i < MAX_HEARTS; i++)
        draw_heart(buf, 1090 + i * 50, 22, 4, i < g->hearts ? 0xFFEF4444 : 0xFF374151);

    /* 4. characters */
    draw_tag(buf, 527, 322, "LOUAY", !lead_ahmed);
    draw_tag(buf, 763, 366, "AHMED", lead_ahmed);

    if (g->scene == S_WIN) {
        char sc_txt[64];
        snprintf(sc_txt, sizeof(sc_txt), "SCORE: %d", g->hearts * 100);
        draw_text(buf, 450, 90, "YOU WIN!", 5, (frame / 6) % 2 ? 0xFFFACC15 : 0xFFFFFFFF);
        draw_text(buf, 500, 160, sc_txt, 3, 0xFFFFFFFF);
    }
    if (g->scene == S_OVER) draw_text(buf, 470, 100, "GAME OVER", 4, 0xFFFFFFFF);
    if (g->scene == S_TITLE) draw_text(buf, 300, 100, "THE LOST TREASURE", 5, 0xFFFACC15);

    /* 5. story text with the face of the current leader */
    draw_rect_a(buf, 30, 396, 1220, 92, 0x0F2737, 215);
    draw_rect(buf, 40, 400, 88, 84, lead_ahmed ? 0xFFEAB308 : 0xFFEAB308);
    blit_scaled(buf, lead_ahmed ? ART_FACE_AHMED : ART_FACE_LOUAY, ART_FACE_W, ART_FACE_H, 44, 404, 80, 76);
    draw_text_n(buf, 150, 410, sc->text, 2, 0xFFFFFFFF, g->chars);

    /* 6. choices */
    int done = (g->chars >= text_len(g));
    if (done) {
        for (int i = 0; i < sc->n; i++) {
            int y = 496 + i * 44;
            int on = (i == g->sel);
            draw_rect_a(buf, 30, y, 1220, 40, on ? 0xEAB308 : 0x1E293B, on ? 245 : 215);
            if (on && ((frame / 15) % 2 == 0)) draw_text(buf, 44, y + 12, ">", 2, 0xFF0F172A);
            draw_text(buf, 80, y + 12, sc->ch[i].label, 2, on ? 0xFF0F172A : 0xFFFFFFFF);
        }
    } else {
        draw_text(buf, 150, 520, "Press X to skip the text...", 2, 0xFFE2E8F0);
    }

    /* 7. feedback + status */
    draw_rect_a(buf, 30, 628, 1220, 32, 0x081620, 225);
    draw_text(buf, 50, 636, g->msg, 2, g->msg_good ? 0xFF4ADE80 : 0xFFF87171);

    char inv[96];
    snprintf(inv, sizeof(inv), "Items: %s%s%s",
             (g->items & ITEM_MAP) ? "Map  " : "",
             (g->items & ITEM_LAMP) ? "Crystal Lamp" : "",
             g->items ? "" : "none");
    draw_rect_a(buf, 30, 662, 1220, 52, 0x081620, 190);
    draw_text(buf, 50, 666, inv, 2, 0xFFFDE047);
    draw_text(buf, 760, 666, g->lead == 1 ? "Leader: AHMED" : "Leader: LOUAY", 2, 0xFF38BDF8);
    draw_text(buf, 50, 692, "Up/Down Choose   X Select   Square Swap leader   Start Exit", 2, 0xFFCBD5E1);

    present();
}

/* ------------------------------------------------------------------ */
/*                  3D TEMPLE (ray casting, 2.5D)                      */
/* ------------------------------------------------------------------ */

static float zbuf[RW];

static const unsigned char *WALL_TEX[4] = { TEX_CARVED, TEX_VINES, TEX_TEMPLE, TEX_GOLD };
static const int STATION_SCENE[4] = { S_WATERFALL, S_CRYSTAL, S_WINDY, S_GATE };
static const int STATION_COL[4][3] = { {56, 189, 248}, {74, 222, 128}, {249, 115, 22}, {239, 68, 68} };

static int is_wall(int x, int y) {
    if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) return 1;
    return MAP[y][x] != '.';
}

static int tex_of(char c) {
    switch (c) { case '1': return 0; case '2': return 1; case '3': return 2; default: return 3; }
}

static void blit_u32(u32 *buf, const u32 *src, int sw, int sh, int dx, int dy, int dw, int dh) {
    static int xm[2048];
    int x0 = SX(dx), x1 = SX(dx + dw), y0 = SY(dy), y1 = SY(dy + dh);
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return;
    if (w > 2048) w = 2048;
    for (int i = 0; i < w; i++) xm[i] = (i * sw) / w;
    for (int j = 0; j < h; j++) {
        int py = y0 + j;
        if (py < 0 || py >= (int)screen_height) continue;
        const u32 *row = src + ((j * sh) / h) * sw;
        u32 *d = buf + py * (pitch / 4);
        for (int i = 0; i < w; i++) {
            int px = x0 + i;
            if (px < 0 || px >= (int)screen_width) continue;
            d[px] = row[xm[i]];
        }
    }
}

static void render_world(const Game *g) {
    /* ceiling and floor */
    for (int y = 0; y < RH; y++) {
        int r, gc, b;
        if (y < RH / 2) {
            int t = y * 256 / (RH / 2);
            r = 58 + (14 - 58) * t / 256; gc = 78 + (26 - 78) * t / 256; b = 66 + (22 - 66) * t / 256;
        } else {
            int t = (y - RH / 2) * 256 / (RH / 2);
            r = 14 + (92 - 14) * t / 256; gc = 26 + (74 - 26) * t / 256; b = 22 + (54 - 22) * t / 256;
        }
        u32 c = 0xFF000000 | ((u32)r << 16) | ((u32)gc << 8) | (u32)b;
        u32 *row = rbuf + y * RW;
        for (int x = 0; x < RW; x++) row[x] = c;
    }

    float dirX = cosf(g->pa), dirY = sinf(g->pa);
    float planeX = -dirY * 0.66f, planeY = dirX * 0.66f;

    /* walls */
    for (int x = 0; x < RW; x++) {
        float camX = 2.0f * x / RW - 1.0f;
        float rdx = dirX + planeX * camX, rdy = dirY + planeY * camX;
        int mx = (int)g->px, my = (int)g->py;
        float ddx = (rdx == 0.0f) ? 1e30f : fabsf(1.0f / rdx);
        float ddy = (rdy == 0.0f) ? 1e30f : fabsf(1.0f / rdy);
        int stepx, stepy;
        float sdx, sdy;
        if (rdx < 0) { stepx = -1; sdx = (g->px - mx) * ddx; } else { stepx = 1; sdx = (mx + 1.0f - g->px) * ddx; }
        if (rdy < 0) { stepy = -1; sdy = (g->py - my) * ddy; } else { stepy = 1; sdy = (my + 1.0f - g->py) * ddy; }
        int hit = 0, side = 0, guard = 0;
        while (!hit && guard++ < 64) {
            if (sdx < sdy) { sdx += ddx; mx += stepx; side = 0; }
            else           { sdy += ddy; my += stepy; side = 1; }
            if (is_wall(mx, my)) hit = 1;
        }
        float perp = (side == 0) ? (mx - g->px + (1 - stepx) / 2.0f) / rdx
                                 : (my - g->py + (1 - stepy) / 2.0f) / rdy;
        if (perp < 0.05f) perp = 0.05f;
        zbuf[x] = perp;

        int lineH = (int)(RH / perp);
        int y0 = RH / 2 - lineH / 2;
        float wallX = (side == 0) ? g->py + perp * rdy : g->px + perp * rdx;
        wallX -= floorf(wallX);
        int tx = (int)(wallX * 64.0f);
        if (tx > 63) tx = 63;
        if ((side == 0 && rdx > 0) || (side == 1 && rdy < 0)) tx = 63 - tx;
        char wc = (mx < 0 || my < 0 || mx >= MAP_W || my >= MAP_H) ? '2' : MAP[my][mx];
        const unsigned char *tex = WALL_TEX[tex_of(wc)];
        int shade = 256 - (int)(perp * 24.0f);
        if (shade < 45) shade = 45;
        if (side == 1) shade = shade * 4 / 5;
        if (wc == 'D' && g->solved == 15) shade += (int)(50.0f * (1.0f + sinf(frame * 0.15f)));
        if (shade > 330) shade = 330;

        int ys = y0 < 0 ? 0 : y0;
        int ye = y0 + lineH; if (ye >= RH) ye = RH - 1;
        float step = 64.0f / lineH;
        float tpos = (ys - y0) * step;
        for (int y = ys; y <= ye; y++) {
            int ty = ((int)tpos) & 63;
            tpos += step;
            const unsigned char *p = tex + (ty * 64 + tx) * 3;
            int r = (p[0] * shade) >> 8, gc = (p[1] * shade) >> 8, b = (p[2] * shade) >> 8;
            if (r > 255) r = 255;
            if (gc > 255) gc = 255;
            if (b > 255) b = 255;
            rbuf[y * RW + x] = 0xFF000000 | ((u32)r << 16) | ((u32)gc << 8) | (u32)b;
        }
    }

    /* glowing crystals (sorted far to near) */
    int order[4], n = 0;
    float dist[4];
    for (int i = 0; i < 4; i++) {
        if (g->solved & (1 << i)) continue;
        float ddx2 = STATION_X[i] - g->px, ddy2 = STATION_Y[i] - g->py;
        order[n] = i; dist[n] = ddx2 * ddx2 + ddy2 * ddy2; n++;
    }
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (dist[b] > dist[a]) {
                float td = dist[a]; dist[a] = dist[b]; dist[b] = td;
                int ti = order[a]; order[a] = order[b]; order[b] = ti;
            }
    for (int k = 0; k < n; k++) {
        int i = order[k];
        float sx = STATION_X[i] - g->px, sy = STATION_Y[i] - g->py;
        float invDet = 1.0f / (planeX * dirY - dirX * planeY);
        float tX = invDet * (dirY * sx - dirX * sy);
        float tY = invDet * (-planeY * sx + planeX * sy);
        if (tY < 0.15f) continue;
        int screenX = (int)((RW / 2) * (1.0f + tX / tY));
        float lh = RH / tY;
        int hh = (int)(lh * 0.26f), hw = (int)(lh * 0.16f);
        if (hw < 1) hw = 1;
        if (hh < 1) hh = 1;
        int cy = RH / 2 + (int)(lh * (0.18f + 0.04f * sinf(frame * 0.08f + i)));
        int shade = 256 - (int)(tY * 18.0f);
        if (shade < 90) shade = 90;
        for (int sxp = screenX - hw; sxp <= screenX + hw; sxp++) {
            if (sxp < 0 || sxp >= RW) continue;
            if (tY >= zbuf[sxp]) continue;
            int adx = abs(sxp - screenX);
            int half = hh * (hw - adx) / hw;
            for (int y = cy - half; y <= cy + half; y++) {
                if (y < 0 || y >= RH) continue;
                int ady = abs(y - cy);
                int wx = 256 - adx * 256 / (hw + 1), wy = 256 - ady * 256 / (hh + 1);
                int w = (wx * wy) >> 8; w = (w * w) >> 8;
                int r = STATION_COL[i][0] + ((255 - STATION_COL[i][0]) * w >> 8);
                int gc = STATION_COL[i][1] + ((255 - STATION_COL[i][1]) * w >> 8);
                int b = STATION_COL[i][2] + ((255 - STATION_COL[i][2]) * w >> 8);
                r = r * shade >> 8; gc = gc * shade >> 8; b = b * shade >> 8;
                rbuf[y * RW + sxp] = 0xFF000000 | ((u32)r << 16) | ((u32)gc << 8) | (u32)b;
            }
        }
    }
}

static void draw_face_card(u32 *buf, const unsigned char *face, int x, int y, int leader, const char *name) {
    draw_rect(buf, x - (leader ? 4 : 2), y - (leader ? 4 : 2), 88 + (leader ? 8 : 4), 84 + (leader ? 8 : 4),
              leader ? 0xFFEAB308 : 0xFF64748B);
    blit_scaled(buf, face, ART_FACE_W, ART_FACE_H, x, y, 88, 84);
    draw_text(buf, x - 2, y + 92, name, 2, leader ? 0xFFFACC15 : 0xFFCBD5E1);
}

static void render_explore(const Game *g) {
    u32 *buf = canvas;
    int lead_ahmed = (g->lead == 1);

    render_world(g);
    blit_u32(buf, rbuf, RW, RH, 0, 0, LW, LH);

    /* header */
    draw_rect_a(buf, 30, 12, 1220, 50, 0x0A1D2B, 185);
    draw_rect(buf, 30, 62, 1220, 3, 0xFFEAB308);
    draw_text(buf, 50, 24, "AHMED & LOUAY: THE LOST TREASURE", 3, 0xFFFACC15);
    for (int i = 0; i < MAX_HEARTS; i++)
        draw_heart(buf, 1090 + i * 50, 22, 4, i < g->hearts ? 0xFFEF4444 : 0xFF374151);

    /* crystal counter */
    int count = 0;
    for (int i = 0; i < 4; i++) if (g->solved & (1 << i)) count++;
    char cs[48];
    snprintf(cs, sizeof(cs), "Crystals: %d/4", count);
    draw_rect_a(buf, 30, 72, 270, 30, 0x0A1D2B, 185);
    draw_text(buf, 42, 79, cs, 2, 0xFF86EFAC);

    /* mini map */
    {
        int mx0 = 1104, my0 = 76, cell = 8;
        draw_rect_a(buf, mx0 - 4, my0 - 4, MAP_W * cell + 8, MAP_H * cell + 8, 0x0A1D2B, 190);
        for (int y = 0; y < MAP_H; y++)
            for (int x = 0; x < MAP_W; x++) {
                char c = MAP[y][x];
                if (c == '.') continue;
                draw_rect(buf, mx0 + x * cell, my0 + y * cell, cell, cell, c == 'D' ? 0xFFFACC15 : 0xFF64748B);
            }
        for (int i = 0; i < 4; i++) {
            if (g->solved & (1 << i)) continue;
            u32 col = 0xFF000000 | ((u32)STATION_COL[i][0] << 16) | ((u32)STATION_COL[i][1] << 8) | (u32)STATION_COL[i][2];
            int bx = mx0 + (int)(STATION_X[i] * cell) - 3, by = my0 + (int)(STATION_Y[i] * cell) - 3;
            if ((frame / 12) % 2 == 0) draw_rect(buf, bx, by, 6, 6, col);
            else draw_rect(buf, bx + 1, by + 1, 4, 4, col);
        }
        int pxm = mx0 + (int)(g->px * cell), pym = my0 + (int)(g->py * cell);
        draw_rect(buf, pxm - 3, pym - 3, 6, 6, 0xFFEF4444);
        draw_rect(buf, pxm + (int)(cosf(g->pa) * 8) - 1, pym + (int)(sinf(g->pa) * 8) - 1, 3, 3, 0xFFFFFFFF);
    }

    /* bottom bar with the two heroes */
    draw_rect_a(buf, 30, 598, 1220, 118, 0x081620, 205);
    draw_face_card(buf, ART_FACE_LOUAY, 48, 608, !lead_ahmed, "LOUAY");
    draw_face_card(buf, ART_FACE_AHMED, 168, 608, lead_ahmed, "AHMED");
    draw_text(buf, 290, 614, g->msg, 2, g->msg_good ? 0xFF4ADE80 : 0xFFF87171);
    draw_text(buf, 290, 646, lead_ahmed ? "Leader: AHMED (gives hints)" : "Leader: LOUAY (runs faster)", 2, 0xFF38BDF8);
    draw_text(buf, 290, 684, "Up/Down Walk  Left/Right Turn  Square Swap leader", 2, 0xFFCBD5E1);

    present();
}

static void try_move(Game *g, float mx, float my) {
    float nx = g->px + mx, ny = g->py + my;
    float mxm = mx > 0 ? 0.25f : -0.25f, mym = my > 0 ? 0.25f : -0.25f;
    if (!is_wall((int)(nx + mxm), (int)g->py)) g->px = nx;
    if (!is_wall((int)g->px, (int)(ny + mym))) g->py = ny;
}

static void set_hint(Game *g) {
    const Scene *sc = &SC[g->scene];
    for (int i = 0; i < sc->n; i++) {
        if (sc->ch[i].hearts < 0) {
            snprintf(g->msg, sizeof(g->msg), "Ahmed's hint: it is NOT %s", sc->ch[i].label);
            g->msg_good = 1;
            return;
        }
    }
}

static void explore_update(Game *g, int up, int down, int left, int right) {
    float spd = (g->lead == 2) ? 0.075f : 0.055f;
    if (left)  g->pa -= 0.05f;
    if (right) g->pa += 0.05f;
    float dx = cosf(g->pa) * spd, dy = sinf(g->pa) * spd;
    if (up)   try_move(g, dx, dy);
    if (down) try_move(g, -dx * 0.7f, -dy * 0.7f);

    for (int i = 0; i < 4; i++) {
        if (g->solved & (1 << i)) continue;
        float ex = STATION_X[i] - g->px, ey = STATION_Y[i] - g->py;
        if (ex * ex + ey * ey < 0.36f) {
            g->mode = MODE_STORY;
            g->scene = STATION_SCENE[i];
            g->station = i;
            g->sel = 0;
            g->chars = 0;
            snprintf(g->msg, sizeof(g->msg), "A crystal! Solve the puzzle to take it.");
            g->msg_good = 1;
            if (g->lead == 1) set_hint(g);
            return;
        }
    }
    float ex = DOOR_X - g->px, ey = DOOR_Y - g->py;
    if (ex * ex + ey * ey < 0.72f) {
        if (g->solved == 15) {
            g->mode = MODE_STORY;
            g->scene = S_TUNNEL;
            g->station = -1;
            g->sel = 0;
            g->chars = 0;
            g->px = DOOR_BACK_X; g->py = DOOR_BACK_Y;
            snprintf(g->msg, sizeof(g->msg), "The golden door swings open!");
            g->msg_good = 1;
        } else if (g->door_cd == 0) {
            snprintf(g->msg, sizeof(g->msg), "The golden door is sealed. Find all 4 crystals!");
            g->msg_good = 0;
            g->door_cd = 120;
        }
    }
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;

    sysUtilRegisterCallback(0, sysutil_cb, NULL);
    if (init_video() != 0) return -1;

    padInfo padinfo;
    padData paddata;
    ioPadInit(7);

    Game g;
    memset(&g, 0, sizeof(g));
    game_reset(&g);
    g.scene = S_TITLE;
    snprintf(g.msg, sizeof(g.msg), "Welcome, brave explorers!");
    g.msg_good = 1;

    int p_up = 0, p_down = 0, p_left = 0, p_right = 0, p_cross = 0, p_square = 0;

    while (running) {
        sysUtilCheckCallback();
        frame++;
        if (g.door_cd > 0) g.door_cd--;
        if (g.mode == MODE_STORY && g.chars < text_len(&g)) g.chars += 2;

        ioPadGetInfo(&padinfo);
        for (int i = 0; i < MAX_PADS; i++) {
            if (!padinfo.status[i]) continue;
            ioPadGetData(i, &paddata);

            int up = paddata.BTN_UP, down = paddata.BTN_DOWN;
            int left = paddata.BTN_LEFT, right = paddata.BTN_RIGHT;
            int cross = paddata.BTN_CROSS, square = paddata.BTN_SQUARE;

            if (square && !p_square) {
                g.lead = (g.lead == 1) ? 2 : 1;
                snprintf(g.msg, sizeof(g.msg), "%s is now leading the way!", g.lead == 1 ? "Ahmed" : "Louay");
                g.msg_good = 1;
                if (g.mode == MODE_STORY && g.lead == 1) set_hint(&g);
            }

            if (g.mode == MODE_EXPLORE) {
                explore_update(&g, up, down, left, right);
            } else {
                int n = SC[g.scene].n;
                int done = (g.chars >= text_len(&g));
                if ((up && !p_up) || (left && !p_left))        g.sel = (g.sel + n - 1) % n;
                if ((down && !p_down) || (right && !p_right))  g.sel = (g.sel + 1) % n;
                if (cross && !p_cross) {
                    if (!done) g.chars = text_len(&g);
                    else do_choice(&g);
                }
            }
            p_up = up; p_down = down; p_left = left; p_right = right;
            p_cross = cross; p_square = square;
            if (paddata.BTN_START) running = 0;
            break; /* first connected pad only */
        }

        if (g.mode == MODE_EXPLORE) render_explore(&g);
        else render(&g);
    }

    ioPadEnd();
    sysUtilUnregisterCallback(0);
    return 0;
}
