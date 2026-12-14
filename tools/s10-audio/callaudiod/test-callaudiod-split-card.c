#include <glib.h>
#include <glib-object.h>
#include <pulse/pulseaudio.h>
#include <pulse/glib-mainloop.h>
#include <string.h>

#include "cad-manager.h"
#include "cad-pulse.h"
#include "libcallaudio.h"

/* Minimal in-memory PulseAudio state machine for testing CadPulse split-card routing. */

struct pa_proplist {
    GHashTable *kv;
};

struct pa_operation {
    int ref;
};

struct pa_glib_mainloop {
    int dummy;
};

struct pa_context {
    pa_context_state_t state;
    pa_context_notify_cb_t state_cb;
    void *state_userdata;
    pa_context_subscribe_cb_t sub_cb;
    void *sub_userdata;
};

typedef struct {
    uint32_t index;
    gchar *name;
    pa_proplist *proplist;
    pa_card_port_info **ports;
    pa_card_port_info *ports_storage;
    uint32_t n_ports;
} MockCard;

typedef struct {
    uint32_t index;
    uint32_t card;
    gchar *name;
    pa_proplist *proplist;
    pa_sink_port_info **ports;
    pa_sink_port_info *ports_storage;
    uint32_t n_ports;
    pa_sink_port_info *active_port;
} MockSink;

typedef struct {
    uint32_t index;
    uint32_t card;
    gchar *name;
    pa_proplist *proplist;
    pa_source_port_info **ports;
    pa_source_port_info *ports_storage;
    uint32_t n_ports;
    pa_source_port_info *active_port;
    int mute;
} MockSource;

static struct {
    pa_context *ctx;
    MockCard cards[16];
    guint n_cards;
    MockSink sinks[16];
    guint n_sinks;
    MockSource sources[16];
    guint n_sources;
    gchar *default_sink;
    gchar *default_source;
} mock;

static pa_operation *new_op(void)
{
    pa_operation *op = g_new0(pa_operation, 1);
    op->ref = 1;
    return op;
}

pa_proplist *pa_proplist_new(void)
{
    pa_proplist *p = g_new0(pa_proplist, 1);
    p->kv = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    return p;
}

int pa_proplist_sets(pa_proplist *p, const char *key, const char *value)
{
    g_hash_table_insert(p->kv, g_strdup(key), g_strdup(value));
    return 0;
}

const char *pa_proplist_gets(const pa_proplist *p, const char *key)
{
    return p ? g_hash_table_lookup(p->kv, key) : NULL;
}

static void free_proplist(pa_proplist *p)
{
    if (!p)
        return;
    g_hash_table_destroy(p->kv);
    g_free(p);
}

pa_glib_mainloop *pa_glib_mainloop_new(GMainContext *c)
{
    (void)c;
    return g_new0(pa_glib_mainloop, 1);
}

void pa_glib_mainloop_free(pa_glib_mainloop *g)
{
    g_free(g);
}

pa_mainloop_api *pa_glib_mainloop_get_api(pa_glib_mainloop *g)
{
    return (pa_mainloop_api *)g;
}

pa_context *pa_context_new(pa_mainloop_api *mainloop, const char *name)
{
    (void)mainloop;
    (void)name;
    pa_context *c = g_new0(pa_context, 1);
    c->state = PA_CONTEXT_UNCONNECTED;
    mock.ctx = c;
    return c;
}

void pa_context_unref(pa_context *c)
{
    if (mock.ctx == c)
        mock.ctx = NULL;
    g_free(c);
}

void pa_context_disconnect(pa_context *c)
{
    c->state = PA_CONTEXT_TERMINATED;
}

pa_context_state_t pa_context_get_state(const pa_context *c)
{
    return c->state;
}

int pa_context_errno(const pa_context *c)
{
    (void)c;
    return 0;
}

const char *pa_strerror(int error)
{
    (void)error;
    return "ok";
}

void pa_context_set_state_callback(pa_context *c, pa_context_notify_cb_t cb, void *userdata)
{
    c->state_cb = cb;
    c->state_userdata = userdata;
}

