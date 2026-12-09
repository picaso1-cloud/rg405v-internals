// RG405V pad tester: visual SDL2 gamepad/joystick tester.
//
// - Draws every joystick button (with the GameController name when mapped),
//   both sticks, all axes and the hat.
// - Marks each control once it has been pressed/moved, and lists what is
//   still untested, so missing buttons are obvious.
// - Exit: hold START+SELECT for ~2 s (also Esc / Q on a keyboard, or close).
//
// Build: see build.sh in this directory.  No font is required: if SDL_ttf or
// a TTF is not found the shapes still work.

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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

static void render(void)
{
    SDL_SetRenderDrawColor(ren, C_BG.r, C_BG.g, C_BG.b, C_BG.a);
    SDL_RenderClear(ren);

    fill_rect(0, 0, W, 52, C_PANEL);
    draw_text(font_big, 10, 8, "RG405V PAD TESTER", C_TEXT);
    draw_text(font_small, 10, 34, "press every button / move both sticks", C_DIM);

    /* Exit combo progress. */
    if (joy) {
        int held = (start_btn < num_btn && SDL_JoystickGetButton(joy, start_btn)) &&
                   (select_btn < num_btn && SDL_JoystickGetButton(joy, select_btn));
        Uint32 now = SDL_GetTicks();
        Uint32 dt = now - last_tick;
        last_tick = now;
        if (held) combo_ms += dt; else combo_ms = 0;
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
    } else {
        last_tick = SDL_GetTicks();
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
        snprintf(buf, sizeof(buf), "%s", btn_label[i]);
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
    SDL_Window *win = SDL_CreateWindow("RG405V Pad Tester",
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       W, H, flags);
    if (!win) win = SDL_CreateWindow("RG405V Pad Tester", 0, 0, W, H, 0);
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
        render();
        SDL_RenderPresent(ren);
        if (combo_ms >= 2000) running = 0;
        SDL_Delay(16);
    }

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
