/*
 * ARJ methods 1 through 4: C adaptation of 7-Zip arithmetic and
 * stream structure, optimized for a bounded-memory, sequential PAPP2
 * service bridge. Upstream reference:
 * https://github.com/ip7z/7zip/tree/d3296e39e1f1f92c7b41c0c3848e65640428d42d
 * CPP/7zip/Compress/LzhDecoder.cpp and LzhDecoder.h
 * CPP/7zip/Archive/ArjHandler.cpp (NCompress::NArj::NDecoder::CCoder)
 *
 * Copyright (C) 1999-2026 Igor Pavlov.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * Modified in Recipe to use checked C canonical Huffman tables, a single
 * modest ring buffer, service callbacks, and bounded error propagation.
 * No UNARJ decoder code is incorporated into this replacement file.
 */
#include "arj_decoder.h"
#include <stdbool.h>

enum { MATCH_MIN=3, MATCH_MAX=256, CODES=256+MATCH_MAX-MATCH_MIN+1,
       T_CODES=19, P_CODES=17, HISTORY_SIZE=26624, BITS_MAX=16,
       FAST_BITS=8, FAST_SIZE=1<<FAST_BITS };
typedef struct {
    unsigned first[BITS_MAX+1], total[BITS_MAX+1], offset[BITS_MAX+1];
    uint16_t sorted[CODES], fast[FAST_SIZE];
    uint8_t fast_bits[FAST_SIZE];
    unsigned singleton;
    bool single;
} huf_table;

static huf_table c_table,t_table;

static bool invalid(const char *message)
{
    /* Interface accepts string literals; bridge does not mutate them. */
    arj_error((char *)message,"");
    return false;
}

/* Complete canonical Huffman code: sorted symbols indexed by code length,
 * with a one-byte prefix cache; long codes need no secondary tree or dynamic
 * allocations. A code length of zero is absent unless a designated singleton
 * is encoded in the block header itself. */
static bool huf_build(huf_table *h,const uint8_t *lengths,unsigned count)
{
    unsigned next_offset[BITS_MAX+1]={0}, first_code=0, total=0;
    h->single=false;
    for(unsigned i=0;i<=BITS_MAX;++i) h->total[i]=0;
    for(unsigned i=0;i<count;++i) {
        unsigned len=lengths[i];
        if(len>BITS_MAX) return invalid("Invalid ARJ code length");
        if(len) ++h->total[len];
    }
    for(unsigned len=1;len<=BITS_MAX;++len) {
        first_code=(first_code+h->total[len-1])*2u;
        if(first_code+h->total[len]>(1u<<len)) return invalid("Oversubscribed ARJ Huffman code");
        h->first[len]=first_code;
        h->offset[len]=total;
        next_offset[len]=total;
        total+=h->total[len];
    }
    if(first_code+h->total[BITS_MAX]!=65536u) return invalid("Incomplete ARJ Huffman code");
    for(unsigned i=0;i<FAST_SIZE;++i) h->fast_bits[i]=0;
    for(unsigned sym=0;sym<count;++sym) {
        unsigned len=lengths[sym];
        if(!len) continue;
        unsigned ndx=next_offset[len]++;
        if(ndx>=count) return invalid("Invalid ARJ symbol index");
        h->sorted[ndx]=(uint16_t)sym;
        if(len<=FAST_BITS) {
            unsigned p=(h->first[len]+ndx-h->offset[len])<<(FAST_BITS-len);
            unsigned end=p+(1u<<(FAST_BITS-len));
            if(end>FAST_SIZE) return invalid("Invalid ARJ prefix");
            while(p<end) {
                h->fast[p]=(uint16_t)sym;
                h->fast_bits[p++]=(uint8_t)len;
            }
        }
    }
    return !arj_decoder_failed();
}

static bool huf_symbol(huf_table *h,unsigned limit,unsigned *result)
{
    if(arj_decoder_failed()) return false;
    if(h->single) {
        *result=h->singleton;
        return *result<limit;
    }
    unsigned prefix=arj_bitbuf>>(BITS_MAX-FAST_BITS);
    unsigned len=h->fast_bits[prefix];
    if(len) {
        *result=h->fast[prefix];
        arj_fillbuf((int)len);
        return *result<limit && !arj_decoder_failed();
    }
    for(len=FAST_BITS+1;len<=BITS_MAX;++len) {
        unsigned bits=arj_bitbuf>>(BITS_MAX-len);
        if(bits>=h->first[len] && bits-h->first[len]<h->total[len]) {
            unsigned ndx=h->offset[len]+bits-h->first[len];
            if(ndx>=limit) return invalid("Invalid ARJ long code index");
            *result=h->sorted[ndx];
            arj_fillbuf((int)len);
            return *result<limit && !arj_decoder_failed();
        }
    }
    return invalid("Invalid ARJ symbol");
}

static bool huf_single(huf_table *h,unsigned limit,unsigned bits)
{
    unsigned sym=arj_getbits((int)bits);
    if(sym>=limit) return invalid("Invalid ARJ singleton symbol");
    h->singleton=sym;
    h->single=true;
    return !arj_decoder_failed();
}