void pa_context_set_subscribe_callback(pa_context *c, pa_context_subscribe_cb_t cb, void *userdata)
{
    c->sub_cb = cb;
    c->sub_userdata = userdata;
}

pa_operation *pa_context_subscribe(pa_context *c, pa_subscription_mask_t m, pa_context_success_cb_t cb, void *userdata)
{
    (void)m;
    if (cb)
        cb(c, 1, userdata);
    return new_op();
}

int pa_context_connect(pa_context *c, const char *server, pa_context_flags_t flags, const pa_spawn_api *api)
{
    (void)server;
    (void)flags;
    (void)api;
    c->state = PA_CONTEXT_READY;
    if (c->state_cb)
        c->state_cb(c, c->state_userdata);
    return 0;
}

void pa_operation_unref(pa_operation *o)
{
    if (!o)
        return;
    if (--o->ref <= 0)
        g_free(o);
}

static void fill_card_info(MockCard *mc, pa_card_info *ci)
{
    memset(ci, 0, sizeof(*ci));
    ci->index = mc->index;
    ci->name = mc->name;
    ci->proplist = mc->proplist;
    ci->n_ports = mc->n_ports;
    ci->ports = mc->ports;
}

static void fill_sink_info(MockSink *ms, pa_sink_info *si)
{
    memset(si, 0, sizeof(*si));
    si->index = ms->index;
    si->card = ms->card;
    si->name = ms->name;
    si->proplist = ms->proplist;
    si->n_ports = ms->n_ports;
    si->ports = ms->ports;
    si->active_port = ms->active_port;
}

static void fill_source_info(MockSource *ms, pa_source_info *si)
{
    memset(si, 0, sizeof(*si));
    si->index = ms->index;
    si->card = ms->card;
    si->name = ms->name;
    si->proplist = ms->proplist;
    si->n_ports = ms->n_ports;
    si->ports = ms->ports;
    si->active_port = ms->active_port;
    si->monitor_of_sink = PA_INVALID_INDEX;
    si->mute = ms->mute;
}

pa_operation *pa_context_get_card_info_list(pa_context *c, pa_card_info_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_cards; i++) {
        if (mock.cards[i].name) {
            pa_card_info ci;
            fill_card_info(&mock.cards[i], &ci);
            cb(c, &ci, 0, userdata);
        }
    }
    cb(c, NULL, 1, userdata);
    return new_op();
}

pa_operation *pa_context_get_card_info_by_index(pa_context *c, uint32_t idx, pa_card_info_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_cards; i++) {
        if (mock.cards[i].name && mock.cards[i].index == idx) {
            pa_card_info ci;
            fill_card_info(&mock.cards[i], &ci);
            cb(c, &ci, 0, userdata);
            cb(c, NULL, 1, userdata);
            return new_op();
        }
    }
    cb(c, NULL, -1, userdata);
    return new_op();
}

pa_operation *pa_context_get_sink_info_list(pa_context *c, pa_sink_info_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sinks; i++) {
        if (mock.sinks[i].name) {
            pa_sink_info si;
            fill_sink_info(&mock.sinks[i], &si);
            cb(c, &si, 0, userdata);
        }
    }
    cb(c, NULL, 1, userdata);
    return new_op();
}

pa_operation *pa_context_get_sink_info_by_index(pa_context *c, uint32_t idx, pa_sink_info_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sinks; i++) {
        if (mock.sinks[i].name && mock.sinks[i].index == idx) {
            pa_sink_info si;
            fill_sink_info(&mock.sinks[i], &si);
            cb(c, &si, 0, userdata);
            cb(c, NULL, 1, userdata);
            return new_op();
        }
    }
    cb(c, NULL, -1, userdata);
    return new_op();
}

pa_operation *pa_context_get_source_info_list(pa_context *c, pa_source_info_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sources; i++) {
        if (mock.sources[i].name) {
            pa_source_info si;
            fill_source_info(&mock.sources[i], &si);
            cb(c, &si, 0, userdata);
        }
    }
    cb(c, NULL, 1, userdata);
    return new_op();
}

