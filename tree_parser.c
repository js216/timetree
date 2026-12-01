/**
 * tree_parser.c --- tree parser library for parsing tree structure
 *
 * Copyright 2025 Jakob Kastelic
 * SPDX-License-Identifier: MIT
 */

#include "timetree.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Tree node structure */
typedef struct TreeNode {
   char *label;                /* NULL-terminated string */
   time_t start_time;          /* Unix timestamp */
   time_t end_time;            /* Unix timestamp (for leaf nodes) */
   long duration;              /* Duration in seconds */
   struct TreeNode *parent;    /* Parent node */
   struct TreeNode **children; /* Array of child nodes */
   int child_count;            /* Number of children */
   int child_capacity;         /* Allocated capacity for children */
   int is_leaf;                /* 1 if leaf node, 0 otherwise */
} TreeNode;

/* Parser state */
typedef struct {
   FILE *file;
   int line_number;
   char line_buffer[MAX_LINE];
   TreeNode *root;
   TreeNode *current_node;
} Parser;

/* Tree list for storing multiple trees */
typedef struct TreeList {
   TreeNode **trees;
   int count;
   int capacity;
} TreeList;

/* Function prototypes */
TreeNode *create_node(time_t timestamp, const char *label);
void add_child(TreeNode *parent, TreeNode *child);
TreeNode *find_child_with_label(TreeNode *parent, const char *label);
void close_node(TreeNode *node, time_t end_time);
void calculate_duration(TreeNode *node);
void print_tree_helper(TreeNode *node, int depth, int is_last, int is_root,
                       int *parent_has_more);
void print_tree(TreeNode *node, int show_timestamp);
void free_tree(TreeNode *node);
char *safe_strdup(const char *str);

int parse_line(Parser *parser, const char *line);
int parse_timestamp(const char **ptr, time_t *timestamp);
int parse_bracket(const char **ptr, char *bracket);
int parse_label(const char **ptr, char *label, int max_len);
void skip_whitespace(const char **ptr);
int parse_file(Parser *parser, const char *filename, TreeList *tree_list);

void add_tree_to_list(TreeList *tree_list, TreeNode *tree);
void free_tree_list(TreeList *tree_list);
void format_duration(long duration_seconds, char *buffer, int buffer_size);

/* Create a new tree node */
TreeNode *create_node(time_t timestamp, const char *label)
{
   TreeNode *node = malloc(sizeof(TreeNode));
   if (!node) {
      ERROR("Memory allocation failed");
   }

   node->label          = safe_strdup(label);
   node->start_time     = timestamp;
   node->end_time       = 0;
   node->duration       = 0;
   node->parent         = NULL;
   node->children       = NULL;
   node->child_count    = 0;
   node->child_capacity = 0;
   node->is_leaf        = 0;

   return node;
}

/* Add a child to a parent node */
void add_child(TreeNode *parent, TreeNode *child)
{
   if (parent->child_count >= parent->child_capacity) {
      parent->child_capacity =
          parent->child_capacity == 0 ? 4 : parent->child_capacity * 2;
      parent->children = realloc(parent->children,
                                 parent->child_capacity * sizeof(TreeNode *));
      if (!parent->children) {
         ERROR("Memory allocation failed");
      }
   }

   parent->children[parent->child_count++] = child;
   child->parent                           = parent;
}

/* Find child of a parent node by label */
TreeNode *find_child_with_label(TreeNode *parent, const char *label)
{
   for (int i = 0; i < parent->child_count; i++) {
      TreeNode *child = parent->children[i];
      if (child->label && strcmp(child->label, label) == 0) {
         return child;
      }
   }
   return NULL;
}

/* Close a node and calculate its duration */
void close_node(TreeNode *node, time_t end_time)
{
   node->end_time = end_time;

if (node->child_count == 0) {
    node->is_leaf = 1;

    if (node->label && node->label[0] != '\0') {
        // Check if label contains any non-whitespace character
        const char *s = node->label;
        int has_visible = 0;
        while (*s) {
            if (!isspace((unsigned char)*s)) {
                has_visible = 1;
                break;
            }
            s++;
        }

        if (has_visible) {
            node->duration += end_time - node->start_time;
        } else {
            node->duration = 0;
        }
    } else {
        node->duration = 0;
    }
} else {
      node->is_leaf = 0;
      calculate_duration(node);
   }
}

