/* %NAME%: a small game: tap the dot before it jumps away. 20 jumps, a little faster each time.
 * It draws the screen itself (PDA_EVT_REDRAW) and moves by a timer (PDA_EVT_TIMER). */
#include "pda_native.h"
#include <stdbool.h>
#include <string.h>

enum { JUMPS = 20, RADIUS = 14, TOP = 40 /* below the title and the score */ };

static int x, y;
static int jumps; /* so far; the game is on from 1 to JUMPS */
static int caught;
static bool hit; /* this dot is caught already */
static uint32_t seed;

/* A number from lo to hi (native apps have no rand). */
static int random_between(int lo, int hi)
{
    seed = seed * 1664525u + 1013904223u;
    return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
}

/* Adds a number of up to two digits to a line. */
static void add_number(char *line, int n)
{
    char digits[3] = {(char)('0' + n / 10), (char)('0' + n % 10), '\0'};
    strcat(line, n < 10 ? digits + 1 : digits);
}

static void middle(int line, const char *text, pda_font_t font)
{
    pda_text(font, (PDA_SCREEN_W - pda_text_width(font, text)) / 2, line, text, PDA_ROLE_TEXT);
}

static bool playing(void)
{
    return jumps > 0 && jumps <= JUMPS;
}

static void draw(void)
{
    char line[24] = "";
    pda_fill_rect(0, 20, PDA_SCREEN_W, PDA_SCREEN_H - 20, PDA_ROLE_BG);
    if (playing()) {
        strcpy(line, "Caught: ");
        add_number(line, caught);
        pda_text(PDA_FONT_STD, 4, 22, line, PDA_ROLE_TEXT);
        pda_fill_circle(x, y, hit ? RADIUS / 3 : RADIUS, PDA_ROLE_ACCENT);
        return;
    }
    if (jumps > 0) {
        add_number(line, caught);
        strcat(line, " of ");
        add_number(line, JUMPS);
        middle(90, line, PDA_FONT_LARGE);
    }
    middle(120, "Tap the dot before it jumps.", PDA_FONT_STD);
    middle(140, "Tap to start.", PDA_FONT_BOLD);
}

static void jump(void)
{
    jumps++;
    hit = false;
    if (playing()) {
        x = random_between(RADIUS, PDA_SCREEN_W - RADIUS - 1);
        y = random_between(TOP + RADIUS, PDA_SCREEN_H - RADIUS - 1);
        pda_set_timer(1000 - 25 * jumps);
    }
    draw();
}

static void pen_down(int px, int py)
{
    int dx = px - x, dy = py - y;
    if (!playing()) {
        jumps = 0;
        caught = 0;
        jump();
    } else if (!hit && dx * dx + dy * dy <= (RADIUS + 4) * (RADIUS + 4)) {
        hit = true;
        caught++;
        pda_beep(1500, 30);
        draw();
    }
}

static void start(void)
{
    pda_title("%NAME%");
    seed = pda_millis();
}

static void event(const pda_event_t *e)
{
    switch (e->type) {
    case PDA_EVT_REDRAW:
        draw();
        break;
    case PDA_EVT_TIMER:
        jump();
        break;
    case PDA_EVT_PEN_DOWN:
        seed += e->time_ms;
        pen_down(e->x, e->y);
        break;
    default:
        break;
    }
}

static void stop(void)
{
}

PDA_APP(start, event, stop);
