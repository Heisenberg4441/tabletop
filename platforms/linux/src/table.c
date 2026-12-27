#include "table.h"
#include "engine.h"
#include "solitaire.h"
#include <math.h>
#include <pango/pangocairo.h>

const Game games[] = {
    {"pool",
     "Pool",
     "Eight-ball, nine-ball and practice",
     {"Eight-ball", "Nine-ball", "Practice"},
     {"{\"mode\":\"eightBall\"}", "{\"mode\":\"nineBall\"}", "{\"mode\":\"practice\"}"}},
    {"poker",
     "Poker",
     "No-limit Texas Hold’em",
     {"Tournament · 5 opponents", "Tournament · 3 opponents", "Heads-up", "Cash game"},
     {"{}", "{\"opponents\":3}", "{\"opponents\":1}", "{\"mode\":\"cash\"}"}},
    {"blackjack",
     "Blackjack",
     "Beat the dealer to twenty-one",
     {"6 decks", "1 deck", "2 decks", "8 decks"},
     {"{}", "{\"decks\":1}", "{\"decks\":2}", "{\"decks\":8}"}},
    {"durak",
     "Durak",
     "Throw-ins and transfers",
     {"2 players", "3 players", "4 players", "2 players · Transfers"},
     {"{}", "{\"players\":3}", "{\"players\":4}", "{\"variant\":\"perevodnoy\"}"}},
    {"solitaire",
     "Solitaire",
     "Klondike, draw one or three",
     {"Draw one", "Draw three"},
     {"{}", "{\"drawCount\":3}"}},
};

Table table;
static JsonObject *response;
static const char *current;
static double pool_aim;
static gboolean aim_locked;
static gint64 replay_start, bot_due;
static const char *automatic;
static SolitaireAnimation solitaire_animation;
static SolitaireLayout solitaire_layout;
static double solitaire_width, solitaire_height, win_started;
static int solitaire_layout_valid, solitaire_won, win_pending;
static int animations_enabled = 1, animation_dirty;
static JsonObject *pending_click;
static char requested_action[32];

static double animation_time(void) { return g_get_monotonic_time() / (double)G_USEC_PER_SEC; }

static const char *suits[] = {"♣", "♦", "♥", "♠"};
static const char *ranks[] = {"A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};
static JsonObject *object(JsonObject *o, const char *key) {
    return o && json_object_has_member(o, key) ? json_object_get_object_member(o, key) : NULL;
}
static JsonArray *array(JsonObject *o, const char *key) {
    return o && json_object_has_member(o, key) ? json_object_get_array_member(o, key) : NULL;
}
static const char *string(JsonObject *o, const char *key) {
    return o && json_object_has_member(o, key) ? json_object_get_string_member(o, key) : "";
}
static int number(JsonObject *o, const char *key) {
    return o && json_object_has_member(o, key) ? (int)json_object_get_int_member(o, key) : 0;
}
static int boolean(JsonObject *o, const char *key) {
    return o && json_object_has_member(o, key) ? json_object_get_boolean_member(o, key) : 0;
}
static int card_code(JsonNode *node) {
    if (!node)
        return 0;
    if (JSON_NODE_HOLDS_VALUE(node))
        return (int)(json_node_get_int(node) % 52);
    return number(json_node_get_object(node), "code");
}
static JsonNode *member(JsonArray *a, guint i) {
    return i < json_array_get_length(a) ? json_array_get_element(a, i) : NULL;
}
static JsonObject *member_object(JsonArray *a, guint i) {
    JsonNode *n = member(a, i);
    return n ? json_node_get_object(n) : NULL;
}
static void clear_response(void) {
    if (response)
        json_object_unref(response);
    response = NULL;
}

static void text(cairo_t *cr, const char *value, double x, double y, double size, double red, double green,
                 double blue, int centre) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    char font[64];
    g_snprintf(font, sizeof font, "Sans %.1fpx", size);
    PangoFontDescription *description = pango_font_description_from_string(font);
    pango_layout_set_font_description(layout, description);
    pango_font_description_free(description);
    pango_layout_set_text(layout, value, -1);
    int width, height;
    pango_layout_get_pixel_size(layout, &width, &height);
    cairo_set_source_rgb(cr, red, green, blue);
    cairo_move_to(cr, centre ? x - width / 2.0 : x, y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static void rounded(cairo_t *cr, double x, double y, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI_2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI_2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI_2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI_2);
    cairo_close_path(cr);
}

static void draw_card(cairo_t *cr, int code, int down, double x, double y, double w) {
    if (code < 0 || code > 51 || w <= 0)
        return;
    double h = w * 1.4, radius = w * 0.065;
    cairo_save(cr);
    rounded(cr, x + w * 0.012, y + w * 0.025, w, h, radius);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.30);
    cairo_fill(cr);
    rounded(cr, x, y, w, h, radius);
    cairo_clip(cr);
    cairo_pattern_t *paper = cairo_pattern_create_linear(x, y, x + w, y + h);
    if (down) {
        cairo_pattern_add_color_stop_rgb(paper, 0, 0.12, 0.29, 0.40);
        cairo_pattern_add_color_stop_rgb(paper, 1, 0.035, 0.12, 0.22);
    } else {
        cairo_pattern_add_color_stop_rgb(paper, 0, 1, 0.995, 0.97);
        cairo_pattern_add_color_stop_rgb(paper, 1, 0.91, 0.925, 0.90);
    }
    cairo_set_source(cr, paper);
    cairo_paint(cr);
    cairo_pattern_destroy(paper);
    if (down) {
        double step = MAX(5, w / 8);
        cairo_set_line_width(cr, MAX(0.55, w * 0.006));
        cairo_set_source_rgba(cr, 0.65, 0.83, 0.88, 0.18);
        for (double d = -h; d < w + h; d += step) {
            cairo_move_to(cr, x + d, y);
            cairo_line_to(cr, x + d + h, y + h);
            cairo_move_to(cr, x + d, y + h);
            cairo_line_to(cr, x + d + h, y);
        }
        cairo_stroke(cr);
        rounded(cr, x + w * 0.065, y + w * 0.065, w * 0.87, h - w * 0.13, radius * 0.65);
        cairo_set_source_rgba(cr, 0.88, 0.73, 0.42, 0.72);
        cairo_set_line_width(cr, MAX(0.8, w * 0.012));
        cairo_stroke(cr);
        double cx = x + w / 2, cy = y + h / 2, side = w * 0.25;
        cairo_move_to(cr, cx, cy - side);
        cairo_line_to(cr, cx + side, cy);
        cairo_line_to(cr, cx, cy + side);
        cairo_line_to(cr, cx - side, cy);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 0.95, 0.82, 0.52, 0.75);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    cairo_save(cr);
    rounded(cr, x, y, w, h, radius);
    cairo_set_source_rgba(cr, down ? 0.025 : 0.16, down ? 0.07 : 0.19, down ? 0.11 : 0.17, 0.75);
    cairo_set_line_width(cr, MAX(0.65, w * 0.007));
    cairo_stroke(cr);
    cairo_restore(cr);
    if (down)
        return;

    double red = code / 13 == 1 || code / 13 == 2;
    double r = red ? 0.72 : 0.055, g = red ? 0.075 : 0.07, b = red ? 0.13 : 0.085;
    text(cr, ranks[code % 13], x + w * 0.075, y + w * 0.045, w * 0.205, r, g, b, 0);
    text(cr, suits[code / 13], x + w * 0.075, y + w * 0.265, w * 0.19, r, g, b, 0);
    text(cr, suits[code / 13], x + w / 2, y + h * 0.42, w * 0.48, r, g, b, 1);
    cairo_save(cr);
    cairo_translate(cr, x + w * 0.925, y + h - w * 0.045);
    cairo_rotate(cr, G_PI);
    text(cr, ranks[code % 13], 0, 0, w * 0.16, r, g, b, 0);
    text(cr, suits[code / 13], 0, w * 0.18, w * 0.15, r, g, b, 0);
    cairo_restore(cr);
}

