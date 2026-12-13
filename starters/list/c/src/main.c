/* %NAME%: a list that is kept on the card: New, Edit and Delete.
 * Each item is a line of the file list.txt in the app's own folder. */
#include "pda_native.h"
#include <string.h>

enum { LIST = 1, NEW, EDIT, DELETE };
enum { MAX_ITEMS = 200, MAX_TEXT = 61 }; /* 60 bytes and the NUL */

static const char FILE_NAME[] = "list.txt";
static char text[MAX_ITEMS][MAX_TEXT];
static const char *items[MAX_ITEMS]; /* what the list shows: it keeps this pointer */
static int count;
static char file[MAX_ITEMS * MAX_TEXT];

static void load(void)
{
    int n = pda_file_read(FILE_NAME, file, sizeof(file)), len = 0;
    for (int i = 0; i < n && count < MAX_ITEMS; i++) {
        if (file[i] == '\n') {
            count += len > 0;
            len = 0;
        } else if (len < MAX_TEXT - 1) {
            text[count][len++] = file[i];
            text[count][len] = '\0';
        }
    }
    count += len > 0 && count < MAX_ITEMS;
}

/* Saved after every change, so that nothing is lost if the battery runs out. */
static void save(void)
{
    int n = 0;
    for (int i = 0; i < count; i++) {
        int len = (int)strlen(text[i]);
        memcpy(file + n, text[i], (size_t)len);
        n += len;
        file[n++] = '\n';
    }
    if (pda_file_write(FILE_NAME, file, n) < 0) {
        pda_alert(PDA_ALERT_ERROR, "Not Saved", "The list could not be saved.", "OK");
    }
}

static void show(int chosen)
{
    for (int i = 0; i < count; i++) {
        items[i] = text[i];
    }
    pda_ctl_set_items(LIST, items, count);
    pda_ctl_set_value(LIST, chosen);
    pda_ctl_draw(LIST);
}

static void start(void)
{
    pda_title("%NAME%");
    pda_ctl_add(LIST, PDA_CTL_LIST, 4, 22, 232, 190, "", 0);
    pda_ctl_add(NEW, PDA_CTL_BUTTON, 4, 218, 50, 18, "New", 0);
    pda_ctl_add(EDIT, PDA_CTL_BUTTON, 60, 218, 50, 18, "Edit", 0);
    pda_ctl_add(DELETE, PDA_CTL_BUTTON, 116, 218, 60, 18, "Delete", 0);
    load();
    show(-1);
}

static void control(int id)
{
    char line[MAX_TEXT] = "";
    if (id == NEW) {
        if (count < MAX_ITEMS && pda_prompt("New Item", "Item:", line, sizeof(line), 0) == 1 && line[0]) {
            strcpy(text[count++], line);
            save();
            show(count - 1);
        }
        return;
    }
    int row = pda_ctl_get_value(LIST); /* the chosen one; -1 if none is */
    if (row < 0 || row >= count) {
        return;
    }
    if (id == EDIT) {
        strcpy(line, text[row]);
        if (pda_prompt("Edit Item", "Item:", line, sizeof(line), 0) == 1 && line[0]) {
            strcpy(text[row], line);
            save();
            show(row);
        }
    } else if (id == DELETE) {
        char ask[MAX_TEXT + 16] = "Delete \"";
        strcat(ask, text[row]);
        strcat(ask, "\"?");
        if (pda_alert(PDA_ALERT_CONFIRM, "Delete", ask, "Delete|Cancel") == 0) {
            count--;
            memmove(text[row], text[row + 1], (size_t)(count - row) * MAX_TEXT);
            save();
            show(-1);
        }
    }
}

static void event(const pda_event_t *e)
{
    if (e->type == PDA_EVT_CONTROL) {
        control(e->id);
    }
}

static void stop(void)
{
}

PDA_APP(start, event, stop);
