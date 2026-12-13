#include <gtk/gtk.h>
#include <gdk/gdk.h>
#include <cairo.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_MARKS 64
#define MAX_TRAIL 64
#define MAX_LOG_LINES 7
#define DEFAULT_TARGET_TAPS 5
#define DEFAULT_MIN_TAPS 1
#define DEFAULT_TIMEOUT_SEC 1800
#define POST_TAP_GRACE_SEC 20

typedef struct {
    double x;
    double y;
} Point;

typedef struct {
    int id;
    gpointer sequence;
    double start_x;
    double start_y;
    double cur_x;
    double cur_y;
    gboolean active;
    Point trail[MAX_TRAIL];
    int trail_len;
} TapMark;

typedef struct {
    GtkWidget *window;
    GtkWidget *area;
    char log_dir[256];
    int target_taps;
    int min_taps;
    int remaining_sec;
    int post_tap_idle_sec;
    int tap_count;
    int completed_taps;
    int active_touches;
    gboolean finishing;
    FILE *log_fp;
    TapMark marks[MAX_MARKS];
    int num_marks;
    char log_lines[MAX_LOG_LINES][128];
    int num_log_lines;
    char last_summary[160];
} AppState;

static double now_mono(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void write_state_file(const char *dir, const char *name, const char *content) {
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *fp = fopen(path, "w");
    if (fp) {
        fputs(content, fp);
        fflush(fp);
        fclose(fp);
    }
}

static void push_ui_line(AppState *st, const char *line) {
    if (st->num_log_lines < MAX_LOG_LINES) {
        snprintf(st->log_lines[st->num_log_lines], sizeof(st->log_lines[0]), "%s", line);
        st->num_log_lines++;
    } else {
        for (int i = 1; i < MAX_LOG_LINES; i++) {
            memcpy(st->log_lines[i - 1], st->log_lines[i], sizeof(st->log_lines[0]));
        }
        snprintf(st->log_lines[MAX_LOG_LINES - 1], sizeof(st->log_lines[0]), "%s", line);
    }
}

static void log_event(AppState *st, const char *kind, GdkEvent *ev, double x, double y, const char *extra) {
    GdkDevice *src = gdk_event_get_source_device(ev);
    const char *dev_name = src ? gdk_device_get_name(src) : "unknown";
    GdkInputSource src_kind = src ? gdk_device_get_source(src) : GDK_SOURCE_MOUSE;
    const char *src_str = (src_kind == GDK_SOURCE_TOUCHSCREEN) ? "touchscreen" :
                          (src_kind == GDK_SOURCE_TOUCHPAD) ? "touchpad" :
                          (src_kind == GDK_SOURCE_PEN) ? "pen" : "pointer";
    double t = now_mono();
    if (st->log_fp) {
        fprintf(st->log_fp, "%.3f %s dev=\"%s\" src=%s x=%.1f y=%.1f%s%s\n",
                t, kind, dev_name ? dev_name : "unknown", src_str, x, y,
                (extra && extra[0]) ? " " : "", extra ? extra : "");
        fflush(st->log_fp);
    }
    char ui[128];
    snprintf(ui, sizeof(ui), "%s (%.0f, %.0f) [%s]", kind, x, y, dev_name ? dev_name : "?");
    push_ui_line(st, ui);
    snprintf(st->last_summary, sizeof(st->last_summary), "%s x=%.1f y=%.1f (%s)",
             kind, x, y, dev_name ? dev_name : "unknown");
}

static TapMark *find_active_mark(AppState *st, gpointer seq) {
    for (int i = st->num_marks - 1; i >= 0; i--) {
        if (st->marks[i].active && st->marks[i].sequence == seq) {
            return &st->marks[i];
        }
    }
    return NULL;
}

static gboolean finish_quit_cb(gpointer data) {
    (void)data;
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}

static void mark_taps_done(AppState *st, guint delay_ms) {
    if (st->finishing) {
        return;
    }
    st->finishing = TRUE;
    char done_buf[64];
    snprintf(done_buf, sizeof(done_buf), "DONE %d\n", st->tap_count);
    write_state_file(st->log_dir, "taps_done", done_buf);
    g_timeout_add(delay_ms, finish_quit_cb, st);
}

static gboolean on_touch(GtkWidget *widget, GdkEventTouch *ev, gpointer data) {
    AppState *st = (AppState *)data;
    char seq_buf[48];
    snprintf(seq_buf, sizeof(seq_buf), "seq=%p tap=%d",
             (void *)ev->sequence,
             st->tap_count + (ev->type == GDK_TOUCH_BEGIN ? 1 : 0));

    if (ev->type == GDK_TOUCH_BEGIN) {
        st->tap_count++;
        st->active_touches++;
        st->post_tap_idle_sec = 0;
        if (st->num_marks < MAX_MARKS) {
            TapMark *m = &st->marks[st->num_marks++];
            memset(m, 0, sizeof(*m));
            m->id = st->tap_count;
            m->sequence = ev->sequence;
            m->start_x = ev->x;
            m->start_y = ev->y;
            m->cur_x = ev->x;
            m->cur_y = ev->y;
            m->active = TRUE;
            m->trail[0].x = ev->x;
            m->trail[0].y = ev->y;
            m->trail_len = 1;
        }
        log_event(st, "GDK_TOUCH_BEGIN", (GdkEvent *)ev, ev->x, ev->y, seq_buf);
        char cnt_buf[32];
        snprintf(cnt_buf, sizeof(cnt_buf), "%d\n", st->tap_count);
        write_state_file(st->log_dir, "tap_count", cnt_buf);
        gtk_widget_queue_draw(widget);
        return TRUE;
    } else if (ev->type == GDK_TOUCH_UPDATE) {
        TapMark *m = find_active_mark(st, ev->sequence);
        if (m) {
            m->cur_x = ev->x;
            m->cur_y = ev->y;
            if (m->trail_len < MAX_TRAIL) {
                Point prev = m->trail[m->trail_len - 1];
                double dx = ev->x - prev.x;
                double dy = ev->y - prev.y;
                if (dx * dx + dy * dy >= 16.0) {
                    m->trail[m->trail_len].x = ev->x;
                    m->trail[m->trail_len].y = ev->y;
                    m->trail_len++;
                }
            }
        }
        log_event(st, "GDK_TOUCH_UPDATE", (GdkEvent *)ev, ev->x, ev->y, seq_buf);
        gtk_widget_queue_draw(widget);
        return TRUE;
    } else if (ev->type == GDK_TOUCH_END || ev->type == GDK_TOUCH_CANCEL) {
        const char *kind = (ev->type == GDK_TOUCH_END) ? "GDK_TOUCH_END" : "GDK_TOUCH_CANCEL";
        TapMark *m = find_active_mark(st, ev->sequence);
        if (m) {
            m->cur_x = ev->x;
            m->cur_y = ev->y;
            m->active = FALSE;
        }
        if (st->active_touches > 0) {
            st->active_touches--;
        }
        log_event(st, kind, (GdkEvent *)ev, ev->x, ev->y, seq_buf);
        if (ev->type == GDK_TOUCH_END) {
            st->completed_taps++;
        }
        char cnt_buf[32];
        snprintf(cnt_buf, sizeof(cnt_buf), "%d\n", st->completed_taps);
        write_state_file(st->log_dir, "tap_completed", cnt_buf);

        if (st->completed_taps >= st->target_taps) {
            mark_taps_done(st, 3500);
        } else if (st->completed_taps >= st->min_taps && st->active_touches == 0 && !st->finishing) {
            st->post_tap_idle_sec = POST_TAP_GRACE_SEC;
        }
        gtk_widget_queue_draw(widget);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_button_press(GtkWidget *widget, GdkEventButton *ev, gpointer data) {
    AppState *st = (AppState *)data;
    char btn_buf[32];
    snprintf(btn_buf, sizeof(btn_buf), "button=%u", ev->button);
    log_event(st, "GDK_BUTTON_PRESS", (GdkEvent *)ev, ev->x, ev->y, btn_buf);
    gtk_widget_queue_draw(widget);
    return FALSE;
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    AppState *st = (AppState *)data;
    int w = gtk_widget_get_allocated_width(widget);
    int h = gtk_widget_get_allocated_height(widget);

    /* Dark background */
    cairo_set_source_rgb(cr, 0.06, 0.09, 0.13);
    cairo_paint(cr);

    /* Subtle coordinate grid */
    cairo_set_source_rgba(cr, 0.25, 0.35, 0.45, 0.22);
    cairo_set_line_width(cr, 1.0);
    for (int x = 60; x < w; x += 60) {
        cairo_move_to(cr, x, 0);
        cairo_line_to(cr, x, h);
    }
    for (int y = 60; y < h; y += 60) {
        cairo_move_to(cr, 0, y);
        cairo_line_to(cr, w, y);
    }
    cairo_stroke(cr);

    /* Target guide rings */
    const double targets[5][2] = {
        {0.22 * w, 0.26 * h},
        {0.78 * w, 0.26 * h},
        {0.50 * w, 0.47 * h},
        {0.22 * w, 0.68 * h},
        {0.78 * w, 0.68 * h}
    };
    for (int i = 0; i < 5; i++) {
        cairo_set_source_rgba(cr, 0.45, 0.65, 0.85, 0.30);
        cairo_set_line_width(cr, 2.0);
        cairo_arc(cr, targets[i][0], targets[i][1], 28.0, 0, 2.0 * M_PI);
        cairo_stroke(cr);
        char lbl[8];
        snprintf(lbl, sizeof(lbl), "T%d", i + 1);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 13.0);
        cairo_set_source_rgba(cr, 0.55, 0.75, 0.95, 0.45);
        cairo_move_to(cr, targets[i][0] - 9.0, targets[i][1] + 5.0);
        cairo_show_text(cr, lbl);
    }

    /* Captured touch marks and trails */
    for (int i = 0; i < st->num_marks; i++) {
        TapMark *m = &st->marks[i];
        if (m->trail_len > 1) {
            cairo_set_source_rgba(cr, 0.20, 0.90, 0.75, 0.75);
            cairo_set_line_width(cr, 3.0);
            cairo_move_to(cr, m->trail[0].x, m->trail[0].y);
            for (int j = 1; j < m->trail_len; j++) {
                cairo_line_to(cr, m->trail[j].x, m->trail[j].y);
            }
            cairo_stroke(cr);
        }

        double cx = m->cur_x;
        double cy = m->cur_y;
        if (m->active) {
            cairo_set_source_rgba(cr, 1.0, 0.75, 0.15, 0.35);
            cairo_arc(cr, cx, cy, 42.0, 0, 2.0 * M_PI);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 1.0, 0.85, 0.25, 0.95);
        } else {
            cairo_set_source_rgba(cr, 0.15, 0.85, 0.95, 0.28);
            cairo_arc(cr, cx, cy, 34.0, 0, 2.0 * M_PI);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 0.25, 0.92, 1.0, 0.95);
        }
        cairo_set_line_width(cr, 2.5);
        cairo_arc(cr, cx, cy, 34.0, 0, 2.0 * M_PI);
        cairo_stroke(cr);

        /* Crosshair */
        cairo_move_to(cr, cx - 14.0, cy);
        cairo_line_to(cr, cx + 14.0, cy);
        cairo_move_to(cr, cx, cy - 14.0);
        cairo_line_to(cr, cx, cy + 14.0);
        cairo_stroke(cr);

        char tag[48];
        snprintf(tag, sizeof(tag), "#%d (%.0f, %.0f)", m->id, cx, cy);
        cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 12.0);
        double tx = (cx + 95.0 > w) ? (cx - 115.0) : (cx + 18.0);
        double ty = (cy - 18.0 < 120.0) ? (cy + 30.0) : (cy - 16.0);
        cairo_set_source_rgba(cr, 0.04, 0.07, 0.10, 0.85);
        cairo_rectangle(cr, tx - 4, ty - 13, 108, 18);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0.95, 0.98, 1.0);
        cairo_move_to(cr, tx, ty);
        cairo_show_text(cr, tag);
    }

    /* Top header panel */
    cairo_set_source_rgba(cr, 0.08, 0.13, 0.20, 0.92);
    cairo_rectangle(cr, 14, 14, w - 28, 96);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 0.25, 0.78, 0.95, 0.80);
    cairo_set_line_width(cr, 1.5);
    cairo_rectangle(cr, 14, 14, w - 28, 96);
    cairo_stroke(cr);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 17.0);
    cairo_set_source_rgb(cr, 0.95, 0.98, 1.0);
    cairo_move_to(cr, 26, 40);
    cairo_show_text(cr, "S10 Debian Finger Touch Test");

    char status_line[160];
    if (st->finishing) {
        if (st->tap_count >= st->min_taps) {
            snprintf(status_line, sizeof(status_line),
                     "Taps: %d (min %d OK) COMPLETE - Rebooting to Nura...",
                     st->tap_count, st->min_taps);
            cairo_set_source_rgb(cr, 0.35, 0.95, 0.55);
        } else {
            snprintf(status_line, sizeof(status_line),
                     "TIMEOUT (0 taps) - Rebooting to Nura...");
            cairo_set_source_rgb(cr, 1.0, 0.45, 0.40);
        }
    } else if (st->completed_taps >= st->min_taps) {
        snprintf(status_line, sizeof(status_line),
                 "Tap captured (%d / %d, >=%d OK) | Finish in %ds (tap more)",
                 st->tap_count, st->target_taps, st->min_taps, st->post_tap_idle_sec);
        cairo_set_source_rgb(cr, 0.35, 0.95, 0.55);
    } else {
        snprintf(status_line, sizeof(status_line),
                 "Tap screen (>=%d OK, up to %d) | Taps: %d | Window: %ds",
                 st->min_taps, st->target_taps, st->tap_count, st->remaining_sec);
        cairo_set_source_rgb(cr, 1.0, 0.84, 0.35);
    }
    cairo_set_font_size(cr, 13.0);
    cairo_move_to(cr, 26, 66);
    cairo_show_text(cr, status_line);

    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11.5);
    cairo_set_source_rgb(cr, 0.75, 0.88, 0.96);
    cairo_move_to(cr, 26, 92);
    cairo_show_text(cr, st->last_summary);

    /* Bottom live GDK event log */
    int panel_h = 128;
    int py = h - panel_h - 14;
    cairo_set_source_rgba(cr, 0.05, 0.08, 0.12, 0.92);
    cairo_rectangle(cr, 14, py, w - 28, panel_h);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 0.30, 0.45, 0.60, 0.70);
    cairo_rectangle(cr, 14, py, w - 28, panel_h);
    cairo_stroke(cr);

    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11.0);
    cairo_set_source_rgb(cr, 0.60, 0.85, 0.95);
    cairo_move_to(cr, 24, py + 18);
    cairo_show_text(cr, "GDK Wayland Touch Delivery Log (s6sy761 -> keel -> GTK3):");

    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 10.5);
    cairo_set_source_rgb(cr, 0.88, 0.93, 0.97);
    for (int i = 0; i < st->num_log_lines; i++) {
        cairo_move_to(cr, 24, py + 36 + i * 14);
        cairo_show_text(cr, st->log_lines[i]);
    }

    return FALSE;
}