static int copy_cards(JsonArray *source, unsigned char *destination) {
    if (!source)
        return 0;
    int count = MIN(SOLITAIRE_CARD_COUNT, (int)json_array_get_length(source));
    for (int i = 0; i < count; i++)
        destination[i] = card_code(member(source, i));
    return count;
}

static void solitaire_board(SolitaireBoard *board) {
    memset(board, 0, sizeof *board);
    JsonObject *game = object(response, "state");
    board->stock_count = copy_cards(array(game, "stock"), board->stock);
    board->waste_count = copy_cards(array(game, "waste"), board->waste);
    JsonArray *foundations = array(game, "foundations");
    for (int i = 0; i < 4; i++)
        board->foundations[i] = (int)json_array_get_int_element(foundations, i);
    JsonArray *tableau = array(game, "tableau");
    for (int column = 0; column < 7; column++) {
        JsonObject *pile = member_object(tableau, column);
        board->down_count[column] = copy_cards(array(pile, "down"), board->tableau_down[column]);
        board->up_count[column] = copy_cards(array(pile, "up"), board->tableau_up[column]);
    }
    board->waste_fan = number(game, "wasteFan");
}

static void clear_pending_click(void) {
    if (pending_click)
        json_object_unref(pending_click);
    pending_click = NULL;
}

static void reset_solitaire_presentation(void) {
    solitaire_animation_reset(&solitaire_animation);
    solitaire_layout_valid = 0;
    solitaire_won = win_pending = 0;
    win_started = 0;
    clear_pending_click();
}

void table_set_animations_enabled(int enabled) {
    int was_active = table_animating();
    animations_enabled = enabled != 0;
    if (!animations_enabled) {
        solitaire_animation_reset(&solitaire_animation);
        win_started = 0;
        win_pending = 0;
        animation_dirty |= was_active;
    }
}

int table_animating(void) {
    if (!current || strcmp(current, "solitaire"))
        return 0;
    double now = animation_time();
    return solitaire_animation_busy(&solitaire_animation, now) || win_pending ||
           (win_started > 0 && now - win_started < 10.5);
}

// One request at a time. Only the UI thread swaps the visible snapshot.
static GThread *worker;
static gint completed;
static gint64 deadline;
typedef struct {
    const char *game;
    char *action;
    JsonObject *params;
} Request;

static gpointer exchange(gpointer data) {
    Request *request = data;
    JsonObject *next = request->action ? engine_call(request->game, request->action, request->params)
                                       : engine_restore(request->game);
    if (request->params)
        json_object_unref(request->params);
    g_free(request->action);
    g_free(request);
    g_atomic_int_set(&completed, 1);
    return next;
}

static void call_game(const char *action, JsonObject *params) {
    if (!current || table.busy || table.replay) {
        if (params)
            json_object_unref(params);
        return;
    }
    Request *request = g_new(Request, 1);
    *request = (Request){current, g_strdup(action), params};
    automatic = NULL;
    g_strlcpy(requested_action, action ? action : "", sizeof requested_action);
    table.busy = 1;
    g_atomic_int_set(&completed, 0);
    deadline = g_get_monotonic_time() + 90 * G_USEC_PER_SEC;
    worker = g_thread_new("engine", exchange, request);
}

int table_init(void) { return engine_start(); }

void table_leave(void) {
    automatic = NULL;
    current = NULL;
    table.game = NULL;
    table.replay = 0;
    reset_solitaire_presentation();
    clear_response();
}

void table_stop(void) {
    if (worker) {
        engine_cancel();
        JsonObject *last = g_thread_join(worker);
        if (last)
            json_object_unref(last);
    }
    table_leave();
    engine_stop();
}

