#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <pthread.h>
#include <unistd.h>
#include <stdint.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <time.h>

static volatile char vlm_status[64] = "";
static char vlm_response[16384] = {0};
static int vlm_resp_len = 0;
static char last_answer[4096] = {0};
static int vlm_scroll = 0;  /* line offset, 0 = bottom */
static int term_h = 120;     /* panel height, toggled by V key */
static uint32_t left_4b_global = 0, right_4b_global = 0;
static volatile int vlm_trigger = 0;
static volatile int vlm_busy = 0;
static _Atomic uint32_t vlm_hash = 0;
static pthread_t vlm_t;
static volatile int pointer_mode = 0;
static volatile float vlm_target_az = 0.0f, vlm_target_el = 0.0f;
static volatile int vlm_morph_active = 0;
static volatile float vlm_morph_t = 0.0f;
static volatile int vlm_holding = 0;
static double last_mx_at_press = -1, last_my_at_press = -1;
static volatile uint32_t vlm_morph_bytes = 0;
static volatile int vlm_morph_live = 0;
static uint32_t vlm_seq[32];
static volatile int vlm_seq_len = 0;
static volatile int vlm_seq_idx = 0;
static int vlm_seq_frame = 0;
static float morph_az[74], morph_el[74];
static int morph_len = 0, morph_idx = 0;
static volatile int morph_recording = 0, morph_looping = 0;
static char log_path[128] = "vlm_log.txt";

#define TWIST 1
#define W 1920
#define H 1080
#define W2 (W/2)
#define PI 3.14159265358979
#define PLATE_FLOATS 147456
#define OUT_W (W / 2)
#define OUT_H (H / 2)
#define RING_TOTAL 144
#define RING_VRAM  144
#define MIRROR_SLOTS 144
#define FRAME_SIZE ((VkDeviceSize)W * H * 4)
#define HALF_SIZE  ((VkDeviceSize)W2 * H * 4)
#define MIRROR_W 240
#define MIRROR_H 135
#define MIRROR_FRAME (MIRROR_W * MIRROR_H)
static uint8_t cpu_ring[MIRROR_SLOTS][MIRROR_FRAME];
#define RGB_FRAME (MIRROR_W * MIRROR_H * 3)
#define VLM_MAX_FRAMES 74
static volatile int vlm_nframes = 5;  /* -f flag, clamped to what fits */
static uint8_t cpu_rgb_ring[MIRROR_SLOTS][RGB_FRAME];
static uint32_t ring_hash[MIRROR_SLOTS] = {0};
/* 8x8 mean grid per frame (64 values, 0-255) for farthest-point selection */
static uint8_t ring_grid[MIRROR_SLOTS][64] = {0};
static uint32_t frame_left_4b[MIRROR_SLOTS] = {0};
static uint32_t frame_right_4b[MIRROR_SLOTS] = {0};
/* 32-byte vector layer: 4-byte → 8×float32, reversible */
typedef struct {
    float nx;       // [0] x / 65535
    float ny;       // [1] y / 65535
    float mag;      // [2] |v| / 65535
    float angle;    // [3] atan2(y, x)
    float cx;       // [4] centered x (-0.5..+0.5)
    float cy;       // [5] centered y (-0.5..+0.5)
    float cross;    // [6] x*y / 65535²
    float w;        // [7] 1.0 (homogeneous, P26)
} Vec32;

static Vec32 expand_4b(uint32_t l, uint32_t r) {
    float x = (float)(l & 0xFFFF);
    float y = (float)((l >> 16) & 0xFFFF);
    float rx = (float)(r & 0xFFFF);
    float ry = (float)((r >> 16) & 0xFFFF);
    float mag = sqrtf(x*x + y*y + rx*rx + ry*ry) / 131070.0f;
    float ang = atan2f(y, x);
    return (Vec32){
        x / 65535.0f,
        y / 65535.0f,
        mag,
        ang,
        x / 65535.0f - 0.5f,
        y / 65535.0f - 0.5f,
        (x * y) / (65535.0f * 65535.0f),
        1.0f
    };
}

static uint32_t reduce_4b(const Vec32 *v) {
    uint16_t x = (uint16_t)(v->nx * 65535.0f + 0.5f);
    uint16_t y = (uint16_t)(v->ny * 65535.0f + 0.5f);
    return ((uint32_t)y << 16) | x;
}
/* Fixed anchor offsets: +10, +20, 0, -10, -20 (as fraction of 144) */
static const float ANCHORS[5] = { 0.0f, 0.0925925925f, 0.181405895f, -0.100308642f, -0.196523053f };
#define N_ANCHORS 5

VkBuffer ring_vram; VkDeviceMemory ring_vram_mem;
int ring_idx = 0;

typedef VkResult (VKAPI_PTR *PFN_vkCreateSwapchainKHR)(VkDevice, const VkSwapchainCreateInfoKHR*, const VkAllocationCallbacks*, VkSwapchainKHR*);
typedef VkResult (VKAPI_PTR *PFN_vkGetSwapchainImagesKHR)(VkDevice, VkSwapchainKHR, uint32_t*, VkImage*);
typedef VkResult (VKAPI_PTR *PFN_vkAcquireNextImageKHR)(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t*);
typedef VkResult (VKAPI_PTR *PFN_vkQueuePresentKHR)(VkQueue, const VkPresentInfoKHR*);

static void vkc(VkResult r) { if (r != VK_SUCCESS) { fprintf(stderr, "VK error %d at line %d\n", (int)r, __LINE__); exit(1); } }

static float cam_az = 2.34f, cam_el = -1.11f;
static double last_mx, last_my;
static int dragging = 0;
static volatile int p_busy = 0;
static char edit_buf[4096] = {0};
static int edit_len = 0;
static volatile int edit_mode = 0;
static volatile int vlm_f0 = 72, vlm_f1 = 36, vlm_f2 = 1;
static char vlm_prompt[1024] = "What do you see, and what changed since last time? One paragraph.";
static void cb_cursor(GLFWwindow *w, double x, double y) {
    (void)w; (void)x; (void)y;
    last_mx = x; last_my = y;
}
static void cb_mouse(GLFWwindow *w, int b, int a, int m) {
    (void)w; (void)b; (void)m; (void)a;
}
static void cb_char(GLFWwindow *w, unsigned int codepoint) {
    (void)w;
    if (!edit_mode) return;
    if (edit_len == 0 && (codepoint == 'e' || codepoint == 'E')) return;
    if (codepoint >= 32 && codepoint < 127 && edit_len < 4095) {
        edit_buf[edit_len++] = (char)codepoint;
    }
}
static void cb_scroll(GLFWwindow *w, double xoff, double yoff) {
    (void)w; (void)xoff;
    vlm_scroll += (int)yoff;
    if (vlm_scroll < 0) vlm_scroll = 0;
}
    static void cb_key(GLFWwindow *w, int key, int sc, int action, int mods) {
        (void)sc;
        if (action != GLFW_PRESS) return;

        if (key == GLFW_KEY_ESCAPE) {
            if (edit_mode) { edit_mode = 0; edit_buf[edit_len] = 0; }
            else glfwSetWindowShouldClose(w, 1);
            return;
        }

        if (edit_mode) {
            if (mods & GLFW_MOD_CONTROL) {
                if (key == GLFW_KEY_V) {
                    const char *clip = glfwGetClipboardString(w);
                    if (clip) {
                        for (const char *p = clip; *p && edit_len < 4095; p++)
                            if (*p >= 32 && *p < 127) edit_buf[edit_len++] = *p;
                    }
                    return;
                }
                if (key == GLFW_KEY_C) {
                    edit_buf[edit_len] = 0;
                    glfwSetClipboardString(w, edit_buf);
                    return;
                }
            }
            if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
                edit_mode = 0;
                edit_buf[edit_len] = 0;
                if (edit_buf[0] == 'F' && edit_buf[1] == ':')
                    sscanf(edit_buf + 2, "%d %d %d", &vlm_f0, &vlm_f1, &vlm_f2);
                else {
                    char *p = edit_buf;
                    if (*p == 'e' || *p == 'E') p++;
                    strncpy(vlm_prompt, p, sizeof(vlm_prompt) - 1);
                    vlm_seq_len = 0;
                    for (int i = 0; edit_buf[i] && vlm_seq_len < 32; i += 4) {
                        uint32_t v = 0;
                        for (int j = 0; j < 4; j++)
                            v |= (uint32_t)(unsigned char)edit_buf[i+j] << (j*8);
                        vlm_seq[vlm_seq_len++] = v;
                    }
                    if (vlm_seq_len == 0) vlm_seq_len = 1;
                    vlm_seq_idx = 0;
                    vlm_seq_frame = 0;
                    vlm_morph_live = 1;
                    vlm_morph_active = 0;
                    vlm_holding = 0;
                }
                printf("[edit] applied: %s (%d keyframes)\n", edit_buf, vlm_seq_len);
                fflush(stdout);
                edit_len = 0;
            } else if (key == GLFW_KEY_BACKSPACE) {
                if (edit_len > 0) edit_buf[--edit_len] = 0;
            }
            return;
        }

        if (key == GLFW_KEY_P) {
            if (!p_busy) dragging = 99;
            else printf("[P] busy, ignored\n");
        }
        if (key == GLFW_KEY_Q) dragging = 97;
        if (key == GLFW_KEY_R) dragging = 98;
        if (key == GLFW_KEY_E) {
            edit_mode = 1;
            edit_len = 1;
            edit_buf[0] = ' ';
            memset(edit_buf + 1, 0, sizeof(edit_buf) - 1);
            printf("[edit] type new prompt or F:<f0> <f1> <f2>. Enter=apply, Esc=cancel.\n");
            fflush(stdout);
        }
        if (key == GLFW_KEY_LEFT_BRACKET) {
            if (vlm_nframes > 1) vlm_nframes--;
            printf("\r[frames] %d\n", vlm_nframes);
        }
        if (key == GLFW_KEY_RIGHT_BRACKET) {
            if (vlm_nframes < 144) vlm_nframes++;
            printf("\r[frames] %d\n", vlm_nframes);
        }
    }


