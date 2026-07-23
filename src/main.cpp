#include "lvgl.h"
#include "lvgl/drivers/wayland/lv_wayland.h"
#include "src/draw/nanovg/lv_draw_nanovg.h"
#include "lv_html.h"
#include "litehtml.h"

/* mquickjs.h has no extern "C" guards; wrap it for C++ linkage. */
extern "C" {
#include "mquickjs.h"
}

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cmath>
#include <thread>
#include <chrono>
#include <ctime>
#include <string>

extern const JSSTDLibraryDef js_stdlib;

/* ------------------------------------------------------------------ */
/* Asset loading                                                       */
/* ------------------------------------------------------------------ */

static char * slurp_file(const char * path)
{
    FILE * f = fopen(path, "rb");
    if(!f) return nullptr;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char * buf = (char *)malloc((size_t)sz + 1);
    if(!buf) { fclose(f); return nullptr; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

/* Replace all occurrences of `from` with `to`. Caller frees result. */
static char * str_replace(const char * src, const char * from, const char * to)
{
    size_t from_len = strlen(from);
    size_t to_len   = strlen(to);
    size_t src_len  = strlen(src);

    size_t count = 0;
    const char * p = src;
    while((p = strstr(p, from)) != nullptr) { count++; p += from_len; }

    size_t new_len = src_len + count * (to_len - from_len);
    char * dst = (char *)malloc(new_len + 1);

    char * q = dst;
    p = src;
    while(*p) {
        if(strncmp(p, from, from_len) == 0) {
            memcpy(q, to, to_len);
            q += to_len;
            p += from_len;
        } else {
            *q++ = *p++;
        }
    }
    *q = '\0';
    return dst;
}

/* Run several replacements in sequence on a heap string. */
static char * str_replace_multi(const char * src, ...)
{
    char * cur = strdup(src);
    va_list ap;
    va_start(ap, src);
    for(;;) {
        const char * from = va_arg(ap, const char *);
        if(!from) break;
        const char * to   = va_arg(ap, const char *);
        char * next = str_replace(cur, from, to ? to : "");
        free(cur);
        cur = next;
    }
    va_end(ap);
    return cur;
}

/* ------------------------------------------------------------------ */
/* MQuickJS integration                                               */
/* ------------------------------------------------------------------ */

static uint8_t js_heap[256 * 1024];
static JSContext * g_js_ctx = nullptr;

static void js_init(void)
{
    g_js_ctx = JS_NewContext(js_heap, sizeof(js_heap), &js_stdlib);
    if(!g_js_ctx) return;

    char * src = slurp_file("app.js");
    if(!src) return;
    JSValue ret = JS_Eval(g_js_ctx, src, strlen(src), "<app.js>", JS_EVAL_REPL);
    free(src);
    if(JS_HasException(g_js_ctx)) {
        JSValue exc = JS_GetException(g_js_ctx);
        const char * msg = JS_ToCString(g_js_ctx, exc, nullptr);
        LV_LOG_ERROR("JS error in app.js: %s", msg ? msg : "?");
    }
}

/* Call a global JS function. With `argc` string args (NULL-terminated). */
static bool js_call(const char * fn_name, int argc, const char ** argv)
{
    if(!g_js_ctx) return false;
    /* Build "fn_name('a','b',...);" as a one-line script. */
    char expr[512];
    int n = snprintf(expr, sizeof(expr), "%s(", fn_name);
    for(int i = 0; i < argc && n < (int)sizeof(expr) - 4; i++) {
        n += snprintf(expr + n, sizeof(expr) - n, "%s'%s'",
                      i ? "," : "", argv[i] ? argv[i] : "");
    }
    n += snprintf(expr + n, sizeof(expr) - n, ");");
    (void)n;

    JSValue ret = JS_Eval(g_js_ctx, expr, strlen(expr), "<js_call>", JS_EVAL_REPL);
    (void)ret;
    if(JS_HasException(g_js_ctx)) {
        JSValue exc = JS_GetException(g_js_ctx);
        const char * msg = JS_ToCString(g_js_ctx, exc, nullptr);
        LV_LOG_ERROR("JS error calling %s: %s", fn_name, msg ? msg : "?");
        return false;
    }
    return true;
}

static void js_pump(void)
{
    if(!g_js_ctx) return;
    JS_GC(g_js_ctx);
}

/* ------------------------------------------------------------------ */
/* Quit flag + HTML template + tick state                             */
/* ------------------------------------------------------------------ */

static volatile bool g_should_exit  = false;
static volatile bool g_html_dirty   = false;
static char *        g_html_tpl     = nullptr;
static lv_obj_t *    g_html_widget  = nullptr;

/* Live state pushed into the DOM every ~1 s. */
static struct {
    int   progress;       /* 0..100, sine-wave */
    int   fps;            /* frames / sec */
    int   timer_sec;      /* uptime seconds */
    int   click_count;    /* total mybtn clicks */
    int   cpu_x10;        /* CPU% * 10, integer (avoids floating rebuilds) */
    int   gpu_x10;        /* GPU% * 10 (devfreq / debugfs, often N/A on lima) */
    bool  gpu_ok;         /* false if no devfreq / debugfs path available */
    int   frame_us;       /* avg µs per compositor ack (GPU+vblank+queue) */
    const char * last_btn;  /* last pressed button id */
    /* For CPU delta calc. */
    uint64_t prev_idle, prev_total;
    /* For FPS / frame-time calc. */
    uint32_t last_tick_ms;
    uint32_t frame_count;
    uint64_t frame_ns_sum;    /* µs sum since last tick */
    uint64_t last_vsync_us;   /* last frame_done timestamp for Δ calc */
    /* GPU sysfs path — discovered on first success, cached. */
    char gpu_path[128];
    bool gpu_path_known;
} g_st;

/* ------------------------------------------------------------------ */
/* Board stats: CPU / GPU                                               */
/* ------------------------------------------------------------------ */

static int read_cpu_pct(float * out_pct)
{
    FILE * f = fopen("/proc/stat", "r");
    if(!f) return -1;
    char line[512];
    uint64_t user=0, nice=0, sys=0, idle=0, iowait=0, irq=0, softirq=0, steal=0;
    if(!fgets(line, sizeof(line), f)) { fclose(f); return -1; }
    fclose(f);
    int n = sscanf(line, "cpu  %llu %llu %llu %llu %llu %llu %llu %llu",
                   (unsigned long long *)&user,
                   (unsigned long long *)&nice,
                   (unsigned long long *)&sys,
                   (unsigned long long *)&idle,
                   (unsigned long long *)&iowait,
                   (unsigned long long *)&irq,
                   (unsigned long long *)&softirq,
                   (unsigned long long *)&steal);
    if(n < 4) return -1;

    uint64_t total = user + nice + sys + idle + iowait + irq + softirq + steal;
    uint64_t idle_total = idle + iowait;

    if(g_st.prev_total != 0 && total > g_st.prev_total) {
        uint64_t d_total = total - g_st.prev_total;
        uint64_t d_idle  = idle_total - g_st.prev_idle;
        if(d_total > 0) {
            *out_pct = 100.0f * (float)(d_total - d_idle) / (float)d_total;
        }
    }
    g_st.prev_total = total;
    g_st.prev_idle  = idle_total;
    return 0;
}

static int read_gpu_pct(float * out_pct)
{
    const char * paths[] = {
        "/sys/class/devfreq/sunxi-gpu/load",
        "/sys/class/devfreq/1c40000.gpu/load",
        "/sys/class/devfreq/mali0/load",
        "/sys/kernel/debug/mali/utilization",
        nullptr
    };

    /* If we already discovered a working path, use it. */
    if(g_st.gpu_path_known) {
        FILE * f = fopen(g_st.gpu_path, "r");
        if(f) {
            char buf[64];
            if(fgets(buf, sizeof(buf), f)) {
                float v = 0;
                if(sscanf(buf, "%f", &v) == 1) {
                    *out_pct = v;
                    fclose(f);
                    return 0;
                }
            }
            fclose(f);
        }
        /* Path disappeared — fall through and re-probe. */
        g_st.gpu_path_known = false;
    }

    for(int i = 0; paths[i]; i++) {
        FILE * f = fopen(paths[i], "r");
        if(!f) continue;
        char buf[64];
        if(fgets(buf, sizeof(buf), f)) {
            float v = 0;
            if(sscanf(buf, "%f", &v) == 1) {
                *out_pct = v;
                snprintf(g_st.gpu_path, sizeof(g_st.gpu_path), "%s", paths[i]);
                g_st.gpu_path_known = true;
                fclose(f);
                return 0;
            }
        }
        fclose(f);
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* DOM event → JS                                                      */
/* ------------------------------------------------------------------ */

static bool on_html_click(lv_obj_t * html, const litehtml::element::ptr & el)
{
    if(!el) return false;
    const char * tag = el->get_tagName();
    const char * id  = el->get_attr("id");
    LV_LOG_USER("click: tag=%s id=%s", tag ? tag : "?", id ? id : "");

    if(tag && strcmp(tag, "button") == 0) {
        if(id && strcmp(id, "closebtn") == 0) {
            g_should_exit = true;
            return true;
        }
        if(id && strcmp(id, "mybtn") == 0) {
            g_st.click_count++;
        }
        if(id) {
            const char * argv[1] = { id };
            js_call("on_button_click", 1, argv);
            g_st.last_btn = id;     /* remembered until next tick */
        }
        g_html_dirty = true;
        return true;
    }
    return false;
}

static void flush_pending_rebuild(void)
{
    if(!g_html_dirty || !g_html_widget || !g_html_tpl) return;

    char prog_s[16], fps_s[16], tim_s[16], cnt_s[16], cpu_s[16], gpu_s[16], frame_s[16];
    snprintf(prog_s, sizeof(prog_s), "%d",  g_st.progress);
    snprintf(fps_s,  sizeof(fps_s),  "%d",  g_st.fps);
    snprintf(tim_s,  sizeof(tim_s),  "%d",  g_st.timer_sec);
    snprintf(cnt_s,  sizeof(cnt_s),  "%d",  g_st.click_count);
    /* CPU/GPU stored as %*10 so 1-decimal display changes only when 0.1% changes. */
    snprintf(cpu_s,  sizeof(cpu_s),  "%.1f", g_st.cpu_x10 / 10.0f);
    if(g_st.gpu_ok)
        snprintf(gpu_s,  sizeof(gpu_s),  "%.1f", g_st.gpu_x10 / 10.0f);
    else
        snprintf(gpu_s,  sizeof(gpu_s),  "%s", "N/A");
    snprintf(frame_s, sizeof(frame_s), "%d",   g_st.frame_us);

    char * new_html = str_replace_multi(g_html_tpl,
        "__PROGRESS__", prog_s,
        "__FPS__",      fps_s,
        "__TIMER__",    tim_s,
        "__COUNT__",    cnt_s,
        "__CPU__",      cpu_s,
        "__GPU__",      gpu_s,
        "__FRAME__",    frame_s,
        "__LASTBTN__",  g_st.last_btn ? g_st.last_btn : "—",
        nullptr);
    if(new_html) {
        lv_html_set_text(g_html_widget, new_html);
        free(new_html);
    }
    g_html_dirty = false;
}

/* LVGL event: vsync / frame done. Triggered from frame_done callback in
   lv_wayland_backend_{shm,egl,g2d}.c — fires once per compositor ack. We
   sum the µs between successive done callbacks to derive per-frame time
   (which includes GPU work + vblank wait + queue submission). */
static uint32_t now_ms(void);   /* fwd-decl: defined below */
static void vsync_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    uint64_t now_us = (uint64_t)now_ms() * 1000ULL;
    if(g_st.last_vsync_us != 0) {
        uint64_t dt = now_us - g_st.last_vsync_us;
        /* Accept anything up to 2 s gap (= rebuild pauses). Reject
           bigger gaps (clock glitch / app paused). */
        if(dt < 2000000ULL) {
            g_st.frame_ns_sum += dt * 1000ULL;
            g_st.frame_count++;
        }
    }
    g_st.last_vsync_us = now_us;
}

/* ------------------------------------------------------------------ */
/* LVGL event handlers                                                 */
/* ------------------------------------------------------------------ */

static void html_pressed_cb(lv_event_t * e)
{
    lv_obj_t * obj = (lv_obj_t *)lv_event_get_target(e);
    lv_indev_t * indev = lv_indev_active();
    if(!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    lv_coord_t wx = p.x - lv_obj_get_x(obj);
    lv_coord_t wy = p.y - lv_obj_get_y(obj);
    lv_html_mouse_down(obj, wx, wy);
}
static void html_released_cb(lv_event_t * e)
{
    lv_obj_t * obj = (lv_obj_t *)lv_event_get_target(e);
    lv_indev_t * indev = lv_indev_active();
    if(!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    lv_coord_t wx = p.x - lv_obj_get_x(obj);
    lv_coord_t wy = p.y - lv_obj_get_y(obj);
    lv_html_mouse_up(obj, wx, wy);
}

static void key_cb(lv_event_t * e)
{
    if(lv_event_get_code(e) == LV_EVENT_KEY &&
       lv_event_get_key(e) == LV_KEY_ESC) {
        LV_LOG_USER("ESC pressed → quitting");
        g_should_exit = true;
    }
}
static void display_delete_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    LV_LOG_USER("window close → quitting");
    g_should_exit = true;
}

/* ------------------------------------------------------------------ */
/* Ticker                                                              */
/* ------------------------------------------------------------------ */

static uint32_t now_ms(void)
{
    return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void tick_stats(void)
{
    uint32_t t = now_ms();
    g_st.frame_count++;

    /* Update every ~1 s — keeps CPU low while staying responsive. */
    if(g_st.last_tick_ms == 0) {
        g_st.last_tick_ms = t;
        return;
    }
    if(t - g_st.last_tick_ms < 1000) return;

    uint32_t dt = t - g_st.last_tick_ms;
    g_st.timer_sec = (int)(t / 1000);
    /* FPS: total frames / uptime seconds. */
    g_st.fps = (int)((uint64_t)g_st.frame_count * 1000 / dt);

    /* Avg compositor-frame time across the same window. Captured by vsync_cb
       from frame_done callback (= commit-to-ack latency). */
    g_st.frame_us = g_st.frame_count > 0
                    ? (int)(g_st.frame_ns_sum / g_st.frame_count / 1000)
                    : 0;

    /* Log once per second. sys=system-wide CPU%, gpu=per-GPU or NA,
       frame_us=avg compositor frame latency (proxy for GPU+vblank). */
    if(g_st.gpu_ok) {
        printf("[tick] uptime=%ds  fps=%d  sys_cpu=%.1f%%  gpu=%.1f%%  frame=%dus\n",
               g_st.timer_sec, g_st.fps, g_st.cpu_x10 / 10.0f,
               g_st.gpu_x10 / 10.0f, g_st.frame_us);
    } else {
        printf("[tick] uptime=%ds  fps=%d  sys_cpu=%.1f%%  gpu=NA(mali/lima)  frame=%dus\n",
               g_st.timer_sec, g_st.fps, g_st.cpu_x10 / 10.0f, g_st.frame_us);
    }
    fflush(stdout);

    /* Progress bar: sine wave 0..100, period 4 s. */
    float phase = (t % 4000) / 4000.0f * 6.2831853f;
    int new_progress = (int)((1.0f - cosf(phase)) * 50.0f + 0.5f);

    /* CPU / GPU samples. */
    float cpu = 0, gpu = 0;
    read_cpu_pct(&cpu);
    bool gpu_ok = (read_gpu_pct(&gpu) == 0);
    int cpu_x10 = (int)(cpu * 10.0f + 0.5f);
    int gpu_x10 = gpu_ok ? (int)(gpu * 10.0f + 0.5f) : -1;

    g_st.frame_count = 0;
    g_st.frame_ns_sum = 0;
    g_st.last_tick_ms = t;
    g_st.progress = new_progress;
    g_st.cpu_x10 = cpu_x10;
    g_st.gpu_x10 = gpu_x10;
    g_st.gpu_ok = gpu_ok;

    g_html_dirty = true;
}

/* ------------------------------------------------------------------ */
/* main                                                               */
/* ------------------------------------------------------------------ */

int main(void)
{
    /* Make stdout line-buffered (or unbuffered) so fps logs are visible
       immediately even when stdout is redirected to a file. */
    setvbuf(stdout, nullptr, _IOLBF, 0);

    lv_init();
    lv_display_t * disp = lv_wayland_window_create(800, 480,
                                (char *)"litehtml + LVGL (NanoVG)", NULL);
    if(!disp) return 1;
    lv_display_add_event_cb(disp, display_delete_cb, LV_EVENT_DELETE, NULL);

    js_init();

    lv_obj_t * html = lv_html_create(lv_screen_active());
    g_html_widget = html;
    lv_obj_set_size(html, 800, 480);

    g_html_tpl = slurp_file("sample.html");
    if(!g_html_tpl) { fprintf(stderr, "no sample.html\n"); return 1; }
    char * first_html = str_replace_multi(g_html_tpl,
        "__PROGRESS__", "0",
        "__FPS__",      "0",
        "__TIMER__",    "0",
        "__COUNT__",    "0",
        "__CPU__",      "0.0",
        "__GPU__",      "0.0",
        "__LASTBTN__",  "—",
        nullptr);
    lv_html_set_text(html, first_html);
    free(first_html);

    LVGLDocumentContainer::click_callback_t cb =
        [html](const litehtml::element::ptr & el) { return on_html_click(html, el); };
    lv_html_set_on_click(html, cb);

    lv_obj_add_flag(html, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(html, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_add_event_cb(html, html_pressed_cb,  LV_EVENT_PRESSED,  NULL);
    lv_obj_add_event_cb(html, html_released_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(html, key_cb,           LV_EVENT_KEY,      NULL);
    lv_obj_add_event_cb(lv_screen_active(), key_cb, LV_EVENT_KEY, NULL);

    lv_group_t * g = lv_group_get_default();
    if(!g) g = lv_group_create();
    lv_group_set_default(g);
    lv_group_add_obj(g, html);
    lv_indev_t * kb = lv_wayland_get_keyboard(disp);
    if(kb) lv_indev_set_group(kb, g);

    /* Subscribe to LV_EVENT_VSYNC fired from the Wayland backend's frame_done
       callback (added in lv_wayland_backend_{shm,egl,g2d}.c). Used to
       measure per-frame compositor time = proxy for GPU+vblank duration. */
    if(lv_display_register_vsync_event(disp, vsync_cb, NULL)) {
        LV_LOG_USER("vsync event subscribed");
    }

    g_st.last_tick_ms = now_ms();
    printf("Rendering loop starting... (ESC or close-button to quit)\n");
    while(!g_should_exit) {
        uint32_t t = lv_timer_handler();
        tick_stats();
        flush_pending_rebuild();
        js_pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(t > 10 ? 10 : t));
    }

    printf("Exiting cleanly.\n");
    if(g_js_ctx) JS_FreeContext(g_js_ctx);
    return 0;
}