void table_open(int index) {
    if (table.busy)
        return;
    table_leave();
    table = (Table){.game = &games[index]};
    current = table.game->name;
    pool_aim = 0;
    aim_locked = FALSE;
    call_game(NULL, NULL);
}

void table_new(int choice) {
    if (!current || table.busy || table.replay || choice < 0 || choice >= 5 || !table.game->settings[choice])
        return;
    g_autoptr(JsonNode) params = json_from_string(table.game->settings[choice], NULL);
    pool_aim = 0;
    aim_locked = FALSE;
    clear_pending_click();
    call_game("new", json_object_ref(json_node_get_object(params)));
}

static void add_action(const char *label, const char *action) {
    g_assert(table.count < ACTION_LIMIT);
    Action *item = &table.actions[table.count++];
    g_strlcpy(item->label, label, sizeof item->label);
    g_strlcpy(item->action, action, sizeof item->action);
    item->amount = 0;
}

static void add_bet(int amount) {
    char label[24];
    g_snprintf(label, sizeof label, "+%d", amount);
    add_action(label, "bet");
    table.actions[table.count - 1].amount = amount;
}

void table_act(int index) {
    if (index < 0 || index >= table.count || table.busy || table.replay)
        return;
    const Action *item = &table.actions[index];
    const char *name = item->action;
    if (item->amount) {
        JsonObject *p = json_object_new();
        json_object_set_int_member(p, "amount", item->amount);
        call_game("bet", p);
        return;
    }
    if (!g_strcmp0(name, "take_special") || !g_strcmp0(name, "pass_special")) {
        JsonObject *p = json_object_new();
        json_object_set_string_member(p, "kind", !g_strcmp0(name, "take_special") ? "take" : "pass");
        call_game("play", p);
        return;
    }
    if (!g_strcmp0(name, "insurance_yes") || !g_strcmp0(name, "insurance_no")) {
        JsonObject *p = json_object_new();
        json_object_set_boolean_member(p, "take", !g_strcmp0(name, "insurance_yes"));
        call_game("insurance", p);
        return;
    }
    if (g_str_has_prefix(name, "poker_")) {
        JsonObject *p = json_object_new();
        json_object_set_string_member(p, "kind", name + 6);
        if (!g_strcmp0(name, "poker_raise")) {
            JsonObject *options = object(response, "options");
            json_object_set_string_member(p, "kind", boolean(options, "canBet") ? "bet" : "raise");
            json_object_set_int_member(p, "total", table.value);
        }
        call_game("play", p);
        return;
    }
    if (!g_strcmp0(name, "pool_shoot")) {
        JsonObject *p = json_object_new();
        json_object_set_double_member(p, "aim", pool_aim);
        json_object_set_double_member(p, "power", table.value / 100.0);
        aim_locked = FALSE;
        call_game("shoot", p);
        return;
    }
    call_game(name, NULL);
}

void table_command(const char *action) {
    for (int i = 0; i < table.count; i++) {
        if (!strcmp(table.actions[i].action, action)) {
            table_act(i);
            return;
        }
    }
}

static void refresh(void) {
    table.count = table.maximum = 0;
    table.error = 0;
    automatic = NULL;
    JsonObject *game = object(response, "state");
    const char *phase = string(response, "phase");
    char *status = table.status;
    size_t size = sizeof table.status;
    if (!strcmp(current, "solitaire")) {
        g_snprintf(status, size, "%sScore %d   ·   Moves %d",
                   boolean(response, "won") ? "You win!   ·   " : "", number(response, "score"),
                   number(response, "moves"));
        if (boolean(response, "canUndo"))
            add_action("Undo", "undo");
        if (boolean(response, "canRedo"))
            add_action("Redo", "redo");
        add_action("Hint", "hint");
        add_action("Auto finish", "autoFinish");
    } else if (!strcmp(current, "blackjack")) {
        g_snprintf(status, size, "Bankroll %g   ·   Bet %d   ·   Minimum 10",
                   json_object_get_double_member(response, "bankroll"), number(response, "pendingBet"));
        if (!strcmp(phase, "betting") || !strcmp(phase, "settled")) {
            if (boolean(response, "isBroke"))
                add_action("New bankroll", "resetBankroll");
            else {
                add_bet(5);
                add_bet(10);
                add_bet(25);
                add_bet(100);
                add_bet(500);
                if (boolean(response, "canDeal"))
                    add_action("Deal", "deal");
                if (boolean(response, "canRebet"))
                    add_action("Rebet", "rebet");
                if (number(response, "pendingBet"))
                    add_action("Clear", "clearBet");
            }
        } else if (!strcmp(phase, "insurance")) {
            add_action("Insurance", "insurance_yes");
            add_action("Decline", "insurance_no");
        } else if (boolean(response, "needsAdvance"))
            automatic = "advance";
        else {
            JsonArray *legal = array(response, "legalActions");
            for (guint i = 0; i < json_array_get_length(legal); i++) {
                const char *name = json_array_get_string_element(legal, i);
                add_action(name, name);
                table.actions[i].label[0] = g_ascii_toupper(name[0]);
            }
        }
    } else if (!strcmp(current, "durak")) {
        JsonObject *result = object(game, "result");
        const char *turn = number(game, "actor") ? "Computer’s turn" : "Your turn";
        if (result)
            turn = object(result, "draw")                  ? "Draw"
                   : number(object(result, "durak"), "_0") ? "You win"
                                                           : "You lose";
        g_snprintf(status, size, "Trump %s   ·   Stock %u   ·   %s",
                   suits[card_code(json_object_get_member(game, "trumpCard")) / 13],
                   json_array_get_length(array(game, "stock")), turn);
        if (!result && number(game, "actor"))
            automatic = "bot";
        else if (!strcmp(string(game, "phase"), "defend"))
            add_action("Take", "take_special");
        else if (!strcmp(string(game, "phase"), "throwIn") || !strcmp(string(game, "phase"), "pileOn"))
            add_action("Pass", "pass_special");
    } else if (!strcmp(current, "poker")) {
        JsonObject *options = object(response, "options");
        static const char *streets[] = {"Preflop", "Flop", "Turn", "River", "Showdown"};
        int street = number(response, "street");
        g_snprintf(status, size, "%s   ·   Pot %d", streets[CLAMP(street, 0, 4)], number(response, "pot"));
        if (options && !number(options, "seat")) {
            if (boolean(options, "canFold"))
                add_action("Fold", "poker_fold");
            if (boolean(options, "canCheck"))
                add_action("Check", "poker_check");
            if (boolean(options, "canCall")) {
                char label[32];
                g_snprintf(label, sizeof label, "Call %d", number(options, "callAmount"));
                add_action(label, "poker_call");
            }
            if (boolean(options, "canRaise") || boolean(options, "canBet")) {
                table.maximum = number(options, "maxTotal");
                table.value = table.minimum = MIN(table.maximum, number(options, "minTotal"));
                add_action(boolean(options, "canBet") ? "Bet" : "Raise", "poker_raise");
                add_action("All-in", "poker_allIn");
            }
        } else if (!strcmp(phase, "betweenHands") || !strcmp(phase, "gameOver")) {
            g_snprintf(status, size, "%s%s", string(response, "result"),
                       !strcmp(phase, "gameOver") ? "   ·   Game over" : "");
            if (!strcmp(phase, "betweenHands"))
                add_action("Next hand", "startHand");
            if (boolean(response, "canTopUp"))
                add_action("Top up", "topUp");
        } else
            automatic = options ? "bot" : "advance";
    } else {
        JsonObject *rules = object(game, "rules");
        const char *hint = json_object_has_member(rules, "ballInHand") ? "Click to aim · Right-click to place"
                                                                       : "Click to aim";
        if (boolean(response, "over"))
            hint = number(rules, "winner") ? "You lose" : "You win";
        else if (boolean(response, "computer")) {
            automatic = "bot";
            hint = "Computer’s turn";
        } else {
            table.minimum = 5;
            table.maximum = 100;
            table.value = 65;
            add_action("Shoot", "pool_shoot");
        }
        const char *mode = string(rules, "mode");
        const char *label = !strcmp(mode, "eightBall")  ? "Eight-ball"
                            : !strcmp(mode, "nineBall") ? "Nine-ball"
                                                        : "Practice";
        g_snprintf(status, size, "%s   ·   %s", label, hint);
    }
    if (boolean(response, "saveFailed"))
        g_strlcpy(status, "Could not save this game. Check available disk space.", size);
    bot_due = g_get_monotonic_time() + 480000;
}