static uint32_t *load_spv(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "MISSING: %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); *out_size = ftell(f); fseek(f, 0, SEEK_SET);
    uint32_t *data = malloc(*out_size);
    if (fread(data, 1, *out_size, f) != *out_size) { fclose(f); exit(1); }
    fclose(f); return data;
}

/* 5x7 bitmap font: 95 chars (ASCII 32-126), bit 4 = leftmost pixel */
static const uint8_t FONT5x7[95][7] = {
    { 0, 0, 0, 0, 0, 0, 0}, /* 32 ' ' */
    { 4, 4, 4, 4, 4, 0, 4}, /* 33 '!' */
    {10,10, 0, 0, 0, 0, 0}, /* 34 '"' */
    {10,10,31,10,31,10,10}, /* 35 '#' */
    { 4,15,20,14, 5,30, 4}, /* 36 '$' */
    {24,25, 2, 4, 8,19, 3}, /* 37 '%' */
    {12,18,20, 8,21,18,13}, /* 38 '&' */
    { 4, 4, 0, 0, 0, 0, 0}, /* 39 ''' */
    { 2, 4, 8, 8, 8, 4, 2}, /* 40 '(' */
    { 8, 4, 2, 2, 2, 4, 8}, /* 41 ')' */
    { 0, 4,21,14,21, 4, 0}, /* 42 '*' */
    { 0, 4, 4,31, 4, 4, 0}, /* 43 '+' */
    { 0, 0, 0, 0, 4, 4, 8}, /* 44 ',' */
    { 0, 0, 0,31, 0, 0, 0}, /* 45 '-' */
    { 0, 0, 0, 0, 0, 4, 4}, /* 46 '.' */
    { 1, 1, 2, 4, 8,16,16}, /* 47 '/' */
    {14,17,19,21,25,17,14}, /* 48 '0' */
    { 4,12, 4, 4, 4, 4,14}, /* 49 '1' */
    {14,17, 1, 6, 8,16,31}, /* 50 '2' */
    {30, 1, 1, 6, 1, 1,30}, /* 51 '3' */
    { 2, 6,10,18,31, 2, 2}, /* 52 '4' */
    {31,16,30, 1, 1,17,14}, /* 53 '5' */
    {14,17,16,30,17,17,14}, /* 54 '6' */
    {31, 1, 2, 4, 8, 8, 8}, /* 55 '7' */
    {14,17,17,14,17,17,14}, /* 56 '8' */
    {14,17,17,15, 1,17,14}, /* 57 '9' */
    { 0, 4, 4, 0, 4, 4, 0}, /* 58 ':' */
    { 0, 4, 4, 0, 4, 4, 8}, /* 59 ';' */
    { 2, 4, 8,16, 8, 4, 2}, /* 60 '<' */
    { 0, 0,31, 0,31, 0, 0}, /* 61 '=' */
    { 8, 4, 2, 1, 2, 4, 8}, /* 62 '>' */
    {14,17, 1, 2, 4, 0, 4}, /* 63 '?' */
    {14,17,23,21,23,16,14}, /* 64 '@' */
    {14,17,17,31,17,17,17}, /* 65 'A' */
    {30,17,17,30,17,17,30}, /* 66 'B' */
    {14,17,16,16,16,17,14}, /* 67 'C' */
    {28,18,17,17,17,18,28}, /* 68 'D' */
    {31,16,16,30,16,16,31}, /* 69 'E' */
    {31,16,16,30,16,16,16}, /* 70 'F' */
    {14,17,16,23,17,17,15}, /* 71 'G' */
    {17,17,17,31,17,17,17}, /* 72 'H' */
    {14, 4, 4, 4, 4, 4,14}, /* 73 'I' */
    { 7, 2, 2, 2, 2,18,12}, /* 74 'J' */
    {17,18,20,24,20,18,17}, /* 75 'K' */
    {16,16,16,16,16,16,31}, /* 76 'L' */
    {17,27,21,21,17,17,17}, /* 77 'M' */
    {17,25,21,19,17,17,17}, /* 78 'N' */
    {14,17,17,17,17,17,14}, /* 79 'O' */
    {30,17,17,30,16,16,16}, /* 80 'P' */
    {14,17,17,17,21,18,13}, /* 81 'Q' */
    {30,17,17,30,20,18,17}, /* 82 'R' */
    {15,16,16,14, 1, 1,30}, /* 83 'S' */
    {31, 4, 4, 4, 4, 4, 4}, /* 84 'T' */
    {17,17,17,17,17,17,14}, /* 85 'U' */
    {17,17,17,17,17,10, 4}, /* 86 'V' */
    {17,17,17,21,21,27,17}, /* 87 'W' */
    {17,17,10, 4,10,17,17}, /* 88 'X' */
    {17,17,10, 4, 4, 4, 4}, /* 89 'Y' */
    {31, 1, 2, 4, 8,16,31}, /* 90 'Z' */
    {14, 8, 8, 8, 8, 8,14}, /* 91 '[' */
    {16,16, 8, 4, 2, 1, 1}, /* 92 '\' */
    {14, 2, 2, 2, 2, 2,14}, /* 93 ']' */
    { 4,10,17, 0, 0, 0, 0}, /* 94 '^' */
    { 0, 0, 0, 0, 0, 0,31}, /* 95 '_' */
    { 8, 4, 0, 0, 0, 0, 0}, /* 96 '`' */
    { 0, 0,14, 1,15,17,15}, /* 97 'a' */
    {16,16,30,17,17,17,30}, /* 98 'b' */
    { 0, 0,14,17,16,17,14}, /* 99 'c' */
    { 1, 1,15,17,17,17,15}, /* 100 'd' */
    { 0, 0,14,17,31,16,14}, /* 101 'e' */
    { 6, 9, 8,28, 8, 8, 8}, /* 102 'f' */
    { 0, 0,15,17,15, 1,14}, /* 103 'g' */
    {16,16,30,17,17,17,17}, /* 104 'h' */
    { 4, 0,12, 4, 4, 4,14}, /* 105 'i' */
    { 2, 0, 6, 2, 2,18,12}, /* 106 'j' */
    {16,16,18,20,24,20,18}, /* 107 'k' */
    {12, 4, 4, 4, 4, 4,14}, /* 108 'l' */
    { 0, 0,26,21,21,21,21}, /* 109 'm' */
    { 0, 0,30,17,17,17,17}, /* 110 'n' */
    { 0, 0,14,17,17,17,14}, /* 111 'o' */
    { 0, 0,30,17,30,16,16}, /* 112 'p' */
    { 0, 0,15,17,15, 1, 1}, /* 113 'q' */
    { 0, 0,22,25,16,16,16}, /* 114 'r' */
    { 0, 0,15,16,14, 1,30}, /* 115 's' */
    { 8, 8,30, 8, 8, 9, 6}, /* 116 't' */
    { 0, 0,17,17,17,17,15}, /* 117 'u' */
    { 0, 0,17,17,17,10, 4}, /* 118 'v' */
    { 0, 0,17,17,21,21,10}, /* 119 'w' */
    { 0, 0,17,10, 4,10,17}, /* 120 'x' */
    { 0, 0,17,17,15, 1,14}, /* 121 'y' */
    { 0, 0,31, 2, 4, 8,31}, /* 122 'z' */
    { 2, 4, 4, 8, 4, 4, 2}, /* 123 '{' */
    { 4, 4, 4, 4, 4, 4, 4}, /* 124 '|' */
    { 8, 4, 4, 2, 4, 4, 8}, /* 125 '}' */
    { 0, 8,21, 2, 0, 0, 0}  /* 126 '~' */
};

