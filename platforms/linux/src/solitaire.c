#include "solitaire.h"
#include <math.h>
#include <string.h>

#define CARD_ASPECT 1.4
#define MAX_CARD_WIDTH 152.0
#define SIDE_MARGIN 0.30
#define COLUMN_GAP 0.16
#define TOP_MARGIN 0.22
#define ROW_GAP 0.34
#define BOTTOM_MARGIN 0.16
#define DOWN_FAN 0.14
#define UP_FAN 0.30
#define MIN_DOWN_FAN 0.035
#define MIN_UP_FAN 0.16
#define WASTE_FAN 0.25
#define SOLITAIRE_PI 3.14159265358979323846

static double maximum(double a, double b) { return a > b ? a : b; }
static double minimum(double a, double b) { return a < b ? a : b; }
static int clamp_int(int value, int low, int high) { return value < low ? low : value > high ? high : value; }

static double column_x(const SolitaireLayout *layout, int column) {
    return layout->origin_x + column * (layout->card_width + layout->column_gap);
}

static void add_placement(SolitaireLayout *layout, int code, SolitairePile pile, int pile_index,
                          int index, double x, double y, int face_up) {
    if (layout->placement_count >= SOLITAIRE_CARD_COUNT || code < 0 || code >= SOLITAIRE_CARD_COUNT)
        return;
    SolitairePlacement *placement = &layout->placements[layout->placement_count];
    *placement = (SolitairePlacement){.code = code,
                                      .pile = pile,
                                      .pile_index = pile_index,
                                      .index_in_pile = index,
                                      .x = x,
                                      .y = y,
                                      .face_up = face_up,
                                      .z = layout->placement_count};
    layout->placement_count++;
}

static void fan_offsets(const SolitaireBoard *board, int column, double card_width, double slack,
                        double *down, double *up) {
    int down_count = clamp_int(board->down_count[column], 0, SOLITAIRE_CARD_COUNT);
    int up_count = clamp_int(board->up_count[column], 0, SOLITAIRE_CARD_COUNT);
    int down_intervals = up_count ? down_count : maximum(0, down_count - 1);
    int up_intervals = maximum(0, up_count - 1);
    *down = card_width * DOWN_FAN;
    *up = card_width * UP_FAN;
    double needed = down_intervals * *down + up_intervals * *up;
    if (needed <= slack || needed <= 0)
        return;

    double min_down = card_width * MIN_DOWN_FAN;
    double min_up = card_width * MIN_UP_FAN;
    if (down_intervals) {
        double reduction = minimum(needed - slack, down_intervals * (*down - min_down));
        *down -= reduction / down_intervals;
        needed -= reduction;
    }
    if (needed > slack && up_intervals) {
        double reduction = minimum(needed - slack, up_intervals * (*up - min_up));
        *up -= reduction / up_intervals;
        needed -= reduction;
    }
    if (needed > slack && needed > 0) {
        double scale = maximum(0, slack) / needed;
        *down *= scale;
        *up *= scale;
    }
}

