#ifndef LEDGER_H
#define LEDGER_H

enum { LEDGER_MAX = 100, LEDGER_NAME = 20, LEDGER_LARGEST = 1000000 };

struct entry {
    int amount;                 /* 0 to LEDGER_LARGEST */
    char name[LEDGER_NAME];     /* never empty */
};

/* Start with  struct ledger l = { 0 };  and change it only through these functions. */
struct ledger {
    struct entry list[LEDGER_MAX];
    int count;
};

/* Adds one line such as "3500 lunch". Returns false, and adds nothing,
   when the line does not have that shape or the ledger is full. */
bool ledger_add_line(struct ledger *l, const char *line);

/* Puts the largest amount first. */
void ledger_sort(struct ledger *l);

/* The sum always fits: LEDGER_MAX entries of LEDGER_LARGEST at most. */
int ledger_total(const struct ledger *l);

/* Copies the largest entry to *out. Returns false, and leaves *out alone, when the ledger is empty. */
bool ledger_largest(const struct ledger *l, struct entry *out);

#endif