pa_operation *pa_context_get_source_info_by_index(pa_context *c, uint32_t idx, pa_source_info_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sources; i++) {
        if (mock.sources[i].name && mock.sources[i].index == idx) {
            pa_source_info si;
            fill_source_info(&mock.sources[i], &si);
            cb(c, &si, 0, userdata);
            cb(c, NULL, 1, userdata);
            return new_op();
        }
    }
    cb(c, NULL, -1, userdata);
    return new_op();
}

pa_operation *pa_context_get_module_info_list(pa_context *c, pa_module_info_cb_t cb, void *userdata)
{
    cb(c, NULL, 1, userdata);
    return new_op();
}

pa_operation *pa_context_unload_module(pa_context *c, uint32_t idx, pa_context_success_cb_t cb, void *userdata)
{
    (void)idx;
    if (cb)
        cb(c, 1, userdata);
    return new_op();
}

pa_operation *pa_context_set_card_profile_by_index(pa_context *c, uint32_t idx, const char *profile, pa_context_success_cb_t cb, void *userdata)
{
    (void)idx;
    (void)profile;
    if (cb)
        cb(c, 1, userdata);
    return new_op();
}

pa_operation *pa_context_set_default_sink(pa_context *c, const char *name, pa_context_success_cb_t cb, void *userdata)
{
    g_free(mock.default_sink);
    mock.default_sink = g_strdup(name);
    if (cb)
        cb(c, 1, userdata);
    return new_op();
}

pa_operation *pa_context_set_default_source(pa_context *c, const char *name, pa_context_success_cb_t cb, void *userdata)
{
    g_free(mock.default_source);
    mock.default_source = g_strdup(name);
    if (cb)
        cb(c, 1, userdata);
    return new_op();
}

pa_operation *pa_context_set_sink_port_by_index(pa_context *c, uint32_t idx, const char *port, pa_context_success_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sinks; i++) {
        if (mock.sinks[i].name && mock.sinks[i].index == idx) {
            for (uint32_t j = 0; j < mock.sinks[i].n_ports; j++) {
                if (g_strcmp0(mock.sinks[i].ports_storage[j].name, port) == 0) {
                    mock.sinks[i].active_port = &mock.sinks[i].ports_storage[j];
                    if (cb)
                        cb(c, 1, userdata);
                    return new_op();
                }
            }
        }
    }
    if (cb)
        cb(c, 0, userdata);
    return new_op();
}

pa_operation *pa_context_set_source_port_by_index(pa_context *c, uint32_t idx, const char *port, pa_context_success_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sources; i++) {
        if (mock.sources[i].name && mock.sources[i].index == idx) {
            for (uint32_t j = 0; j < mock.sources[i].n_ports; j++) {
                if (g_strcmp0(mock.sources[i].ports_storage[j].name, port) == 0) {
                    mock.sources[i].active_port = &mock.sources[i].ports_storage[j];
                    if (cb)
                        cb(c, 1, userdata);
                    return new_op();
                }
            }
        }
    }
    if (cb)
        cb(c, 0, userdata);
    return new_op();
}

pa_operation *pa_context_set_source_mute_by_index(pa_context *c, uint32_t idx, int mute, pa_context_success_cb_t cb, void *userdata)
{
    for (guint i = 0; i < mock.n_sources; i++) {
        if (mock.sources[i].name && mock.sources[i].index == idx) {
            mock.sources[i].mute = mute;
            if (cb)
                cb(c, 1, userdata);
            if (c->sub_cb)
                c->sub_cb(c, PA_SUBSCRIPTION_EVENT_SOURCE | PA_SUBSCRIPTION_EVENT_CHANGE, idx, c->sub_userdata);
            return new_op();
        }
    }
    if (cb)
        cb(c, 0, userdata);
    return new_op();
}

/* Test helpers */

static void drain_events(void)
{
    while (g_main_context_pending(NULL))
        g_main_context_iteration(NULL, FALSE);
}

