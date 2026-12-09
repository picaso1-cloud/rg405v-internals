// RG405V stick logger / pad tester clone.
//
// Normal tester view, plus a logged calibration routine:
//   - Hold Y for 5 s to enter logger mode; hold Y for another 5 s to stop.
//   - First captures a centered baseline, then asks for each of the 8 stick
//     directions (left/right stick up/down/left/right), 3 s per direction.
//   - A non-responsive direction is marked failed with A (or B aborts the
//     whole logger).  The routine cannot get stuck silently.
//   - Writes a raw CSV (all 4 axes + hat + button bitmask, 50 Hz) and a
//     per-gesture min/max/mean + cross-talk summary under
//     /storage/roms/ports/controller-logs/.
//
// Exit: hold START+SELECT for ~2 s (also Esc / Q on a keyboard, or close).
//
// Build: same cross sysroot as padtest.c; see build.sh in this directory.

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>

/* Minimal SDL2_ttf declarations (the target has the runtime; the cross
 * sysroot here only carries the SDL2 headers). */
typedef struct _TTF_Font TTF_Font;
extern int TTF_Init(void);
extern TTF_Font *TTF_OpenFont(const char *file, int ptsize);
extern SDL_Surface *TTF_RenderUTF8_Blended(TTF_Font *font, const char *text,
                                           SDL_Color fg);
extern void TTF_CloseFont(TTF_Font *font);
extern void TTF_Quit(void);

#define W 640
#define H 480
#define MAX_BTN 64
#define MAX_AXIS 16

#define LOG_DIR "/storage/roms/ports/controller-logs"
#define LOG_MAX_GESTURES 8
#define LOG_ARM_MS 5000
#define LOG_WAIT_MS 12000
#define LOG_CAPTURE_MS 3000
#define LOG_BASELINE_MS 1500
#define LOG_SAMPLE_MS 20
#define LOG_AXIS_THRESHOLD 8000
#define LOG_CENTER_THRESHOLD 4000
#define LOG_RELEASE_THRESHOLD 4000

static SDL_Renderer *ren;
static TTF_Font *font_small, *font_big;
static SDL_Joystick *joy;
static SDL_GameController *ctrl;
static int num_btn, num_axis, num_hat;
static char btn_label[MAX_BTN][16];
static int start_btn = 9, select_btn = 8;
static Uint8 tested_btn[MAX_BTN];
static Uint8 tested_axis[MAX_AXIS];
static Uint32 combo_ms;
static Uint32 last_tick;

/* Raw button indices for the logger controls. */
static int a_btn = 0, b_btn = 1, y_btn = 2;

/* Logger mode state. */
typedef struct {
    const char *name;
    int axis;       /* raw joystick axis 0..3 */
    int sign;       /* -1 = up/left, +1 = down/right */
} LogGesture;

static const LogGesture log_gestures[LOG_MAX_GESTURES] = {
    { "LEFT_UP",     1, -1 },
    { "LEFT_DOWN",   1,  1 },
    { "LEFT_LEFT",   0, -1 },
    { "LEFT_RIGHT",  0,  1 },
    { "RIGHT_UP",    3, -1 },
    { "RIGHT_DOWN",  3,  1 },
    { "RIGHT_LEFT",  2, -1 },
    { "RIGHT_RIGHT", 2,  1 },
};

enum { MODE_TEST = 0, MODE_LOGGER = 1 };
enum { LP_BASELINE = 0, LP_WAIT, LP_CAPTURE, LP_FAIL, LP_DONE };

static int mode = MODE_TEST;
static Uint32 y_hold_ms = 0;
static int y_latched = 0;
static int a_prev = 0, b_prev = 0;

static int logger_phase = LP_BASELINE;
static int logger_index = -1;
static int logger_need_center = 1;
static Uint32 logger_start = 0;
static Uint32 logger_phase_start = 0;
static Uint32 logger_last_sample = 0;
static int logger_sample_idx = 0;
static int logger_released = 0;
static int logger_complete = 0;
static int logger_finished = 0;
static int logger_failed[LOG_MAX_GESTURES];
static int logger_released_gesture[LOG_MAX_GESTURES];
static FILE *logger_fp = NULL;
static char logger_path[256];
static char logger_summary_path[256];
static char logger_stamp[32];

#define LOG_STATS_N (LOG_MAX_GESTURES + 1)
#define LOG_BASELINE_IDX LOG_MAX_GESTURES
static long long stat_sum[LOG_STATS_N][4];
static int stat_min[LOG_STATS_N][4];
static int stat_max[LOG_STATS_N][4];
static int stat_count[LOG_STATS_N];