/* Adapted from 7-Zip NLzh CCoder::ReadTP. */
static bool tp_load(unsigned alphabet,bool insert_gap)
{
    uint8_t lens[T_CODES]={0};
    unsigned n=arj_getbits(5);
    if(!n) return huf_single(&t_table,alphabet,5);
    if(n>alphabet) return invalid("Invalid ARJ table count");
    unsigned i=0;
    do {
        unsigned peek=arj_bitbuf;
        unsigned len=peek>>13, advance=3;
        if(len==7) {
            unsigned mask=1u<<12;
            while(mask && (peek&mask)) {mask>>=1;++len;}
            if(len>16) return invalid("Invalid ARJ extended code length");
            advance=len-3;
        }
        lens[i++]=(uint8_t)len;
        arj_fillbuf((int)advance);
        if(insert_gap && i==3) {
            i+=arj_getbits(2);
            if(i>alphabet) return invalid("Invalid ARJ table gap");
        }
    } while(i<n && !arj_decoder_failed());
    return !arj_decoder_failed() && huf_build(&t_table,lens,alphabet);
}

/* Adapted from 7-Zip NLzh CCoder::ReadC. */
static bool character_load(void)
{
    uint8_t lens[CODES]={0};
    unsigned n=arj_getbits(9);
    if(!n) return huf_single(&c_table,CODES,9);
    if(n>CODES) return invalid("Invalid ARJ character count");
    unsigned i=0;
    do {
        unsigned sym;
        if(!huf_symbol(&t_table,T_CODES,&sym)) return false;
        if(sym<=2) {
            unsigned zeros=sym==0?1:(sym==1?arj_getbits(4)+3:arj_getbits(9)+20);
            if(zeros>n-i) return invalid("Invalid ARJ zero-length run");
            i+=zeros;
        } else lens[i++]=(uint8_t)(sym-2);
    } while(i<n && !arj_decoder_failed());
    return !arj_decoder_failed() && huf_build(&c_table,lens,CODES);
}

typedef struct {
    uint8_t *bytes;
    unsigned next;
    long written;
} history;

static bool output_byte(history *h,uint8_t value)
{
    if(arj_decoder_failed()) return false;
    if(h->written>=arj_origsize) return invalid("ARJ output size exceeded");
    h->bytes[h->next++]=value;
    ++h->written;
    if(h->next==HISTORY_SIZE) {
        h->next=0;
        arj_fwrite_txt_crc(h->bytes,HISTORY_SIZE);
    }
    return !arj_decoder_failed();
}

static bool output_block(history *h,unsigned distance,unsigned length)
{
    /* Zero-based distance; no reference to uninitialized or future data. */
    if(distance>=HISTORY_SIZE || (long)distance>=h->written ||
       (long)length>arj_origsize-h->written)
        return invalid("ARJ match outside available history or output");
    unsigned source=(h->next+HISTORY_SIZE-distance-1)%HISTORY_SIZE;
    if(h->next>source && h->next+length<HISTORY_SIZE) {
        h->written+=length;
        while(length--) h->bytes[h->next++]=h->bytes[source++];
        return !arj_decoder_failed();
    }
    while(length--) {
        if(!output_byte(h,h->bytes[source])) return false;
        if(++source==HISTORY_SIZE) source=0;
    }
    return true;
}

static bool open_window(history *h)
{
    h->next=0; h->written=0;
    h->bytes=arj_malloc_msg(HISTORY_SIZE);
    if(!h->bytes) return invalid("Not enough memory for ARJ history");
    arj_init_getbits();
    return true;
}

static void close_window(history *h)
{
    if(!arj_decoder_failed()) {
        if(h->written!=arj_origsize) invalid("ARJ output is incomplete");
        else if(h->next) arj_fwrite_txt_crc(h->bytes,(int)h->next);
    }
    arj_decoder_free(h->bytes);
}

/* Based on 7-Zip NLzh CCoder::CodeReal, with the ARJ history-size setting. */
void arj_decode(void)
{
    if(arj_origsize<=0) return;
    history h;
    if(!open_window(&h)) return;
    unsigned block=0;
    while(h.written<arj_origsize && !arj_decoder_failed()) {
        if(!block) {
            block=arj_getbits(16);
            if(!block) { invalid("Invalid empty ARJ block"); break; }
            if(!tp_load(T_CODES,true) || !character_load() || !tp_load(P_CODES,false))
                break;
        }
        --block;
        unsigned number;
        if(!huf_symbol(&c_table,CODES,&number)) break;
        if(number<256) {
            if(!output_byte(&h,(uint8_t)number)) break;
        } else {
            unsigned dist;
            if(!huf_symbol(&t_table,P_CODES,&dist)) break;
            if(dist>1) {
                --dist; dist=(1u<<dist)+arj_getbits((int)dist);
            }
            if(arj_decoder_failed() || !output_block(&h,dist,number-256+MATCH_MIN))
                break;
        }
    }
    if(!arj_decoder_failed() && block) invalid("ARJ block has unused symbols");
    close_window(&h);
}

/* Prefix method used by ArjHandler.cpp NArj CCoder. One continuation bit
 * per width increase (until max); then width bits of payload. */
static unsigned continued_width(unsigned first,unsigned max)
{
    unsigned width=first;
    while(width<max && arj_getbits(1)) ++width;
    return width;
}

void arj_decode_f(void)
{
    if(arj_origsize<=0) return;
    history h;
    if(!open_window(&h)) return;
    while(h.written<arj_origsize && !arj_decoder_failed()) {
        unsigned width=continued_width(0,7);
        if(!width) {
            if(!output_byte(&h,(uint8_t)arj_getbits(8))) break;
            continue;
        }
        unsigned length=(1u<<width)+MATCH_MIN-2+arj_getbits((int)width);
        width=continued_width(9,13);
        unsigned distance=(1u<<width)-(1u<<9)+arj_getbits((int)width);
        if(arj_decoder_failed() || !output_block(&h,distance,length)) break;
    }
    close_window(&h);
}