/* Calculate duration for non-leaf nodes */
void calculate_duration(TreeNode *node)
{
   if (node->is_leaf) {
      return;
   }

   node->duration = 0;
   for (int i = 0; i < node->child_count; i++) {
      node->duration += node->children[i]->duration;
   }
}

/* Safe string duplication */
char *safe_strdup(const char *str)
{
   if (!str)
      return NULL;

   size_t len = strlen(str);
   char *copy = malloc(len + 1);
   if (!copy) {
      ERROR("Memory allocation failed");
   }

   strcpy(copy, str);
   return copy;
}

/* Helper function to format duration as hh:mm:ss, or Nd hh:mm:ss */
void format_duration(long duration_seconds, char *buffer, int buffer_size)
{
   long days   = duration_seconds / 86400;
   int hours   = (duration_seconds % 86400) / 3600;
   int minutes = (duration_seconds % 3600) / 60;
   int seconds = duration_seconds % 60;

   if (days > 0)
      snprintf(buffer, buffer_size, "%ldd %02d:%02d:%02d", days, hours,
               minutes, seconds);
   else
      snprintf(buffer, buffer_size, "%02d:%02d:%02d", hours, minutes,
               seconds);
}

static int duration_width = 8;

/* Longest duration anywhere in the tree */
static long max_duration(TreeNode *node)
{
   long max = node->duration;
   for (int i = 0; i < node->child_count; i++) {
      long d = max_duration(node->children[i]);
      if (d > max)
         max = d;
   }
   return max;
}

/* Print tree structure with duration on left, tree-style on right */
void print_tree(TreeNode *node, int show_timestamp)
{
   if (!node)
      return;

   if (show_timestamp) {
      char timebuf[64];
      struct tm *tm_info = localtime(&node->start_time);
      strftime(timebuf, sizeof(timebuf), "%Y-%m-%d %H:%M:%S", tm_info);
      printf("%s\n=======================\n", timebuf);
   }

   char buf[32];
   format_duration(max_duration(node), buf, sizeof(buf));
   duration_width = strlen(buf);

   int parent_has_more[MAX_TREE_DEPTH] = {0};
   print_tree_helper(node, 0, 1, 1, parent_has_more);
}

/* Helper function for tree-style printing */
void print_tree_helper(TreeNode *node, int depth, int is_last, int is_root,
                       int *parent_has_more)
{
   if (!node)
      return;

   if (node->is_leaf && (node->label == NULL || node->label[0] == '\0' || node->duration == 0)) {
    return;
}

   char duration_str[32];
   format_duration(node->duration, duration_str, sizeof(duration_str));
   printf("%*s ", duration_width, duration_str);

   if (!is_root) {
      for (int i = 0; i < depth - 1; i++) {
         if (parent_has_more[i])
            printf("│   ");
         else
            printf("    ");
      }

      if (is_last)
         printf("└── ");
      else
         printf("├── ");
   }

   printf("%s\n",
          node->label && strlen(node->label) > 0 ? node->label : "(empty)");

   for (int i = 0; i < node->child_count; i++) {
      parent_has_more[depth] = (i != node->child_count - 1);
      print_tree_helper(node->children[i], depth + 1,
                        i == node->child_count - 1, 0, parent_has_more);
   }
}

/* Free tree memory */
void free_tree(TreeNode *node)
{
   if (!node)
      return;

   for (int i = 0; i < node->child_count; i++) {
      free_tree(node->children[i]);
   }

   free(node->label);
   free(node->children);
   free(node);
}

/* Add a tree to the tree list */
void add_tree_to_list(TreeList *tree_list, TreeNode *tree)
{
   if (tree_list->count >= tree_list->capacity) {
      tree_list->capacity =
          tree_list->capacity == 0 ? 4 : tree_list->capacity * 2;
      tree_list->trees =
          realloc(tree_list->trees, tree_list->capacity * sizeof(TreeNode *));
      if (!tree_list->trees) {
         ERROR("Memory allocation failed");
      }
   }

   tree_list->trees[tree_list->count++] = tree;
}