static void render_log_text(uint8_t *buf, int iw, int ih, const char *text, int len) {
    int char_w = 10, char_h = 14;
    int cols = iw / char_w;
    int rows = term_h / char_h;
    int term_top = ih - term_h;

    for (int y = term_top; y < ih; y++)
        for (int x = 0; x < iw; x++) {
            uint8_t *px = buf + (y * iw + x) * 4;
            px[0] = 0; px[1] = 0; px[2] = 0; px[3] = 255;
        }

    /* Wrap into lines */
    char lines[32][256];
    int line_count = 0, li = 0;
    for (int i = 0; i < len && line_count < 31; i++) {
        char c = text[i];
        if (c < 32 || c > 126) c = ' ';
        lines[line_count][li++] = c;
        if (li >= cols || text[i] == '\n') {
            lines[line_count][li] = 0;
            line_count++;
            li = 0;
            if (text[i] == '\n') i++;
        }
    }
    if (li > 0) { lines[line_count < 31 ? line_count : 31][li] = 0; line_count++; }

    /* Scroll from bottom */
    int start = line_count - rows + vlm_scroll;
    if (start < 0) start = 0;
    if (start + rows > line_count) start = line_count - rows;
    if (start < 0) start = 0;

    for (int r = 0; r < rows; r++) {
        int li_idx = start + r;
        if (li_idx < 0 || li_idx >= line_count) continue;
        const char *line = lines[li_idx];
        for (int c = 0; c < cols && line[c]; c++) {
            char ch = line[c];
            if (ch < 32 || ch > 126) ch = ' ';
            int ox = c * char_w;
            int oy = term_top + r * char_h;
            const uint8_t *g = FONT5x7[ch - 32];
            for (int gy = 0; gy < 7; gy++)
                for (int gx = 0; gx < 5; gx++)
                    if (g[gy] & (1 << (4 - gx))) {
                        for (int sy = 0; sy < 2; sy++)
                            for (int sx = 0; sx < 2; sx++) {
                                int px_x = ox + gx * 2 + sx;
                                int px_y = oy + gy * 2 + sy;
                                if (px_x < iw && px_y < ih) {
                                    uint8_t *px = buf + (px_y * iw + px_x) * 4;
                                    px[0] = 0; px[1] = 255; px[2] = 0; px[3] = 255;
                                }
                            }
                    }
        }
    }
}

/* Encode 24-bit BGR image as base64 BMP */
static int bmp24_b64(const uint8_t *bgr, int w, int h, char *out) {
    int row_size = (w * 3 + 3) & ~3;
    int img_size = row_size * h;
    uint32_t fsize = 54 + img_size, offset = 54;
    uint8_t hdr[54]; memset(hdr, 0, 54);
    hdr[0]='B'; hdr[1]='M';
    memcpy(hdr+2, &fsize, 4);
    memcpy(hdr+10, &offset, 4);
    hdr[14]=40;
    hdr[26] = 1;
    int32_t iw=w, ih=h;
    memcpy(hdr+18, &iw, 4);
    memcpy(hdr+22, &ih, 4);
    uint16_t bpp=24; memcpy(hdr+28, &bpp, 2);
    uint32_t isz=img_size; memcpy(hdr+34, &isz, 4);

    const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int pos = 0;
    #define B64B(ptr, len) do { \
        for (int _i = 0; _i < (int)(len); _i += 3) { \
            uint32_t v = ((uint8_t*)(ptr))[_i] << 16; \
            if (_i+1 < (int)(len)) v |= ((uint8_t*)(ptr))[_i+1] << 8; \
            if (_i+2 < (int)(len)) v |= ((uint8_t*)(ptr))[_i+2]; \
            out[pos++] = t[(v>>18)&63]; out[pos++] = t[(v>>12)&63]; \
            out[pos++] = (_i+1<(int)(len)) ? t[(v>>6)&63] : '='; \
            out[pos++] = (_i+2<(int)(len)) ? t[v&63] : '='; \
        } \
    } while(0)

    B64B(hdr, 54);
    uint8_t rowbuf[768];
    int pad = row_size - w * 3;
    for (int y = h - 1; y >= 0; y--) {
        memcpy(rowbuf, bgr + (size_t)y * w * 3, w * 3);
        memset(rowbuf + w * 3, 0, pad);
        B64B(rowbuf, row_size);
    }
    out[pos] = 0;
    return pos;
}