static gboolean tick_cb(gpointer data) {
    AppState *st = (AppState *)data;
    if (st->finishing) {
        return G_SOURCE_CONTINUE;
    }
    st->remaining_sec--;
    if (st->completed_taps >= st->min_taps && st->active_touches == 0 && st->post_tap_idle_sec > 0) {
        st->post_tap_idle_sec--;
        if (st->post_tap_idle_sec <= 0) {
            mark_taps_done(st, 1500);
            gtk_widget_queue_draw(st->area);
            return G_SOURCE_REMOVE;
        }
    }
    if (st->remaining_sec <= 0) {
        if (st->tap_count >= st->min_taps) {
            mark_taps_done(st, 1500);
        } else {
            st->finishing = TRUE;
            char buf[64];
            snprintf(buf, sizeof(buf), "TIMEOUT %d\n", st->tap_count);
            write_state_file(st->log_dir, "taps_timeout", buf);
            g_timeout_add(1500, finish_quit_cb, st);
        }
        gtk_widget_queue_draw(st->area);
        return G_SOURCE_REMOVE;
    }
    gtk_widget_queue_draw(st->area);
    return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);

    AppState st;
    memset(&st, 0, sizeof(st));
    snprintf(st.log_dir, sizeof(st.log_dir), "%s", (argc > 1) ? argv[1] : "/tmp/finger-check");
    st.target_taps = (argc > 2) ? atoi(argv[2]) : DEFAULT_TARGET_TAPS;
    if (st.target_taps <= 0) st.target_taps = DEFAULT_TARGET_TAPS;
    st.min_taps = DEFAULT_MIN_TAPS;
    st.remaining_sec = (argc > 3) ? atoi(argv[3]) : DEFAULT_TIMEOUT_SEC;
    if (st.remaining_sec < DEFAULT_TIMEOUT_SEC) st.remaining_sec = DEFAULT_TIMEOUT_SEC;
    snprintf(st.last_summary, sizeof(st.last_summary), "Waiting for physical finger tap on s6sy761...");

    char log_path[320];
    snprintf(log_path, sizeof(log_path), "%s/gdk-events.log", st.log_dir);
    st.log_fp = fopen(log_path, "w");
    if (st.log_fp) {
        fprintf(st.log_fp, "%.3f OVERLAY_START min_taps=%d target_taps=%d timeout=%ds\n",
                now_mono(), st.min_taps, st.target_taps, st.remaining_sec);
        fflush(st.log_fp);
    }

    st.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(st.window), "S10 Debian Finger Touch Test");
    gtk_window_set_default_size(GTK_WINDOW(st.window), 480, 960);
    gtk_window_maximize(GTK_WINDOW(st.window));

    st.area = gtk_drawing_area_new();
    gtk_widget_add_events(st.area,
        GDK_TOUCH_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    g_signal_connect(st.area, "draw", G_CALLBACK(on_draw), &st);
    g_signal_connect(st.area, "touch-event", G_CALLBACK(on_touch), &st);
    g_signal_connect(st.area, "button-press-event", G_CALLBACK(on_button_press), &st);
    g_signal_connect(st.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    gtk_container_add(GTK_CONTAINER(st.window), st.area);
    gtk_widget_show_all(st.window);

    write_state_file(st.log_dir, "overlay_ready", "ready\n");
    g_timeout_add_seconds(1, tick_cb, &st);

    gtk_main();

    if (st.log_fp) {
        fprintf(st.log_fp, "%.3f OVERLAY_EXIT taps=%d completed=%d\n",
                now_mono(), st.tap_count, st.completed_taps);
        fclose(st.log_fp);
    }
    return 0;
}