static void reset_mock(void)
{
    for (guint i = 0; i < mock.n_cards; i++) {
        g_free(mock.cards[i].name);
        free_proplist(mock.cards[i].proplist);
        for (uint32_t j = 0; j < mock.cards[i].n_ports; j++)
            g_free((gchar *)mock.cards[i].ports_storage[j].name);
        g_free(mock.cards[i].ports);
        g_free(mock.cards[i].ports_storage);
    }
    for (guint i = 0; i < mock.n_sinks; i++) {
        g_free(mock.sinks[i].name);
        free_proplist(mock.sinks[i].proplist);
        for (uint32_t j = 0; j < mock.sinks[i].n_ports; j++)
            g_free((gchar *)mock.sinks[i].ports_storage[j].name);
        g_free(mock.sinks[i].ports);
        g_free(mock.sinks[i].ports_storage);
    }
    for (guint i = 0; i < mock.n_sources; i++) {
        g_free(mock.sources[i].name);
        free_proplist(mock.sources[i].proplist);
        for (uint32_t j = 0; j < mock.sources[i].n_ports; j++)
            g_free((gchar *)mock.sources[i].ports_storage[j].name);
        g_free(mock.sources[i].ports);
        g_free(mock.sources[i].ports_storage);
    }
    g_free(mock.default_sink);
    g_free(mock.default_source);
    memset(&mock, 0, sizeof(mock));
}