void solitaire_compute_layout(const SolitaireBoard *board, double width, double height, SolitaireLayout *layout) {
    memset(layout, 0, sizeof *layout);
    layout->width = maximum(1, width);
    layout->height = maximum(1, height);
    double units = 7 + 6 * COLUMN_GAP + 2 * SIDE_MARGIN;
    double height_units = TOP_MARGIN + 2 * CARD_ASPECT + ROW_GAP + BOTTOM_MARGIN;
    double by_height = layout->height / height_units;
    layout->card_width = minimum(MAX_CARD_WIDTH, maximum(1, minimum(layout->width / units, by_height)));
    layout->card_height = layout->card_width * CARD_ASPECT;
    layout->corner_radius = maximum(2, layout->card_width * 0.065);
    layout->column_gap = layout->card_width * COLUMN_GAP;
    layout->row_gap = layout->card_width * ROW_GAP;
    layout->waste_fan = layout->card_width * WASTE_FAN;
    double content_width = 7 * layout->card_width + 6 * layout->column_gap;
    layout->origin_x = (layout->width - content_width) / 2;
    layout->top_y = maximum(4, minimum(layout->card_width * TOP_MARGIN, layout->height * 0.06));
    layout->tableau_y = layout->top_y + layout->card_height + layout->row_gap;
    double bottom = maximum(4, layout->card_width * BOTTOM_MARGIN);
    layout->tableau_height = maximum(layout->card_height, layout->height - layout->tableau_y - bottom);
    double slack = maximum(0, layout->tableau_height - layout->card_height);

    for (int column = 0; column < 7; column++)
        fan_offsets(board, column, layout->card_width, slack, &layout->down_step[column],
                    &layout->up_step[column]);

    int stock_count = clamp_int(board->stock_count, 0, SOLITAIRE_CARD_COUNT);
    for (int i = 0; i < stock_count; i++)
        add_placement(layout, board->stock[i], SOLITAIRE_STOCK, 0, i, column_x(layout, 0), layout->top_y, 0);

    int waste_count = clamp_int(board->waste_count, 0, SOLITAIRE_CARD_COUNT);
    int fan = clamp_int(board->waste_fan, 0, 3);
    if (waste_count && !fan)
        fan = 1;
    fan = minimum(fan, waste_count);
    for (int i = 0; i < waste_count; i++) {
        int from_top = waste_count - 1 - i;
        int step = maximum(0, fan - 1 - from_top);
        add_placement(layout, board->waste[i], SOLITAIRE_WASTE, 0, i,
                      column_x(layout, 1) + step * layout->waste_fan, layout->top_y, 1);
    }

    for (int suit = 0; suit < 4; suit++) {
        int height = clamp_int(board->foundations[suit], 0, 13);
        for (int rank = 1; rank <= height; rank++)
            add_placement(layout, suit * 13 + rank - 1, SOLITAIRE_FOUNDATION, suit, rank - 1,
                          column_x(layout, 3 + suit), layout->top_y, 1);
    }

    for (int column = 0; column < 7; column++) {
        double x = column_x(layout, column), y = layout->tableau_y;
        int down_count = clamp_int(board->down_count[column], 0, SOLITAIRE_CARD_COUNT);
        int up_count = clamp_int(board->up_count[column], 0, SOLITAIRE_CARD_COUNT);
        int index = 0;
        for (int i = 0; i < down_count; i++) {
            add_placement(layout, board->tableau_down[column][i], SOLITAIRE_TABLEAU, column, index++, x, y, 0);
            y += layout->down_step[column];
        }
        for (int i = 0; i < up_count; i++) {
            add_placement(layout, board->tableau_up[column][i], SOLITAIRE_TABLEAU, column, index++, x, y, 1);
            y += layout->up_step[column];
        }
    }
}

const SolitairePlacement *solitaire_find_placement(const SolitaireLayout *layout, int code) {
    for (int i = 0; i < layout->placement_count; i++)
        if (layout->placements[i].code == code)
            return &layout->placements[i];
    return 0;
}

static int point_in_card(const SolitaireLayout *layout, const SolitairePlacement *placement,
                         const SolitairePlacement *next, double x, double y) {
    double right = placement->x + layout->card_width;
    double bottom = placement->y + layout->card_height;
    if (next) {
        if (next->y > placement->y)
            bottom = minimum(bottom, next->y);
        else if (next->x > placement->x)
            right = minimum(right, next->x);
        else
            return 0;
    }
    return x >= placement->x && x < right && y >= placement->y && y < bottom;
}

SolitaireHit solitaire_hit_test(const SolitaireBoard *board, const SolitaireLayout *layout, double x, double y) {
    for (int i = layout->placement_count - 1; i >= 0; i--) {
        const SolitairePlacement *placement = &layout->placements[i];
        const SolitairePlacement *next = 0;
        for (int j = i + 1; j < layout->placement_count; j++) {
            const SolitairePlacement *candidate = &layout->placements[j];
            if (candidate->pile == placement->pile && candidate->pile_index == placement->pile_index &&
                candidate->index_in_pile == placement->index_in_pile + 1) {
                next = candidate;
                break;
            }
        }
        if (!point_in_card(layout, placement, next, x, y))
            continue;
        if (placement->pile == SOLITAIRE_STOCK)
            return (SolitaireHit){SOLITAIRE_HIT_STOCK, 0, 0};
        if (placement->pile == SOLITAIRE_WASTE && placement->index_in_pile == board->waste_count - 1)
            return (SolitaireHit){SOLITAIRE_HIT_WASTE, 0, 0};
        if (placement->pile == SOLITAIRE_TABLEAU && placement->face_up)
            return (SolitaireHit){SOLITAIRE_HIT_TABLEAU, placement->pile_index,
                                  board->up_count[placement->pile_index] - 1 -
                                      (placement->index_in_pile - board->down_count[placement->pile_index])};
        return (SolitaireHit){SOLITAIRE_HIT_NONE, 0, 0};
    }

    if (x >= column_x(layout, 0) && x < column_x(layout, 0) + layout->card_width && y >= layout->top_y &&
        y < layout->top_y + layout->card_height)
        return (SolitaireHit){SOLITAIRE_HIT_STOCK, 0, 0};
    if (x >= column_x(layout, 1) && x < column_x(layout, 1) + layout->card_width && y >= layout->top_y &&
        y < layout->top_y + layout->card_height)
        return (SolitaireHit){SOLITAIRE_HIT_WASTE, 0, 0};
    if (y >= layout->tableau_y && y < layout->tableau_y + layout->card_height) {
        for (int column = 0; column < 7; column++) {
            double left = column_x(layout, column);
            if (x >= left && x < left + layout->card_width && !board->down_count[column] &&
                !board->up_count[column])
                return (SolitaireHit){SOLITAIRE_HIT_TABLEAU, column, 0};
        }
    }
    return (SolitaireHit){SOLITAIRE_HIT_NONE, 0, 0};
}