static const SDL_Color C_BG      = { 12, 14, 22, 255 };
static const SDL_Color C_PANEL   = { 24, 28, 42, 255 };
static const SDL_Color C_LINE    = { 70, 80, 110, 255 };
static const SDL_Color C_TEXT    = { 220, 228, 245, 255 };
static const SDL_Color C_DIM     = { 120, 130, 155, 255 };
static const SDL_Color C_PRESS   = { 80, 240, 140, 255 };
static const SDL_Color C_TESTED  = { 40, 130, 80, 255 };
static const SDL_Color C_RED     = { 255, 100, 100, 255 };
static const SDL_Color C_YELLOW  = { 255, 210, 80, 255 };
static const SDL_Color C_BLUE    = { 100, 180, 255, 255 };

static void draw_text(TTF_Font *f, int x, int y, const char *s, SDL_Color c)
{
    if (!f || !s) return;
    SDL_Surface *surf = TTF_RenderUTF8_Blended(f, s, c);
    if (!surf) return;
    SDL_Texture *tex = SDL_CreateTextureFromSurface(ren, surf);
    if (tex) {
        SDL_Rect dst = { x, y, surf->w, surf->h };
        SDL_RenderCopy(ren, tex, NULL, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}

static void fill_rect(int x, int y, int w, int h, SDL_Color c)
{
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(ren, &r);
}

static void outline_rect(int x, int y, int w, int h, SDL_Color c)
{
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderDrawRect(ren, &r);
}

static void circle(int cx, int cy, int r, SDL_Color c)
{
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    for (int i = 0; i < 72; i++) {
        float a0 = (float)i * 2.0f * (float)M_PI / 72.0f;
        float a1 = (float)(i + 1) * 2.0f * (float)M_PI / 72.0f;
        SDL_RenderDrawLine(ren, cx + (int)(cosf(a0) * r), cy + (int)(sinf(a0) * r),
                           cx + (int)(cosf(a1) * r), cy + (int)(sinf(a1) * r));
    }
}

static void fill_circle(int cx, int cy, int r, SDL_Color c)
{
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    for (int dy = -r; dy <= r; dy++) {
        int dx = (int)sqrtf((float)(r * r - dy * dy));
        SDL_RenderDrawLine(ren, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

static void set_label_from_bind(SDL_GameControllerButton b, const char *name)
{
    if (!ctrl) return;
    SDL_GameControllerButtonBind bind =
        SDL_GameControllerGetBindForButton(ctrl, b);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON &&
        bind.value.button >= 0 && bind.value.button < MAX_BTN) {
        snprintf(btn_label[bind.value.button], sizeof(btn_label[0]),
                 "%s", name);
    }
}

static void init_labels(void)
{
    for (int i = 0; i < MAX_BTN; i++)
        snprintf(btn_label[i], sizeof(btn_label[0]), "b%d", i);

    set_label_from_bind(SDL_CONTROLLER_BUTTON_A, "A");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_B, "B");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_X, "X");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_Y, "Y");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_BACK, "BACK");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_START, "START");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, "L1");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, "R1");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_DPAD_UP, "UP");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_DPAD_DOWN, "DOWN");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_DPAD_LEFT, "LEFT");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, "RIGHT");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_LEFTSTICK, "L3");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_RIGHTSTICK, "R3");
    set_label_from_bind(SDL_CONTROLLER_BUTTON_GUIDE, "FUN");

    /* The RG405V map has the triggers as buttons; label them too. */
    if (ctrl) {
        SDL_GameControllerButtonBind b =
            SDL_GameControllerGetBindForAxis(ctrl, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && b.value.button >= 0 &&
            b.value.button < MAX_BTN)
            snprintf(btn_label[b.value.button], sizeof(btn_label[0]), "L2");
        b = SDL_GameControllerGetBindForAxis(ctrl, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && b.value.button >= 0 &&
            b.value.button < MAX_BTN)
            snprintf(btn_label[b.value.button], sizeof(btn_label[0]), "R2");
    }

    /* Start/Select raw indices for the exit combo. */
    start_btn = 9;
    select_btn = 8;
    if (ctrl) {
        SDL_GameControllerButtonBind b =
            SDL_GameControllerGetBindForButton(ctrl, SDL_CONTROLLER_BUTTON_START);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) start_btn = b.value.button;
        b = SDL_GameControllerGetBindForButton(ctrl, SDL_CONTROLLER_BUTTON_BACK);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) select_btn = b.value.button;
    }

    /* Raw indices for A / B / Y (logger skip, abort, start-stop). */
    a_btn = 0;
    b_btn = 1;
    y_btn = 2;
    if (ctrl) {
        SDL_GameControllerButtonBind b =
            SDL_GameControllerGetBindForButton(ctrl, SDL_CONTROLLER_BUTTON_A);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) a_btn = b.value.button;
        b = SDL_GameControllerGetBindForButton(ctrl, SDL_CONTROLLER_BUTTON_B);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) b_btn = b.value.button;
        b = SDL_GameControllerGetBindForButton(ctrl, SDL_CONTROLLER_BUTTON_Y);
        if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) y_btn = b.value.button;
    }
}