static double replay_time(void) { return (g_get_monotonic_time() - replay_start) / 1e6; }

static void prepare_solitaire_transition(void) {
    SolitaireBoard board;
    solitaire_board(&board);
    if (solitaire_width < 1 || solitaire_height < 1) {
        solitaire_width = 1120;
        solitaire_height = 660;
    }
    SolitaireLayout next, previous = solitaire_layout;
    solitaire_compute_layout(&board, solitaire_width, solitaire_height, &next);
    int had_layout = solitaire_layout_valid;
    int was_won = solitaire_won;
    double now = animation_time();
    solitaire_animation_transition(&solitaire_animation, had_layout ? &previous : NULL, &next, now,
                                   !strcmp(requested_action, "new"), animations_enabled);
    solitaire_layout = next;
    solitaire_layout_valid = 1;
    solitaire_won = boolean(response, "won");
    win_started = 0;
    win_pending = solitaire_won && !was_won && animations_enabled;
}

static void ensure_solitaire_layout(double width, double height) {
    if (solitaire_layout_valid && fabs(width - solitaire_width) < 0.01 &&
        fabs(height - solitaire_height) < 0.01)
        return;
    SolitaireBoard board;
    solitaire_board(&board);
    solitaire_width = width;
    solitaire_height = height;
    solitaire_compute_layout(&board, width, height, &solitaire_layout);
    solitaire_layout_valid = 1;
    solitaire_animation_reset(&solitaire_animation);
    win_started = win_started > 0 && solitaire_won ? animation_time() - 11 : 0;
    win_pending = 0;
}

int table_tick(void) {
    if (worker) {
        if (!g_atomic_int_get(&completed)) {
            if (g_get_monotonic_time() > deadline)
                engine_cancel();
            return IDLE;
        }
        JsonObject *next = g_thread_join(worker);
        worker = NULL;
        table.busy = 0;
        if (!current) {
            if (next)
                json_object_unref(next);
            return REFRESH;
        }
        if (!next) {
            // Recover from a timeout or broken pipe on the next visit.
            engine_stop();
            int restarted = engine_start();
            table.error = 1;
            table.count = table.maximum = 0;
            if (!restarted) {
                g_strlcpy(table.status, "Could not restart the engine. Check the installation.",
                          sizeof table.status);
                return REFRESH;
            }
            g_strlcpy(table.status, "Could not apply that action. Reopen the game from the library.",
                      sizeof table.status);
            return REFRESH;
        }
        clear_response();
        response = next;
        if (!g_strcmp0(current, "solitaire"))
            prepare_solitaire_transition();
        if (object(response, "replay")) {
            replay_start = g_get_monotonic_time();
            table.replay = 1;
            table.count = table.maximum = 0;
            return REFRESH;
        }
        refresh();
        if (pending_click && current && !table.replay) {
            JsonObject *queued = pending_click;
            pending_click = NULL;
            call_game("click", queued);
        }
        return REFRESH;
    }
    if (table.replay) {
        if (replay_time() < json_object_get_double_member(object(response, "replay"), "duration"))
            return REPAINT;
        table.replay = 0;
        refresh();
        return REFRESH;
    }
    if (animation_dirty) {
        animation_dirty = 0;
        return REPAINT;
    }
    if (current && !strcmp(current, "solitaire")) {
        double now = animation_time();
        int moving = solitaire_animation_tick(&solitaire_animation, now);
        if (win_pending && !solitaire_animation_busy(&solitaire_animation, now)) {
            win_pending = 0;
            win_started = now;
            moving = 1;
        }
        if (moving || (win_started > 0 && now - win_started < 10.5))
            return REPAINT;
    }
    if (automatic && g_get_monotonic_time() >= bot_due)
        call_game(automatic, NULL);
    return IDLE;
}