static void add_s10_card_and_sink(uint32_t card_idx, uint32_t sink_idx)
{
    MockCard *c = &mock.cards[mock.n_cards++];
    c->index = card_idx;
    c->name = g_strdup("alsa_card.platform-soc_0_abox-speaker-card");
    c->proplist = pa_proplist_new();
    pa_proplist_sets(c->proplist, "alsa.card_name", "S10");
    pa_proplist_sets(c->proplist, PA_PROP_DEVICE_FORM_FACTOR, "internal");
    c->n_ports = 2;
    c->ports_storage = g_new0(pa_card_port_info, 2);
    c->ports = g_new0(pa_card_port_info *, 2);
    c->ports_storage[0].name = g_strdup("mb007-s10-speaker");
    c->ports_storage[0].type = PA_DEVICE_PORT_TYPE_SPEAKER;
    c->ports_storage[0].priority = 100;
    c->ports_storage[0].available = PA_PORT_AVAILABLE_UNKNOWN;
    c->ports_storage[1].name = g_strdup("mb007-s10-earpiece");
    c->ports_storage[1].type = PA_DEVICE_PORT_TYPE_EARPIECE;
    c->ports_storage[1].priority = 50;
    c->ports_storage[1].available = PA_PORT_AVAILABLE_UNKNOWN;
    c->ports[0] = &c->ports_storage[0];
    c->ports[1] = &c->ports_storage[1];

    MockSink *s = &mock.sinks[mock.n_sinks++];
    s->index = sink_idx;
    s->card = card_idx;
    s->name = g_strdup("alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    s->proplist = pa_proplist_new();
    pa_proplist_sets(s->proplist, PA_PROP_DEVICE_CLASS, "sound");
    s->n_ports = 2;
    s->ports_storage = g_new0(pa_sink_port_info, 2);
    s->ports = g_new0(pa_sink_port_info *, 2);
    s->ports_storage[0].name = g_strdup("mb007-s10-speaker");
    s->ports_storage[0].type = PA_DEVICE_PORT_TYPE_SPEAKER;
    s->ports_storage[0].priority = 100;
    s->ports_storage[0].available = PA_PORT_AVAILABLE_UNKNOWN;
    s->ports_storage[1].name = g_strdup("mb007-s10-earpiece");
    s->ports_storage[1].type = PA_DEVICE_PORT_TYPE_EARPIECE;
    s->ports_storage[1].priority = 50;
    s->ports_storage[1].available = PA_PORT_AVAILABLE_UNKNOWN;
    s->ports[0] = &s->ports_storage[0];
    s->ports[1] = &s->ports_storage[1];
    s->active_port = &s->ports_storage[0];
}

static void add_s10mic_card_and_source(uint32_t card_idx, uint32_t source_idx)
{
    MockCard *c = &mock.cards[mock.n_cards++];
    c->index = card_idx;
    c->name = g_strdup("alsa_card.platform-soc_0_abox-mic-card");
    c->proplist = pa_proplist_new();
    pa_proplist_sets(c->proplist, "alsa.card_name", "S10Mic");
    pa_proplist_sets(c->proplist, PA_PROP_DEVICE_FORM_FACTOR, "internal");
    c->n_ports = 2;
    c->ports_storage = g_new0(pa_card_port_info, 2);
    c->ports = g_new0(pa_card_port_info *, 2);
    c->ports_storage[0].name = g_strdup("mb007-s10-headphones");
    c->ports_storage[0].type = PA_DEVICE_PORT_TYPE_HEADPHONES;
    c->ports_storage[0].priority = 200;
    c->ports_storage[0].available = PA_PORT_AVAILABLE_NO;
    c->ports_storage[1].name = g_strdup("mb007-s10-mic-internal");
    c->ports_storage[1].type = PA_DEVICE_PORT_TYPE_MIC;
    c->ports_storage[1].priority = 100;
    c->ports_storage[1].available = PA_PORT_AVAILABLE_UNKNOWN;
    c->ports[0] = &c->ports_storage[0];
    c->ports[1] = &c->ports_storage[1];

    MockSource *src = &mock.sources[mock.n_sources++];
    src->index = source_idx;
    src->card = card_idx;
    src->name = g_strdup("alsa_input.platform-soc_0_abox-mic-card.analog-input");
    src->proplist = pa_proplist_new();
    pa_proplist_sets(src->proplist, PA_PROP_DEVICE_CLASS, "sound");
    src->n_ports = 1;
    src->ports_storage = g_new0(pa_source_port_info, 1);
    src->ports = g_new0(pa_source_port_info *, 1);
    src->ports_storage[0].name = g_strdup("mb007-s10-mic-internal");
    src->ports_storage[0].type = PA_DEVICE_PORT_TYPE_MIC;
    src->ports_storage[0].priority = 100;
    src->ports_storage[0].available = PA_PORT_AVAILABLE_UNKNOWN;
    src->ports[0] = &src->ports_storage[0];
    src->active_port = &src->ports_storage[0];
    src->mute = 0;
}

static uint32_t add_s10mic_hp_sink(uint32_t card_idx, uint32_t sink_idx, int avail)
{
    MockSink *s = &mock.sinks[mock.n_sinks++];
    s->index = sink_idx;
    s->card = card_idx;
    s->name = g_strdup("alsa_output.platform-soc_0_abox-mic-card.analog-output");
    s->proplist = pa_proplist_new();
    pa_proplist_sets(s->proplist, PA_PROP_DEVICE_CLASS, "sound");
    s->n_ports = 1;
    s->ports_storage = g_new0(pa_sink_port_info, 1);
    s->ports = g_new0(pa_sink_port_info *, 1);
    s->ports_storage[0].name = g_strdup("mb007-s10-headphones");
    s->ports_storage[0].type = PA_DEVICE_PORT_TYPE_HEADPHONES;
    s->ports_storage[0].priority = 200;
    s->ports_storage[0].available = avail;
    s->ports[0] = &s->ports_storage[0];
    s->active_port = &s->ports_storage[0];
    return sink_idx;
}

static void remove_card(uint32_t card_idx)
{
    for (guint i = 0; i < mock.n_cards; i++) {
        if (mock.cards[i].name && mock.cards[i].index == card_idx) {
            g_clear_pointer(&mock.cards[i].name, g_free);
            if (mock.ctx && mock.ctx->sub_cb) {
                mock.ctx->sub_cb(mock.ctx,
                                 PA_SUBSCRIPTION_EVENT_CARD | PA_SUBSCRIPTION_EVENT_REMOVE,
                                 card_idx, mock.ctx->sub_userdata);
            }
            return;
        }
    }
}

static void remove_source(uint32_t source_idx)
{
    for (guint i = 0; i < mock.n_sources; i++) {
        if (mock.sources[i].name && mock.sources[i].index == source_idx) {
            g_clear_pointer(&mock.sources[i].name, g_free);
            if (mock.ctx && mock.ctx->sub_cb) {
                mock.ctx->sub_cb(mock.ctx,
                                 PA_SUBSCRIPTION_EVENT_SOURCE | PA_SUBSCRIPTION_EVENT_REMOVE,
                                 source_idx, mock.ctx->sub_userdata);
            }
            return;
        }
    }
}

static void remove_sink(uint32_t sink_idx)
{
    for (guint i = 0; i < mock.n_sinks; i++) {
        if (mock.sinks[i].name && mock.sinks[i].index == sink_idx) {
            g_clear_pointer(&mock.sinks[i].name, g_free);
            if (mock.ctx && mock.ctx->sub_cb) {
                mock.ctx->sub_cb(mock.ctx,
                                 PA_SUBSCRIPTION_EVENT_SINK | PA_SUBSCRIPTION_EVENT_REMOVE,
                                 sink_idx, mock.ctx->sub_userdata);
            }
            return;
        }
    }
}

static void set_sink_port_avail(uint32_t sink_idx, int avail)
{
    for (guint i = 0; i < mock.n_sinks; i++) {
        if (mock.sinks[i].name && mock.sinks[i].index == sink_idx) {
            mock.sinks[i].ports_storage[0].available = avail;
            if (mock.ctx && mock.ctx->sub_cb) {
                mock.ctx->sub_cb(mock.ctx,
                                 PA_SUBSCRIPTION_EVENT_SINK | PA_SUBSCRIPTION_EVENT_CHANGE,
                                 sink_idx, mock.ctx->sub_userdata);
            }
            return;
        }
    }
}

static MockSink *find_sink(const char *name)
{
    for (guint i = 0; i < mock.n_sinks; i++) {
        if (mock.sinks[i].name && g_strcmp0(mock.sinks[i].name, name) == 0)
            return &mock.sinks[i];
    }
    return NULL;
}

static gboolean last_op_ok;
static int op_calls;

static void op_cb(CadOperation *op)
{
    op_calls++;
    last_op_ok = op->success;
}

static void run_select_mode(CallAudioMode mode)
{
    CadOperation *op = g_new0(CadOperation, 1);
    op->type = CAD_OPERATION_SELECT_MODE;
    op->value = GUINT_TO_POINTER(mode);
    op->callback = op_cb;
    int before = op_calls;
    cad_pulse_select_mode(mode, op);
    drain_events();
    g_assert_cmpint(op_calls, ==, before + 1);
    g_assert_true(last_op_ok);
}

static void run_enable_speaker(gboolean enable)
{
    CadOperation *op = g_new0(CadOperation, 1);
    op->type = CAD_OPERATION_ENABLE_SPEAKER;
    op->value = GUINT_TO_POINTER(enable ? CALL_AUDIO_SPEAKER_ON : CALL_AUDIO_SPEAKER_OFF);
    op->callback = op_cb;
    int before = op_calls;
    cad_pulse_enable_speaker(enable, op);
    drain_events();
    g_assert_cmpint(op_calls, ==, before + 1);
    g_assert_true(last_op_ok);
}

static void run_mute_mic(gboolean mute)
{
    CadOperation *op = g_new0(CadOperation, 1);
    op->type = CAD_OPERATION_MUTE_MIC;
    op->value = GUINT_TO_POINTER(mute ? CALL_AUDIO_MIC_OFF : CALL_AUDIO_MIC_ON);
    op->callback = op_cb;
    int before = op_calls;
    cad_pulse_mute_mic(mute, op);
    drain_events();
    g_assert_cmpint(op_calls, ==, before + 1);
    g_assert_true(last_op_ok);
}

static void test_plug_unplug_and_call_transitions(void)
{
    CadPulse *pulse;

    reset_mock();
    add_s10_card_and_sink(0, 10);
    add_s10mic_card_and_source(1, 20);

    pulse = cad_pulse_get_default();
    drain_events();

    /* Initial state: S10 speaker default, S10Mic source default */
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");
    g_assert_cmpstr(mock.default_source, ==, "alsa_input.platform-soc_0_abox-mic-card.analog-input");
    g_assert_cmpint(cad_pulse_get_audio_mode(), ==, CALL_AUDIO_MODE_DEFAULT);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_OFF);
    g_assert_cmpint(cad_pulse_get_mic_state(), ==, CALL_AUDIO_MIC_ON);

    /* 1. Plug in headphones in DEFAULT mode -> switches default sink to S10Mic */
    add_s10mic_hp_sink(1, 11, PA_PORT_AVAILABLE_YES);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_SINK | PA_SUBSCRIPTION_EVENT_NEW,
                     11, mock.ctx->sub_userdata);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    /* 2. Start call with headphones plugged -> stays on S10Mic headphones, NOT earpiece */
    run_select_mode(CALL_AUDIO_MODE_CALL);
    g_assert_cmpint(cad_pulse_get_audio_mode(), ==, CALL_AUDIO_MODE_CALL);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_OFF);
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    /* 3. Enable speaker mid-call -> switches to S10 speaker */
    run_enable_speaker(TRUE);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_ON);
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");

    /* 4. Disable speaker mid-call -> returns to S10Mic headphones */
    run_enable_speaker(FALSE);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_OFF);
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    /* 5. Mute mic and unplug headphones mid-call -> falls back to S10 earpiece */
    run_mute_mic(TRUE);
    g_assert_cmpint(cad_pulse_get_mic_state(), ==, CALL_AUDIO_MIC_OFF);
    remove_sink(11);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-earpiece");

    /* 6. Re-plug headphones mid-call -> returns to S10Mic headphones */
    add_s10mic_hp_sink(1, 12, PA_PORT_AVAILABLE_YES);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_SINK | PA_SUBSCRIPTION_EVENT_NEW,
                     12, mock.ctx->sub_userdata);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    /* 7. Port availability flip NO -> YES -> toggles cleanly */
    set_sink_port_avail(12, PA_PORT_AVAILABLE_NO);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-earpiece");

    set_sink_port_avail(12, PA_PORT_AVAILABLE_YES);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    /* 8. Enable speaker, then end call -> resets SpeakerState=OFF, unmutes mic, returns to headphones */
    run_enable_speaker(TRUE);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_ON);
    run_select_mode(CALL_AUDIO_MODE_DEFAULT);
    g_assert_cmpint(cad_pulse_get_audio_mode(), ==, CALL_AUDIO_MODE_DEFAULT);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_OFF);
    g_assert_cmpint(cad_pulse_get_mic_state(), ==, CALL_AUDIO_MIC_ON);
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    /* 9. Unplug headphones in DEFAULT mode -> returns to S10 speaker */
    remove_sink(12);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");

    /* 10. Normal call cycle without headphones */
    run_select_mode(CALL_AUDIO_MODE_CALL);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-earpiece");
    run_enable_speaker(TRUE);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");
    run_select_mode(CALL_AUDIO_MODE_DEFAULT);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_OFF);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");

    g_object_unref(pulse);
    drain_events();
}

