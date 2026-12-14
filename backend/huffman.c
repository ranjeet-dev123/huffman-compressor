#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "huffman.h"

#define MAX_CHARS 256

typedef struct Node {
    unsigned char ch;
    uint64_t freq;
    struct Node *left, *right;
    int is_leaf;
} Node;

typedef struct { Node **arr; int size; int capacity; } MinHeap;

static MinHeap* heap_create(int cap) {
    MinHeap *h = malloc(sizeof(MinHeap));
    h->arr = malloc(sizeof(Node*) * cap);
    h->size = 0; h->capacity = cap;
    return h;
}
static void heap_swap(Node **a, Node **b) { Node *t = *a; *a = *b; *b = t; }
static void heap_insert(MinHeap *h, Node *n) {
    h->arr[h->size] = n;
    int i = h->size++;
    while (i > 0) {
        int p = (i - 1) / 2;
        if (h->arr[p]->freq <= h->arr[i]->freq) break;
        heap_swap(&h->arr[p], &h->arr[i]); i = p;
    }
}
static Node* heap_extract_min(MinHeap *h) {
    Node *min = h->arr[0];
    h->arr[0] = h->arr[--h->size];
    int i = 0;
    while (1) {
        int l = 2*i+1, r = 2*i+2, smallest = i;
        if (l < h->size && h->arr[l]->freq < h->arr[smallest]->freq) smallest = l;
        if (r < h->size && h->arr[r]->freq < h->arr[smallest]->freq) smallest = r;
        if (smallest == i) break;
        heap_swap(&h->arr[i], &h->arr[smallest]); i = smallest;
    }
    return min;
}

static Node* make_leaf(unsigned char ch, uint64_t freq) {
    Node *n = malloc(sizeof(Node));
    n->ch = ch; n->freq = freq; n->left = n->right = NULL; n->is_leaf = 1;
    return n;
}
static Node* make_internal(Node *l, Node *r) {
    Node *n = malloc(sizeof(Node));
    n->freq = l->freq + r->freq; n->left = l; n->right = r; n->is_leaf = 0; n->ch = 0;
    return n;
}
static void free_tree(Node *n) {
    if (!n) return;
    free_tree(n->left); free_tree(n->right); free(n);
}
static Node* build_tree(uint64_t freq[MAX_CHARS]) {
    MinHeap *h = heap_create(MAX_CHARS);
    for (int i = 0; i < MAX_CHARS; i++)
        if (freq[i] > 0) heap_insert(h, make_leaf((unsigned char)i, freq[i]));
    if (h->size == 0) { free(h->arr); free(h); return NULL; }
    while (h->size > 1) {
        Node *a = heap_extract_min(h);
        Node *b = heap_extract_min(h);
        heap_insert(h, make_internal(a, b));
    }
    Node *root = heap_extract_min(h);
    free(h->arr); free(h);
    return root;
}

typedef struct { char bits[256]; int len; } Code;

static void generate_codes(Node *n, Code table[MAX_CHARS], char *cur, int depth) {
    if (!n) return;
    if (n->is_leaf) {
        cur[depth] = '\0';
        if (depth == 0) {
            table[n->ch].bits[0] = '0'; table[n->ch].bits[1] = '\0'; table[n->ch].len = 1;
        } else {
            strcpy(table[n->ch].bits, cur); table[n->ch].len = depth;
        }
        return;
    }
    cur[depth] = '0'; generate_codes(n->left, table, cur, depth + 1);
    cur[depth] = '1'; generate_codes(n->right, table, cur, depth + 1);
}

typedef struct { FILE *f; unsigned char buffer; int bit_count; } BitWriter;
static void bw_init(BitWriter *bw, FILE *f) { bw->f = f; bw->buffer = 0; bw->bit_count = 0; }
static void bw_write_bit(BitWriter *bw, int bit) {
    bw->buffer = (bw->buffer << 1) | (bit & 1);
    bw->bit_count++;
    if (bw->bit_count == 8) {
        fputc(bw->buffer, bw->f);
        bw->buffer = 0; bw->bit_count = 0;
    }
}
static void bw_write_bits(BitWriter *bw, const char *bits, int len) {
    for (int i = 0; i < len; i++) bw_write_bit(bw, bits[i] - '0');
}
static void bw_flush(BitWriter *bw) {
    if (bw->bit_count > 0) {
        bw->buffer <<= (8 - bw->bit_count);
        fputc(bw->buffer, bw->f);
        bw->buffer = 0; bw->bit_count = 0;
    }
}

