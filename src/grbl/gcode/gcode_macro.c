/*
  gcode_macro.c - M98/G65/G66 macro management for gcode.c

  Part of grblHAL
*/

#include <stdlib.h>

#include "hal.h"
#include "gcode_macro.h"
#include "ngc_params.h"

static m98_macro_t *m98_macros = NULL;

FLASHMEM m98_macro_t *gc_macro_find (macro_id_t id)
{
    m98_macro_t *sub;

    if((sub = m98_macros)) do {
        if(sub->id == id)
            break;
    } while((sub = sub->next));

    return sub;
}

FLASHMEM size_t gc_macro_get_pos (macro_id_t id, vfs_file_t *file)
{
    m98_macro_t *sub = gc_macro_find(id);

    return sub && sub->file == file ? sub->pos : 0;
}

FLASHMEM void gc_macros_clear (void)
{
    m98_macro_t *next;

    if(m98_macros) do {
        next = m98_macros->next;
        free(m98_macros);
    } while((m98_macros = next));
}

FLASHMEM status_code_t gc_macro_add (macro_id_t id, line_number_t line_number, vfs_file_t *file)
{
    m98_macro_t *sub = gc_macro_find(id);

    if(sub == NULL && (sub = calloc(1, sizeof(m98_macro_t)))) {
        sub->id = id;
        sub->file = file;
        sub->line_number = line_number;
        if(m98_macros) {
            m98_macro_t *add = m98_macros;
            while(add->next)
                add = add->next;
            add->next = sub;
        } else
            m98_macros = sub;
    }

    return sub ? Status_OK : Status_FlowControlOutOfMemory;
}

FLASHMEM status_code_t gc_macro_call (macro_id_t macro, line_number_t line_number, parameter_words_t args, uint8_t repeats)
{
    status_code_t status;

    ngc_set_return_value(0.0f, false);

    if((status = grbl.on_macro_execute(macro, line_number, args, repeats)) != Status_Handled)
        ngc_call_pop();

    return status == Status_Unhandled ? Status_GcodeValueOutOfRange : (status == Status_Handled ? Status_OK : status);
}
