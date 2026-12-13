// fillcard.h — Device ▸ Fill the Card: made-up records on the simulated device's card, as many
// as someone has after years, because an app tried with three can fail with three thousand.
// Always the same ones (names, .example addresses, 555 numbers: no real people).
#pragma once

#include <QString>

struct CardFill {
    int contacts = 2000, events = 3000, memos = 500, todos = 800;
};

// Whether the card (cardRoot: the folder with PDA/ in it) has records of these kinds.
bool cardHasRecords(const QString &cardRoot);
// Replaces the card's contacts.vcf, datebook.ics and todo.json and puts the memos in memos/
// (named "fill 0001.md"; earlier ones are replaced, others stay). The device must be off.
bool fillCard(const QString &cardRoot, const CardFill &n, QString *error);