static double hand_step(guint count) { return count < 2 ? 78 : fmin(78, 880.0 / (count - 1)); }
static double hand_left(guint count) { return (934 - (count - 1.0) * hand_step(count)) / 2; }

static int replay_ball(int n, double *x, double *y) {
    JsonArray *tracks = array(object(response, "replay"), "tracks");
    double t = replay_time();
    for (guint i = 0; i < json_array_get_length(tracks); i++) {
        JsonObject *track = member_object(tracks, i);
        if (number(track, "number") != n)
            continue;
        JsonArray *keys = array(track, "keys");
        guint lo = 0, hi = json_array_get_length(keys);
        if (!hi)
            return 0;
        while (lo + 1 < hi) {
            guint mid = (lo + hi) / 2;
            if (json_object_get_double_member(member_object(keys, mid), "time") <= t)
                lo = mid;
            else
                hi = mid;
        }
        JsonObject *key = member_object(keys, lo);
        *x = json_object_get_double_member(key, "x");
        *y = json_object_get_double_member(key, "y");
        return json_object_get_double_member(key, "drop") >= 1 ? -1 : 1;
    }
    return 0;
}
static void paint_felt(cairo_t *cr, double width, double height) {
    cairo_pattern_t *felt = cairo_pattern_create_radial(width * 0.46, height * 0.35, 20,
                                                        width * 0.5, height * 0.45,
                                                        MAX(width, height) * 0.75);
    cairo_pattern_add_color_stop_rgb(felt, 0, 0.105, 0.34, 0.255);
    cairo_pattern_add_color_stop_rgb(felt, 1, 0.025, 0.13, 0.105);
    cairo_set_source(cr, felt);
    cairo_paint(cr);
    cairo_pattern_destroy(felt);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.012);
    cairo_set_line_width(cr, 0.6);
    for (double y = 1; y < height; y += 5) {
        cairo_move_to(cr, 0, y);
        cairo_line_to(cr, width, y + 1);
    }
    cairo_stroke(cr);
}

static double solitaire_column_x(int column) {
    return solitaire_layout.origin_x + column * (solitaire_layout.card_width + solitaire_layout.column_gap);
}

static void draw_slot(cairo_t *cr, double x, double y, int suit, int stock) {
    double w = solitaire_layout.card_width, h = solitaire_layout.card_height;
    rounded(cr, x + 0.75, y + 0.75, w - 1.5, h - 1.5, solitaire_layout.corner_radius);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.08);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.85, 0.94, 0.89, 0.22);
    cairo_set_line_width(cr, MAX(0.8, w * 0.010));
    cairo_stroke(cr);
    if (suit >= 0) {
        text(cr, suits[suit], x + w / 2, y + h * 0.29, w * 0.43, 0.78, 0.88, 0.83, 1);
    } else if (stock) {
        double cx = x + w / 2, cy = y + h / 2, radius = w * 0.19;
        cairo_set_source_rgba(cr, 0.85, 0.94, 0.89, 0.38);
        cairo_set_line_width(cr, MAX(1.2, w * 0.022));
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_arc(cr, cx, cy, radius, -G_PI * 0.35, G_PI * 1.15);
        cairo_stroke(cr);
        double ax = cx + radius * cos(-G_PI * 0.35), ay = cy + radius * sin(-G_PI * 0.35);
        cairo_move_to(cr, ax - radius * 0.45, ay - radius * 0.45);
        cairo_line_to(cr, ax, ay);
        cairo_line_to(cr, ax + radius * 0.45, ay + radius * 0.12);
        cairo_stroke(cr);
    }
}

static void draw_visual_card(cairo_t *cr, const SolitairePlacement *placement, SolitaireVisual visual) {
    double w = solitaire_layout.card_width, h = solitaire_layout.card_height;
    cairo_save(cr);
    if (visual.moving && visual.lift > 0.01) {
        rounded(cr, visual.x + w * 0.035, visual.y + h * (0.025 + visual.lift * 0.035), w, h,
                solitaire_layout.corner_radius);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.16 + visual.lift * 0.15);
        cairo_fill(cr);
    }
    cairo_translate(cr, visual.x + w / 2, visual.y);
    cairo_scale(cr, visual.scale_x, 1);
    draw_card(cr, placement->code, !visual.face_up, -w / 2, 0, w);
    cairo_restore(cr);
}

static int covered_card(const SolitaireBoard *board, const SolitairePlacement *placement) {
    if (placement->pile == SOLITAIRE_STOCK)
        return placement->index_in_pile < board->stock_count - 1;
    if (placement->pile == SOLITAIRE_FOUNDATION)
        return placement->index_in_pile < board->foundations[placement->pile_index] - 1;
    if (placement->pile == SOLITAIRE_WASTE) {
        int fan = CLAMP(board->waste_fan, 1, 3);
        return placement->index_in_pile < board->waste_count - fan;
    }
    return 0;
}

static double win_launch_time(const SolitairePlacement *placement) {
    int rank = placement->code % 13, suit = placement->code / 13;
    return win_started + ((12 - rank) * 4 + suit) * 0.09;
}

