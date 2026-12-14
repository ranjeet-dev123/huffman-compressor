/* Windows-compatible HTTP server for Huffman compression tool */

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ============ Windows networking ============ */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>

#pragma comment(lib, "ws2_32.lib")

#define close_socket closesocket

/* ============ Constants ============ */
#define PORT 8080
#define MAX_BODY (20 * 1024 * 1024)   /* 20 MB upload limit */

#include "../backend/huffman.h"

/* ============ Helpers ============ */

static int send_all(SOCKET fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = send(fd, buf + (int)sent, (int)(len - sent), 0);
        if (n <= 0) return -1;
        sent += n;
    }
    return 0;
}

/* Case-insensitive substring search (Windows has no strcasestr) */
static const char* find_ci(const char *haystack, const char *needle) {
    if (!needle || !*needle) return haystack;
    for (const char *h = haystack; *h; h++) {
        const char *hp = h, *np = needle;
        while (*hp && *np && tolower((unsigned char)*hp) == tolower((unsigned char)*np)) {
            hp++; np++;
        }
        if (!*np) return h;
    }
    return NULL;
}

static int recv_all(SOCKET fd, char *buf, size_t max, size_t *body_offset) {
    size_t total = 0;
    while (total < max) {
        int n = recv(fd, buf + total, (int)(max - total - 1), 0);
        if (n <= 0) break;
        total += n;
        buf[total] = '\0';
        char *end = strstr(buf, "\r\n\r\n");
        if (end) {
            *body_offset = (size_t)(end - buf) + 4;
            return (int)total;
        }
    }
    return (int)total;
}

static long get_content_length(const char *headers) {
    const char *p = find_ci(headers, "Content-Length:");
    if (!p) return 0;
    p += 15;
    while (*p == ' ') p++;
    return atol(p);
}

static void get_content_type(const char *headers, char *out, size_t outsz) {
    const char *p = find_ci(headers, "Content-Type:");
    out[0] = '\0';
    if (!p) return;
    p += 13;
    while (*p == ' ') p++;
    const char *eol = strstr(p, "\r\n");
    size_t len = eol ? (size_t)(eol - p) : strlen(p);
    if (len >= outsz) len = outsz - 1;
    memcpy(out, p, len);
    out[len] = '\0';
}

static void extract_boundary(const char *ct, char *boundary, size_t outsz) {
    const char *p = strstr(ct, "boundary=");
    boundary[0] = '\0';
    if (!p) return;
    p += 9;
    if (*p == '"') p++;
    const char *e = p;
    while (*e && *e != '"' && *e != ';' && *e != '\r' && *e != '\n') e++;
    size_t len = (size_t)(e - p);
    if (len >= outsz) len = outsz - 1;
    memcpy(boundary, p, len);
    boundary[len] = '\0';
}

static int parse_multipart(const char *body, size_t body_len,
                           const char *boundary,
                           unsigned char **out_data, size_t *out_len,
                           char *out_filename, size_t fn_size) {
    char marker[256];
    snprintf(marker, sizeof(marker), "--%s", boundary);
    size_t mlen = strlen(marker);

    const char *p = body;
    const char *end = body + body_len;
    while (p + mlen < end && memcmp(p, marker, mlen) != 0) p++;
    if (p + mlen >= end) return -1;
    p += mlen;

    const char *hdr_end = strstr(p, "\r\n\r\n");
    if (!hdr_end || hdr_end >= end) return -1;

    const char *fn = strstr(p, "filename=\"");
    if (fn && fn < hdr_end) {
        fn += 10;
        const char *fn_end = strchr(fn, '"');
        if (fn_end) {
            size_t flen = (size_t)(fn_end - fn);
            if (flen >= fn_size) flen = fn_size - 1;
            memcpy(out_filename, fn, flen);
            out_filename[flen] = '\0';
        } else out_filename[0] = '\0';
    } else out_filename[0] = '\0';

    const char *data_start = hdr_end + 4;

    char end_marker[260];
    snprintf(end_marker, sizeof(end_marker), "\r\n--%s", boundary);
    size_t end_len = strlen(end_marker);
    const char *data_end = data_start;
    while (data_end + end_len <= end && memcmp(data_end, end_marker, end_len) != 0)
        data_end++;
    if (data_end + end_len > end) return -1;

    size_t dlen = (size_t)(data_end - data_start);
    unsigned char *buf = (unsigned char*)malloc(dlen ? dlen : 1);
    if (!buf) return -1;
    if (dlen) memcpy(buf, data_start, dlen);

    *out_data = buf;
    *out_len = dlen;
    return 0;
}

static void serve_file(SOCKET fd, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        const char *resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\nConnection: close\r\n\r\nNot Found";
        send_all(fd, resp, strlen(resp));
        return;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    char *buf = (char*)malloc(sz ? sz : 1);
    if (sz) fread(buf, 1, sz, f);
    fclose(f);

    const char *ct = "application/octet-stream";
    if (strstr(path, ".html")) ct = "text/html; charset=utf-8";
    else if (strstr(path, ".css")) ct = "text/css";
    else if (strstr(path, ".js"))  ct = "application/javascript";
    else if (strstr(path, ".png")) ct = "image/png";

    char header[512];
    int hlen = snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %ld\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n"
        "\r\n", ct, sz);
    send_all(fd, header, hlen);
    send_all(fd, buf, sz);
    free(buf);
}