static void *vlm_thread(void *arg) {
    (void)arg;
    while (1) {
        if (!vlm_trigger) { usleep(100000); continue; }
        vlm_trigger = 0;
        if (vlm_busy) continue;
        vlm_busy = 1;

        int n = vlm_nframes;
        if (n > MIRROR_SLOTS) n = MIRROR_SLOTS;
        if (n < 1) n = 1;

        int sel[MIRROR_SLOTS];
        int count = 0;

        /* Always include 5 anchors */
        int base = (ring_idx - 37 + MIRROR_SLOTS) % MIRROR_SLOTS;
        for (int i = 0; i < N_ANCHORS && count < n; i++) {
            int off = (int)(ANCHORS[i] * 144.0f + 0.5f);
            if (off < 0) off += 144;
            int slot = (base - off + 288) % MIRROR_SLOTS;
            sel[count++] = slot;
        }

        /* Auto-select remaining by diff (skip already-picked) */
        for (int i = 0; i < MIRROR_SLOTS && count < n; i++) {
            int slot = (ring_idx - i + MIRROR_SLOTS) % MIRROR_SLOTS;
            int dup = 0;
            for (int j = 0; j < count; j++) if (sel[j] == slot) { dup = 1; break; }
            if (!dup && ring_hash[slot] > 0) sel[count++] = slot;
        }
        /* If still not enough, fill with any unused slot */
        for (int i = 0; i < MIRROR_SLOTS && count < n; i++) {
            int slot = (ring_idx - i + MIRROR_SLOTS) % MIRROR_SLOTS;
            int dup = 0;
            for (int j = 0; j < count; j++) if (sel[j] == slot) { dup = 1; break; }
            if (!dup) sel[count++] = slot;
        }

        /* Sort into temporal order: oldest → newest */
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++) {
                int age_i = (ring_idx - sel[i] + MIRROR_SLOTS) % MIRROR_SLOTS;
                int age_j = (ring_idx - sel[j] + MIRROR_SLOTS) % MIRROR_SLOTS;
                if (age_j > age_i) { int t = sel[i]; sel[i] = sel[j]; sel[j] = t; }
            }

        /* Encode selected frames */
        char (*b64)[200*1024] = malloc((size_t)n * 200 * 1024);
        for (int i = 0; i < n; i++)
            bmp24_b64(cpu_rgb_ring[sel[i]], MIRROR_W, MIRROR_H, b64[i]);

        /* Build JSON */
        char *body = malloc((size_t)n * 200 * 1024 + 4096);
        int blen = 0;
        blen += snprintf(body + blen, (size_t)n * 200 * 1024 + 4096 - blen,
            "{\"messages\":[{\"role\":\"user\",\"content\":[");
        for (int i = 0; i < n; i++) {
            if (i > 0) blen += snprintf(body + blen, (size_t)n * 200 * 1024 + 4096 - blen, ",");
            blen += snprintf(body + blen, (size_t)n * 200 * 1024 + 4096 - blen,
                "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/bmp;base64,%s\"}}",
                b64[i]);
        }
        char san_prompt[1024]; int sp = 0;
        for (int i = 0; vlm_prompt[i] && sp < 1023; i++)
            if (vlm_prompt[i] != '"' && vlm_prompt[i] != '\\' &&
                vlm_prompt[i] != '\n' && vlm_prompt[i] != '\r' &&
                vlm_prompt[i] != '\t') san_prompt[sp++] = vlm_prompt[i];
        san_prompt[sp] = 0;

        char full_text[2048];
        snprintf(full_text, sizeof(full_text), "%s", san_prompt);

        blen += snprintf(body + blen, (size_t)n * 200 * 1024 + 4096 - blen,
            ",{\"type\":\"text\",\"text\":\"%s\"}"
            "]}],\"max_tokens\":512,\"temperature\":0.1,\"cache_prompt\":false}",
            full_text);

        FILE *dbg = fopen("/tmp/vlm_body.json", "w");
        if (dbg) { fwrite(body, 1, blen, dbg); fclose(dbg); }

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        struct timeval tv = { .tv_sec = 120, .tv_usec = 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(8080), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        if (connect(fd, (struct sockaddr*)&a, sizeof(a)) == 0) {
            char hdr[256];
            int hlen = snprintf(hdr, sizeof(hdr),
                "POST /v1/chat/completions HTTP/1.1\r\n"
                "Host: 127.0.0.1:8080\r\n"
                "Content-Type: application/json\r\n"
                "Content-Length: %d\r\n"
                "Connection: close\r\n\r\n", blen);
            send(fd, hdr, hlen, 0);
            send(fd, body, blen, 0);
            char resp[131072] = {0}; int total = 0;
            while (total < 131071) {
                int r = recv(fd, resp+total, 131071-total, 0);
                if (r <= 0) break;
                total += r;
            }
            resp[total] = 0;
            close(fd);
            char *s = strstr(resp, "\"content\":\"");
            if (s) {
                s += 11;
                char *e = s;
                while (*e && *e != '"') {
                    if (*e == '\\' && *(e+1) == '"') { e++; }
                    e++;
                }
                *e = 0;
                char clean[4096];
                int ci = 0;
                for (int i = 0; s[i] && ci < 4095; i++) {
                    if (s[i] == '\\' && s[i+1]) {
                        i++;
                        switch (s[i]) {
                            case 'n': clean[ci++] = '\n'; break;
                            case 't': clean[ci++] = '\t'; break;
                            case '"': clean[ci++] = '"'; break;
                            case '\\': clean[ci++] = '\\'; break;
                            default: clean[ci++] = s[i]; break;
                        }
                    } else { clean[ci++] = s[i]; }
                }
                clean[ci] = 0;
                strncpy(last_answer, clean, sizeof(last_answer) - 1);
                if (vlm_resp_len > 0)
                    vlm_resp_len += snprintf(vlm_response + vlm_resp_len, sizeof(vlm_response) - vlm_resp_len, "\n\n---\n\n");
                vlm_resp_len += snprintf(vlm_response + vlm_resp_len, sizeof(vlm_response) - vlm_resp_len, "%s", clean);
                if (vlm_resp_len >= (int)sizeof(vlm_response) - 1) {
                    memcpy(vlm_response, vlm_response + 4096, vlm_resp_len - 4096);
                    vlm_resp_len -= 4096;
                }
                vlm_response[vlm_resp_len] = 0;
                vlm_scroll = 0;
                snprintf((char*)vlm_status, 64, "DONE (%d chars, %d frames)", (int)strlen(clean), n);
                printf("[vlm] %d frames: %s\n", n, clean);
                fflush(stdout);
                FILE *lf = fopen("/tmp/figure8_term.log", "a");
                if (lf) { fprintf(lf, "[vlm] %d frames: %s\n", n, clean); fclose(lf); }
                FILE *logf = fopen(log_path, "a");
                if (logf) {
                    fprintf(logf, "\n=== Q: %s\n=== A:\n%s\n", full_text, clean);
                    fclose(logf);
                }
                uint32_t h = 0; for (int i = 0; clean[i]; i++) h = h*31 + (unsigned char)clean[i];
                vlm_hash = h;
                Vec32 vh = expand_4b(vlm_hash, 0);
                vlm_target_az = vh.cx * 2.0f * 4.0f;
                vlm_target_el = vh.cy * 2.0f * 2.0f;
                vlm_morph_active = 1;
                vlm_morph_t = 0.0f;
                vlm_holding = 0;
                vlm_morph_live = 1;
                vlm_morph_bytes = vlm_hash;
                last_mx_at_press = last_mx;
                last_my_at_press = last_my;
            } else { printf("[vlm] no content\n"); snprintf((char*)vlm_status, 64, "ERROR: no response"); }
        } else {
            close(fd);
            printf("[vlm] server not running\n");
            snprintf((char*)vlm_status, 64, "ERROR: server not running");
        }
        free(body);
        free(b64);
        vlm_busy = 0; p_busy = 0;
    }
    return NULL;
}

