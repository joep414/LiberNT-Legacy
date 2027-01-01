/*
 * PROJECT:     LiberNT Direct3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex shaders run on the processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#define DIRECT3D_VERSION 0x0900
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <float.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <objbase.h>
#include <d3d9types.h>
#include <d3d9caps.h>

#include "xddm_program.h"
#include "xddm_simd.h"

#define PROGRAM_TEMPORARIES 32
#define PROGRAM_SCRATCH PROGRAM_TEMPORARIES
#define PROGRAM_RAW_OUTPUTS 16
#define PROGRAM_LABELS 16
#define PROGRAM_LOOPS 4
#define PROGRAM_BLOCKS 64
#define PROGRAM_NOWHERE ~0u
#define PROGRAM_DCL_TOKEN 0x0000001f
#define PROGRAM_DCL_SIZE 3
#define PROGRAM_PARAMETER 0x80000000
#define PROGRAM_INPUT_REGISTER 0x900f0000
#define PROGRAM_MAX_POWER 127.9961f

enum program_bank
{
    BANK_TEMPORARY,
    BANK_INPUT,
    BANK_OUTPUT,
    BANK_CONSTANT,
    BANK_LOCAL,
    BANK_ADDRESS,
    BANK_PREDICATE,
    BANK_BOOLEAN,
    BANK_LOCAL_BOOLEAN,
    BANK_INTEGER,
    BANK_LOCAL_INTEGER,
    BANK_LOOP,
    BANK_SAMPLER,
};

enum program_relative
{
    RELATIVE_NONE,
    RELATIVE_ADDRESS,
    RELATIVE_LOOP = RELATIVE_ADDRESS + 4,
};

struct program_source
{
    BYTE bank, relative, modifier;
    BOOLEAN plain;
    BYTE swizzle[4];
    WORD index;
};

struct program_operation
{
    WORD handler;
    BYTE flags, mask;
    BYTE bank, relative;
    BOOLEAN saturate, predicated;
    WORD index;
    unsigned int jump;
    struct program_source sources[3], predicate;
};

struct program_output
{
    BYTE index, mask, output, shift;
};

struct program_constant
{
    unsigned int index;
    float value[4];
};

struct xddm_program
{
    unsigned int major;
    DWORD inputs, declared;
    size_t declarations[XDDM_PROGRAM_INPUTS];
    unsigned int declaration_count;
    BYTE usages[XDDM_PROGRAM_INPUTS], usage_indices[XDDM_PROGRAM_INPUTS];
    BYTE outputs[XDDM_OUTPUT_COUNT];
    unsigned int operation_count, constant_count, output_count;
    SIZE_T operation_capacity, constant_capacity, output_capacity;
    struct program_operation *operations;
    struct program_constant *constants;
    struct program_output *output_map;
    int integers[WINED3D_MAX_CONSTS_I][4];
    BOOL booleans[WINED3D_MAX_CONSTS_B];
    WORD local_integers, local_booleans;
};

struct program_block
{
    enum WINED3D_SHADER_INSTRUCTION_HANDLER handler;
    unsigned int position;
};

struct program_decoder
{
    struct xddm_program *program;
    struct program_block blocks[PROGRAM_BLOCKS];
    unsigned int block_count, loop_count;
    unsigned int labels[PROGRAM_LABELS];
};

struct program_loop
{
    int remaining, value, step;
};

struct program_machine
{
    const struct xddm_program *program;
    struct xddm_program_run *run;
    const struct program_loop *loop;
    float (*outputs)[4];
    float temporaries[PROGRAM_TEMPORARIES + 1][4];
    float raw_outputs[PROGRAM_RAW_OUTPUTS][4];
    int address[4];
    BOOL predicate[4];
};

#ifndef XDDM_HOT_ONLY
WINE_DEFAULT_DEBUG_CHANNEL(d3d_shader);

static BOOL decode_relative(const struct wined3d_shader_src_param *address, BYTE *relative)
{
    *relative = RELATIVE_NONE;
    if (!address)
        return TRUE;
    if (address->reg.type == WINED3DSPR_LOOP)
        *relative = RELATIVE_LOOP;
    else if (address->reg.type == WINED3DSPR_ADDR)
        *relative = RELATIVE_ADDRESS + (address->swizzle & 3);
    return *relative != RELATIVE_NONE;
}

static BOOL decode_register(struct xddm_program *program, const struct wined3d_shader_register *reg,
        BOOL written, BYTE *bank, WORD *index)
{
    unsigned int offset = reg->idx[0].offset;

    *index = offset;
    switch (reg->type)
    {
        case WINED3DSPR_TEMP:
            *bank = BANK_TEMPORARY;
            return offset < PROGRAM_TEMPORARIES;
        case WINED3DSPR_INPUT:
            *bank = BANK_INPUT;
            if (written || offset >= XDDM_PROGRAM_INPUTS)
                return FALSE;
            program->inputs |= 1u << offset;
            return TRUE;
        case WINED3DSPR_CONST:
            *bank = BANK_CONSTANT;
            return !written && offset < XDDM_PROGRAM_CONSTANTS;
        case WINED3DSPR_ADDR:
            *bank = BANK_ADDRESS;
            return written && !offset;
        case WINED3DSPR_RASTOUT:
            *bank = BANK_OUTPUT;
            *index = XDDM_OUTPUT_POSITION + offset;
            return written && program->major < 3 && offset < 3;
        case WINED3DSPR_ATTROUT:
            *bank = BANK_OUTPUT;
            *index = XDDM_OUTPUT_DIFFUSE + offset;
            return written && program->major < 3 && offset < 2;
        case WINED3DSPR_TEXCRDOUT:
            *bank = BANK_OUTPUT;
            if (program->major >= 3)
                return written && offset < PROGRAM_RAW_OUTPUTS;
            *index = XDDM_OUTPUT_TEXTURE + offset;
            return written && offset < WINED3D_MAX_FFP_TEXTURES;
        case WINED3DSPR_PREDICATE:
            *bank = BANK_PREDICATE;
            return !offset;
        case WINED3DSPR_CONSTBOOL:
            if (offset >= WINED3D_MAX_CONSTS_B)
                return FALSE;
            *bank = program->local_booleans & (1u << offset) ? BANK_LOCAL_BOOLEAN : BANK_BOOLEAN;
            return !written;
        case WINED3DSPR_CONSTINT:
            if (offset >= WINED3D_MAX_CONSTS_I)
                return FALSE;
            *bank = program->local_integers & (1u << offset) ? BANK_LOCAL_INTEGER : BANK_INTEGER;
            return !written;
        case WINED3DSPR_LOOP:
            *bank = BANK_LOOP;
            return !written;
        case WINED3DSPR_SAMPLER:
            *bank = BANK_SAMPLER;
            return !written && offset < XDDM_SAMPLERS;
        default:
            return FALSE;
    }
}

static BOOL decode_source(struct xddm_program *program, const struct wined3d_shader_src_param *param,
        struct program_source *source)
{
    unsigned int i;

    if (!decode_register(program, &param->reg, FALSE, &source->bank, &source->index)
            || !decode_relative(param->reg.idx[0].rel_addr, &source->relative))
        return FALSE;
    if (source->relative && source->bank != BANK_CONSTANT && source->bank != BANK_INPUT)
        return FALSE;
    source->modifier = param->modifiers;
    for (i = 0; i < 4; ++i)
        source->swizzle[i] = (param->swizzle >> (2 * i)) & 3;
    source->plain = param->swizzle == WINED3DSP_NOSWIZZLE && !param->modifiers;
    for (i = 0; source->bank == BANK_CONSTANT && !source->relative && i < program->constant_count; ++i)
    {
        if (program->constants[i].index == source->index)
        {
            source->bank = BANK_LOCAL;
            source->index = i;
        }
    }
    return TRUE;
}

static BOOL is_condition(const struct program_source *source)
{
    return source->bank == BANK_BOOLEAN || source->bank == BANK_LOCAL_BOOLEAN || source->bank == BANK_PREDICATE;
}

static BOOL is_loop_control(const struct program_source *source)
{
    return source->bank == BANK_INTEGER || source->bank == BANK_LOCAL_INTEGER;
}

static BOOL is_value(const struct program_source *source)
{
    return source->bank <= BANK_LOCAL;
}

static struct program_operation *add_operation(struct xddm_program *program)
{
    struct program_operation *operation;

    if (!wined3d_array_reserve((void **)&program->operations, &program->operation_capacity,
            program->operation_count + 1, sizeof(*program->operations)))
        return NULL;
    operation = &program->operations[program->operation_count++];
    memset(operation, 0, sizeof(*operation));
    operation->jump = PROGRAM_NOWHERE;
    return operation;
}

static BOOL decode_destination(struct xddm_program *program, const struct wined3d_shader_dst_param *param,
        struct program_operation *operation)
{
    if (!decode_register(program, &param->reg, TRUE, &operation->bank, &operation->index)
            || !decode_relative(param->reg.idx[0].rel_addr, &operation->relative))
        return FALSE;
    if (operation->relative && operation->bank != BANK_OUTPUT)
        return FALSE;
    operation->mask = param->write_mask;
    operation->saturate = !!(param->modifiers & WINED3DSPDM_SATURATE);
    if (operation->bank == BANK_OUTPUT && program->major < 3)
    {
        if (operation->relative)
            return FALSE;
        program->outputs[operation->index] |= param->write_mask;
    }
    return TRUE;
}

static BOOL decode_constant(struct xddm_program *program, const struct wined3d_shader_instruction *ins)
{
    unsigned int index = ins->dst->reg.idx[0].offset;
    struct program_constant *constant;

    if (ins->handler_idx == WINED3DSIH_DEFB)
    {
        if (index >= WINED3D_MAX_CONSTS_B)
            return FALSE;
        program->local_booleans |= 1u << index;
        program->booleans[index] = !!ins->src[0].reg.u.immconst_data[0];
        return TRUE;
    }
    if (ins->handler_idx == WINED3DSIH_DEFI)
    {
        if (index >= WINED3D_MAX_CONSTS_I)
            return FALSE;
        program->local_integers |= 1u << index;
        memcpy(program->integers[index], ins->src[0].reg.u.immconst_data, sizeof(program->integers[index]));
        return TRUE;
    }
    if (!wined3d_array_reserve((void **)&program->constants, &program->constant_capacity,
            program->constant_count + 1, sizeof(*program->constants)))
        return FALSE;
    constant = &program->constants[program->constant_count++];
    constant->index = index;
    memcpy(constant->value, ins->src[0].reg.u.immconst_data, sizeof(constant->value));
    return TRUE;
}

static BOOL decode_declaration(struct xddm_program *program, const struct wined3d_shader_semantic *semantic)
{
    unsigned int index = semantic->reg.reg.idx[0].offset;
    struct program_output *map;
    unsigned int output;

    if (semantic->reg.reg.type == WINED3DSPR_INPUT)
    {
        if (index >= XDDM_PROGRAM_INPUTS)
            return FALSE;
        program->inputs |= 1u << index;
        program->declared |= 1u << index;
        program->usages[index] = semantic->usage;
        program->usage_indices[index] = semantic->usage_idx;
        return TRUE;
    }
    if (semantic->reg.reg.type != WINED3DSPR_OUTPUT || program->major < 3)
        return TRUE;
    if (index >= PROGRAM_RAW_OUTPUTS)
        return FALSE;
    if (semantic->usage == WINED3D_DECL_USAGE_TEXCOORD && semantic->usage_idx < WINED3D_MAX_FFP_TEXTURES)
        output = XDDM_OUTPUT_TEXTURE + semantic->usage_idx;
    else if (semantic->usage == WINED3D_DECL_USAGE_COLOR && semantic->usage_idx < 2)
        output = XDDM_OUTPUT_DIFFUSE + semantic->usage_idx;
    else if ((semantic->usage == WINED3D_DECL_USAGE_POSITION || semantic->usage == WINED3D_DECL_USAGE_POSITIONT)
            && !semantic->usage_idx)
        output = XDDM_OUTPUT_POSITION;
    else if (semantic->usage == WINED3D_DECL_USAGE_FOG && !semantic->usage_idx)
        output = XDDM_OUTPUT_FOG;
    else if (semantic->usage == WINED3D_DECL_USAGE_PSIZE && !semantic->usage_idx)
        output = XDDM_OUTPUT_POINT_SIZE;
    else
        return TRUE;
    if (!wined3d_array_reserve((void **)&program->output_map, &program->output_capacity,
            program->output_count + 1, sizeof(*program->output_map)))
        return FALSE;
    map = &program->output_map[program->output_count++];
    map->index = index;
    map->mask = semantic->reg.write_mask;
    map->output = output;
    for (map->shift = 0; map->shift < 3 && !(map->mask & (1u << map->shift)); ++map->shift)
        ;
    program->outputs[output] |= map->mask >> map->shift;
    return TRUE;
}

static BOOL open_block(struct program_decoder *decoder, enum WINED3D_SHADER_INSTRUCTION_HANDLER handler)
{
    struct program_block *block;

    if (decoder->block_count == PROGRAM_BLOCKS)
        return FALSE;
    block = &decoder->blocks[decoder->block_count++];
    block->handler = handler;
    block->position = decoder->program->operation_count - 1;
    return TRUE;
}

static BOOL close_loop(struct program_decoder *decoder, enum WINED3D_SHADER_INSTRUCTION_HANDLER opened)
{
    struct xddm_program *program = decoder->program;
    struct program_operation *operation;
    const struct program_block *block;
    unsigned int i;

    if (!decoder->block_count)
        return FALSE;
    block = &decoder->blocks[--decoder->block_count];
    if (block->handler != opened)
        return FALSE;
    --decoder->loop_count;
    program->operations[program->operation_count - 1].jump = block->position + 1;
    program->operations[block->position].jump = program->operation_count;
    for (i = block->position + 1; i < program->operation_count; ++i)
    {
        operation = &program->operations[i];
        if ((operation->handler == WINED3DSIH_BREAK || operation->handler == WINED3DSIH_BREAKC
                || operation->handler == WINED3DSIH_BREAKP) && operation->jump == PROGRAM_NOWHERE)
            operation->jump = program->operation_count;
    }
    return TRUE;
}

static BOOL decode_flow(struct program_decoder *decoder, const struct wined3d_shader_instruction *ins,
        struct program_operation *operation)
{
    struct xddm_program *program = decoder->program;
    struct program_block *block = decoder->block_count ? &decoder->blocks[decoder->block_count - 1] : NULL;
    unsigned int label;

    switch (ins->handler_idx)
    {
        case WINED3DSIH_IF:
            return is_condition(&operation->sources[0]) && open_block(decoder, WINED3DSIH_IF);
        case WINED3DSIH_IFC:
            return is_value(&operation->sources[0]) && is_value(&operation->sources[1])
                    && open_block(decoder, WINED3DSIH_IF);
        case WINED3DSIH_ELSE:
            if (!block || block->handler != WINED3DSIH_IF)
                return FALSE;
            program->operations[block->position].jump = program->operation_count;
            block->handler = WINED3DSIH_ELSE;
            block->position = program->operation_count - 1;
            return TRUE;
        case WINED3DSIH_ENDIF:
            if (!block || (block->handler != WINED3DSIH_IF && block->handler != WINED3DSIH_ELSE))
                return FALSE;
            program->operations[block->position].jump = program->operation_count;
            --decoder->block_count;
            return TRUE;
        case WINED3DSIH_REP:
            return is_loop_control(&operation->sources[0]) && ++decoder->loop_count <= PROGRAM_LOOPS
                    && open_block(decoder, WINED3DSIH_REP);
        case WINED3DSIH_LOOP:
            return is_loop_control(&operation->sources[1]) && ++decoder->loop_count <= PROGRAM_LOOPS
                    && open_block(decoder, WINED3DSIH_LOOP);
        case WINED3DSIH_ENDREP:
            return close_loop(decoder, WINED3DSIH_REP);
        case WINED3DSIH_ENDLOOP:
            return close_loop(decoder, WINED3DSIH_LOOP);
        case WINED3DSIH_BREAK:
            return decoder->loop_count;
        case WINED3DSIH_BREAKC:
            return decoder->loop_count && is_value(&operation->sources[0]) && is_value(&operation->sources[1]);
        case WINED3DSIH_BREAKP:
            return decoder->loop_count && operation->sources[0].bank == BANK_PREDICATE;
        case WINED3DSIH_CALL:
        case WINED3DSIH_CALLNZ:
            label = ins->src[0].reg.idx[0].offset;
            operation->index = label;
            return ins->src[0].reg.type == WINED3DSPR_LABEL && label < PROGRAM_LABELS
                    && decoder->labels[label] == PROGRAM_NOWHERE
                    && (ins->handler_idx == WINED3DSIH_CALL || is_condition(&operation->sources[1]));
        case WINED3DSIH_LABEL:
            label = ins->src[0].reg.idx[0].offset;
            if (ins->src[0].reg.type != WINED3DSPR_LABEL || label >= PROGRAM_LABELS || decoder->block_count
                    || decoder->labels[label] != PROGRAM_NOWHERE)
                return FALSE;
            decoder->labels[label] = program->operation_count - 1;
            operation->handler = WINED3DSIH_RET;
            return TRUE;
        case WINED3DSIH_RET:
            return !decoder->block_count;
        default:
            return FALSE;
    }
}

static BOOL is_flow(enum WINED3D_SHADER_INSTRUCTION_HANDLER handler)
{
    switch (handler)
    {
        case WINED3DSIH_IF:
        case WINED3DSIH_IFC:
        case WINED3DSIH_ELSE:
        case WINED3DSIH_ENDIF:
        case WINED3DSIH_REP:
        case WINED3DSIH_LOOP:
        case WINED3DSIH_ENDREP:
        case WINED3DSIH_ENDLOOP:
        case WINED3DSIH_BREAK:
        case WINED3DSIH_BREAKC:
        case WINED3DSIH_BREAKP:
        case WINED3DSIH_CALL:
        case WINED3DSIH_CALLNZ:
        case WINED3DSIH_LABEL:
        case WINED3DSIH_RET:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL decode_matrix(struct xddm_program *program, const struct program_operation *pattern)
{
    static const struct { WORD handler; BYTE rows; WORD product; } matrices[] =
    {
        { WINED3DSIH_M4x4, 4, WINED3DSIH_DP4 },
        { WINED3DSIH_M4x3, 3, WINED3DSIH_DP4 },
        { WINED3DSIH_M3x4, 4, WINED3DSIH_DP3 },
        { WINED3DSIH_M3x3, 3, WINED3DSIH_DP3 },
        { WINED3DSIH_M3x2, 2, WINED3DSIH_DP3 },
    };
    const struct program_operation whole = *pattern;
    struct program_operation *operation;
    BOOL scratch = whole.bank == BANK_TEMPORARY && (whole.sources[0].bank == BANK_TEMPORARY
            || whole.sources[1].bank == BANK_TEMPORARY);
    unsigned int i = 0, row, k;

    while (matrices[i].handler != whole.handler)
        ++i;
    --program->operation_count;
    for (row = 0; row < matrices[i].rows; ++row)
    {
        if (!(whole.mask & (1u << row)))
            continue;
        if (!(operation = add_operation(program)))
            return FALSE;
        *operation = whole;
        operation->handler = matrices[i].product;
        operation->mask = 1u << row;
        if (scratch)
            operation->index = PROGRAM_SCRATCH;
        if (whole.sources[1].bank != BANK_CONSTANT && whole.sources[1].bank != BANK_LOCAL)
        {
            operation->sources[1].index += row;
            if (whole.sources[1].bank != BANK_TEMPORARY || operation->sources[1].index >= PROGRAM_TEMPORARIES)
                return FALSE;
            continue;
        }
        operation->sources[1].bank = BANK_CONSTANT;
        operation->sources[1].index = whole.sources[1].bank == BANK_LOCAL
                ? program->constants[whole.sources[1].index].index : whole.sources[1].index;
        operation->sources[1].index += row;
        for (k = 0; k < program->constant_count && !whole.sources[1].relative; ++k)
        {
            if (operation->sources[1].bank == BANK_CONSTANT
                    && program->constants[k].index == operation->sources[1].index)
            {
                operation->sources[1].bank = BANK_LOCAL;
                operation->sources[1].index = k;
            }
        }
    }
    if (!scratch)
        return TRUE;
    if (!(operation = add_operation(program)))
        return FALSE;
    *operation = whole;
    operation->handler = WINED3DSIH_MOV;
    operation->mask &= (1u << matrices[i].rows) - 1;
    memset(&operation->sources[0], 0, sizeof(operation->sources[0]));
    operation->sources[0].index = PROGRAM_SCRATCH;
    operation->sources[0].plain = TRUE;
    return TRUE;
}

static BOOL is_supported(const struct program_operation *operation, unsigned int source_count)
{
    unsigned int i;

    for (i = 0; i < source_count && i < ARRAY_SIZE(operation->sources); ++i)
        if (operation->handler == WINED3DSIH_TEXLDL && i ? operation->sources[i].bank != BANK_SAMPLER
                : !is_value(&operation->sources[i]))
            return FALSE;
    if (operation->handler == WINED3DSIH_SETP)
        return operation->bank == BANK_PREDICATE;
    if (operation->bank == BANK_ADDRESS)
        return operation->handler == WINED3DSIH_MOV || operation->handler == WINED3DSIH_MOVA;
    if (operation->bank == BANK_PREDICATE || operation->handler == WINED3DSIH_MOVA)
        return FALSE;
    switch (operation->handler)
    {
        case WINED3DSIH_MOV: case WINED3DSIH_ADD: case WINED3DSIH_SUB: case WINED3DSIH_MAD:
        case WINED3DSIH_MUL: case WINED3DSIH_RCP: case WINED3DSIH_RSQ: case WINED3DSIH_DP3:
        case WINED3DSIH_DP4: case WINED3DSIH_MIN: case WINED3DSIH_MAX: case WINED3DSIH_SLT:
        case WINED3DSIH_SGE: case WINED3DSIH_ABS: case WINED3DSIH_EXP: case WINED3DSIH_LOG:
        case WINED3DSIH_EXPP: case WINED3DSIH_LOGP: case WINED3DSIH_LIT: case WINED3DSIH_DST:
        case WINED3DSIH_LRP: case WINED3DSIH_FRC: case WINED3DSIH_POW: case WINED3DSIH_CRS:
        case WINED3DSIH_SGN: case WINED3DSIH_NRM: case WINED3DSIH_SINCOS: case WINED3DSIH_M4x4:
        case WINED3DSIH_M4x3: case WINED3DSIH_M3x4: case WINED3DSIH_M3x3: case WINED3DSIH_M3x2:
        case WINED3DSIH_TEXLDL:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL decode_instruction(struct program_decoder *decoder, const struct wined3d_shader_instruction *ins)
{
    struct xddm_program *program = decoder->program;
    struct program_operation *operation;
    BOOL call = ins->handler_idx == WINED3DSIH_CALL || ins->handler_idx == WINED3DSIH_CALLNZ;
    unsigned int i;

    if (ins->handler_idx == WINED3DSIH_NOP)
        return TRUE;
    if (ins->handler_idx == WINED3DSIH_DCL)
        return decode_declaration(program, &ins->declaration.semantic);
    if (ins->handler_idx == WINED3DSIH_DEF || ins->handler_idx == WINED3DSIH_DEFB
            || ins->handler_idx == WINED3DSIH_DEFI)
        return decode_constant(program, ins);
    if (!(operation = add_operation(program)))
        return FALSE;
    operation->handler = ins->handler_idx;
    operation->flags = ins->flags;
    if (ins->dst_count && !decode_destination(program, ins->dst, operation))
        return FALSE;
    for (i = call || ins->handler_idx == WINED3DSIH_LABEL;
            i < ins->src_count && i < ARRAY_SIZE(operation->sources); ++i)
        if (!decode_source(program, &ins->src[i], &operation->sources[i]))
            return FALSE;
    if (ins->predicate)
    {
        operation->predicated = TRUE;
        if (!decode_source(program, ins->predicate, &operation->predicate)
                || operation->predicate.bank != BANK_PREDICATE)
            return FALSE;
    }
    if (is_flow(ins->handler_idx))
        return decode_flow(decoder, ins, operation);
    if (!is_supported(operation, ins->src_count))
        return FALSE;
    if (operation->handler >= WINED3DSIH_M3x2 && operation->handler <= WINED3DSIH_M4x4)
        return decode_matrix(program, operation);
    return TRUE;
}

static BOOL resolve_calls(struct program_decoder *decoder)
{
    struct xddm_program *program = decoder->program;
    struct program_operation *operation;
    unsigned int i;

    if (decoder->block_count)
        return FALSE;
    for (i = 0; i < program->operation_count; ++i)
    {
        operation = &program->operations[i];
        if (operation->handler != WINED3DSIH_CALL && operation->handler != WINED3DSIH_CALLNZ)
            continue;
        if (decoder->labels[operation->index] == PROGRAM_NOWHERE)
            return FALSE;
        operation->jump = decoder->labels[operation->index] + 1;
    }
    return TRUE;
}

static BOOL note_declaration(struct xddm_program *program, size_t position)
{
    if (program->declaration_count == ARRAY_SIZE(program->declarations))
        return FALSE;
    program->declarations[program->declaration_count++] = position;
    return TRUE;
}

struct xddm_program *xddm_program_create(const struct wined3d_shader_frontend *frontend,
        const DWORD *code, size_t size)
{
    static const struct wined3d_shader_signature signature;
    struct wined3d_shader_instruction ins;
    struct wined3d_shader_version version;
    struct program_decoder decoder;
    const DWORD *position;
    BOOL valid = TRUE;
    void *data;

    if (!(data = frontend->shader_init(code, size, &signature)))
        return NULL;
    frontend->shader_read_header(data, &position, &version);
    memset(&decoder, 0, sizeof(decoder));
    memset(decoder.labels, 0xff, sizeof(decoder.labels));
    if (version.type != WINED3D_SHADER_TYPE_VERTEX || !(decoder.program = calloc(1, sizeof(*decoder.program))))
    {
        frontend->shader_free(data);
        return NULL;
    }
    decoder.program->major = version.major;
    while (valid && !frontend->shader_is_end(data, &position))
    {
        frontend->shader_read_instruction(data, &position, &ins);
        valid = ins.handler_idx != WINED3DSIH_TABLE_SIZE && decode_instruction(&decoder, &ins)
                && (ins.handler_idx != WINED3DSIH_DCL || version.major > 1
                || note_declaration(decoder.program, position - code - PROGRAM_DCL_SIZE));
    }
    frontend->shader_free(data);
    if (valid && resolve_calls(&decoder))
        return decoder.program;
    WARN("Unsupported vertex shader.\n");
    xddm_program_destroy(decoder.program);
    return NULL;
}

void xddm_program_destroy(struct xddm_program *program)
{
    free(program->operations);
    free(program->constants);
    free(program->output_map);
    free(program);
}

DWORD xddm_program_inputs(const struct xddm_program *program)
{
    return program->inputs;
}

BOOL xddm_program_semantic(const struct xddm_program *program, unsigned int input, BYTE *usage, BYTE *usage_index)
{
    assert(input < XDDM_PROGRAM_INPUTS);
    if (!program->declared)
    {
        *usage = input ? WINED3D_DECL_USAGE_TEXCOORD : WINED3D_DECL_USAGE_POSITION;
        *usage_index = input;
        return !!(program->inputs & (1u << input));
    }
    if (!(program->declared & (1u << input)))
        return FALSE;
    *usage = program->usages[input];
    *usage_index = program->usage_indices[input];
    return TRUE;
}

static size_t undeclared_code(const struct xddm_program *program, const DWORD *code, size_t size, DWORD *out)
{
    size_t start = 0, end;
    unsigned int i;

    for (i = 0; out && i <= program->declaration_count; ++i)
    {
        end = i < program->declaration_count ? program->declarations[i] : size / sizeof(*code);
        memcpy(out, code + start, (end - start) * sizeof(*code));
        out += end - start;
        start = end + PROGRAM_DCL_SIZE;
    }
    return size - program->declaration_count * PROGRAM_DCL_SIZE * sizeof(*code);
}

size_t xddm_program_code(const struct xddm_program *program, const DWORD *code, size_t size, BOOL declare, DWORD *out)
{
    unsigned int i, count = 0;
    BYTE usage, usage_index;

    if (!declare)
        return undeclared_code(program, code, size, out);
    if (out)
        *out++ = *code;
    for (i = 0; i < XDDM_PROGRAM_INPUTS && !program->declared; ++i)
    {
        if (!xddm_program_semantic(program, i, &usage, &usage_index))
            continue;
        ++count;
        if (!out)
            continue;
        *out++ = PROGRAM_DCL_TOKEN;
        *out++ = PROGRAM_PARAMETER | (usage_index << 16) | usage;
        *out++ = PROGRAM_INPUT_REGISTER | i;
    }
    if (out)
        memcpy(out, code + 1, size - sizeof(*code));
    return size + PROGRAM_DCL_SIZE * count * sizeof(*code);
}

DWORD xddm_program_output(const struct xddm_program *program, enum xddm_output output)
{
    return program->outputs[output];
}
#endif

static int relative_offset(const struct program_machine *machine, unsigned int relative)
{
    if (relative == RELATIVE_LOOP)
        return machine->loop->value;
    return relative ? machine->address[relative - RELATIVE_ADDRESS] : 0;
}

static const float *read_register(const struct program_machine *machine, const struct program_source *source)
{
    static const float zero[4];
    const struct xddm_program *program = machine->program;
    unsigned int index = source->index, i;

    if (source->relative)
        index += relative_offset(machine, source->relative);
    switch (source->bank)
    {
        case BANK_TEMPORARY:
            return machine->temporaries[index];
        case BANK_INPUT:
            return index < XDDM_PROGRAM_INPUTS ? machine->run->inputs[index] : zero;
        case BANK_LOCAL:
            return program->constants[index].value;
        case BANK_CONSTANT:
            for (i = 0; source->relative && i < program->constant_count; ++i)
                if (program->constants[i].index == index)
                    return program->constants[i].value;
            return index < XDDM_PROGRAM_CONSTANTS ? &machine->run->constants[index].x : zero;
        default:
            return zero;
    }
}

static const float *read_source(const struct program_machine *machine, const struct program_source *source, float *out)
{
    const float *value = read_register(machine, source);

    if (source->plain)
        return value;
    swizzle4(out, value, source->swizzle);
    if (source->modifier == WINED3DSPSM_ABS || source->modifier == WINED3DSPSM_ABSNEG)
        absolute4(out, out);
    if (source->modifier == WINED3DSPSM_NEG || source->modifier == WINED3DSPSM_ABSNEG)
        negate4(out, out);
    return out;
}

static void read_texture(const struct program_machine *machine, const struct program_source *source,
        const float *coordinates, float *out)
{
    float texel[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    if (machine->run->textures)
        xddm_sample(&machine->run->textures[source->index], coordinates, texel);
    swizzle4(out, texel, source->swizzle);
}

static BOOL read_condition(const struct program_machine *machine, const struct program_source *source,
        unsigned int component)
{
    BOOL value;

    if (source->bank == BANK_PREDICATE)
        value = machine->predicate[source->swizzle[component]];
    else if (source->bank == BANK_LOCAL_BOOLEAN)
        value = machine->program->booleans[source->index];
    else
        value = !!machine->run->booleans[source->index];
    return source->modifier == WINED3DSPSM_NOT ? !value : value;
}

static BOOL compare(unsigned int operation, float a, float b)
{
    switch (operation)
    {
        case WINED3D_SHADER_REL_OP_GT: return a > b;
        case WINED3D_SHADER_REL_OP_EQ: return a == b;
        case WINED3D_SHADER_REL_OP_GE: return a >= b;
        case WINED3D_SHADER_REL_OP_LT: return a < b;
        case WINED3D_SHADER_REL_OP_NE: return a != b;
        case WINED3D_SHADER_REL_OP_LE: return a <= b;
        default: return FALSE;
    }
}

static int to_address(float value)
{
    return value > -65536.0f && value < 65536.0f ? (int)value : XDDM_PROGRAM_CONSTANTS;
}

static void light_coefficients(float *out, const float *a)
{
    float exponent = min(max(a[3], -PROGRAM_MAX_POWER), PROGRAM_MAX_POWER);

    out[0] = out[3] = 1.0f;
    out[1] = a[0] > 0.0f ? a[0] : 0.0f;
    out[2] = a[0] > 0.0f && a[1] > 0.0f ? powf(a[1], exponent) : 0.0f;
}

static void compute(const struct program_machine *machine, const struct program_operation *operation, float *out)
{
    float buffers[3][4], scale;
    const float *a, *b = NULL, *c = NULL;
    unsigned int i;

    a = read_source(machine, &operation->sources[0], buffers[0]);
    switch (operation->handler)
    {
        case WINED3DSIH_MAD:
        case WINED3DSIH_LRP:
            c = read_source(machine, &operation->sources[2], buffers[2]);
        case WINED3DSIH_ADD:
        case WINED3DSIH_SUB:
        case WINED3DSIH_MUL:
        case WINED3DSIH_DP3:
        case WINED3DSIH_DP4:
        case WINED3DSIH_MIN:
        case WINED3DSIH_MAX:
        case WINED3DSIH_SLT:
        case WINED3DSIH_SGE:
        case WINED3DSIH_DST:
        case WINED3DSIH_POW:
        case WINED3DSIH_CRS:
            b = read_source(machine, &operation->sources[1], buffers[1]);
            break;
        default:
            break;
    }

    switch (operation->handler)
    {
        case WINED3DSIH_MOV:
        case WINED3DSIH_MOVA:
            copy4(out, a);
            break;
        case WINED3DSIH_ADD:
            add4(out, a, b);
            break;
        case WINED3DSIH_SUB:
            subtract4(out, a, b);
            break;
        case WINED3DSIH_MUL:
            multiply4(out, a, b);
            break;
        case WINED3DSIH_MAD:
            multiply_add4(out, a, b, c);
            break;
        case WINED3DSIH_LRP:
            subtract4(out, b, c);
            multiply_add4(out, a, out, c);
            break;
        case WINED3DSIH_DP3:
            replicate(out, dot3(a, b));
            break;
        case WINED3DSIH_DP4:
            replicate(out, dot4(a, b));
            break;
        case WINED3DSIH_MIN:
            minimum4(out, a, b);
            break;
        case WINED3DSIH_MAX:
            maximum4(out, a, b);
            break;
        case WINED3DSIH_SLT:
            less4(out, a, b);
            break;
        case WINED3DSIH_SGE:
            not_less4(out, a, b);
            break;
        case WINED3DSIH_ABS:
            absolute4(out, a);
            break;
        case WINED3DSIH_FRC:
            for (i = 0; i < 4; ++i)
                out[i] = a[i] - floorf(a[i]);
            break;
        case WINED3DSIH_SGN:
            for (i = 0; i < 4; ++i)
                out[i] = a[i] < 0.0f ? -1.0f : a[i] > 0.0f ? 1.0f : 0.0f;
            break;
        case WINED3DSIH_RCP:
            replicate(out, a[3] == 0.0f ? FLT_MAX : 1.0f / a[3]);
            break;
        case WINED3DSIH_RSQ:
            replicate(out, a[3] == 0.0f ? FLT_MAX : 1.0f / sqrtf(fabsf(a[3])));
            break;
        case WINED3DSIH_EXPP:
            if (machine->program->major < 2)
            {
                scale = floorf(a[3]);
                out[1] = a[3] - scale;
                out[2] = powf(2.0f, a[3]);
                out[0] = powf(2.0f, scale);
                out[3] = 1.0f;
                break;
            }
        case WINED3DSIH_EXP:
            replicate(out, powf(2.0f, a[3]));
            break;
        case WINED3DSIH_LOG:
        case WINED3DSIH_LOGP:
            replicate(out, a[3] == 0.0f ? -FLT_MAX : logf(fabsf(a[3])) * 1.44269504f);
            break;
        case WINED3DSIH_POW:
            replicate(out, powf(fabsf(a[3]), b[3]));
            break;
        case WINED3DSIH_LIT:
            light_coefficients(out, a);
            break;
        case WINED3DSIH_DST:
            out[0] = 1.0f;
            out[1] = a[1] * b[1];
            out[2] = a[2];
            out[3] = b[3];
            break;
        case WINED3DSIH_CRS:
            out[0] = a[1] * b[2] - a[2] * b[1];
            out[1] = a[2] * b[0] - a[0] * b[2];
            out[2] = a[0] * b[1] - a[1] * b[0];
            out[3] = 0.0f;
            break;
        case WINED3DSIH_NRM:
            scale = dot3(a, a);
            scale = scale > 0.0f ? 1.0f / sqrtf(scale) : 1.0f;
            for (i = 0; i < 4; ++i)
                out[i] = a[i] * scale;
            break;
        case WINED3DSIH_SINCOS:
            out[0] = cosf(a[3]);
            out[1] = sinf(a[3]);
            out[2] = out[3] = 0.0f;
            break;
        case WINED3DSIH_TEXLDL:
            read_texture(machine, &operation->sources[1], a, out);
            break;
        default:
            out[0] = out[1] = out[2] = 0.0f;
            out[3] = 1.0f;
            break;
    }
}

static void write_result(struct program_machine *machine, const struct program_operation *operation,
        const float *value)
{
    BYTE mask = operation->mask;
    float *out, limited[4];
    unsigned int index, i;

    for (i = 0; operation->predicated && i < 4; ++i)
        if (!read_condition(machine, &operation->predicate, i))
            mask &= ~(1u << i);
    if (operation->bank == BANK_ADDRESS)
    {
        for (i = 0; i < 4; ++i)
            if (mask & (1u << i))
                machine->address[i] = to_address(operation->handler == WINED3DSIH_MOVA
                        ? value[i] + (value[i] < 0.0f ? -0.5f : 0.5f) : floorf(value[i]));
        return;
    }
    if (operation->bank == BANK_TEMPORARY)
    {
        out = machine->temporaries[operation->index];
    }
    else
    {
        index = operation->index + relative_offset(machine, operation->relative);
        if (index >= PROGRAM_RAW_OUTPUTS)
            return;
        out = machine->outputs[index];
    }
    if (operation->saturate)
    {
        saturate4(limited, value);
        value = limited;
    }
    if (mask == 0xf)
    {
        copy4(out, value);
        return;
    }
    for (i = 0; i < 4; ++i)
        if (mask & (1u << i))
            out[i] = value[i];
}

static void set_predicate(struct program_machine *machine, const struct program_operation *operation)
{
    float buffers[2][4];
    const float *a = read_source(machine, &operation->sources[0], buffers[0]);
    const float *b = read_source(machine, &operation->sources[1], buffers[1]);
    unsigned int i;

    for (i = 0; i < 4; ++i)
        if (operation->mask & (1u << i))
            machine->predicate[i] = compare(operation->flags, a[i], b[i]);
}

static BOOL compare_sources(const struct program_machine *machine, const struct program_operation *operation)
{
    float buffers[2][4];

    return compare(operation->flags, read_source(machine, &operation->sources[0], buffers[0])[0],
            read_source(machine, &operation->sources[1], buffers[1])[0]);
}

static void start_outputs(struct program_machine *machine)
{
    float (*outputs)[4] = machine->run->outputs;
    unsigned int i;

    memset(outputs, 0, sizeof(machine->run->outputs));
    replicate(outputs[XDDM_OUTPUT_DIFFUSE], 1.0f);
    for (i = 0; i < WINED3D_MAX_FFP_TEXTURES; ++i)
        outputs[XDDM_OUTPUT_TEXTURE + i][3] = 1.0f;
    machine->outputs = outputs;
    if (machine->program->major < 3)
        return;
    machine->outputs = machine->raw_outputs;
    memset(machine->raw_outputs, 0, sizeof(machine->raw_outputs));
}

static void finish_outputs(struct program_machine *machine)
{
    const struct program_output *map;
    unsigned int i, k;

    for (i = 0; i < machine->program->output_count; ++i)
    {
        map = &machine->program->output_map[i];
        for (k = map->shift; k < 4; ++k)
            if (map->mask & (1u << k))
                machine->run->outputs[map->output][k - map->shift] = machine->raw_outputs[map->index][k];
    }
}

static BOOL start_loop(const struct program_machine *machine, const struct program_source *source,
        struct program_loop *loop, BOOL counts)
{
    const int *control = source->bank == BANK_LOCAL_INTEGER ? machine->program->integers[source->index]
            : &machine->run->integers[source->index].x;

    loop->remaining = min(control[0], 255);
    if (!counts)
        return loop->remaining > 0;
    loop->value = control[1];
    loop->step = control[2];
    return loop->remaining > 0;
}

void xddm_program_execute(const struct xddm_program *program, struct xddm_program_run *run)
{
    struct program_loop loops[PROGRAM_LOOPS * (PROGRAM_LABELS + 1) + 1], *loop = loops;
    unsigned int returns[PROGRAM_LABELS], depth = 0, position = 0;
    const struct program_operation *operation;
    struct program_machine machine;
    float value[4];
    BOOL taken;

    machine.program = program;
    machine.run = run;
    machine.loop = loops;
    memset(loops, 0, sizeof(loops[0]));
    memset(machine.temporaries, 0, sizeof(machine.temporaries));
    memset(machine.address, 0, sizeof(machine.address));
    memset(machine.predicate, 0, sizeof(machine.predicate));
    start_outputs(&machine);

    while (position < program->operation_count)
    {
        operation = &program->operations[position++];
        switch (operation->handler)
        {
            case WINED3DSIH_IF:
                if (!read_condition(&machine, &operation->sources[0], 0))
                    position = operation->jump;
                break;
            case WINED3DSIH_IFC:
                if (!compare_sources(&machine, operation))
                    position = operation->jump;
                break;
            case WINED3DSIH_ELSE:
                position = operation->jump;
                break;
            case WINED3DSIH_ENDIF:
                break;
            case WINED3DSIH_REP:
            case WINED3DSIH_LOOP:
                loop[1] = loop[0];
                taken = operation->handler == WINED3DSIH_LOOP;
                if (start_loop(&machine, &operation->sources[taken], &loop[1], taken))
                    machine.loop = ++loop;
                else
                    position = operation->jump;
                break;
            case WINED3DSIH_ENDLOOP:
                loop->value += loop->step;
            case WINED3DSIH_ENDREP:
                if (--loop->remaining > 0)
                    position = operation->jump;
                else
                    machine.loop = --loop;
                break;
            case WINED3DSIH_BREAK:
            case WINED3DSIH_BREAKC:
            case WINED3DSIH_BREAKP:
                taken = operation->handler == WINED3DSIH_BREAKP ? read_condition(&machine, &operation->sources[0], 0)
                        : operation->handler == WINED3DSIH_BREAK || compare_sources(&machine, operation);
                if (!taken)
                    break;
                position = operation->jump;
                machine.loop = --loop;
                break;
            case WINED3DSIH_CALLNZ:
                if (!read_condition(&machine, &operation->sources[1], 0))
                    break;
            case WINED3DSIH_CALL:
                assert(depth < ARRAY_SIZE(returns));
                returns[depth++] = position;
                position = operation->jump;
                break;
            case WINED3DSIH_RET:
                position = depth ? returns[--depth] : program->operation_count;
                break;
            case WINED3DSIH_SETP:
                set_predicate(&machine, operation);
                break;
            default:
                compute(&machine, operation, value);
                write_result(&machine, operation, value);
                break;
        }
    }
    if (program->major >= 3)
        finish_outputs(&machine);
}