static void send_download(SOCKET fd, const char *path, const char *download_name) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        const char *resp = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, resp, strlen(resp));
        return;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    char *buf = (char*)malloc(sz ? sz : 1);
    if (sz) fread(buf, 1, sz, f);
    fclose(f);

    char header[512];
    int hlen = snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/octet-stream\r\n"
        "Content-Disposition: attachment; filename=\"%s\"\r\n"
        "Content-Length: %ld\r\n"
        "Connection: close\r\n"
        "\r\n", download_name, sz);
    send_all(fd, header, hlen);
    send_all(fd, buf, sz);
    free(buf);
}

static void handle_upload(SOCKET fd, const char *mode,
                          const char *body, size_t body_len,
                          const char *boundary) {
    unsigned char *data = NULL;
    size_t data_len = 0;
    char filename[512] = "file";

    if (parse_multipart(body, body_len, boundary,
                        &data, &data_len, filename, sizeof(filename)) != 0) {
        const char *resp = "HTTP/1.1 400 Bad Request\r\nContent-Length: 17\r\nConnection: close\r\n\r\nInvalid multipart";
        send_all(fd, resp, strlen(resp));
        return;
    }

    char in_path[256], out_path[256], dl_name[256];
    DWORD pid = GetCurrentProcessId();

    if (strcmp(mode, "c") == 0) {
        snprintf(in_path,  sizeof(in_path),  "uploads\\in_%lu.bin",  (unsigned long)pid);
        snprintf(out_path, sizeof(out_path), "uploads\\out_%lu.huff", (unsigned long)pid);
        snprintf(dl_name,  sizeof(dl_name),  "%s.huff", filename);
    } else {
        snprintf(in_path,  sizeof(in_path),  "uploads\\in_%lu.huff", (unsigned long)pid);
        snprintf(out_path, sizeof(out_path), "uploads\\out_%lu.bin", (unsigned long)pid);
        snprintf(dl_name,  sizeof(dl_name),  "restored_%s", filename);
        char *dot = strstr(dl_name, ".huff");
        if (dot) *dot = '\0';
    }

    FILE *f = fopen(in_path, "wb");
    if (!f) { free(data); send_download(fd, "nonexistent", "x"); return; }
    if (data_len) fwrite(data, 1, data_len, f);
    fclose(f);
    free(data);

    int rc = (strcmp(mode, "c") == 0)
        ? huffman_compress(in_path, out_path)
        : huffman_decompress(in_path, out_path);

    if (rc != 0) {
        remove(in_path);
        const char *resp = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 16\r\nConnection: close\r\n\r\nCompression fail";
        send_all(fd, resp, strlen(resp));
        return;
    }

    send_download(fd, out_path, dl_name);

    remove(in_path);
    remove(out_path);
}

static void handle_client(SOCKET fd) {
    char *buf = (char*)malloc(MAX_BODY + 8192);
    if (!buf) return;

    size_t body_offset = 0;
    int n = recv_all(fd, buf, MAX_BODY + 8192, &body_offset);
    if (n <= 0) { free(buf); return; }

    char method[16], path[256], version[16];
    sscanf(buf, "%15s %255s %15s", method, path, version);

    long clen = get_content_length(buf);
    if (clen > 0) {
        size_t have = (size_t)n - body_offset;
        while ((long)have < clen) {
            int r = recv(fd, buf + n, (int)(clen - have), 0);
            if (r <= 0) break;
            n += r;
            have += r;
        }
    }

    if (strcmp(method, "GET") == 0) {
        if (strcmp(path, "/") == 0) {
            serve_file(fd, "web/index.html");
        } else {
            char fp[512];
            snprintf(fp, sizeof(fp), "web%s", path);
            serve_file(fd, fp);
        }
    } else if (strcmp(method, "POST") == 0) {
        char ct[256];
        get_content_type(buf, ct, sizeof(ct));
        char boundary[128];
        extract_boundary(ct, boundary, sizeof(boundary));

        const char *body = buf + body_offset;
        size_t body_len = (size_t)clen;

        if (strcmp(path, "/compress") == 0)
            handle_upload(fd, "c", body, body_len, boundary);
        else if (strcmp(path, "/decompress") == 0)
            handle_upload(fd, "d", body, body_len, boundary);
        else {
            const char *resp = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send_all(fd, resp, strlen(resp));
        }
    } else {
        const char *resp = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, resp, strlen(resp));
    }

    free(buf);
}

int main(void) {
    /* Winsock init */
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed: %d\n", WSAGetLastError());
        return 1;
    }

    /* Create uploads folder (ignore error if exists) */
    _mkdir("uploads");

    SOCKET server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == INVALID_SOCKET) {
        fprintf(stderr, "socket() failed: %d\n", WSAGetLastError());
        WSACleanup(); return 1;
    }

    int opt = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(PORT);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(server, (struct sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        fprintf(stderr, "bind() failed: %d\n", WSAGetLastError());
        closesocket(server); WSACleanup(); return 1;
    }

    if (listen(server, 10) == SOCKET_ERROR) {
        fprintf(stderr, "listen() failed: %d\n", WSAGetLastError());
        closesocket(server); WSACleanup(); return 1;
    }

    printf("=================================================\n");
    printf("  Huffman File Compressor - Server Running\n");
    printf("  Open:  http://localhost:%d\n", PORT);
    printf("  Press Ctrl+C to stop.\n");
    printf("=================================================\n");
    fflush(stdout);

    while (1) {
        SOCKET cfd = accept(server, NULL, NULL);
        if (cfd == INVALID_SOCKET) {
            fprintf(stderr, "accept() failed: %d\n", WSAGetLastError());
            continue;
        }
        handle_client(cfd);
        closesocket(cfd);
    }

    closesocket(server);
    WSACleanup();
    return 0;
}