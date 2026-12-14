#ifndef HUFFMAN_H
#define HUFFMAN_H

#include <stdint.h>

int huffman_compress(const char *input_path, const char *output_path);
int huffman_decompress(const char *input_path, const char *output_path);
long long file_size(const char *path);

#endif