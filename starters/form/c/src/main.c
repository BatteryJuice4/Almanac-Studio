/* %NAME%: splits a bill. The screen is the form forms/main.form: open it to change it.
 * A control's event calls the function here that is named for it (BILL: on_bill_changed). */
#include "pda_native.h"
#include <string.h>
#include "forms/main.h"

/* "42.5" as 4250 cents; 0 for what isn't an amount. */
static int cents(const char *s)
{
    int n = 0, places = -1; /* digits after the point; -1 before it */
    for (; *s && places < 2; s++) {
        if (*s == '.') {
            places = 0;
        } else if (*s >= '0' && *s <= '9') {
            n = n * 10 + (*s - '0');
            places += places >= 0;
        } else {
            return 0;
        }
    }
    for (places = places < 0 ? 0 : places; places < 2; places++) {
        n *= 10;
    }
    return n;
}

/* "Each pays 23.38" (native apps have no printf). */
static void amount(char *out, int n)
{
    char digits[12];
    int i = 0;
    while (n > 0 || i < 3) {
        digits[i++] = (char)('0' + n % 10);
        n /= 10;
    }
    strcpy(out, "Each pays ");
    out += strlen(out);
    while (i > 0) {
        if (i == 2) {
            *out++ = '.';
        }
        *out++ = digits[--i];
    }
    *out = '\0';
}

static void show(void)
{
    char line[32];
    int64_t all = (int64_t)cents(main_bill_text) * (100 + pda_ctl_get_value(MAIN_TIP)) / 100;
    int people = pda_ctl_get_value(MAIN_PEOPLE);
    int each = (int)((all + people - 1) / people);
    if (pda_ctl_get_value(MAIN_ROUND)) {
        each = (each + 99) / 100 * 100;
    }
    amount(line, each);
    pda_ctl_set_text(MAIN_EACH, line);
    pda_ctl_draw(MAIN_EACH);
}

void on_bill_changed(void)
{
    show();
}

void on_tip_changed(int value)
{
    show();
}

void on_people_changed(int value)
{
    show();
}

void on_round_changed(int on)
{
    show();
}

static void start(void)
{
    main_form_create();
    show();
}

static void event(const pda_event_t *e)
{
    if (e->type == PDA_EVT_CONTROL) {
        main_form_control(e->id, e->value);
    }
}

static void stop(void)
{
}

PDA_APP(start, event, stop);
