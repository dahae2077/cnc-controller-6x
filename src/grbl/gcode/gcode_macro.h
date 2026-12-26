/*
  gcode_macro.h - M98/G65/G66 macro management for gcode.c

  Part of grblHAL
*/

#ifndef _GCODE_MACRO_H_
#define _GCODE_MACRO_H_

#include "gcode.h"

typedef struct m98_macro {
    macro_id_t id;
    line_number_t line_number;
    vfs_file_t *file;
    size_t pos;
    struct m98_macro *next;
} m98_macro_t;

m98_macro_t *gc_macro_find (macro_id_t id);
void gc_macros_clear (void);
status_code_t gc_macro_add (macro_id_t id, line_number_t line_number, vfs_file_t *file);
status_code_t gc_macro_call (macro_id_t macro, line_number_t line_number, parameter_words_t args, uint8_t repeats);

#endif
