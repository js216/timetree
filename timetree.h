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

void print_summary(char *fname, int last_only);

// end file timetree.h
