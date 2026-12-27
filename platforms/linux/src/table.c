#include "table.h"
#include "engine.h"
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
    if (code < 0 || code > 51)
        return;
    double h = w * 1.4;
    rounded(cr, x, y, w, h, 7);
    cairo_set_source_rgb(cr, down ? 0.10 : 0.97, down ? 0.20 : 0.96, down ? 0.34 : 0.92);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.7, 0.7, 0.65, 1);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    if (down) {
        text(cr, "◆", x + w / 2, y + h / 2 - 15, w * 0.38, 0.85, 0.72, 0.43, 1);
        return;
    }
    double red = code / 13 == 1 || code / 13 == 2;
    char corner[16];
    g_snprintf(corner, sizeof corner, "%s%s", ranks[code % 13], suits[code / 13]);
    text(cr, corner, x + 6, y + 5, w * 0.20, red ? 0.7 : 0.06, red ? 0.08 : 0.08, red ? 0.12 : 0.07, 0);
    text(cr, suits[code / 13], x + w / 2, y + h / 2 - w * 0.20, w * 0.46, red ? 0.7 : 0.06, red ? 0.08 : 0.08,
         red ? 0.12 : 0.07, 1);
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
        if (object(response, "replay")) {
            replay_start = g_get_monotonic_time();
            table.replay = 1;
            table.count = table.maximum = 0;
            return REFRESH;
        }
        refresh();
        return REFRESH;
    }
    if (table.replay) {
        if (replay_time() < json_object_get_double_member(object(response, "replay"), "duration"))
            return REPAINT;
        table.replay = 0;
        refresh();
        return REFRESH;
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
static void draw_solitaire(cairo_t *cr) {
    JsonObject *game = object(response, "state");
    JsonArray *stock = array(game, "stock"), *waste = array(game, "waste"),
              *foundations = array(game, "foundations"), *tableau = array(game, "tableau");
    if (json_array_get_length(stock))
        draw_card(cr, 0, 1, 30, 25, 78);
    else
        text(cr, "Recycle", 69, 68, 17, 1, 1, 1, 1);
    if (json_array_get_length(waste))
        draw_card(cr, card_code(member(waste, json_array_get_length(waste) - 1)), 0, 135, 25, 78);
    for (int i = 0; i < 4; i++) {
        int height = (int)json_node_get_int(member(foundations, i));
        if (height)
            draw_card(cr, i * 13 + height - 1, 0, 510 + i * 110, 25, 78);
    }
    for (int col = 0; col < 7; col++) {
        JsonObject *column = member_object(tableau, col);
        JsonArray *down = array(column, "down"), *up = array(column, "up");
        double y = 175;
        for (guint i = 0; i < json_array_get_length(down); i++, y += 12)
            draw_card(cr, 0, 1, 30 + col * 110, y, 78);
        for (guint i = 0; i < json_array_get_length(up); i++) {
            draw_card(cr, card_code(member(up, i)), 0, 30 + col * 110, y, 78);
            y += fmin(32, 280.0 / json_array_get_length(up));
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
    double scale = fmin(width / 1000, height / 600);
    if (scale <= 0)
        return;
    cairo_translate(cr, (width - scale * 1000) / 2, (height - scale * 600) / 2);
    cairo_scale(cr, scale, scale);
    cairo_pattern_t *felt = cairo_pattern_create_radial(500, 240, 40, 500, 240, 670);
    cairo_pattern_add_color_stop_rgb(felt, 0, 0.12, 0.39, 0.29);
    cairo_pattern_add_color_stop_rgb(felt, 1, 0.035, 0.18, 0.14);
    cairo_set_source(cr, felt);
    cairo_paint(cr);
    cairo_pattern_destroy(felt);
    if (!response || !current)
        return;
    if (!g_strcmp0(current, "solitaire"))
        draw_solitaire(cr);
    else if (!g_strcmp0(current, "blackjack"))
        draw_blackjack(cr);
    else if (!g_strcmp0(current, "durak"))
        draw_durak(cr);
    else if (!g_strcmp0(current, "poker"))
        draw_poker(cr);
    else if (!g_strcmp0(current, "pool"))
        draw_pool(cr);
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

void table_click(double x, double y, double width, double height, int secondary) {
    if (!response || !current || table.error || table.busy || table.replay || automatic ||
        boolean(response, "over"))
        return;
    double scale = fmin(width / 1000, height / 600);
    if (scale <= 0)
        return;
    if (secondary && strcmp(current, "pool"))
        return;
    double lx = (x - width / 2) / scale + 500, ly = (y - height / 2) / scale + 300;
    if (!strcmp(current, "solitaire")) {
        JsonObject *p = json_object_new();
        if (ly >= 25 && ly <= 135 && lx >= 30 && lx <= 108)
            json_object_set_string_member(p, "target", "stock");
        else if (ly >= 25 && ly <= 135 && lx >= 135 && lx <= 213)
            json_object_set_string_member(p, "target", "waste");
        else {
            int col = floor((lx - 30) / 110);
            if (col < 0 || col > 6 || lx > 108 + col * 110) {
                json_object_unref(p);
                return;
            }
            JsonObject *column = member_object(array(object(response, "state"), "tableau"), col);
            int count = json_array_get_length(array(column, "up"));
            double start = 175 + 12 * json_array_get_length(array(column, "down"));
            double step = fmin(32, 280.0 / MAX(1, count));
            if (!count || ly < start || ly > start + step * (count - 1) + 110) {
                json_object_unref(p);
                return;
            }
            json_object_set_string_member(p, "target", "tableau");
            json_object_set_int_member(p, "column", col);
            json_object_set_int_member(p, "depth", MAX(0, count - 1 - (int)((ly - start) / step)));
        }
        call_game("click", p);
    } else if (!strcmp(current, "durak") && ly >= 430 && ly <= 523) {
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
