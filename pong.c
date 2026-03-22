#include <furi.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <input/input.h>

#include <stdio.h>

#define SCREEN_W 128
#define SCREEN_H 64

#define PADDLE_W 3
#define PADDLE_H 12
#define BALL_SIZE 3

#define PLAYER_X 4
#define AI_X (SCREEN_W - 4 - PADDLE_W)

#define FRAME_MS 33
#define PLAYER_SPEED 3
#define AI_SPEED 2
#define WIN_SCORE 5

typedef enum {
    PongPhaseTitle,
    PongPhasePlaying,
    PongPhaseGameOver,
} PongPhase;

typedef struct {
    Gui* gui;
    ViewPort* view_port;
    FuriMessageQueue* input_queue;
    FuriMutex* mutex;

    bool running;
    bool up_pressed;
    bool down_pressed;

    PongPhase phase;

    int player_score;
    int ai_score;

    int player_y;
    int ai_y;

    int ball_x;
    int ball_y;
    int ball_vx;
    int ball_vy;
} PongApp;

static int clampi(int value, int min_value, int max_value) {
    if(value < min_value) return min_value;
    if(value > max_value) return max_value;
    return value;
}

static bool rects_overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return (ax < (bx + bw)) && ((ax + aw) > bx) && (ay < (by + bh)) && ((ay + ah) > by);
}

static void pong_apply_bounce(int* vy, int ball_y, int paddle_y) {
    const int ball_center = ball_y + (BALL_SIZE / 2);
    const int paddle_center = paddle_y + (PADDLE_H / 2);
    const int delta = ball_center - paddle_center;

    if(delta <= -4) {
        *vy = -2;
    } else if(delta < 0) {
        *vy = -1;
    } else if(delta == 0) {
        *vy = (*vy >= 0) ? 1 : -1;
    } else if(delta < 4) {
        *vy = 1;
    } else {
        *vy = 2;
    }
}

static void pong_reset_round(PongApp* app, bool serve_to_right) {
    app->player_y = (SCREEN_H - PADDLE_H) / 2;
    app->ai_y = (SCREEN_H - PADDLE_H) / 2;

    app->ball_x = (SCREEN_W - BALL_SIZE) / 2;
    app->ball_y = (SCREEN_H - BALL_SIZE) / 2;
    app->ball_vx = serve_to_right ? 2 : -2;
    app->ball_vy = ((app->player_score + app->ai_score) & 1) ? 1 : -1;

    app->up_pressed = false;
    app->down_pressed = false;
}

static void pong_start_new_game(PongApp* app) {
    app->player_score = 0;
    app->ai_score = 0;
    app->phase = PongPhasePlaying;
    pong_reset_round(app, true);
}

static void pong_draw_callback(Canvas* canvas, void* context) {
    PongApp* app = context;

    PongPhase phase;
    int player_score;
    int ai_score;
    int player_y;
    int ai_y;
    int ball_x;
    int ball_y;

    furi_mutex_acquire(app->mutex, FuriWaitForever);
    phase = app->phase;
    player_score = app->player_score;
    ai_score = app->ai_score;
    player_y = app->player_y;
    ai_y = app->ai_y;
    ball_x = app->ball_x;
    ball_y = app->ball_y;
    furi_mutex_release(app->mutex);

    canvas_clear(canvas);
    canvas_draw_frame(canvas, 0, 0, SCREEN_W, SCREEN_H);

    if(phase == PongPhaseTitle) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, SCREEN_W / 2, 10, AlignCenter, AlignTop, "PONG");

        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, SCREEN_W / 2, 28, AlignCenter, AlignTop, "Up/Down = move");
        canvas_draw_str_aligned(canvas, SCREEN_W / 2, 40, AlignCenter, AlignTop, "OK = start");
        canvas_draw_str_aligned(canvas, SCREEN_W / 2, 50, AlignCenter, AlignTop, "BACK = exit");
        return;
    }

    for(int y = 3; y < SCREEN_H - 3; y += 6) {
        canvas_draw_line(canvas, SCREEN_W / 2, y, SCREEN_W / 2, y + 2);
    }

    canvas_draw_box(canvas, PLAYER_X, player_y, PADDLE_W, PADDLE_H);
    canvas_draw_box(canvas, AI_X, ai_y, PADDLE_W, PADDLE_H);
    canvas_draw_box(canvas, ball_x, ball_y, BALL_SIZE, BALL_SIZE);

    char score[16];
    snprintf(score, sizeof(score), "%d   %d", player_score, ai_score);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, SCREEN_W / 2, 3, AlignCenter, AlignTop, score);

    if(phase == PongPhaseGameOver) {
        const char* winner = (player_score > ai_score) ? "You win" : "Flipper wins";
        canvas_draw_rframe(canvas, 19, 21, 90, 22, 3);
        canvas_draw_str_aligned(canvas, SCREEN_W / 2, 24, AlignCenter, AlignTop, winner);
        canvas_draw_str_aligned(canvas, SCREEN_W / 2, 35, AlignCenter, AlignTop, "OK = again");
    }
}

static void pong_input_callback(InputEvent* event, void* context) {
    PongApp* app = context;
    furi_message_queue_put(app->input_queue, event, 0);
}