typedef struct { FILE *f; unsigned char buffer; int bit_count; } BitReader;
static void br_init(BitReader *br, FILE *f) { br->f = f; br->buffer = 0; br->bit_count = 0; }
static int br_read_bit(BitReader *br) {
    if (br->bit_count == 0) {
        int c = fgetc(br->f);
        if (c == EOF) return -1;
        br->buffer = (unsigned char)c; br->bit_count = 8;
    }
    br->bit_count--;
    return (br->buffer >> br->bit_count) & 1;
}

long long file_size(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long long sz = ftell(f);
    fclose(f);
    return sz;
}

int huffman_compress(const char *input_path, const char *output_path) {
    FILE *in = fopen(input_path, "rb");
    if (!in) { perror("[compress] open input"); return 1; }

    uint64_t freq[MAX_CHARS] = {0};
    uint64_t total = 0;
    int c;
    while ((c = fgetc(in)) != EOF) { freq[c]++; total++; }
    rewind(in);

    if (total == 0) { fprintf(stderr, "Empty file.\n"); fclose(in); return 1; }

    Node *root = build_tree(freq);
    Code table[MAX_CHARS] = {{0}};
    char cur[256];
    generate_codes(root, table, cur, 0);

    FILE *out = fopen(output_path, "wb");
    if (!out) { perror("[compress] open output"); fclose(in); free_tree(root); return 1; }

    fwrite("HUFF", 1, 4, out);
    fwrite(&total, sizeof(uint64_t), 1, out);

    uint16_t uniq = 0;
    for (int i = 0; i < MAX_CHARS; i++) if (freq[i]) uniq++;
    fwrite(&uniq, sizeof(uint16_t), 1, out);

    for (int i = 0; i < MAX_CHARS; i++) {
        if (freq[i]) {
            unsigned char ch = (unsigned char)i;
            fwrite(&ch, 1, 1, out);
            fwrite(&freq[i], sizeof(uint64_t), 1, out);
        }
    }

    BitWriter bw; bw_init(&bw, out);
    while ((c = fgetc(in)) != EOF)
        bw_write_bits(&bw, table[c].bits, table[c].len);
    bw_flush(&bw);

    fclose(in); fclose(out);
    free_tree(root);
    return 0;
}

int huffman_decompress(const char *input_path, const char *output_path) {
    FILE *in = fopen(input_path, "rb");
    if (!in) { perror("[decompress] open input"); return 1; }

    char magic[4];
    if (fread(magic, 1, 4, in) != 4 || memcmp(magic, "HUFF", 4) != 0) {
        fprintf(stderr, "Invalid Huffman file.\n");
        fclose(in); return 1;
    }

    uint64_t total;
    fread(&total, sizeof(uint64_t), 1, in);
    uint16_t uniq;
    fread(&uniq, sizeof(uint16_t), 1, in);

    uint64_t freq[MAX_CHARS] = {0};
    for (int i = 0; i < uniq; i++) {
        unsigned char ch; uint64_t f;
        fread(&ch, 1, 1, in);
        fread(&f, sizeof(uint64_t), 1, in);
        freq[ch] = f;
    }

    Node *root = build_tree(freq);
    FILE *out = fopen(output_path, "wb");
    if (!out) { perror("[decompress] open output"); fclose(in); free_tree(root); return 1; }

    BitReader br; br_init(&br, in);
    Node *cur = root;
    uint64_t written = 0;

    if (root && root->is_leaf) {
        for (uint64_t i = 0; i < total; i++) fputc(root->ch, out);
    } else {
        while (written < total) {
            int bit = br_read_bit(&br);
            if (bit < 0) break;
            cur = bit ? cur->right : cur->left;
            if (cur->is_leaf) {
                fputc(cur->ch, out);
                written++;
                cur = root;
            }
        }
    }

    fclose(in); fclose(out);
    free_tree(root);
    return 0;
}