static void open_pad(void)
{
    if (joy) return;
    int n = SDL_NumJoysticks();
    if (n <= 0) return;
    int chosen = 0;
    for (int i = 0; i < n; i++) {
        if (SDL_IsGameController(i)) { chosen = i; break; }
    }
    joy = SDL_JoystickOpen(chosen);
    if (!joy) return;
    if (SDL_IsGameController(chosen))
        ctrl = SDL_GameControllerOpen(chosen);
    num_btn = SDL_JoystickNumButtons(joy);
    num_axis = SDL_JoystickNumAxes(joy);
    num_hat = SDL_JoystickNumHats(joy);
    if (num_btn > MAX_BTN) num_btn = MAX_BTN;
    if (num_axis > MAX_AXIS) num_axis = MAX_AXIS;
    init_labels();
}

static void draw_stick(int cx, int cy, int rad, int ax, int ay)
{
    if (!joy) return;
    circle(cx, cy, rad, C_LINE);
    SDL_SetRenderDrawColor(ren, C_LINE.r, C_LINE.g, C_LINE.b, C_LINE.a);
    SDL_RenderDrawLine(ren, cx - rad, cy, cx + rad, cy);
    SDL_RenderDrawLine(ren, cx, cy - rad, cx, cy + rad);
    if (ax < 0 || ay < 0) return;
    int vx = SDL_JoystickGetAxis(joy, ax);
    int vy = SDL_JoystickGetAxis(joy, ay);
    if (vx > 2000 || vx < -2000) tested_axis[ax] = 1;
    if (vy > 2000 || vy < -2000) tested_axis[ay] = 1;
    int px = cx + (int)((float)vx / 32767.0f * rad);
    int py = cy + (int)((float)vy / 32767.0f * rad);
    fill_circle(px, py, 8, C_PRESS);

    char buf[64];
    snprintf(buf, sizeof(buf), "a%d %+d", ax, vx);
    draw_text(font_small, cx - 50, cy + rad + 6, buf, C_DIM);
    snprintf(buf, sizeof(buf), "a%d %+d", ay, vy);
    draw_text(font_small, cx - 50, cy + rad + 22, buf, C_DIM);
}

static void draw_progress(int x, int y, int w, int h, float frac, SDL_Color c)
{
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    fill_rect(x, y, w, h, C_PANEL);
    outline_rect(x, y, w, h, C_LINE);
    int fw = (int)((float)w * frac);
    if (fw > 0) fill_rect(x, y, fw, h, c);
}

static int axis_value(int a)
{
    if (!joy || a < 0 || a >= num_axis) return 0;
    return SDL_JoystickGetAxis(joy, a);
}

static int button_down(int b)
{
    return joy && b >= 0 && b < num_btn && SDL_JoystickGetButton(joy, b);
}

static void make_log_paths(void)
{
    time_t t = time(NULL);
    struct tm tmv;
    localtime_r(&t, &tmv);
    strftime(logger_stamp, sizeof(logger_stamp), "%Y%m%d-%H%M%S", &tmv);
    mkdir(LOG_DIR, 0755);
    snprintf(logger_path, sizeof(logger_path), "%s/sticklog-%s.csv",
             LOG_DIR, logger_stamp);
    snprintf(logger_summary_path, sizeof(logger_summary_path),
             "%s/sticklog-%s-summary.txt", LOG_DIR, logger_stamp);
}

static void write_logger_header(void)
{
    if (!logger_fp) return;
    fprintf(logger_fp, "# RG405V stick logger\n");
    fprintf(logger_fp, "# date=%s\n", logger_stamp);
    fprintf(logger_fp, "# device=%s\n",
            (joy && SDL_JoystickName(joy)) ? SDL_JoystickName(joy) : "unknown");
    fprintf(logger_fp, "# axes=%d buttons=%d hats=%d\n", num_axis, num_btn, num_hat);
    fprintf(logger_fp, "# raw joystick axes: a0/a1 = left X/Y, a2/a3 = right X/Y\n");
    fprintf(logger_fp, "# gestures:");
    for (int i = 0; i < LOG_MAX_GESTURES; i++)
        fprintf(logger_fp, " %s", log_gestures[i].name);
    fprintf(logger_fp, "\n");
    fprintf(logger_fp, "# btn_mask is a 64-bit hex bitmask of raw button indices\n");
    fprintf(logger_fp, "time_ms,phase,gesture,sample,a0,a1,a2,a3,hat,btn_mask\n");
    fflush(logger_fp);
}

static void log_sample(const char *phase, const char *gesture, int stats_idx)
{
    if (!logger_fp || !joy) return;

    unsigned long long mask = 0;
    for (int i = 0; i < num_btn && i < 64; i++) {
        if (SDL_JoystickGetButton(joy, i)) mask |= (1ULL << i);
    }

    int a0 = axis_value(0), a1 = axis_value(1);
    int a2 = axis_value(2), a3 = axis_value(3);
    int hat = num_hat > 0 ? SDL_JoystickGetHat(joy, 0) : 0;
    Uint32 now = SDL_GetTicks();

    fprintf(logger_fp, "%u,%s,%s,%d,%d,%d,%d,%d,%d,%016llx\n",
            (unsigned)(now - logger_start), phase, gesture, logger_sample_idx,
            a0, a1, a2, a3, hat, mask);
    logger_sample_idx++;

    if (stats_idx >= 0 && stats_idx < LOG_STATS_N) {
        int vals[4] = { a0, a1, a2, a3 };
        for (int a = 0; a < 4; a++) {
            if (vals[a] < stat_min[stats_idx][a]) stat_min[stats_idx][a] = vals[a];
            if (vals[a] > stat_max[stats_idx][a]) stat_max[stats_idx][a] = vals[a];
            stat_sum[stats_idx][a] += vals[a];
        }
        stat_count[stats_idx]++;
    }
    fflush(logger_fp);
}