static int win_position(const SolitairePlacement *placement, double now, double *x, double *y) {
    double t = now - win_launch_time(placement);
    if (t < 0)
        return 0;
    double w = solitaire_layout.card_width;
    double direction = placement->pile_index < 2 ? 1 : -1;
    double speed = w * (1.55 + ((placement->code * 37) % 90) / 100.0);
    *x = placement->x + direction * speed * t;
    if (*x < -w * 1.5 || *x > solitaire_layout.width + w * 0.5 || t > 6)
        return -1;
    double floor_y = solitaire_layout.height - solitaire_layout.card_height - MAX(3, w * 0.04);
    double start_y = placement->y, velocity = -w * (2.1 + (placement->code % 5) * 0.11);
    double gravity = w * 8.2;
    for (int bounce = 0; bounce < 12; bounce++) {
        double discriminant = velocity * velocity - 2 * gravity * (start_y - floor_y);
        double impact = discriminant >= 0 ? (-velocity + sqrt(discriminant)) / gravity : t + 1;
        if (impact >= 0 && impact < t) {
            t -= impact;
            start_y = floor_y;
            velocity = -(velocity + gravity * impact) * 0.74;
            if (fabs(velocity) < w * 1.15)
                velocity = -w * 1.45;
            continue;
        }
        break;
    }
    *y = start_y + velocity * t + gravity * t * t / 2;
    return 1;
}

static void draw_solitaire(cairo_t *cr, double width, double height) {
    ensure_solitaire_layout(width, height);
    SolitaireBoard board;
    solitaire_board(&board);
    draw_slot(cr, solitaire_column_x(0), solitaire_layout.top_y, -1, !board.stock_count);
    draw_slot(cr, solitaire_column_x(1), solitaire_layout.top_y, -1, 0);
    for (int suit = 0; suit < 4; suit++)
        draw_slot(cr, solitaire_column_x(3 + suit), solitaire_layout.top_y, suit, 0);
    for (int column = 0; column < 7; column++)
        draw_slot(cr, solitaire_column_x(column), solitaire_layout.tableau_y, -1, 0);

    double now = animation_time();
    int cascading = win_started > 0;
    for (int moving = 0; moving <= 1; moving++) {
        for (int i = 0; i < solitaire_layout.placement_count; i++) {
            const SolitairePlacement *placement = &solitaire_layout.placements[i];
            SolitaireVisual visual = solitaire_animation_sample(&solitaire_animation, placement, now);
            if (visual.moving != moving || (covered_card(&board, placement) && !visual.moving))
                continue;
            if (cascading && now >= win_launch_time(placement))
                continue;
            draw_visual_card(cr, placement, visual);
        }
    }
    if (!cascading)
        return;
    for (int suit_pass = 0; suit_pass < 2; suit_pass++) {
        for (int i = 0; i < solitaire_layout.placement_count; i++) {
            const SolitairePlacement *placement = &solitaire_layout.placements[i];
            if (placement->pile != SOLITAIRE_FOUNDATION)
                continue;
            double x, y;
            if (win_position(placement, now, &x, &y) != 1)
                continue;
            if (!suit_pass) {
                for (int trail = 3; trail >= 1; trail--) {
                    double tx, ty;
                    if (win_position(placement, now - trail * 0.035, &tx, &ty) != 1)
                        continue;
                    cairo_save(cr);
                    cairo_push_group(cr);
                    SolitaireVisual ghost = {.x = tx, .y = ty, .scale_x = 1, .face_up = 1};
                    draw_visual_card(cr, placement, ghost);
                    cairo_pattern_t *group = cairo_pop_group(cr);
                    cairo_set_source(cr, group);
                    cairo_paint_with_alpha(cr, 0.035 + (3 - trail) * 0.025);
                    cairo_pattern_destroy(group);
                    cairo_restore(cr);
                }
            } else {
                SolitaireVisual flying = {.x = x, .y = y, .scale_x = 1, .face_up = 1, .moving = 1, .lift = 0.5};
                draw_visual_card(cr, placement, flying);
            }
        }
    }
}

static void card_row(cairo_t *cr, JsonArray *cards, double centre, double y, int hidden) {
    guint count = json_array_get_length(cards);
    double start = centre - (count * 64.0 - 6) / 2;
    for (guint i = 0; i < count; i++)
        draw_card(cr, card_code(member(cards, i)), i == hidden, start + i * 64, y, 58);
}

static void draw_blackjack(cairo_t *cr) {
    JsonObject *round = object(object(response, "state"), "round");
    text(cr, "DEALER", 500, 35, 16, 1, 1, 1, 1);
    if (!round) {
        text(cr, "Place your bet", 500, 245, 28, 1, 1, 1, 1);
        return;
    }
    card_row(cr, array(round, "dealer"), 500, 70, boolean(round, "isHoleRevealed") ? -1 : 1);
    JsonArray *hands = array(round, "hands");
    guint count = json_array_get_length(hands);
    for (guint i = 0; i < count; i++) {
        JsonObject *hand = member_object(hands, i);
        card_row(cr, array(hand, "cards"), 500 + ((int)i - ((int)count - 1) / 2.0) * 250, 330, -1);
        char label[80];
        g_snprintf(label, sizeof label, "%s %d · bet %d", string(hand, "result"),
                   (int)json_array_get_int_element(array(response, "totals"), i), number(hand, "bet"));
        text(cr, label, 500 + ((int)i - ((int)count - 1) / 2.0) * 250, 425, 14, 1, 1, 1, 1);
    }
}

