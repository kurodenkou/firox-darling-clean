// A small real-world CLI tool: wc(1) with BSD-style output, using getopt,
// stdio and ctype the way a macOS command-line program does.
#include <ctype.h>
#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int do_lines, do_words, do_chars;

static void print_counts(long lines, long words, long chars, const char *name) {
    if (do_lines) printf(" %7ld", lines);
    if (do_words) printf(" %7ld", words);
    if (do_chars) printf(" %7ld", chars);
    if (name) printf(" %s", name);
    putchar('\n');
}

int main(int argc, char **argv) {
    int ch;
    while ((ch = getopt(argc, argv, "lwc")) != -1) {
        switch (ch) {
        case 'l': do_lines = 1; break;
        case 'w': do_words = 1; break;
        case 'c': do_chars = 1; break;
        default:
            fprintf(stderr, "usage: wc [-lwc] [file ...]\n");
            return 1;
        }
    }
    if (!do_lines && !do_words && !do_chars) do_lines = do_words = do_chars = 1;
    argc -= optind;
    argv += optind;

    long tl = 0, tw = 0, tc = 0;
    int status = 0;
    for (int i = 0; i < argc; i++) {
        FILE *f = fopen(argv[i], "r");
        if (!f) {
            warn("%s", argv[i]);
            status = 1;
            continue;
        }
        long lines = 0, words = 0, chars = 0;
        int in_word = 0, c;
        while ((c = getc(f)) != EOF) {
            chars++;
            if (c == '\n') lines++;
            if (isspace(c)) {
                in_word = 0;
            } else if (!in_word) {
                in_word = 1;
                words++;
            }
        }
        fclose(f);
        print_counts(lines, words, chars, argv[i]);
        tl += lines, tw += words, tc += chars;
    }
    if (argc > 1) print_counts(tl, tw, tc, "total");
    return status;
}