static void pong_handle_event_locked(PongApp* app, const InputEvent* event) {
    if((event->key == InputKeyBack) && (event->type == InputTypeShort)) {
        app->running = false;
        return;
    }

    if(app->phase == PongPhaseTitle) {
        if((event->key == InputKeyOk) && (event->type == InputTypeShort)) {
            pong_start_new_game(app);
        }
        return;
    }

    if(app->phase == PongPhaseGameOver) {
        if((event->key == InputKeyOk) && (event->type == InputTypeShort)) {
            pong_start_new_game(app);
        }
        return;
    }

    if(event->key == InputKeyUp) {
        if(event->type == InputTypePress) {
            app->up_pressed = true;
        } else if(event->type == InputTypeRelease) {
            app->up_pressed = false;
        }
    } else if(event->key == InputKeyDown) {
        if(event->type == InputTypePress) {
            app->down_pressed = true;
        } else if(event->type == InputTypeRelease) {
            app->down_pressed = false;
        }
    }
}

static void pong_step_locked(PongApp* app) {
    if(app->phase != PongPhasePlaying) {
        return;
    }

    if(app->up_pressed && !app->down_pressed) {
        app->player_y -= PLAYER_SPEED;
    } else if(app->down_pressed && !app->up_pressed) {
        app->player_y += PLAYER_SPEED;
    }
    app->player_y = clampi(app->player_y, 1, SCREEN_H - PADDLE_H - 1);

    const int ball_center = app->ball_y + (BALL_SIZE / 2);
    const int ai_center = app->ai_y + (PADDLE_H / 2);
    if(ball_center < ai_center - 1) {
        app->ai_y -= AI_SPEED;
    } else if(ball_center > ai_center + 1) {
        app->ai_y += AI_SPEED;
    }
    app->ai_y = clampi(app->ai_y, 1, SCREEN_H - PADDLE_H - 1);

    app->ball_x += app->ball_vx;
    app->ball_y += app->ball_vy;

    if(app->ball_y <= 1) {
        app->ball_y = 1;
        app->ball_vy = -app->ball_vy;
    } else if(app->ball_y >= SCREEN_H - BALL_SIZE - 1) {
        app->ball_y = SCREEN_H - BALL_SIZE - 1;
        app->ball_vy = -app->ball_vy;
    }

    if((app->ball_vx < 0) &&
       rects_overlap(app->ball_x, app->ball_y, BALL_SIZE, BALL_SIZE, PLAYER_X, app->player_y, PADDLE_W, PADDLE_H)) {
        app->ball_x = PLAYER_X + PADDLE_W;
        app->ball_vx = -app->ball_vx;
        pong_apply_bounce(&app->ball_vy, app->ball_y, app->player_y);
    }

    if((app->ball_vx > 0) &&
       rects_overlap(app->ball_x, app->ball_y, BALL_SIZE, BALL_SIZE, AI_X, app->ai_y, PADDLE_W, PADDLE_H)) {
        app->ball_x = AI_X - BALL_SIZE;
        app->ball_vx = -app->ball_vx;
        pong_apply_bounce(&app->ball_vy, app->ball_y, app->ai_y);
    }

    if(app->ball_x < 0) {
        app->ai_score++;
        if(app->ai_score >= WIN_SCORE) {
            app->phase = PongPhaseGameOver;
            app->up_pressed = false;
            app->down_pressed = false;
        } else {
            pong_reset_round(app, false);
        }
        return;
    }

    if(app->ball_x > SCREEN_W - BALL_SIZE) {
        app->player_score++;
        if(app->player_score >= WIN_SCORE) {
            app->phase = PongPhaseGameOver;
            app->up_pressed = false;
            app->down_pressed = false;
        } else {
            pong_reset_round(app, true);
        }
        return;
    }
}

int32_t pong_zero_app(void* p) {
    (void)p;

    PongApp app = {0};
    app.running = true;
    app.phase = PongPhaseTitle;
    app.player_y = (SCREEN_H - PADDLE_H) / 2;
    app.ai_y = (SCREEN_H - PADDLE_H) / 2;
    app.ball_x = (SCREEN_W - BALL_SIZE) / 2;
    app.ball_y = (SCREEN_H - BALL_SIZE) / 2;
    app.ball_vx = 2;
    app.ball_vy = 1;

    app.input_queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    app.mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app.view_port = view_port_alloc();
    app.gui = furi_record_open(RECORD_GUI);

    view_port_draw_callback_set(app.view_port, pong_draw_callback, &app);
    view_port_input_callback_set(app.view_port, pong_input_callback, &app);
    gui_add_view_port(app.gui, app.view_port, GuiLayerFullscreen);
    view_port_update(app.view_port);

    uint32_t next_tick = furi_get_tick();

    while(app.running) {
        bool needs_redraw = false;
        InputEvent event;

        while(furi_message_queue_get(app.input_queue, &event, 0) == FuriStatusOk) {
            furi_mutex_acquire(app.mutex, FuriWaitForever);
            pong_handle_event_locked(&app, &event);
            furi_mutex_release(app.mutex);
            needs_redraw = true;
        }

        const uint32_t now = furi_get_tick();
        if((int32_t)(now - next_tick) >= 0) {
            furi_mutex_acquire(app.mutex, FuriWaitForever);
            pong_step_locked(&app);
            furi_mutex_release(app.mutex);
            needs_redraw = true;
            next_tick = now + FRAME_MS;
        }

        if(needs_redraw) {
            view_port_update(app.view_port);
        }

        furi_delay_ms(1);
    }

    gui_remove_view_port(app.gui, app.view_port);
    view_port_free(app.view_port);
    furi_record_close(RECORD_GUI);
    furi_message_queue_free(app.input_queue);
    furi_mutex_free(app.mutex);

    return 0;
}
