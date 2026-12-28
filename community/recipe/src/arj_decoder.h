/* Interface for Recipe's ARJ decoder.
 * Adapted from 7-Zip (Copyright (C) 1999-2026 Igor Pavlov).
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

extern long arj_origsize;
extern uint16_t arj_bitbuf;

void arj_decode(void);
void arj_decode_f(void);
void arj_init_getbits(void);
void arj_fillbuf(int n);
uint16_t arj_getbits(int n);
void arj_fwrite_txt_crc(uint8_t *p, int n);
void *arj_malloc_msg(int size);
void arj_decoder_free(void *ptr);
int arj_decoder_failed(void);
void arj_error(char *message, char *argument);
