// Xiaozhi voice service: the OS owns network/audio workers; apps only issue commands from the frame loop.
#pragma once

#include <stdbool.h>
#include <stddef.h>

struct fig_app;

typedef enum {
    FIG_XIAOZHI_CONNECTING,
    FIG_XIAOZHI_ACTIVATING,
    FIG_XIAOZHI_READY,
    FIG_XIAOZHI_LISTENING,
    FIG_XIAOZHI_THINKING,
    FIG_XIAOZHI_SPEAKING,
    FIG_XIAOZHI_ERROR,
} fig_xiaozhi_state_t;

typedef struct {
    fig_xiaozhi_state_t state;
    char activation_code[16];
    char error[80];
    bool microphone_live;
} fig_xiaozhi_snapshot_t;

/// Starts the single OS-owned Xiaozhi service once, then associates it with this app.
void fig_xiaozhi_start(const struct fig_app *app);
/// Starts an automatic-VAD listening turn. Call from the frame loop after microphone permission is granted.
void fig_xiaozhi_listen(const struct fig_app *app);
/// Leaves the foreground screen, stops pending recording/playback and closes its chat session.
void fig_xiaozhi_leave(const struct fig_app *app);
/// Ends the current listening turn and submits its audio.
void fig_xiaozhi_stop_listening(const struct fig_app *app);
/// Interrupts spoken audio and starts a fresh listening turn.
void fig_xiaozhi_interrupt(const struct fig_app *app);
/// Advances microphone permission, worker commands and foreground cleanup from the frame loop.
void fig_xiaozhi_step(const struct fig_app *app);
/// Copies the latest state. The output is always zero-terminated.
void fig_xiaozhi_snapshot(const struct fig_app *app, fig_xiaozhi_snapshot_t *out);
