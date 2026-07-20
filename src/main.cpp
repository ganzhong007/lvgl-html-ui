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
#include <thread>
#include <chrono>

/* The generated stdlib table (js_stdlib) lives in libmquickjs.a.
   MQuickJS is a ROM-style engine: JSValue/string lifetimes are GC-managed,
   so there is no JS_FreeValue / JS_FreeCString. */
extern const JSSTDLibraryDef js_stdlib;

/* ------------------------------------------------------------------ */
/* Asset loading                                                       */
/* ------------------------------------------------------------------ */

static char * slurp_file(const char * path)
{
    FILE * f = fopen(path, "rb");
    if(!f) {
        fprintf(stderr, "slurp_file: cannot open %s\n", path);
        return nullptr;
    }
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

/* Replace all occurrences of `from` with `to` in a heap-allocated string.
   Returns a newly-allocated buffer the caller must free. */
static char * str_replace(const char * src, const char * from, const char * to)
{
    size_t from_len = strlen(from);
    size_t to_len   = strlen(to);
    size_t src_len  = strlen(src);

    /* Count occurrences. */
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

/* ------------------------------------------------------------------ */
/* MQuickJS integration                                               */
/* ------------------------------------------------------------------ */

static uint8_t js_heap[256 * 1024];   /* 256 KB JS heap */
static JSContext * g_js_ctx = nullptr;

static void js_init(void)
{
    g_js_ctx = JS_NewContext(js_heap, sizeof(js_heap), &js_stdlib);
    if(!g_js_ctx) {
        LV_LOG_ERROR("MQuickJS: failed to create context");
        return;
    }

    char * src = slurp_file("app.js");
    if(!src) {
        LV_LOG_ERROR("MQuickJS: could not load app.js");
        return;
    }
    JSValue ret = JS_Eval(g_js_ctx, src, strlen(src), "<app.js>", JS_EVAL_REPL);
    free(src);
    if(JS_HasException(g_js_ctx)) {
        JSValue exc = JS_GetException(g_js_ctx);
        const char * msg = JS_ToCString(g_js_ctx, exc, nullptr);
        LV_LOG_ERROR("JS error in app.js: %s", msg ? msg : "?");
    }
}

/* Call a no-arg JS function by global name. Returns true on success. */
static bool js_call0(const char * fn_name)
{
    if(!g_js_ctx) return false;

    /* Build "fn_name();" as a one-line script. */
    char expr[128];
    snprintf(expr, sizeof(expr), "%s();", fn_name);

    JSValue ret = JS_Eval(g_js_ctx, expr, strlen(expr), "<js_call0>", JS_EVAL_REPL);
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
/* Quit flag + HTML template + click counter                           */
/* ------------------------------------------------------------------ */

static volatile bool g_should_exit  = false;
static volatile bool g_html_dirty   = false;   /* pending rebuild from main loop */
static char *        g_html_tpl     = nullptr;  /* sample.html with __COUNT__ */
static int           g_click_count  = 0;
static lv_obj_t *    g_html_widget  = nullptr;  /* for deferred rebuild */

/* ------------------------------------------------------------------ */
/* Click handler: button → JS                                          */
/* ------------------------------------------------------------------ */

static bool on_html_click(lv_obj_t * html, const litehtml::element::ptr & el)
{
    if(!el) return false;
    const char * tag = el->get_tagName();
    const char * id  = el->get_attr("id");
    LV_LOG_USER("click: tag=%s id=%s", tag ? tag : "?", id ? id : "");

    if(tag && strcmp(tag, "button") == 0) {
        const char * id = el->get_attr("id");
        /* The little red ✕ in the corner. */
        if(id && strcmp(id, "closebtn") == 0) {
            LV_LOG_USER("close button → quitting");
            g_should_exit = true;
            return true;
        }
        /* Main demo button ("Click me"). */
        js_call0("on_button_click");
        g_click_count++;
        g_html_dirty = true;
        return true;             /* consume; don't propagate */
    }
    return false;
}

/* Called from the main loop (after lv_timer_handler) to apply any pending
   HTML rebuild. Safe to call lv_html_set_text here because no litehtml
   call stack is active. */
static void flush_pending_rebuild(void)
{
    if(!g_html_dirty || !g_html_widget || !g_html_tpl) return;

    LV_LOG_USER("flush_pending_rebuild: count=%d", g_click_count);
    char nstr[16];
    snprintf(nstr, sizeof(nstr), "%d", g_click_count);
    char * new_html = str_replace(g_html_tpl, "__COUNT__", nstr);
    if(new_html) {
        lv_html_set_text(g_html_widget, new_html);
        free(new_html);
        LV_LOG_USER("flush_pending_rebuild: done");
    }
    g_html_dirty = false;
}

/* ------------------------------------------------------------------ */
/* LVGL event handlers                                                 */
/* ------------------------------------------------------------------ */

/* Map screen pointer events to widget-local coords and forward to litehtml.
   The HTML widget is full-screen, so screen coords == widget coords here. */
static void html_pressed_cb(lv_event_t * e)
{
lv_obj_t * obj = (lv_obj_t *)lv_event_get_target(e);
    lv_indev_t * indev = lv_indev_active();
    if(!indev) { LV_LOG_USER("pressed: no active indev"); return; }
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    LV_LOG_USER("pressed at (%d,%d) obj=(%d,%d %dx%d)",
                p.x, p.y, lv_obj_get_x(obj), lv_obj_get_y(obj),
                lv_obj_get_width(obj), lv_obj_get_height(obj));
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
    LV_LOG_USER("released at (%d,%d)", p.x, p.y);
    lv_coord_t wx = p.x - lv_obj_get_x(obj);
    lv_coord_t wy = p.y - lv_obj_get_y(obj);
    lv_html_mouse_up(obj, wx, wy);
}

/* Keyboard ESC → quit. LVGL delivers LV_EVENT_KEY to the focused obj, so
   we attach to both the html widget AND the screen, and also add the widget
   to the default group so it can receive focus from clicks. */
static void key_cb(lv_event_t * e)
{
    uint32_t key = lv_event_get_key(e);
    LV_LOG_USER("key event code=%d key=0x%lx",
                (int)lv_event_get_code(e), (unsigned long)key);
    if(lv_event_get_code(e) == LV_EVENT_KEY && key == LV_KEY_ESC) {
        LV_LOG_USER("ESC pressed → quitting");
        g_should_exit = true;
    }
}

/* Wayland close-button on the toplevel → LV_EVENT_DELETE on the display. */
static void display_delete_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    LV_LOG_USER("window close requested → quitting");
    g_should_exit = true;
}

/* ------------------------------------------------------------------ */
/* main                                                               */
/* ------------------------------------------------------------------ */

int main(void)
{
    /* LVGL + Wayland + NanoVG */
    lv_init();
    lv_display_t * disp = lv_wayland_window_create(800, 480, (char *)"litehtml + LVGL (NanoVG)", NULL);
    if(!disp) {
        fprintf(stderr, "Failed to create Wayland/EGL display\n");
        return 1;
    }
    lv_display_add_event_cb(disp, display_delete_cb, LV_EVENT_DELETE, NULL);

    /* MQuickJS (loads app.js) */
    js_init();

    /* HTML view */
    lv_obj_t * html = lv_html_create(lv_screen_active());
    g_html_widget = html;
    lv_obj_set_size(html, 800, 480);

    g_html_tpl = slurp_file("sample.html");
    if(!g_html_tpl) {
        fprintf(stderr, "Failed to load sample.html\n");
        return 1;
    }
    /* First render: substitute __COUNT__ → "0" (one-time, leave the template
       with placeholder for later per-click regeneration). */
    char * first_html = str_replace(g_html_tpl, "__COUNT__", "0");
    lv_html_set_text(html, first_html);
    free(first_html);

    /* Wire DOM-event → JS */
    LVGLDocumentContainer::click_callback_t cb =
        [html](const litehtml::element::ptr & el) { return on_html_click(html, el); };
    lv_html_set_on_click(html, cb);

    /* Pointer / keyboard event routing.
       The HTML widget must be CLICKABLE + CLICK_FOCUSABLE so it receives
       pointer events and grabs focus on click (so ESC also reaches it). */
    lv_obj_add_flag(html, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(html, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_add_event_cb(html, html_pressed_cb,  LV_EVENT_PRESSED,  NULL);
    lv_obj_add_event_cb(html, html_released_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(html, key_cb,           LV_EVENT_KEY,      NULL);
    /* ESC backup: also catch at screen level in case focus is elsewhere. */
    lv_obj_add_event_cb(lv_screen_active(), key_cb, LV_EVENT_KEY, NULL);

    /* Add the widget to the default input group so it can receive focus
       (and thus keyboard events). LVGL v9 keyboard nav requires this. */
    lv_group_t * g = lv_group_get_default();
    if(!g) g = lv_group_create();
    lv_group_set_default(g);
    lv_group_add_obj(g, html);

    /* Bind the wayland keyboard indev to the group. Without this, the
       keyboard never dispatches LV_EVENT_KEY to anyone. */
    lv_indev_t * kb = lv_wayland_get_keyboard(disp);
    if(kb) {
        LV_LOG_USER("wayland keyboard indev found, binding to group");
        lv_indev_set_group(kb, g);
    } else {
        LV_LOG_USER("wayland keyboard indev NOT found");
    }

    printf("Rendering loop starting... (ESC or close-button to quit)\n");
    while(!g_should_exit) {
        uint32_t t = lv_timer_handler();
        flush_pending_rebuild();   /* apply deferred HTML changes */
        js_pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(t > 10 ? 10 : t));
    }

    printf("Exiting cleanly.\n");
    if(g_js_ctx) JS_FreeContext(g_js_ctx);
    return 0;
}