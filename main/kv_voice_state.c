#include "kv_voice_state.h"
#include <string.h>

static bool resting(const kv_voice_machine_t *m)
{
    return m->state == KV_IDLE || m->state == KV_MESSAGE_READY;
}
static kv_voice_action_t play(kv_voice_machine_t *m, kv_voice_action_t action)
{
    m->state = KV_PLAYING;
    m->stop_requested = false;
    return action;
}
void kv_voice_machine_init(kv_voice_machine_t *m)
{
    memset(m, 0, sizeof(*m));
    m->state = KV_IDLE;
}
kv_voice_action_t kv_voice_control(kv_voice_machine_t *m, kv_voice_control_t c)
{
    switch (c) {
    case KV_SET_DOWN:
        if (m->set_held) break;
        m->set_held = true;
        m->mode_valid = false;
        if (m->state == KV_PLAYING) {
            m->stop_requested = true;
            return KV_ACTION_STOP;
        }
        if (resting(m)) {
            m->state = KV_RECORDING;
            m->has_message = false;
            m->stop_requested = false;
            return KV_ACTION_RECORD;
        }
        break;
    case KV_SET_UP:
        m->set_held = false;
        if (m->state == KV_RECORDING) {
            m->stop_requested = true;
            return KV_ACTION_STOP;
        }
        break;
    case KV_MODE_DOWN:
        if (!m->mode_held) {
            m->mode_held = true;
            m->mode_long = false;
            m->mode_valid = resting(m) && !m->set_held;
        }
        break;
    case KV_MODE_LONG:
        if (!m->mode_held || m->mode_long) break;
        m->mode_long = true;
        if (m->mode_valid && resting(m) && !m->set_held)
            return play(m, KV_ACTION_PLAY_REFERENCE);
        break;
    case KV_MODE_UP: {
        bool accepted = m->mode_held && m->mode_valid && !m->mode_long && resting(m) && !m->set_held;
        m->mode_held = m->mode_valid = m->mode_long = false;
        if (accepted) {
            if (!m->has_message) return KV_ACTION_NO_MESSAGE;
            return play(m, KV_ACTION_PLAY_MESSAGE);
        }
        break;
    }
    case KV_VOLUME_UP:
    case KV_VOLUME_DOWN:
        if (resting(m) && !m->set_held)
            return c == KV_VOLUME_UP ? KV_ACTION_VOLUME_UP : KV_ACTION_VOLUME_DOWN;
        break;
    case KV_TONE_REQUEST:
        if (resting(m) && !m->set_held) return play(m, KV_ACTION_TONE);
        break;
    default:
        break;
    }
    return KV_ACTION_NONE;
}
void kv_voice_finished(kv_voice_machine_t *m, bool success, bool recorded_samples)
{
    if (!success) {
        m->state = KV_ERROR;
        m->mode_valid = false;
        m->stop_requested = true;
        return;
    }
    if (m->state != KV_RECORDING && m->state != KV_PLAYING) return;
    if (m->state == KV_RECORDING) m->has_message = recorded_samples;
    m->state = m->has_message ? KV_MESSAGE_READY : KV_IDLE;
    /* set_held survives completion: a stop or the 5s limit cannot re-arm SET. */
}
const char *kv_voice_state_name(kv_voice_state_t s)
{
    switch (s) {
    case KV_IDLE: return "IDLE";
    case KV_RECORDING: return "RECORDING";
    case KV_MESSAGE_READY: return "MESSAGE_READY";
    case KV_PLAYING: return "PLAYING";
    case KV_ERROR: return "ERROR";
    default: return "UNKNOWN";
    }
}
