/* DEFLATE (RFC 1951) and gzip (RFC 1952) decoding, for data read from other releases' archives (steam_edges.c), and
 * xdelta 1 patches (rompatch.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Decodes the gzip member in[0..n-1] into out[0..out_n-1]. Returns the bytes written, or -1 when the data is not a
 * gzip member, is damaged (its CRC-32 or length does not match) or does not fit. With used, *used gets the member's
 * own length (other data may follow it). */
long rt_gunzip(const uint8_t *in, size_t n, uint8_t *out, size_t out_n, size_t *used);