/* Free tree list memory */
void free_tree_list(TreeList *tree_list)
{
   if (!tree_list)
      return;

   for (int i = 0; i < tree_list->count; i++) {
      free_tree(tree_list->trees[i]);
   }

   free(tree_list->trees);
   tree_list->trees    = NULL;
   tree_list->count    = 0;
   tree_list->capacity = 0;
}

/* Skip whitespace characters */
void skip_whitespace(const char **ptr)
{
   while (**ptr && isspace(**ptr)) {
      (*ptr)++;
   }
}

/* Parse Unix timestamp from string */
int parse_timestamp(const char **ptr, time_t *timestamp)
{
   const char *start = *ptr;
   char *end;

   skip_whitespace(ptr);

   if (!isdigit(**ptr)) {
      return 0;
   }

   errno   = 0;
   long ts = strtol(*ptr, &end, 10);

   if (errno != 0 || end == *ptr || ts < 0) {
      return 0;
   }

   *timestamp = (time_t)ts;
   *ptr       = end;
   return 1;
}

/* Parse bracket character */
int parse_bracket(const char **ptr, char *bracket)
{
   skip_whitespace(ptr);

   if (**ptr == '[' || **ptr == ']') {
      *bracket = **ptr;
      (*ptr)++;
      return 1;
   }

   return 0;
}

/* Parse label string */
int parse_label(const char **ptr, char *label, int max_len)
{
   int len = 0;

   while (**ptr && (**ptr == ' ' || **ptr == '\t')) {
      (*ptr)++;
   }

   while (**ptr && **ptr != '\n' && **ptr != '\r' && len < max_len - 1) {
      label[len++] = **ptr;
      (*ptr)++;
   }

   while (len > 0 && isspace(label[len - 1])) {
      len--;
   }

   label[len] = '\0';

   if (len >= max_len - 1) {
      ERROR("Label exceeds maximum length");
   }

   return len;
}

/* Parse a single line */
int parse_line(Parser *parser, const char *line)
{
   const char *ptr = line;
   time_t timestamp;
   char bracket;
   char label[MAX_LABEL];

   skip_whitespace(&ptr);
   if (*ptr == '\0' || *ptr == '\n' || *ptr == '\r') {
      return 1;
   }

   if (!parse_timestamp(&ptr, &timestamp)) {
      fprintf(stderr, "Error at line %d: Invalid timestamp\n",
              parser->line_number);
      return 0;
   }

   if (!parse_bracket(&ptr, &bracket)) {
      fprintf(stderr, "Error at line %d: Missing bracket\n",
              parser->line_number);
      return 0;
   }

   if (bracket == '[') {
      int label_len  = parse_label(&ptr, label, MAX_LABEL);
      TreeNode *node = create_node(timestamp, label);

      if (parser->root == NULL) {
         parser->root         = node;
         parser->current_node = node;
      } else {
         if (parser->current_node == NULL) {
            fprintf(stderr, "Error at line %d: No current node for child\n",
                    parser->line_number);
            free_tree(node);
            return 0;
         }

         TreeNode *existing =
             find_child_with_label(parser->current_node, label);
         if (existing) {
            existing->start_time = timestamp;
            parser->current_node = existing;
            free_tree(node);
         } else {
            add_child(parser->current_node, node);
            parser->current_node = node;
         }
      }

   } else if (bracket == ']') {
      if (parser->current_node == NULL) {
         fprintf(stderr,
                 "Error at line %d: Closing bracket without matching opening "
                 "bracket\n",
                 parser->line_number);
         return 0;
      }

      close_node(parser->current_node, timestamp);
      parser->current_node = parser->current_node->parent;

   } else {
      fprintf(stderr, "Error at line %d: Invalid bracket character\n",
              parser->line_number);
      return 0;
   }

   return 1;
}