static void log_fail_event(int gi)
{
    if (!logger_fp || gi < 0 || gi >= LOG_MAX_GESTURES) return;
    fprintf(logger_fp, "# FAIL gesture=%s time_ms=%u\n",
            log_gestures[gi].name, (unsigned)(SDL_GetTicks() - logger_start));
    fflush(logger_fp);
}

static void write_logger_summary(void)
{
    FILE *sf = fopen(logger_summary_path, "w");
    if (!sf) return;

    fprintf(sf, "RG405V stick logger summary\n");
    fprintf(sf, "date=%s\n", logger_stamp);
    fprintf(sf, "device=%s\n",
            (joy && SDL_JoystickName(joy)) ? SDL_JoystickName(joy) : "unknown");
    fprintf(sf, "log=%s\n", logger_path);
    fprintf(sf, "status=%s\n\n", logger_complete ? "COMPLETE" : "ABORTED");
    fprintf(sf, "Raw joystick axes: a0/a1 = left X/Y, a2/a3 = right X/Y.\n");
    fprintf(sf, "Values are raw SDL joystick values (-32768..32767).\n\n");

    if (stat_count[LOG_BASELINE_IDX] > 0) {
        fprintf(sf, "BASELINE (centered, %d samples)\n",
                stat_count[LOG_BASELINE_IDX]);
        for (int a = 0; a < 4; a++) {
            double mean = (double)stat_sum[LOG_BASELINE_IDX][a] /
                          (double)stat_count[LOG_BASELINE_IDX];
            fprintf(sf, "  a%d min=%d max=%d mean=%.1f range=%d\n", a,
                    stat_min[LOG_BASELINE_IDX][a],
                    stat_max[LOG_BASELINE_IDX][a], mean,
                    stat_max[LOG_BASELINE_IDX][a] - stat_min[LOG_BASELINE_IDX][a]);
        }
        fprintf(sf, "\n");
    }

    for (int gi = 0; gi < LOG_MAX_GESTURES; gi++) {
        const LogGesture *g = &log_gestures[gi];
        if (stat_count[gi] == 0) {
            fprintf(sf, "%s: FAILED (%s)\n", g->name,
                    logger_failed[gi] ? "marked with A" : "no samples");
            continue;
        }

        int req = g->axis;
        int req_range = stat_max[gi][req] - stat_min[gi][req];
        fprintf(sf, "%s: %d samples%s\n", g->name, stat_count[gi],
                logger_released_gesture[gi] ? " (released early)" : "");

        for (int a = 0; a < 4; a++) {
            double mean = (double)stat_sum[gi][a] / (double)stat_count[gi];
            fprintf(sf, "  a%d min=%d max=%d mean=%.1f range=%d\n", a,
                    stat_min[gi][a], stat_max[gi][a], mean,
                    stat_max[gi][a] - stat_min[gi][a]);
        }
        fprintf(sf, "  requested a%d range=%d\n", req, req_range);
        for (int a = 0; a < 4; a++) {
            if (a == req) continue;
            int r = stat_max[gi][a] - stat_min[gi][a];
            double pct = req_range > 0 ? 100.0 * (double)r / (double)req_range : 0.0;
            fprintf(sf, "  cross-talk a%d: range=%d (%.1f%% of requested a%d)\n",
                    a, r, pct, req);
        }
        fprintf(sf, "\n");
    }
    fclose(sf);
}

static void finish_logger(int complete)
{
    if (logger_finished) return;
    logger_complete = complete;
    logger_finished = 1;
    if (logger_fp) {
        fflush(logger_fp);
        fclose(logger_fp);
        logger_fp = NULL;
    }
    write_logger_summary();
}

