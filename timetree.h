/**
 * timetree --- a program to keep track of nested tasks
 *
 * Copyright 2025 Jakob Kastelic
 * SPDX-License-Identifier: MIT
 */

#define ERROR(...)                                                             \
   do {                                                                        \
      printf("\033[1;31merror:\033[0m %s: ", __func__);                        \
      printf(__VA_ARGS__);                                                     \
      printf("\n");                                                            \
   } while (0)

#define MAX_LINE       256
#define MAX_LABEL      128
#define MAX_TREE_DEPTH 10
#define LINE_WIDTH     60 // screen columns, including timestamp
#define TIME_FMT       "%Y-%m-%d %H:%M"
#define TIME_LEN       16 // strlen of a formatted TIME_FMT
#define TIME_COL       (LINE_WIDTH - TIME_LEN)

void print_summary(char *fname, int last_only);

// end file timetree.h