/* Parse entire file and collect all trees */
int parse_file(Parser *parser, const char *filename, TreeList *tree_list)
{
   parser->file = fopen(filename, "r");
   if (!parser->file) {
      fprintf(stderr, "Error opening file '%s': %s\n", filename,
              strerror(errno));
      return 0;
   }

   parser->line_number  = 0;
   parser->root         = NULL;
   parser->current_node = NULL;

   while (fgets(parser->line_buffer, MAX_LINE, parser->file)) {
      parser->line_number++;

      int line_len = strlen(parser->line_buffer);
      if (line_len >= MAX_LINE - 1 &&
          parser->line_buffer[line_len - 1] != '\n') {
         ERROR("Line exceeds maximum length");
      }

      if (!parse_line(parser, parser->line_buffer)) {
         fclose(parser->file);
         return 0;
      }

      if (parser->root != NULL && parser->current_node == NULL) {
         add_tree_to_list(tree_list, parser->root);
         parser->root = NULL;
      }
   }

   fclose(parser->file);

   if (parser->root != NULL) {
      if (parser->current_node != NULL) {
         fprintf(stderr,
                 "Error: Unmatched opening bracket(s) at end of file\n");
         free_tree(parser->root);
         return 0;
      }
      add_tree_to_list(tree_list, parser->root);
   }

   return 1;
}

/* Find the child of parent with the given label, creating it if needed */
static TreeNode *get_child(TreeNode *parent, const char *label)
{
   TreeNode *child = find_child_with_label(parent, label);
   if (!child) {
      child = create_node(0, label);
      add_child(parent, child);
   }
   return child;
}

/* Add the time recorded directly on leaves of src to the matching nodes
 * under dest. The totals of inner nodes are computed afterwards. */
static void merge_tree_into(TreeNode *dest, TreeNode *src)
{
   if (src->child_count == 0)
      dest->duration += src->duration;

   for (int i = 0; i < src->child_count; i++)
      merge_tree_into(get_child(dest, src->children[i]->label),
                      src->children[i]);
}

/* Make each node's duration its own time plus that of all its children */
static void sum_durations(TreeNode *node)
{
   node->is_leaf = node->child_count == 0;
   for (int i = 0; i < node->child_count; i++) {
      sum_durations(node->children[i]);
      node->duration += node->children[i]->duration;
   }
}

TreeNode *merge_all_roots(TreeList *tree_list)
{
   TreeNode *summary = create_node(0, "(summary)");

   for (int i = 0; i < tree_list->count; i++) {
      TreeNode *tree = tree_list->trees[i];
      merge_tree_into(get_child(summary, tree->label), tree);
   }

   sum_durations(summary);
   return summary;
}

int compare_children(const void *a, const void *b)
{
   TreeNode *node1 = *(TreeNode **)a;
   TreeNode *node2 = *(TreeNode **)b;
   return strcmp(node1->label ? node1->label : "",
                 node2->label ? node2->label : "");
}

void sort_tree_children(TreeNode *node)
{
   if (!node || node->child_count == 0)
      return;

   qsort(node->children, node->child_count, sizeof(TreeNode *),
         compare_children);

   for (int i = 0; i < node->child_count; i++) {
      sort_tree_children(node->children[i]);
   }
}

/* Main library function - parse file and print summary */
void print_summary(char *fname, int last_only)
{
   Parser parser;
   TreeList tree_list = {NULL, 0, 0};

   if (!parse_file(&parser, fname, &tree_list)) {
      fprintf(stderr, "Failed to parse file: %s\n", fname);
      free_tree_list(&tree_list);
      return;
   }

   if (tree_list.count == 0) {
      printf("No trees found in file: %s\n", fname);
      return;
   }

   if (last_only) {
      print_tree(tree_list.trees[tree_list.count - 1], 1);
   } else {
      if (tree_list.count == 1) {
         print_tree(tree_list.trees[0], 1);
      } else {
         TreeNode *summary = merge_all_roots(&tree_list);
         sort_tree_children(summary);
         print_tree(summary, 0);
         free_tree(summary); // clean up
      }
   }

   free_tree_list(&tree_list);
}

// end file tree_parser.c