static void start_logger(void)
{
    if (mode == MODE_LOGGER) return;

    make_log_paths();
    logger_fp = fopen(logger_path, "w");
    if (!logger_fp) {
        snprintf(logger_path, sizeof(logger_path), "/tmp/sticklog-%s.csv", logger_stamp);
        snprintf(logger_summary_path, sizeof(logger_summary_path),
                 "/tmp/sticklog-%s-summary.txt", logger_stamp);
        logger_fp = fopen(logger_path, "w");
    }

    logger_start = SDL_GetTicks();
    logger_phase = LP_BASELINE;
    logger_index = -1;
    logger_need_center = 1;
    logger_sample_idx = 0;
    logger_released = 0;
    logger_complete = 0;
    logger_finished = 0;
    memset(logger_failed, 0, sizeof(logger_failed));
    memset(logger_released_gesture, 0, sizeof(logger_released_gesture));
    memset(stat_count, 0, sizeof(stat_count));
    for (int i = 0; i < LOG_STATS_N; i++) {
        for (int a = 0; a < 4; a++) {
            stat_min[i][a] = 32767;
            stat_max[i][a] = -32768;
            stat_sum[i][a] = 0;
        }
    }
    logger_phase_start = logger_start;
    logger_last_sample = logger_start;
    a_prev = button_down(a_btn);
    b_prev = button_down(b_btn);
    write_logger_header();
    mode = MODE_LOGGER;
    y_hold_ms = 0;
}

static void stop_logger(void)
{
    if (mode != MODE_LOGGER) return;
    finish_logger(0);
    mode = MODE_TEST;
    y_hold_ms = 0;
}

static void advance_gesture(void)
{
    logger_index++;
    logger_sample_idx = 0;
    logger_released = 0;
    logger_need_center = 1;
    if (logger_index >= LOG_MAX_GESTURES) {
        logger_phase = LP_DONE;
        finish_logger(1);
    } else {
        logger_phase = LP_WAIT;
        logger_phase_start = SDL_GetTicks();
    }
}

static void handle_logger_buttons(void)
{
    int a = button_down(a_btn);
    int b = button_down(b_btn);

    if (a && !a_prev) {
        if (logger_phase == LP_WAIT || logger_phase == LP_FAIL) {
            if (logger_index >= 0 && logger_index < LOG_MAX_GESTURES) {
                logger_failed[logger_index] = 1;
                log_fail_event(logger_index);
            }
            advance_gesture();
        } else if (logger_phase == LP_DONE) {
            stop_logger();
        }
    }
    if (b && !b_prev) stop_logger();

    a_prev = a;
    b_prev = b;
}

static void update_logger(void)
{
    if (mode != MODE_LOGGER) return;

    Uint32 now = SDL_GetTicks();

    switch (logger_phase) {
    case LP_BASELINE:
        if (now - logger_last_sample >= LOG_SAMPLE_MS) {
            log_sample("baseline", "CENTER", LOG_BASELINE_IDX);
            logger_last_sample = now;
        }
        if (now - logger_phase_start >= LOG_BASELINE_MS) {
            logger_index = 0;
            logger_phase = LP_WAIT;
            logger_need_center = 1;
            logger_sample_idx = 0;
            logger_phase_start = now;
            logger_last_sample = now;
        }
        break;

    case LP_WAIT: {
        int gi = logger_index;
        if (gi < 0 || gi >= LOG_MAX_GESTURES) { logger_phase = LP_DONE; finish_logger(0); break; }
        int v = axis_value(log_gestures[gi].axis);

        if (logger_need_center) {
            if (abs(v) < LOG_CENTER_THRESHOLD) {
                logger_need_center = 0;
                logger_phase_start = now;
            }
            break;
        }

        if (v * log_gestures[gi].sign >= LOG_AXIS_THRESHOLD) {
            logger_phase = LP_CAPTURE;
            logger_phase_start = now;
            logger_last_sample = now;
            logger_sample_idx = 0;
            logger_released = 0;
        } else if (now - logger_phase_start >= LOG_WAIT_MS) {
            logger_phase = LP_FAIL;
        }
        break;
    }

    case LP_CAPTURE: {
        int gi = logger_index;
        if (gi < 0 || gi >= LOG_MAX_GESTURES) { logger_phase = LP_DONE; finish_logger(0); break; }

        if (now - logger_last_sample >= LOG_SAMPLE_MS) {
            log_sample("capture", log_gestures[gi].name, gi);
            logger_last_sample = now;
        }

        int v = axis_value(log_gestures[gi].axis);
        if (v * log_gestures[gi].sign < LOG_RELEASE_THRESHOLD) {
            logger_released = 1;
            logger_released_gesture[gi] = 1;
        }

        if (now - logger_phase_start >= LOG_CAPTURE_MS) {
            advance_gesture();
        }
        break;
    }

    case LP_FAIL: {
        int gi = logger_index;
        if (gi < 0 || gi >= LOG_MAX_GESTURES) { logger_phase = LP_DONE; finish_logger(0); break; }
        int v = axis_value(log_gestures[gi].axis);
        if (v * log_gestures[gi].sign >= LOG_AXIS_THRESHOLD) {
            logger_phase = LP_CAPTURE;
            logger_phase_start = now;
            logger_last_sample = now;
            logger_sample_idx = 0;
            logger_released = 0;
        }
        break;
    }

    case LP_DONE:
    default:
        break;
    }
}