static void draw_durak(cairo_t *cr) {
    JsonObject *game = object(response, "state");
    JsonArray *hands = array(game, "hands");
    for (guint seat = 1; seat < json_array_get_length(hands); seat++) {
        JsonArray *hand = json_node_get_array(member(hands, seat));
        double x = 500 + ((int)seat - (int)json_array_get_length(hands) / 2.0) * 230;
        char label[60];
        g_snprintf(label, sizeof label, "Player %u · %u cards", seat + 1, json_array_get_length(hand));
        text(cr, label, x, 20, 14, 1, 1, 1, 1);
        for (int i = 0; i < MIN(5, (int)json_array_get_length(hand)); i++)
            draw_card(cr, 0, 1, x - 70 + i * 28, 48, 42);
    }
    JsonArray *pairs = array(game, "table");
    for (guint i = 0; i < json_array_get_length(pairs); i++) {
        JsonObject *pair = member_object(pairs, i);
        double x = 180 + i * 112;
        draw_card(cr, card_code(json_object_get_member(pair, "attack")), 0, x, 185, 72);
        if (json_object_has_member(pair, "defence"))
            draw_card(cr, card_code(json_object_get_member(pair, "defence")), 0, x + 25, 220, 72);
    }
    JsonArray *hand = json_node_get_array(member(hands, 0));
    for (guint i = 0; i < json_array_get_length(hand); i++)
        draw_card(cr, card_code(member(hand, i)), 0,
                  hand_left(json_array_get_length(hand)) + i * hand_step(json_array_get_length(hand)), 430,
                  66);
}

static void draw_poker(cairo_t *cr) {
    JsonObject *game = object(response, "state");
    JsonArray *players = array(game, "players");
    for (guint i = 1; i < json_array_get_length(players); i++) {
        JsonObject *p = member_object(players, i);
        double x = 50 + (i - 1) * 195;
        char label[80];
        g_snprintf(label, sizeof label, "%s · %d", string(p, "name"), number(p, "stack"));
        text(cr, label, x + 65, 25, 13, 1, 1, 1, 1);
        JsonArray *cards = array(p, "holeCards");
        for (guint k = 0; k < json_array_get_length(cards); k++)
            draw_card(cr, card_code(member(cards, k)),
                      (!boolean(game, "handsAreRevealed") && number(game, "street") != 4) ||
                          !strcmp(string(p, "status"), "folded"),
                      x + k * 46, 55, 42);
    }
    card_row(cr, array(game, "board"), 500, 205, -1);
    if (json_array_get_length(players)) {
        JsonObject *p = member_object(players, 0);
        JsonArray *cards = array(p, "holeCards");
        card_row(cr, cards, 500, 390, -1);
        char label[80];
        g_snprintf(label, sizeof label, "You · %d chips · bet %d", number(p, "stack"), number(p, "bet"));
        text(cr, label, 500, 510, 15, 1, 1, 1, 1);
    }
}

static void pool_xy(double x, double y, double *px, double *py) {
    *px = (x + 1.27) / 2.54 * 850 + 75;
    *py = (y + 0.635) / 1.27 * 420 + 80;
}
static double position_component(JsonNode *position, int component) {
    if (JSON_NODE_HOLDS_OBJECT(position))
        return json_object_get_double_member(json_node_get_object(position), component ? "y" : "x");
    return json_array_get_double_element(json_node_get_array(position), component);
}
static void draw_pool(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0.24, 0.12, 0.06);
    rounded(cr, 50, 55, 900, 470, 12);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.08, 0.38, 0.25);
    cairo_rectangle(cr, 70, 75, 860, 430);
    cairo_fill(cr);
    for (int i = 0; i < 6; i++) {
        cairo_set_source_rgb(cr, 0.04, 0.05, 0.04);
        cairo_arc(cr, 75 + (i % 3) * 425, 80 + (i / 3) * 420, 17, 0, 2 * G_PI);
        cairo_fill(cr);
    }
    JsonObject *board = object(object(response, "state"), "table");
    JsonArray *balls = array(board, "balls");
    double colors[16][3] = {{0.95, 0.94, 0.86}, {0.9, 0.73, 0.14},  {0.14, 0.35, 0.65}, {0.77, 0.23, 0.2},
                            {0.4, 0.2, 0.55},   {0.87, 0.46, 0.16}, {0.15, 0.44, 0.3},  {0.48, 0.13, 0.15},
                            {0.08, 0.08, 0.08}, {0.9, 0.73, 0.14},  {0.14, 0.35, 0.65}, {0.77, 0.23, 0.2},
                            {0.4, 0.2, 0.55},   {0.87, 0.46, 0.16}, {0.15, 0.44, 0.3},  {0.48, 0.13, 0.15}};
    for (guint i = 0; i < json_array_get_length(balls); i++) {
        JsonObject *ball = member_object(balls, i);
        int n = number(ball, "number");
        JsonNode *position = json_object_get_member(ball, "position");
        double x, y, bx = position_component(position, 0), by = position_component(position, 1);
        int frame = table.replay ? replay_ball(n, &bx, &by) : 0;
        if (frame < 0 || (!frame && json_object_has_member(ball, "pocket")) || n < 0 || n > 15)
            continue;
        pool_xy(bx, by, &x, &y);
        cairo_save(cr);
        cairo_arc(cr, x, y, 10, 0, 2 * G_PI);
        cairo_clip(cr);
        cairo_set_source_rgb(cr, 1, 1, 0.96);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, colors[n][0], colors[n][1], colors[n][2]);
        if (n > 8) {
            cairo_rectangle(cr, x - 11, y - 6, 22, 12);
            cairo_fill(cr);
        } else
            cairo_paint(cr);
        cairo_restore(cr);
        if (n) {
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_arc(cr, x, y, 6.5, 0, 2 * G_PI);
            cairo_fill(cr);
            char label[4];
            g_snprintf(label, sizeof label, "%d", n);
            text(cr, label, x, y - 6, 10, 0, 0, 0, 1);
        }
    }
    JsonObject *cue = NULL;
    for (guint i = 0; i < json_array_get_length(balls); i++)
        if (number(member_object(balls, i), "number") == 0)
            cue = member_object(balls, i);
    if (!table.replay && !automatic && !boolean(response, "over") && cue &&
        !json_object_has_member(cue, "pocket")) {
        JsonNode *position = json_object_get_member(cue, "position");
        double x, y;
        pool_xy(position_component(position, 0), position_component(position, 1), &x, &y);
        cairo_set_source_rgba(cr, 1, 1, 0.85, 0.6);
        cairo_set_line_width(cr, 1.5);
        cairo_move_to(cr, x, y);
        cairo_line_to(cr, x + cos(pool_aim) * 230, y + sin(pool_aim) * 230);
        cairo_stroke(cr);
    }
}