void solitaire_animation_reset(SolitaireAnimation *animation) {
    memset(animation, 0, sizeof *animation);
}

static double eased(double t) {
    double remaining = 1 - t;
    return 1 - remaining * remaining * remaining;
}

SolitaireVisual solitaire_animation_sample(const SolitaireAnimation *animation,
                                           const SolitairePlacement *placement, double now) {
    SolitaireVisual visual = {.x = placement->x, .y = placement->y, .scale_x = 1, .face_up = placement->face_up};
    if (placement->code < 0 || placement->code >= SOLITAIRE_CARD_COUNT)
        return visual;
    const SolitaireMotion *motion = &animation->motions[placement->code];
    if (!motion->active)
        return visual;
    double t = (now - motion->start) / motion->duration;
    if (t <= 0) {
        visual.x = motion->from_x;
        visual.y = motion->from_y;
        visual.face_up = motion->from_face;
        visual.moving = 1;
        return visual;
    }
    if (t >= 1)
        return visual;
    double progress = eased(t);
    visual.x = motion->from_x + (motion->to_x - motion->from_x) * progress;
    visual.y = motion->from_y + (motion->to_y - motion->from_y) * progress;
    visual.moving = 1;
    visual.lift = sin(t * SOLITAIRE_PI);
    if (motion->from_face != motion->to_face) {
        double flip = t * 2;
        visual.scale_x = maximum(0.025, fabs(cos(t * SOLITAIRE_PI)));
        visual.face_up = flip < 1 ? motion->from_face : motion->to_face;
    }
    return visual;
}

void solitaire_animation_transition(SolitaireAnimation *animation, const SolitaireLayout *previous,
                                    const SolitaireLayout *next, double now, int deal, int enabled) {
    SolitaireVisual current[SOLITAIRE_CARD_COUNT];
    int present[SOLITAIRE_CARD_COUNT] = {0};
    if (previous && !deal) {
        for (int i = 0; i < previous->placement_count; i++) {
            const SolitairePlacement *placement = &previous->placements[i];
            if (placement->code >= 0 && placement->code < SOLITAIRE_CARD_COUNT) {
                current[placement->code] = solitaire_animation_sample(animation, placement, now);
                present[placement->code] = 1;
            }
        }
    }
    memset(animation->motions, 0, sizeof animation->motions);
    animation->generation++;
    if (!enabled)
        return;

    for (int i = 0; i < next->placement_count; i++) {
        const SolitairePlacement *placement = &next->placements[i];
        double from_x = column_x(next, 0), from_y = next->top_y;
        int from_face = 0;
        if (present[placement->code]) {
            from_x = current[placement->code].x;
            from_y = current[placement->code].y;
            from_face = current[placement->code].face_up;
        } else if (!deal) {
            continue;
        }
        int moved = fabs(from_x - placement->x) > 0.25 || fabs(from_y - placement->y) > 0.25;
        int flipped = from_face != placement->face_up;
        if (!moved && !flipped)
            continue;
        double delay = 0, duration = 0.20;
        if (deal) {
            if (placement->pile == SOLITAIRE_TABLEAU)
                delay = (placement->pile_index + placement->index_in_pile * 7) * 0.018;
            duration = 0.28;
        } else if (placement->pile == SOLITAIRE_STOCK && previous) {
            const SolitairePlacement *before = solitaire_find_placement(previous, placement->code);
            if (before && before->pile == SOLITAIRE_WASTE) {
                delay = placement->index_in_pile * 0.004;
                duration = 0.24;
            }
        }
        animation->motions[placement->code] =
            (SolitaireMotion){.active = 1,
                              .from_x = from_x,
                              .from_y = from_y,
                              .to_x = placement->x,
                              .to_y = placement->y,
                              .start = now + delay,
                              .duration = duration,
                              .from_face = from_face,
                              .to_face = placement->face_up};
    }
}

int solitaire_animation_busy(const SolitaireAnimation *animation, double now) {
    for (int i = 0; i < SOLITAIRE_CARD_COUNT; i++) {
        const SolitaireMotion *motion = &animation->motions[i];
        if (motion->active && now < motion->start + motion->duration)
            return 1;
    }
    return 0;
}

int solitaire_animation_tick(SolitaireAnimation *animation, double now) {
    int busy = solitaire_animation_busy(animation, now);
    for (int i = 0; i < SOLITAIRE_CARD_COUNT; i++) {
        SolitaireMotion *motion = &animation->motions[i];
        if (motion->active && now >= motion->start + motion->duration)
            motion->active = 0;
    }
    return busy;
}