static void update_controls(void)
{
    Uint32 now = SDL_GetTicks();
    Uint32 dt = now - last_tick;
    last_tick = now;
    if (dt > 100) dt = 100;

    if (!joy) {
        combo_ms = 0;
        y_hold_ms = 0;
        y_latched = 0;
        a_prev = 0;
        b_prev = 0;
        return;
    }

    int held = button_down(start_btn) && button_down(select_btn);
    if (held) combo_ms += dt; else combo_ms = 0;

    int y = button_down(y_btn);
    if (y) {
        if (!y_latched) {
            y_hold_ms += dt;
            if (y_hold_ms >= LOG_ARM_MS) {
                if (mode == MODE_TEST) start_logger();
                else stop_logger();
                y_hold_ms = 0;
                y_latched = 1;
            }
        }
    } else {
        y_hold_ms = 0;
        y_latched = 0;
    }

    if (mode == MODE_LOGGER) {
        handle_logger_buttons();
    } else {
        a_prev = button_down(a_btn);
        b_prev = button_down(b_btn);
    }
}

static void render_logger(void)
{
    fill_rect(0, 0, W, 52, C_PANEL);
    draw_text(font_big, 10, 8, "RG405V STICK LOGGER", C_TEXT);
    draw_text(font_small, 10, 34, "Y hold 5s to STOP", C_YELLOW);
    if (y_hold_ms > 0)
        draw_progress(430, 32, 180, 10, (float)y_hold_ms / (float)LOG_ARM_MS, C_RED);
    else
        draw_text(font_small, 430, 34, "A=skip  B=abort", C_DIM);

    char buf[256];
    int y = 64;

    if (logger_phase == LP_BASELINE) {
        draw_text(font_big, 24, y, "CENTER BOTH STICKS", C_TEXT);
        draw_text(font_small, 24, y + 28,
                  "release sticks and buttons; capturing neutral...", C_DIM);
        draw_progress(24, y + 50, 400, 12,
                      (float)(SDL_GetTicks() - logger_phase_start) /
                      (float)LOG_BASELINE_MS, C_BLUE);
    } else if (logger_phase == LP_WAIT) {
        const LogGesture *g = &log_gestures[logger_index];
        snprintf(buf, sizeof(buf), "GESTURE %d/%d:  %s",
                 logger_index + 1, LOG_MAX_GESTURES, g->name);
        draw_text(font_big, 24, y, buf, C_TEXT);
        if (logger_need_center)
            draw_text(font_small, 24, y + 28,
                      "release the stick to center, then hold the direction", C_YELLOW);
        else
            draw_text(font_small, 24, y + 28,
                      "hold for 3 seconds   A = not registered   B = abort", C_DIM);
        draw_progress(24, y + 50, 400, 12,
                      logger_need_center ? 0.0f :
                      (float)(SDL_GetTicks() - logger_phase_start) /
                      (float)LOG_WAIT_MS, C_YELLOW);
    } else if (logger_phase == LP_CAPTURE) {
        const LogGesture *g = &log_gestures[logger_index];
        snprintf(buf, sizeof(buf), "CAPTURING %s", g->name);
        draw_text(font_big, 24, y, buf, C_PRESS);
        draw_text(font_small, 24, y + 28,
                  logger_released ? "released early - keep holding!" :
                  "HOLD the direction ...",
                  logger_released ? C_RED : C_DIM);
        draw_progress(24, y + 50, 400, 12,
                      (float)(SDL_GetTicks() - logger_phase_start) /
                      (float)LOG_CAPTURE_MS, C_PRESS);
    } else if (logger_phase == LP_FAIL) {
        draw_text(font_big, 24, y, "NOT REGISTERED", C_RED);
        snprintf(buf, sizeof(buf), "%s did not reach the threshold.",
                 log_gestures[logger_index].name);
        draw_text(font_small, 24, y + 28, buf, C_TEXT);
        draw_text(font_small, 24, y + 46,
                  "A = mark failed/skip    B = abort    or move to retry", C_YELLOW);
        int v = axis_value(log_gestures[logger_index].axis);
        snprintf(buf, sizeof(buf), "axis a%d = %+d",
                 log_gestures[logger_index].axis, v);
        draw_text(font_small, 24, y + 64, buf, C_DIM);
    } else if (logger_phase == LP_DONE) {
        draw_text(font_big, 24, y, "LOGGER COMPLETE", C_PRESS);
        draw_text(font_small, 24, y + 28, "CSV log:", C_DIM);
        draw_text(font_small, 24, y + 44, logger_path, C_TEXT);
        draw_text(font_small, 24, y + 60, "Summary:", C_DIM);
        draw_text(font_small, 24, y + 76, logger_summary_path, C_TEXT);
        draw_text(font_small, 24, y + 96,
                  "A = back to tester    Y hold 5s = stop", C_YELLOW);
    }

    int by = 220;
    static const char *anames[4] = { "LX a0", "LY a1", "RX a2", "RY a3" };
    for (int a = 0; a < 4; a++) {
        int v = axis_value(a);
        snprintf(buf, sizeof(buf), "%s %+6d", anames[a], v);
        draw_text(font_small, 24, by, buf, C_DIM);
        int bx = 120, bw = 190;
        fill_rect(bx, by + 4, bw, 9, C_PANEL);
        SDL_SetRenderDrawColor(ren, C_LINE.r, C_LINE.g, C_LINE.b, C_LINE.a);
        SDL_RenderDrawLine(ren, bx + bw / 2, by + 2, bx + bw / 2, by + 15);
        int half = bw / 2;
        int len = (int)((float)abs(v) / 32767.0f * half);
        if (len > half) len = half;
        if (v >= 0) fill_rect(bx + half, by + 4, len, 9, C_PRESS);
        else fill_rect(bx + half - len, by + 4, len, 9, C_PRESS);
        by += 18;
    }

    draw_text(font_small, 40, 322, "LEFT", C_BLUE);
    draw_text(font_small, 180, 322, "RIGHT", C_BLUE);
    draw_stick(95, 380, 44, 0, 1);
    draw_stick(235, 380, 44, 2, 3);

    char pressed[160] = "pressed:";
    int plen = (int)strlen(pressed);
    for (int i = 0; i < num_btn && i < MAX_BTN && plen < 140; i++) {
        if (SDL_JoystickGetButton(joy, i)) {
            plen += snprintf(pressed + plen, sizeof(pressed) - plen,
                             " %s", btn_label[i]);
        }
    }
    if (plen == (int)strlen("pressed:"))
        snprintf(pressed, sizeof(pressed), "pressed: none");
    draw_text(font_small, 430, 150, pressed, C_DIM);

    if (y_hold_ms > 0) {
        draw_text(font_small, 430, 430, "STOPPING in...", C_RED);
        draw_progress(430, 448, 180, 10,
                      (float)y_hold_ms / (float)LOG_ARM_MS, C_RED);
    } else {
        draw_text(font_small, 430, 430, "Y hold 5s = stop", C_DIM);
    }
}