static void test_boot_with_headphones_s10mic_first(void)
{
    CadPulse *pulse;

    /* Enumerate S10Mic card and headphone sink BEFORE S10 card and sink */
    reset_mock();
    add_s10mic_card_and_source(1, 20);
    add_s10mic_hp_sink(1, 11, PA_PORT_AVAILABLE_YES);
    add_s10_card_and_sink(0, 10);

    pulse = cad_pulse_get_default();
    drain_events();

    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");
    g_assert_cmpint(cad_pulse_get_audio_mode(), ==, CALL_AUDIO_MODE_DEFAULT);
    g_assert_cmpint(cad_pulse_get_speaker_state(), ==, CALL_AUDIO_SPEAKER_OFF);

    g_object_unref(pulse);
    drain_events();
}

static void test_boot_with_unplugged_alt_sink_ignored(void)
{
    CadPulse *pulse;

    /* Even if alt sink exists on S10Mic, PA_PORT_AVAILABLE_NO keeps S10 as default sink */
    reset_mock();
    add_s10mic_card_and_source(1, 20);
    add_s10mic_hp_sink(1, 11, PA_PORT_AVAILABLE_NO);
    add_s10_card_and_sink(0, 10);

    pulse = cad_pulse_get_default();
    drain_events();

    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");

    g_object_unref(pulse);
    drain_events();
}