void table_draw(cairo_t *cr, double width, double height) {
    if (width <= 0 || height <= 0)
        return;
    cairo_save(cr);
    paint_felt(cr, width, height);
    if (response && current && !g_strcmp0(current, "solitaire")) {
        draw_solitaire(cr, width, height);
        cairo_restore(cr);
        return;
    }
    cairo_restore(cr);
    double scale = fmin(width / 1000, height / 600);
    cairo_save(cr);
    cairo_translate(cr, (width - scale * 1000) / 2, (height - scale * 600) / 2);
    cairo_scale(cr, scale, scale);
    paint_felt(cr, 1000, 600);
    if (response && current) {
        if (!g_strcmp0(current, "blackjack"))
            draw_blackjack(cr);
        else if (!g_strcmp0(current, "durak"))
            draw_durak(cr);
        else if (!g_strcmp0(current, "poker"))
            draw_poker(cr);
        else if (!g_strcmp0(current, "pool"))
            draw_pool(cr);
    }
    cairo_restore(cr);
}

static void durak_play_card(int code) {
    JsonObject *game = object(response, "state");
    if (number(game, "actor") != 0)
        return;
    JsonObject *p = json_object_new();
    json_object_set_int_member(p, "card", code);
    JsonArray *legal = array(response, "legalActions");
    for (guint i = 0; i < json_array_get_length(legal); i++) {
        JsonObject *action = member_object(legal, i);
        JsonObject *defend = object(action, "defend"), *transfer = object(action, "transfer");
        JsonObject *attack = object(action, "attack");
        if (attack && card_code(json_object_get_member(attack, "_0")) == code) {
            json_object_set_string_member(p, "kind", "attack");
            call_game("play", p);
            return;
        }
        if (defend && card_code(json_object_get_member(defend, "_0")) == code) {
            json_object_set_string_member(p, "kind", "defend");
            json_object_set_int_member(p, "on", card_code(json_object_get_member(defend, "on")));
            call_game("play", p);
            return;
        }
        if (transfer && card_code(json_object_get_member(transfer, "_0")) == code) {
            json_object_set_string_member(p, "kind", "transfer");
            call_game("play", p);
            return;
        }
    }
    json_object_unref(p);
}

static void solitaire_click(double x, double y, double width, double height) {
    ensure_solitaire_layout(width, height);
    SolitaireBoard board;
    solitaire_board(&board);
    SolitaireHit hit = solitaire_hit_test(&board, &solitaire_layout, x, y);
    if (hit.kind == SOLITAIRE_HIT_NONE)
        return;
    JsonObject *p = json_object_new();
    if (hit.kind == SOLITAIRE_HIT_STOCK)
        json_object_set_string_member(p, "target", "stock");
    else if (hit.kind == SOLITAIRE_HIT_WASTE)
        json_object_set_string_member(p, "target", "waste");
    else {
        json_object_set_string_member(p, "target", "tableau");
        json_object_set_int_member(p, "column", hit.column);
        json_object_set_int_member(p, "depth", hit.depth);
    }
    if (table.busy) {
        clear_pending_click();
        pending_click = p;
    } else {
        call_game("click", p);
    }
}

void table_click(double x, double y, double width, double height, int secondary) {
    if (!response || !current || table.error || table.replay || automatic || boolean(response, "over"))
        return;
    if (!strcmp(current, "solitaire")) {
        if (!secondary)
            solitaire_click(x, y, width, height);
        return;
    }
    if (table.busy)
        return;
    double scale = fmin(width / 1000, height / 600);
    if (scale <= 0 || (secondary && strcmp(current, "pool")))
        return;
    double lx = (x - width / 2) / scale + 500, ly = (y - height / 2) / scale + 300;
    if (!strcmp(current, "durak") && ly >= 430 && ly <= 523) {
        JsonArray *hand = json_node_get_array(member(array(object(response, "state"), "hands"), 0));
        int count = json_array_get_length(hand);
        double offset = lx - hand_left(count), step = hand_step(count);
        int index = MIN(count - 1, (int)floor(offset / step));
        if (index >= 0 && offset - index * step <= 66)
            durak_play_card(card_code(member(hand, index)));
    } else if (!g_strcmp0(current, "pool")) {
        JsonObject *rules = object(object(response, "state"), "rules");
        if (!secondary) {
            aim_locked = FALSE;
            aim_locked = table_motion(x, y, width, height);
        } else if (json_object_has_member(rules, "ballInHand")) {
            aim_locked = FALSE;
            JsonObject *p = json_object_new();
            json_object_set_double_member(p, "x", (lx - 75) / 850 * 2.54 - 1.27);
            json_object_set_double_member(p, "y", (ly - 80) / 420 * 1.27 - 0.635);
            call_game("place", p);
        }
    }
}

int table_motion(double x, double y, double width, double height) {
    double scale = fmin(width / 1000, height / 600);
    if (aim_locked || !response || !current || strcmp(current, "pool") || table.busy || table.replay ||
        automatic || scale <= 0)
        return 0;
    JsonArray *balls = array(object(object(response, "state"), "table"), "balls");
    for (guint i = 0; i < json_array_get_length(balls); i++) {
        JsonObject *cue = member_object(balls, i);
        if (number(cue, "number") || json_object_has_member(cue, "pocket"))
            continue;
        JsonNode *position = json_object_get_member(cue, "position");
        double cx, cy;
        pool_xy(position_component(position, 0), position_component(position, 1), &cx, &cy);
        pool_aim = atan2((y - height / 2) / scale + 300 - cy, (x - width / 2) / scale + 500 - cx);
        return 1;
    }
    return 0;
}