static void render(void)
{
    SDL_SetRenderDrawColor(ren, C_BG.r, C_BG.g, C_BG.b, C_BG.a);
    SDL_RenderClear(ren);

    if (mode == MODE_LOGGER) {
        render_logger();
        return;
    }

    fill_rect(0, 0, W, 52, C_PANEL);
    draw_text(font_big, 10, 8, "RG405V STICK LOGGER", C_TEXT);
    draw_text(font_small, 10, 34, "press every button / move both sticks", C_DIM);
    draw_text(font_small, 300, 34, "hold Y 5s: LOGGER", C_YELLOW);
    if (y_hold_ms > 0)
        draw_progress(300, 50, 180, 6,
                      (float)y_hold_ms / (float)LOG_ARM_MS, C_YELLOW);

    /* Exit combo progress (combo_ms is updated in update_controls). */
    if (joy) {
        int held = (start_btn < num_btn && SDL_JoystickGetButton(joy, start_btn)) &&
                   (select_btn < num_btn && SDL_JoystickGetButton(joy, select_btn));
        if (held) {
            draw_text(font_small, 430, 8, "EXIT", C_RED);
            fill_rect(430, 28, 200, 12, C_PANEL);
            outline_rect(430, 28, 200, 12, C_LINE);
            int fill = (int)(200.0f * (float)combo_ms / 2000.0f);
            if (fill > 200) fill = 200;
            fill_rect(430, 28, fill, 12, C_RED);
        } else {
            draw_text(font_small, 400, 8, "hold START+SELECT to exit", C_DIM);
        }
    }

    if (!joy) {
        draw_text(font_big, 150, 200, "NO JOYSTICK FOUND", C_RED);
        draw_text(font_small, 190, 240, "plug a pad / press a button", C_DIM);
        return;
    }

    /* Sticks. */
    draw_stick(95, 155, 56, 0, 1);
    draw_stick(235, 155, 56, 2, 3);
    draw_text(font_small, 40, 102, "LEFT", C_BLUE);
    draw_text(font_small, 180, 102, "RIGHT", C_BLUE);

    /* Hat / dpad. */
    if (num_hat > 0) {
        Uint8 h = SDL_JoystickGetHat(joy, 0);
        int cx = 375, cy = 155;
        circle(cx, cy, 48, C_LINE);
        if (h & SDL_HAT_UP)    { fill_rect(cx - 12, cy - 46, 24, 22, C_PRESS); }
        if (h & SDL_HAT_DOWN)  { fill_rect(cx - 12, cy + 24, 24, 22, C_PRESS); }
        if (h & SDL_HAT_LEFT)  { fill_rect(cx - 46, cy - 12, 22, 24, C_PRESS); }
        if (h & SDL_HAT_RIGHT) { fill_rect(cx + 24, cy - 12, 22, 24, C_PRESS); }
        draw_text(font_small, cx - 22, cy + 54, "HAT", C_DIM);
    }

    /* Buttons: 3 columns on the right. */
    int cols = 3, cellw = 92, cellh = 34, x0 = 430, y0 = 96;
    int rows = (num_btn + cols - 1) / cols;
    if (rows > 8) rows = 8;
    for (int i = 0; i < num_btn; i++) {
        int x = x0 + (i % cols) * cellw;
        int y = y0 + (i / cols) * cellh;
        if (y + cellh > 360) break;
        int pressed = SDL_JoystickGetButton(joy, i);
        if (pressed) tested_btn[i] = 1;
        SDL_Color bg = pressed ? C_PRESS : (tested_btn[i] ? C_TESTED : C_PANEL);
        fill_rect(x, y, cellw - 6, cellh - 6, bg);
        outline_rect(x, y, cellw - 6, cellh - 6, C_LINE);
        char buf[32];
        snprintf(buf, sizeof(buf), "%.15s", btn_label[i]);
        draw_text(font_small, x + 5, y + 4, buf,
                  pressed ? C_BG : (tested_btn[i] ? C_TEXT : C_DIM));
        snprintf(buf, sizeof(buf), "b%d", i);
        draw_text(font_small, x + 52, y + 4, buf, C_DIM);
    }
    draw_text(font_small, x0, y0 + rows * cellh + 6, "buttons", C_DIM);

    /* Axes bars. */
    int y = 392;
    for (int a = 0; a < num_axis && y < H - 12; a++, y += 17) {
        int v = SDL_JoystickGetAxis(joy, a);
        if (v > 2000 || v < -2000) tested_axis[a] = 1;
        char buf[32];
        snprintf(buf, sizeof(buf), "a%-2d %+6d", a, v);
        draw_text(font_small, 10, y, buf, C_DIM);
        int bx = 110, bw = 180;
        fill_rect(bx, y + 4, bw, 9, C_PANEL);
        SDL_SetRenderDrawColor(ren, C_LINE.r, C_LINE.g, C_LINE.b, C_LINE.a);
        SDL_RenderDrawLine(ren, bx + bw / 2, y + 2, bx + bw / 2, y + 15);
        int half = bw / 2;
        int len = (int)((float)abs(v) / 32767.0f * half);
        if (v >= 0) fill_rect(bx + half, y + 4, len, 9, C_PRESS);
        else        fill_rect(bx + half - len, y + 4, len, 9, C_PRESS);
    }

    /* Summary: tested and missing. */
    int tb = 0, ta = 0;
    for (int i = 0; i < num_btn; i++) tb += tested_btn[i] ? 1 : 0;
    for (int i = 0; i < num_axis; i++) ta += tested_axis[i] ? 1 : 0;
    char buf[96];
    snprintf(buf, sizeof(buf), "TESTED  buttons %d/%d   axes %d/%d", tb, num_btn, ta, num_axis);
    draw_text(font_small, 310, 392, buf, tb == num_btn && ta == num_axis ? C_PRESS : C_TEXT);

    char missing[256] = "MISSING: ";
    int mlen = (int)strlen(missing);
    for (int i = 0; i < num_btn && mlen < 200; i++) {
        if (!tested_btn[i]) {
            mlen += snprintf(missing + mlen, sizeof(missing) - mlen, "%s ", btn_label[i]);
        }
    }
    for (int i = 0; i < num_axis && mlen < 200; i++) {
        if (!tested_axis[i]) {
            mlen += snprintf(missing + mlen, sizeof(missing) - mlen, "a%d ", i);
        }
    }
    if (mlen == (int)strlen("MISSING: "))
        snprintf(missing, sizeof(missing), "MISSING: none - everything tested");
    draw_text(font_small, 310, 412, missing, C_YELLOW);
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    TTF_Init();

    Uint32 flags = SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_Window *win = SDL_CreateWindow("RG405V Stick Logger",
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       W, H, flags);
    if (!win) win = SDL_CreateWindow("RG405V Stick Logger", 0, 0, W, H, 0);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        return 1;
    }
    SDL_RenderSetLogicalSize(ren, W, H);
    SDL_ShowCursor(SDL_DISABLE);

    const char *fonts[] = {
        "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf",
        NULL
    };
    for (int i = 0; fonts[i] && !font_small; i++) {
        font_small = TTF_OpenFont(fonts[i], 14);
        if (font_small) font_big = TTF_OpenFont(fonts[i], 22);
    }

    open_pad();
    last_tick = SDL_GetTicks();

    int running = 1;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_KEYDOWN &&
                     (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_q))
                running = 0;
            else if (e.type == SDL_JOYDEVICEADDED && !joy)
                open_pad();
        }
        if (!joy) open_pad();
        SDL_JoystickUpdate();
        update_controls();
        if (mode == MODE_LOGGER) update_logger();
        render();
        SDL_RenderPresent(ren);
        if (combo_ms >= 2000) running = 0;
        SDL_Delay(16);
    }

    if (mode == MODE_LOGGER) stop_logger();

    if (ctrl) SDL_GameControllerClose(ctrl);
    if (joy) SDL_JoystickClose(joy);
    if (font_small) TTF_CloseFont(font_small);
    if (font_big) TTF_CloseFont(font_big);
    TTF_Quit();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