static void test_late_s10mic_card_with_headphones(void)
{
    CadPulse *pulse;

    /* Start with S10 only, then S10Mic arrives late via CARD NEW with HP sink */
    reset_mock();
    add_s10_card_and_sink(0, 10);

    pulse = cad_pulse_get_default();
    drain_events();

    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");

    add_s10mic_card_and_source(1, 20);
    add_s10mic_hp_sink(1, 11, PA_PORT_AVAILABLE_YES);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_CARD | PA_SUBSCRIPTION_EVENT_NEW,
                     1, mock.ctx->sub_userdata);
    drain_events();

    g_assert_cmpstr(mock.default_source, ==, "alsa_input.platform-soc_0_abox-mic-card.analog-input");
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    g_object_unref(pulse);
    drain_events();
}

static void test_card_remove_and_rebind_mid_call(void)
{
    CadPulse *pulse;

    reset_mock();
    add_s10_card_and_sink(0, 10);
    add_s10mic_card_and_source(1, 20);

    pulse = cad_pulse_get_default();
    drain_events();

    /* Enter a call on earpiece, then simulate wireplumber restart removing all objects. */
    run_select_mode(CALL_AUDIO_MODE_CALL);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-earpiece");

    remove_sink(10);
    remove_source(20);
    remove_card(0);
    remove_card(1);
    drain_events();

    /* Re-add S10Mic first then S10 with new card/sink/source indices (split CARD/SINK NEW events). */
    add_s10mic_card_and_source(3, 21);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_CARD | PA_SUBSCRIPTION_EVENT_NEW,
                     3, mock.ctx->sub_userdata);
    drain_events();

    add_s10_card_and_sink(2, 12);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_CARD | PA_SUBSCRIPTION_EVENT_NEW,
                     2, mock.ctx->sub_userdata);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_SINK | PA_SUBSCRIPTION_EVENT_NEW,
                     12, mock.ctx->sub_userdata);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_SOURCE | PA_SUBSCRIPTION_EVENT_NEW,
                     21, mock.ctx->sub_userdata);
    drain_events();

    /* Call state stays on earpiece and all call operations succeed against new indices. */
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-earpiece");
    g_assert_cmpstr(mock.default_source, ==, "alsa_input.platform-soc_0_abox-mic-card.analog-input");

    run_enable_speaker(TRUE);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");
    run_enable_speaker(FALSE);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-earpiece");
    run_mute_mic(TRUE);
    g_assert_cmpint(cad_pulse_get_mic_state(), ==, CALL_AUDIO_MIC_OFF);
    run_select_mode(CALL_AUDIO_MODE_DEFAULT);
    g_assert_cmpint(cad_pulse_get_mic_state(), ==, CALL_AUDIO_MIC_ON);
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");

    /* Plugging headphones then removing S10Mic card restores S10 speaker cleanly. */
    add_s10mic_hp_sink(3, 13, PA_PORT_AVAILABLE_YES);
    mock.ctx->sub_cb(mock.ctx, PA_SUBSCRIPTION_EVENT_SINK | PA_SUBSCRIPTION_EVENT_NEW,
                     13, mock.ctx->sub_userdata);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-mic-card.analog-output");

    remove_card(3);
    drain_events();
    g_assert_cmpstr(mock.default_sink, ==, "alsa_output.platform-soc_0_abox-speaker-card.analog-stereo");
    g_assert_cmpstr(find_sink(mock.default_sink)->active_port->name, ==, "mb007-s10-speaker");

    g_object_unref(pulse);
    drain_events();
}

int main(int argc, char *argv[])
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/callaudiod/split-card/plug-unplug-and-call", test_plug_unplug_and_call_transitions);
    g_test_add_func("/callaudiod/split-card/boot-hp-s10mic-first", test_boot_with_headphones_s10mic_first);
    g_test_add_func("/callaudiod/split-card/boot-unplugged-alt-sink", test_boot_with_unplugged_alt_sink_ignored);
    g_test_add_func("/callaudiod/split-card/late-s10mic-with-hp", test_late_s10mic_card_with_headphones);
    g_test_add_func("/callaudiod/split-card/card-remove-rebind-mid-call", test_card_remove_and_rebind_mid_call);
    return g_test_run();
}
