/**
 * timetree --- a program to keep track of nested tasks
 *
 * Copyright 2025 Jakob Kastelic
 * SPDX-License-Identifier: MIT
 */

#include "timetree.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char line[MAX_LINE];
static int level;

static void open_log(const char *fname)
{
   FILE *fd = fopen(fname, "r");
   if (!fd) {
      level = 0;
      return;
   }

   // determine current level
   while (fgets(line, sizeof(line), fd)) {
      unsigned char *p = (unsigned char *)line;
      while (isspace(*p) || isdigit(*p))
         p++;
      if (*p == '[') {
         level++;
      } else if (*p == ']') {
         if (level < 0) {
            ERROR("No task to close");
            exit(1);
         }
         level--;
      }
   }

   fclose(fd);
}

static void read_cmd_line(void)
{
   if (!fgets(line, sizeof(line), stdin)) {
      exit(0);
   }
}

static void parse_cmd_line(char *fname)
{
   if (line[0] == '[') {
      if (level >= MAX_TREE_DEPTH) {
         ERROR("Too many nested tasks");
         exit(1);
      }
      level++;
   } else if (line[0] == ']') {
      if (level <= 0) {
         print_summary(fname, 0);
         exit(0);
      }
      level--;
   } else {
      ERROR("Unknown command");
      exit(1);
   }
}

static void print_indentation(void)
{
   for (int i = 0; i < level; i++)
      printf("   ");
}

static void write_log(const char *const fname)
{
   FILE *fd = fopen(fname, "a");
   if (!fd) {
      ERROR("cannot open file");
      exit(1);
   }

   time_t now = time(NULL);
   fprintf(fd, "%ld ", now);
   fprintf(fd, "%s", line);

   fflush(fd);
   fclose(fd);
}

int main(int argc, char **argv)
{
   if (argc != 2) {
      fprintf(stderr, "Usage: %s log.txt\n", argv[0]);
      return 1;
   }

   open_log(argv[1]);

   while (1) {
      print_indentation();
      read_cmd_line();
      parse_cmd_line(argv[1]);
      write_log(argv[1]);
      if (level == 0) {
         print_summary(argv[1], 1);
         exit(0);
      }
   }
}

// end file timetree.c