int main(int argc, char **argv) {
    int min_imgs = 2;
    int drv_flag = -1, ovl_flag = -1;
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "-s", 2) == 0 && i + 1 < argc)
            min_imgs = atoi(argv[++i]);
        else if (strncmp(argv[i], "-f", 2) == 0 && i + 1 < argc)
            vlm_nframes = atoi(argv[++i]);
        else if (strncmp(argv[i], "-d1", 3) == 0 && i + 1 < argc)
            drv_flag = atoi(argv[++i]);
        else if (strncmp(argv[i], "-d2", 3) == 0 && i + 1 < argc)
            ovl_flag = atoi(argv[++i]);
    }

    mkdir("logs", 0755);
    {
        time_t t = time(NULL);
        struct tm *lt = localtime(&t);
        snprintf(log_path, sizeof(log_path), "logs/vlm_%04d%02d%02d_%02d%02d.txt",
            lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday, lt->tm_hour, lt->tm_min);
    }

    printf("dino - live compute viewer (split: 6600|7600)\n");

    if (!glfwInit()) { fprintf(stderr, "glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow *win = glfwCreateWindow(W, H, "figure8", NULL, NULL);
    if (!win) { fprintf(stderr, "GLFW window failed\n"); return 1; }

    int sw = W, sh = H;
    printf("surface: %dx%d\n", sw, sh);

    glfwSetCursorPosCallback(win, cb_cursor);
    glfwSetMouseButtonCallback(win, cb_mouse);
    glfwSetKeyCallback(win, cb_key);
    glfwSetCharCallback(win, cb_char);
    glfwSetScrollCallback(win, cb_scroll);
    glfwGetCursorPos(win, &last_mx, &last_my);



    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "dino", .applicationVersion = 1, .pEngineName = "dino", .engineVersion = 1, .apiVersion = VK_API_VERSION_1_0 };
    uint32_t extCount = 0;
    const char **reqExts = glfwGetRequiredInstanceExtensions(&extCount);
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai, .enabledExtensionCount = extCount, .ppEnabledExtensionNames = reqExts };
    VkInstance inst;
    vkc(vkCreateInstance(&ici, NULL, &inst));

    VkSurfaceKHR surf;
    vkc(glfwCreateWindowSurface(inst, win, NULL, &surf));

    uint32_t n = 0;
    vkEnumeratePhysicalDevices(inst, &n, NULL);
    if (n < 2) { fprintf(stderr, "need 2 GPUs\n"); return 1; }
    VkPhysicalDevice *pds = malloc(n * sizeof(VkPhysicalDevice));
    vkEnumeratePhysicalDevices(inst, &n, pds);

    int drv_i = 0, ovl_i = -1;
    if (drv_flag >= 0) {
        drv_i = drv_flag;
        if (ovl_flag >= 0) ovl_i = ovl_flag;
        else if (n >= 2) ovl_i = (drv_i == 0) ? 1 : 0;
    } else {
        for (uint32_t i = 0; i < n; i++) {
            VkPhysicalDeviceProperties pp;
            vkGetPhysicalDeviceProperties(pds[i], &pp);
            if (strstr(pp.deviceName, "NAVI33")) { drv_i = (int)i; break; }
        }
        if (n >= 2) ovl_i = (drv_i == 0) ? 1 : 0;
    }
    VkPhysicalDevice drv_pd = pds[drv_i];
    VkPhysicalDevice ovl_pd = pds[ovl_i];

    VkPhysicalDeviceProperties prop;
    vkGetPhysicalDeviceProperties(drv_pd, &prop);
    printf("ENGINE: %s\n", prop.deviceName);
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(drv_pd, &mp);

    uint32_t qf = 0, qfc = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(drv_pd, &qfc, NULL);
    VkQueueFamilyProperties *qfps = malloc(qfc * sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(drv_pd, &qfc, qfps);
    for (uint32_t i = 0; i < qfc; i++)
        if (qfps[i].queueFlags & (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT)) { qf = i; break; }

    float pq = 1.0f;
    VkDeviceQueueCreateInfo dqci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf, .queueCount = 1, .pQueuePriorities = &pq };
    const char *exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = exts };
    VkDevice dev;
    vkc(vkCreateDevice(drv_pd, &dci, NULL, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, qf, 0, &q);

    VkPhysicalDeviceProperties prop_ovl;
    vkGetPhysicalDeviceProperties(ovl_pd, &prop_ovl);
    printf("OVERLAY: %s\n", prop_ovl.deviceName);
    VkPhysicalDeviceMemoryProperties mp_ovl;
    vkGetPhysicalDeviceMemoryProperties(ovl_pd, &mp_ovl);

    uint32_t qf_ovl = 0, qfc_ovl = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(ovl_pd, &qfc_ovl, NULL);
    VkQueueFamilyProperties *qfps_ovl = malloc(qfc_ovl * sizeof(VkQueueFamilyProperties));
    vkGetPhysicalDeviceQueueFamilyProperties(ovl_pd, &qfc_ovl, qfps_ovl);
    for (uint32_t i = 0; i < qfc_ovl; i++)
        if (qfps_ovl[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qf_ovl = i; break; }

    float pq_ovl = 1.0f;
    VkDeviceQueueCreateInfo dqci_ovl = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = qf_ovl, .queueCount = 1, .pQueuePriorities = &pq_ovl };
    VkDeviceCreateInfo dci_ovl = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &dqci_ovl, .enabledExtensionCount = 0, .ppEnabledExtensionNames = NULL };
    VkDevice dev_ovl;
    vkc(vkCreateDevice(ovl_pd, &dci_ovl, NULL, &dev_ovl));
    VkQueue q_ovl;
    vkGetDeviceQueue(dev_ovl, qf_ovl, 0, &q_ovl);
    free(qfps_ovl);

    /* --- swapchain (on ENGINE) --- */
    PFN_vkCreateSwapchainKHR pfnCreateSwapchain = (PFN_vkCreateSwapchainKHR)vkGetDeviceProcAddr(dev, "vkCreateSwapchainKHR");
    PFN_vkGetSwapchainImagesKHR pfnGetSwapchainImages = (PFN_vkGetSwapchainImagesKHR)vkGetDeviceProcAddr(dev, "vkGetSwapchainImagesKHR");
    PFN_vkAcquireNextImageKHR pfnAcquireNextImage = (PFN_vkAcquireNextImageKHR)vkGetDeviceProcAddr(dev, "vkAcquireNextImageKHR");
    PFN_vkQueuePresentKHR pfnQueuePresent = (PFN_vkQueuePresentKHR)vkGetDeviceProcAddr(dev, "vkQueuePresentKHR");
    if (!pfnCreateSwapchain || !pfnGetSwapchainImages || !pfnAcquireNextImage || !pfnQueuePresent) {
        fprintf(stderr, "MISSING swapchain function\n"); return 1;
    }

    VkSurfaceCapabilitiesKHR caps;
    vkc(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(drv_pd, surf, &caps));
    uint32_t sc_w, sc_h;
    if (caps.currentExtent.width != 0xFFFFFFFF) { sc_w = caps.currentExtent.width; sc_h = caps.currentExtent.height; }
    else { sc_w = sw; sc_h = sh; }

    VkSurfaceFormatKHR sf = { .format = VK_FORMAT_B8G8R8A8_UNORM, .colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
    VkSwapchainCreateInfoKHR scic = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surf,
        .minImageCount = min_imgs,
        .imageFormat = sf.format,
        .imageColorSpace = sf.colorSpace,
        .imageExtent = { W, H},
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_RELAXED_KHR,
        .clipped = VK_TRUE
    };
    if (min_imgs > 8) min_imgs = 8;
    VkSwapchainKHR swap;
    vkc(pfnCreateSwapchain(dev, &scic, NULL, &swap));
    uint32_t scN = 0;
    pfnGetSwapchainImages(dev, swap, &scN, NULL);
    VkImage *scImgs = malloc(scN * sizeof(VkImage));
    pfnGetSwapchainImages(dev, swap, &scN, scImgs);
    printf("swapchain OK (%u images)\n", scN);
    VkImageView scViews[8];
    for (uint32_t i = 0; i < scN; i++) {
        VkImageViewCreateInfo ivc = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = scImgs[i], .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = sf.format,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        vkc(vkCreateImageView(dev, &ivc, NULL, &scViews[i]));
    }

    /* === ENGINE buffers === */
    VkBuffer play_buf; VkDeviceMemory play_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &play_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, play_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &play_mem));
        vkc(vkBindBufferMemory(dev, play_buf, play_mem, 0));
    }

    VkBuffer out_buf; VkDeviceMemory out_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = FRAME_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &out_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, out_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &out_mem));
        vkc(vkBindBufferMemory(dev, out_buf, out_mem, 0));
    }
    VkBuffer rb_buf; VkDeviceMemory rb_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = FRAME_SIZE, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &rb_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, rb_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &rb_mem));
        vkc(vkBindBufferMemory(dev, rb_buf, rb_mem, 0));
    }
    VkBuffer stage_buf; VkDeviceMemory stage_mem;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &stage_buf));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, stage_buf, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &stage_mem));
        vkc(vkBindBufferMemory(dev, stage_buf, stage_mem, 0));
    }

    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)RING_VRAM * FRAME_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev, &bc, NULL, &ring_vram));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, ring_vram, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev, &ma, NULL, &ring_vram_mem));
        vkc(vkBindBufferMemory(dev, ring_vram, ring_vram_mem, 0));
    }
    printf("ring OK (%d slots x %.1f MB)\n", RING_VRAM, FRAME_SIZE / 1048576.0);

    /* === OVERLAY buffers === */
    VkBuffer play_buf_ovl; VkDeviceMemory play_mem_ovl;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev_ovl, &bc, NULL, &play_buf_ovl));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev_ovl, play_buf_ovl, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp_ovl.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp_ovl.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev_ovl, &ma, NULL, &play_mem_ovl));
        vkc(vkBindBufferMemory(dev_ovl, play_buf_ovl, play_mem_ovl, 0));
    }
    VkBuffer stage_buf_ovl; VkDeviceMemory stage_mem_ovl;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = PLATE_FLOATS * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev_ovl, &bc, NULL, &stage_buf_ovl));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev_ovl, stage_buf_ovl, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp_ovl.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp_ovl.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev_ovl, &ma, NULL, &stage_mem_ovl));
        vkc(vkBindBufferMemory(dev_ovl, stage_buf_ovl, stage_mem_ovl, 0));
    }
    VkBuffer out_buf_ovl; VkDeviceMemory out_mem_ovl;
    {
        VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = FRAME_SIZE, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
        vkc(vkCreateBuffer(dev_ovl, &bc, NULL, &out_buf_ovl));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev_ovl, out_buf_ovl, &mr);
        VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size };
        for (uint32_t i = 0; i < mp_ovl.memoryTypeCount; i++)
            if ((mr.memoryTypeBits & (1u << i)) && (mp_ovl.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))) { ma.memoryTypeIndex = i; break; }
        vkc(vkAllocateMemory(dev_ovl, &ma, NULL, &out_mem_ovl));
        vkc(vkBindBufferMemory(dev_ovl, out_buf_ovl, out_mem_ovl, 0));
    }

    /* --- upload chord to both GPUs --- */
    {
        FILE *f = fopen("plate_data.bin", "rb");
        if (!f) { fprintf(stderr, "MISSING: plate_data.bin\n"); return 1; }
        fseek(f, 0, SEEK_END); long fsize = ftell(f); fseek(f, 0, SEEK_SET);
        printf("chord: %ld bytes\n", fsize);

        void *m;
        vkc(vkMapMemory(dev, stage_mem, 0, fsize, 0, &m));
        fread(m, 1, fsize, f);
        vkUnmapMemory(dev, stage_mem);
        fseek(f, 0, SEEK_SET);
        vkc(vkMapMemory(dev_ovl, stage_mem_ovl, 0, fsize, 0, &m));
        fread(m, 1, fsize, f);
        vkUnmapMemory(dev_ovl, stage_mem_ovl);
        fclose(f);

        VkCommandPool cp0;
        vkc(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf}, NULL, &cp0));
        VkCommandBuffer c0;
        vkc(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp0,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &c0));
        vkc(vkBeginCommandBuffer(c0, &(VkCommandBufferBeginInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
        vkCmdCopyBuffer(c0, stage_buf, play_buf, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=fsize});
        vkc(vkEndCommandBuffer(c0));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&c0}, NULL));
        vkc(vkQueueWaitIdle(q));
        vkFreeCommandBuffers(dev, cp0, 1, &c0);
        vkDestroyCommandPool(dev, cp0, NULL);

        VkCommandPool cp0o;
        vkc(vkCreateCommandPool(dev_ovl, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf_ovl}, NULL, &cp0o));
        VkCommandBuffer c0o;
        vkc(vkAllocateCommandBuffers(dev_ovl, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp0o,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &c0o));
        vkc(vkBeginCommandBuffer(c0o, &(VkCommandBufferBeginInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT}));
        vkCmdCopyBuffer(c0o, stage_buf_ovl, play_buf_ovl, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=fsize});
        vkc(vkEndCommandBuffer(c0o));
        vkc(vkQueueSubmit(q_ovl, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&c0o}, NULL));
        vkc(vkQueueWaitIdle(q_ovl));
        vkFreeCommandBuffers(dev_ovl, cp0o, 1, &c0o);
        vkDestroyCommandPool(dev_ovl, cp0o, NULL);
    }
    printf("chord uploaded to both\n");

    {
        FILE *lf = fopen("cycle.txt", "rb");
        if (lf) { fread(&left_4b_global, 4, 1, lf); fclose(lf); }
        FILE *rf = fopen("right_cycle.txt", "rb");
        if (rf) { fread(&right_4b_global, 4, 1, rf); fclose(rf); }
        printf("left=0x%08x right=0x%08x\n", left_4b_global, right_4b_global);
    }

    /* === shader + pipelines === */
    size_t spv_sz;
    uint32_t *spv = load_spv("wave_funnel.comp.spv", &spv_sz);

    VkShaderModule cmod;
    vkc(vkCreateShaderModule(dev, &(VkShaderModuleCreateInfo){.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=spv_sz,.pCode=spv}, NULL, &cmod));
    VkDescriptorSetLayoutBinding bl[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT }
    };
    VkDescriptorSetLayout cdsn;
    vkc(vkCreateDescriptorSetLayout(dev, &(VkDescriptorSetLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=2,.pBindings=bl}, NULL, &cdsn));
    VkDescriptorPoolSize dps = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 2 };
    VkDescriptorPool cdp;
    vkc(vkCreateDescriptorPool(dev, &(VkDescriptorPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=1,.poolSizeCount=1,.pPoolSizes=&dps}, NULL, &cdp));
    VkDescriptorSet cds;
    vkc(vkAllocateDescriptorSets(dev, &(VkDescriptorSetAllocateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,.descriptorPool=cdp,.descriptorSetCount=1,.pSetLayouts=&cdsn}, &cds));
    VkDescriptorBufferInfo dbi[2] = {
        { .buffer = play_buf, .offset = 0, .range = PLATE_FLOATS * 4 },
        { .buffer = out_buf, .offset = 0, .range = FRAME_SIZE }
    };
    VkWriteDescriptorSet wd[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[1] }
    };
    vkUpdateDescriptorSets(dev, 2, wd, 0, NULL);
    VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 32 };
    VkPipelineLayout cpl;
    vkc(vkCreatePipelineLayout(dev, &(VkPipelineLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&cdsn,.pushConstantRangeCount=1,.pPushConstantRanges=&pcr}, NULL, &cpl));
    VkPipeline cpipe;
    vkc(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1,
        &(VkComputePipelineCreateInfo){.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=cpl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=cmod,.pName="main"}},
        NULL, &cpipe));

    VkShaderModule cmod_ovl;
    vkc(vkCreateShaderModule(dev_ovl, &(VkShaderModuleCreateInfo){.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=spv_sz,.pCode=spv}, NULL, &cmod_ovl));
    VkDescriptorSetLayoutBinding bl_ovl[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT }
    };
    VkDescriptorSetLayout cdsn_ovl;
    vkc(vkCreateDescriptorSetLayout(dev_ovl, &(VkDescriptorSetLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=2,.pBindings=bl_ovl}, NULL, &cdsn_ovl));
    VkDescriptorPoolSize dps_ovl = { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 2 };
    VkDescriptorPool cdp_ovl;
    vkc(vkCreateDescriptorPool(dev_ovl, &(VkDescriptorPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=1,.poolSizeCount=1,.pPoolSizes=&dps_ovl}, NULL, &cdp_ovl));
    VkDescriptorSet cds_ovl;
    vkc(vkAllocateDescriptorSets(dev_ovl, &(VkDescriptorSetAllocateInfo){.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,.descriptorPool=cdp_ovl,.descriptorSetCount=1,.pSetLayouts=&cdsn_ovl}, &cds_ovl));
    VkDescriptorBufferInfo dbi_ovl[2] = {
        { .buffer = play_buf_ovl, .offset = 0, .range = PLATE_FLOATS * 4 },
        { .buffer = out_buf_ovl, .offset = 0, .range = FRAME_SIZE }
    };
    VkWriteDescriptorSet wd_ovl[2] = {
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds_ovl, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi_ovl[0] },
        { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = cds_ovl, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi_ovl[1] }
    };
    vkUpdateDescriptorSets(dev_ovl, 2, wd_ovl, 0, NULL);
    VkPushConstantRange pcr_ovl = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = 32 };
    VkPipelineLayout cpl_ovl;
    vkc(vkCreatePipelineLayout(dev_ovl, &(VkPipelineLayoutCreateInfo){.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&cdsn_ovl,.pushConstantRangeCount=1,.pPushConstantRanges=&pcr_ovl}, NULL, &cpl_ovl));
    VkPipeline cpipe_ovl;
    vkc(vkCreateComputePipelines(dev_ovl, VK_NULL_HANDLE, 1,
        &(VkComputePipelineCreateInfo){.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=cpl_ovl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=cmod_ovl,.pName="main"}},
        NULL, &cpipe_ovl));

    pthread_create(&vlm_t, NULL, vlm_thread, NULL);
    printf("pipelines OK (both)\n");

    VkCommandPool cp;
    vkc(vkCreateCommandPool(dev, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &cp));
    VkCommandBuffer cmd;
    vkc(vkAllocateCommandBuffers(dev, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &cmd));
    VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };

    VkCommandPool cp_ovl;
    vkc(vkCreateCommandPool(dev_ovl, &(VkCommandPoolCreateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=qf_ovl,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT}, NULL, &cp_ovl));
    VkCommandBuffer cmd_ovl;
    vkc(vkAllocateCommandBuffers(dev_ovl, &(VkCommandBufferAllocateInfo){.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=cp_ovl,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1}, &cmd_ovl));

    VkFence fence;
    vkc(vkCreateFence(dev, &(VkFenceCreateInfo){.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,.flags=VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &fence));
    VkFence fence_ovl;
    vkc(vkCreateFence(dev_ovl, &(VkFenceCreateInfo){.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,.flags=VK_FENCE_CREATE_SIGNALED_BIT}, NULL, &fence_ovl));

    printf("RUNNING. P=ask  R=reload  ESC=quit\n");

    /* Redirect stdout to log file (unbuffered) */
    {
        int log_fd = open("/tmp/figure8_term.log", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        dup2(log_fd, 1);
        close(log_fd);
        setbuf(stdout, NULL);
    }

    double FRAME_TIME = 1.0 / 74.0;
    double last_t = glfwGetTime();
    static int frame_counter = 0;

    while (!glfwWindowShouldClose(win)) {
        double now = glfwGetTime();
        double elapsed = now - last_t;
        if (elapsed < FRAME_TIME) {
            usleep((useconds_t)((FRAME_TIME - elapsed) * 1000000.0));
            continue;
        }
        last_t = now;

        glfwPollEvents();
        glfwSetWindowTitle(win, last_answer[0] ? last_answer : "figure8 — P to ask");
        glfwSetWindowTitle(win, vlm_busy ? "figure8 - THINKING..." : "figure8");
        if (vlm_busy) glfwSetWindowTitle(win, "THINKING");
        else glfwSetWindowTitle(win, last_answer[0] ? "GOT ANSWER" : "IDLE — press P");
        int frame = frame_counter % 144;
        frame_counter++;

        /* === 4-byte read === */
        uint32_t left_4b = 0, right_4b = 0;
        {
            FILE *lf = fopen("cycle.txt", "rb");
            if (lf) { fread(&left_4b, 4, 1, lf); fclose(lf); }
            FILE *rf = fopen("right_cycle.txt", "rb");
            if (rf) { fread(&right_4b, 4, 1, rf); fclose(rf); }
        }
        left_4b_global = left_4b;
        right_4b_global = right_4b;
        frame_left_4b[ring_idx % MIRROR_SLOTS] = left_4b;
        frame_right_4b[ring_idx % MIRROR_SLOTS] = right_4b;
        Vec32 v32 = expand_4b(left_4b, right_4b);
        {
            float load = ((float)(left_4b & 0xFFFF)) / 65535.0f;
            FRAME_TIME = 1.0 / (63.0 + (145.0 - 63.0) * load);
            }

           /* === 4-byte drives camera as 2D pan position === */
        float cam_az_final = 0.0f, cam_el_final = 0.0f;
        if (vlm_holding) {
            if (last_mx != last_mx_at_press || last_my != last_my_at_press) {
                vlm_holding = 0;
            } else {
                cam_az_final = vlm_target_az;
                cam_el_final = vlm_target_el;
            }
        }
        if (!vlm_holding) {
            cam_az_final = ((float)last_my / 1080.0f - 0.5f) * 4.0f;
            cam_el_final = ((float)last_mx / 1920.0f - 0.5f) * 4.0f;
        }
        if (vlm_morph_active) {
            vlm_morph_t += 1.0f / 72.0f;
            if (vlm_morph_t >= 1.0f) {
                vlm_morph_t = 0.0f;
            }
                        // In the mouse handler, before computing cam_el_final:
           printf("el=%.4f\n", cam_el_final);
           int adjusted_my = last_my + 80;  // 80px up to compensate
            cam_el_final = ((float)adjusted_my / 1080.0f - 0.5f) * 4.0f;
            cam_el_final += 0.0f;
            cam_az_final += (vlm_target_az - cam_az_final) * vlm_morph_t;
            cam_el_final += (vlm_target_el - cam_el_final) * vlm_morph_t;

        }

        /* === Fill curve === */
        int shape_frame = (frame + 73) % 144;
        float fill;
        if (shape_frame <= 72) {
            if (shape_frame < 30)       fill = 1.0f - (shape_frame / 30.0f) * 0.34f;
            else if (shape_frame < 50)  fill = 0.66f - ((shape_frame - 30) / 20.0f) * 0.33f;
            else if (shape_frame < 62)  fill = 0.528f - ((shape_frame - 50) / 12.0f) * 0.25f;
            else                        fill = 0.278f - ((shape_frame - 62) / 10.0f) * 0.278f;
        } else {
            int f2 = shape_frame - 72;
            if (f2 < 10)          fill = (f2 / 10.0f) * 0.278f;
            else if (f2 < 22)     fill = 0.278f + ((f2 - 10) / 12.0f) * 0.25f;
            else if (f2 < 42)     fill = 0.528f + ((f2 - 22) / 20.0f) * 0.33f;
            else                  fill = 0.66f + ((f2 - 42) / 29.0f) * 0.34f;
        }
        float t = (float)shape_frame / 144.0f * PI;
        float analytic = 1.0f - 2.0f * fabsf(sinf(t) * sinf(t * 0.5f) * sinf(t * 0.5f));
        if (dragging == 97) {
            dragging = 0;
            vlm_holding = 0;
            vlm_morph_active = 0;
            vlm_morph_live = 0;
            printf("[key] Q: released\n");
        }
        /* === P-key === */
        if (dragging == 99) {
            dragging = 0;
            if (!p_busy) {
                p_busy = 1;
                vlm_trigger = 1;
                snprintf((char*)vlm_status, 64, "THINKING... frame %d", frame);
                int f_start = (frame - 37 + 144) % 144;
                printf("frames %d..%d, model thinking...\n", f_start, (f_start+37)%144);
            }
        }


        /* === Dispatch === */
        /* === Dispatch === */
        float m0, m1, m2, m3;
        if (vlm_morph_live) {
            m0 = (float)((vlm_morph_bytes >> 0) & 0xFF) / 255.0f;
            m1 = (float)((vlm_morph_bytes >> 8) & 0xFF) / 255.0f;
            m2 = (float)((vlm_morph_bytes >> 16) & 0xFF) / 255.0f;
            m3 = (float)((vlm_morph_bytes >> 24) & 0xFF) / 255.0f;
        } else {
            m0 = m1 = m2 = m3 = 0.0f;
        }
        float tm = (float)shape_frame / 144.0f;
        float fill_mod = fill * (1.0f + 0.5f * m0 * sinf(6.28318f * tm * (1.0f + 2.0f * m1)));
        float ramp_mod = 0.04f * (1.0f + m2);
        float analytic_mod = analytic * (1.0f + 0.3f * m3 * sinf(6.28318f * tm * (0.5f + m2)));
        float pd_drv[8] = { fill_mod, (float)shape_frame, ramp_mod, 0.0f, analytic_mod,
                            cam_az_final, cam_el_final, 0.0f };

        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &cds, 0, NULL);
        vkCmdPushConstants(cmd, cpl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 32, pd_drv);
        vkCmdDispatch(cmd, W, H, 1);
        vkc(vkEndCommandBuffer(cmd));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, fence));
        vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        vkc(vkResetFences(dev, 1, &fence));

        /* === Ring write === */
        VkDeviceSize ring_off = (VkDeviceSize)(ring_idx % RING_VRAM) * FRAME_SIZE;
        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));
        vkCmdCopyBuffer(cmd, out_buf, ring_vram, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=ring_off,.size=FRAME_SIZE});
        vkc(vkEndCommandBuffer(cmd));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, NULL));
        vkc(vkQueueWaitIdle(q));
        ring_idx = (ring_idx + 1) % RING_TOTAL;

         /* === Readback + ring (every frame) === */
        {
            vkc(vkResetCommandPool(dev, cp, 0));
            vkc(vkBeginCommandBuffer(cmd, &cbbi));
            vkCmdCopyBuffer(cmd, out_buf, rb_buf, 1, &(VkBufferCopy){.srcOffset=0,.dstOffset=0,.size=FRAME_SIZE});
            vkc(vkEndCommandBuffer(cmd));
            vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, fence));
            vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
            vkc(vkResetFences(dev, 1, &fence));

            uint8_t *src;
            vkc(vkMapMemory(dev, rb_mem, 0, FRAME_SIZE, 0, (void**)&src));

            {
                uint8_t *dst = cpu_ring[ring_idx % MIRROR_SLOTS];
                for (int dy = 0; dy < MIRROR_H; dy++) {
                    int sy = dy * (H / MIRROR_H);
                    for (int dx = 0; dx < MIRROR_W; dx++) {
                        int sx = dx * (W / MIRROR_W);
                        uint8_t *px = src + (sy * W + sx) * 4;
                        dst[dy * MIRROR_W + dx] = (uint8_t)((px[0] + px[1] + px[2]) / 3);
                    }
                }
            }
            {
                uint8_t *dst3 = cpu_rgb_ring[ring_idx % MIRROR_SLOTS];
                uint8_t *prev3 = cpu_rgb_ring[(ring_idx + MIRROR_SLOTS - 1) % MIRROR_SLOTS];
                uint32_t diff = 0;
                for (int dy = 0; dy < MIRROR_H; dy++) {
                    int sy = dy * (H / MIRROR_H);
                    for (int dx = 0; dx < MIRROR_W; dx++) {
                        int sx = dx * (W / MIRROR_W);
                        const uint8_t *px = src + (sy * W + sx) * 4;
                        uint8_t *d = dst3 + (dy * MIRROR_W + dx) * 3;
                        uint8_t *p = prev3 + (dy * MIRROR_W + dx) * 3;
                        d[0] = px[2]; d[1] = px[1]; d[2] = px[0];
                        diff += abs((int)d[0] - (int)p[0]);
                        diff += abs((int)d[1] - (int)p[1]);
                        diff += abs((int)d[2] - (int)p[2]);
                    }
                }
                ring_hash[ring_idx % MIRROR_SLOTS] = diff;
            }

            if (1) {
                char display[8192];
                if (edit_mode) {
                    snprintf(display, sizeof(display), "EDIT: %s_", edit_buf);
                } else if (vlm_busy) {
                    snprintf(display, sizeof(display),
                        "P=ask E=edit Q=rel V=exp [%d frames]\nTHINKING...\nQ: %s\nA: %s",
                        vlm_nframes, vlm_prompt, last_answer);
                } else if (last_answer[0]) {
                    snprintf(display, sizeof(display),
                        "P=ask E=edit Q=rel V=exp [%d frames]\nQ: %s\nA: %s",
                        vlm_nframes, vlm_prompt, last_answer);
                } else {
                    snprintf(display, sizeof(display),
                        "P=ask E=edit Q=rel V=exp [%d frames]\nQ: %s",
                        vlm_nframes, vlm_prompt);
                }
                render_log_text(src, W, H, display, (int)strlen(display));
                vkUnmapMemory(dev, rb_mem);
                VkDeviceSize off = (VkDeviceSize)(H - term_h) * W * 4;
                VkDeviceSize sz  = (VkDeviceSize)term_h * W * 4;
                vkc(vkResetCommandPool(dev, cp, 0));
                vkc(vkBeginCommandBuffer(cmd, &cbbi));
                vkCmdCopyBuffer(cmd, rb_buf, out_buf, 1,
                    &(VkBufferCopy){.srcOffset=off, .dstOffset=off, .size=sz});
                vkc(vkEndCommandBuffer(cmd));
                vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, NULL));
                vkc(vkQueueWaitIdle(q));
            } else {
                vkUnmapMemory(dev, rb_mem);
            }
        }
        /* === Present === */
        uint32_t imgIdx;
        VkResult ar = pfnAcquireNextImage(dev, swap, 1000000, VK_NULL_HANDLE, VK_NULL_HANDLE, &imgIdx);
        if (ar != VK_SUCCESS) { usleep(16000); continue; }

        vkc(vkResetCommandPool(dev, cp, 0));
        vkc(vkBeginCommandBuffer(cmd, &cbbi));
        VkBufferImageCopy bic = {
            .bufferOffset = 0, .bufferRowLength = W, .bufferImageHeight = H,
            .imageSubresource = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageOffset = {0,0,0}, .imageExtent = {W, H, 1}
        };
        vkCmdCopyBufferToImage(cmd, out_buf, scImgs[imgIdx], VK_IMAGE_LAYOUT_UNDEFINED, 1, &bic);
        vkc(vkEndCommandBuffer(cmd));
        vkc(vkQueueSubmit(q, 1, &(VkSubmitInfo){.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd}, fence));
        vkc(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        vkc(vkResetFences(dev, 1, &fence));
        VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .swapchainCount = 1, .pSwapchains = &swap, .pImageIndices = &imgIdx };
        vkc(pfnQueuePresent(q, &pi));
    }

    vkc(vkDeviceWaitIdle(dev));
    vkc(vkDeviceWaitIdle(dev_ovl));
    vkDestroyPipeline(dev, cpipe, NULL);
    vkDestroyShaderModule(dev, cmod, NULL);
    vkDestroyPipelineLayout(dev, cpl, NULL);
    vkDestroyDescriptorSetLayout(dev, cdsn, NULL);
    vkDestroyDescriptorPool(dev, cdp, NULL);
    vkDestroyBuffer(dev, play_buf, NULL);
    vkFreeMemory(dev, play_mem, NULL);
    vkDestroyBuffer(dev, out_buf, NULL);
    vkFreeMemory(dev, out_mem, NULL);
    vkDestroyBuffer(dev, rb_buf, NULL);
    vkFreeMemory(dev, rb_mem, NULL);
    vkDestroyBuffer(dev, stage_buf, NULL);
    vkFreeMemory(dev, stage_mem, NULL);
    vkDestroyBuffer(dev, ring_vram, NULL);
    vkFreeMemory(dev, ring_vram_mem, NULL);
    vkDestroyFence(dev, fence, NULL);
    vkFreeCommandBuffers(dev, cp, 1, &cmd);
    vkDestroyCommandPool(dev, cp, NULL);

    vkDestroyPipeline(dev_ovl, cpipe_ovl, NULL);
    vkDestroyShaderModule(dev_ovl, cmod_ovl, NULL);
    vkDestroyPipelineLayout(dev_ovl, cpl_ovl, NULL);
    vkDestroyDescriptorSetLayout(dev_ovl, cdsn_ovl, NULL);
    vkDestroyDescriptorPool(dev_ovl, cdp_ovl, NULL);
    vkDestroyBuffer(dev_ovl, play_buf_ovl, NULL);
    vkFreeMemory(dev_ovl, play_mem_ovl, NULL);
    vkDestroyBuffer(dev_ovl, out_buf_ovl, NULL);
    vkFreeMemory(dev_ovl, out_mem_ovl, NULL);
    vkDestroyBuffer(dev_ovl, stage_buf_ovl, NULL);
    vkFreeMemory(dev_ovl, stage_mem_ovl, NULL);
    vkDestroyFence(dev_ovl, fence_ovl, NULL);
    vkFreeCommandBuffers(dev_ovl, cp_ovl, 1, &cmd_ovl);
    vkDestroyCommandPool(dev_ovl, cp_ovl, NULL);

    vkDestroySwapchainKHR(dev, swap, NULL);
    vkDestroySurfaceKHR(inst, surf, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyDevice(dev_ovl, NULL);
    vkDestroyInstance(inst, NULL);

    glfwDestroyWindow(win);
    glfwTerminate();
    free(spv); free(qfps); free(pds); free(scImgs);
    return 0;
}
