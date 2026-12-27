#include "solitaire.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                           \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static int close_enough(double a, double b) { return fabs(a - b) < 0.001; }

static const SolitairePlacement *pile_card(const SolitaireLayout *layout, SolitairePile pile, int pile_index,
                                           int index) {
    for (int i = 0; i < layout->placement_count; i++) {
        const SolitairePlacement *card = &layout->placements[i];
        if (card->pile == pile && card->pile_index == pile_index && card->index_in_pile == index)
            return card;
    }
    return NULL;
}

static void layout_fills_width(void) {
    SolitaireBoard board = {0};
    SolitaireLayout layout;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    CHECK(layout.card_width >= 130 && layout.card_width <= 150);
    double right = layout.origin_x + 7 * layout.card_width + 6 * layout.column_gap;
    CHECK(close_enough(layout.origin_x, 1120 - right));
    CHECK(close_enough(layout.card_height, layout.card_width * 1.4));
    const SolitairePlacement *foundation = NULL;
    board.foundations[0] = 1;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    foundation = pile_card(&layout, SOLITAIRE_FOUNDATION, 0, 0);
    CHECK(foundation != NULL);
    CHECK(close_enough(foundation->x, layout.origin_x + 3 * (layout.card_width + layout.column_gap)));
    CHECK(close_enough(foundation->y, layout.top_y));
}

static void long_columns_fit(void) {
    SolitaireBoard board = {0};
    board.down_count[0] = 6;
    board.up_count[0] = 13;
    for (int i = 0; i < 6; i++)
        board.tableau_down[0][i] = i;
    for (int i = 0; i < 13; i++)
        board.tableau_up[0][i] = 13 + i;
    SolitaireLayout layout;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    const SolitairePlacement *last = pile_card(&layout, SOLITAIRE_TABLEAU, 0, 18);
    CHECK(last != NULL);
    CHECK(last->y + layout.card_height <= 660 - layout.card_width * 0.10);
    CHECK(layout.up_step[0] < layout.card_width * 0.30);
    CHECK(layout.down_step[0] >= 0 && layout.up_step[0] >= 0);

    solitaire_compute_layout(&board, 420, 240, &layout);
    last = pile_card(&layout, SOLITAIRE_TABLEAU, 0, 18);
    CHECK(last != NULL);
    CHECK(last->y + layout.card_height <= 240 + 0.001);
    CHECK(layout.origin_x >= 0);
}

static void waste_fans_three(void) {
    SolitaireBoard board = {.waste_count = 3, .waste_fan = 3};
    board.waste[0] = 4;
    board.waste[1] = 17;
    board.waste[2] = 30;
    SolitaireLayout layout;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    const SolitairePlacement *first = pile_card(&layout, SOLITAIRE_WASTE, 0, 0);
    const SolitairePlacement *second = pile_card(&layout, SOLITAIRE_WASTE, 0, 1);
    const SolitairePlacement *third = pile_card(&layout, SOLITAIRE_WASTE, 0, 2);
    CHECK(first && second && third);
    CHECK(close_enough(second->x - first->x, layout.waste_fan));
    CHECK(close_enough(third->x - second->x, layout.waste_fan));
    SolitaireHit hit = solitaire_hit_test(&board, &layout, third->x + 4, third->y + 4);
    CHECK(hit.kind == SOLITAIRE_HIT_WASTE);
    hit = solitaire_hit_test(&board, &layout, first->x + 4, first->y + 4);
    CHECK(hit.kind == SOLITAIRE_HIT_NONE);
}

static void hits_match_visible_cards(void) {
    SolitaireBoard board = {0};
    board.down_count[2] = 2;
    board.up_count[2] = 3;
    board.tableau_down[2][0] = 0;
    board.tableau_down[2][1] = 1;
    board.tableau_up[2][0] = 12;
    board.tableau_up[2][1] = 24;
    board.tableau_up[2][2] = 38;
    SolitaireLayout layout;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    const SolitairePlacement *first = pile_card(&layout, SOLITAIRE_TABLEAU, 2, 2);
    const SolitairePlacement *down = pile_card(&layout, SOLITAIRE_TABLEAU, 2, 0);
    CHECK(first && down);
    SolitaireHit hit = solitaire_hit_test(&board, &layout, first->x + 5, first->y + 5);
    CHECK(hit.kind == SOLITAIRE_HIT_TABLEAU && hit.column == 2 && hit.depth == 2);
    hit = solitaire_hit_test(&board, &layout, down->x + 5, down->y + 2);
    CHECK(hit.kind == SOLITAIRE_HIT_NONE);

    board.stock_count = 1;
    board.stock[0] = 3;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    hit = solitaire_hit_test(&board, &layout, layout.origin_x + 5, layout.top_y + 5);
    CHECK(hit.kind == SOLITAIRE_HIT_STOCK);
    board.stock_count = 0;
    solitaire_compute_layout(&board, 1120, 660, &layout);
    hit = solitaire_hit_test(&board, &layout, layout.origin_x + 5, layout.top_y + 5);
    CHECK(hit.kind == SOLITAIRE_HIT_STOCK);
}

static void animation_tracks_identity_and_flip(void) {
    SolitaireBoard before = {.stock_count = 1};
    before.stock[0] = 7;
    SolitaireBoard after = {.waste_count = 1, .waste_fan = 1};
    after.waste[0] = 7;
    SolitaireLayout old_layout, new_layout;
    solitaire_compute_layout(&before, 1120, 660, &old_layout);
    solitaire_compute_layout(&after, 1120, 660, &new_layout);
    SolitaireAnimation animation;
    solitaire_animation_reset(&animation);
    solitaire_animation_transition(&animation, &old_layout, &new_layout, 1.0, 0, 1);
    CHECK(solitaire_animation_busy(&animation, 1.0));
    const SolitairePlacement *card = solitaire_find_placement(&new_layout, 7);
    SolitaireVisual visual = solitaire_animation_sample(&animation, card, 1.1);
    CHECK(visual.moving && visual.face_up);
    CHECK(visual.x > old_layout.origin_x && visual.x < card->x);
    visual = solitaire_animation_sample(&animation, card, 1.3);
    CHECK(!visual.moving && close_enough(visual.x, card->x));
    CHECK(!solitaire_animation_busy(&animation, 1.3));

    SolitaireBoard down = {.down_count[0] = 1};
    down.tableau_down[0][0] = 9;
    SolitaireBoard up = {.up_count[0] = 1};
    up.tableau_up[0][0] = 9;
    solitaire_compute_layout(&down, 1120, 660, &old_layout);
    solitaire_compute_layout(&up, 1120, 660, &new_layout);
    solitaire_animation_transition(&animation, &old_layout, &new_layout, 2.0, 0, 1);
    card = solitaire_find_placement(&new_layout, 9);
    visual = solitaire_animation_sample(&animation, card, 2.09);
    CHECK(visual.moving && !visual.face_up && visual.scale_x < 0.2);
    visual = solitaire_animation_sample(&animation, card, 2.1);
    CHECK(visual.face_up && visual.scale_x <= 0.026);
    visual = solitaire_animation_sample(&animation, card, 2.11);
    CHECK(visual.face_up && visual.scale_x > 0.1);
}

static void animation_interrupts_without_jumping(void) {
    SolitaireBoard stock = {.stock_count = 1};
    stock.stock[0] = 2;
    SolitaireBoard waste = {.waste_count = 1, .waste_fan = 1};
    waste.waste[0] = 2;
    SolitaireLayout first, second, third;
    solitaire_compute_layout(&stock, 1120, 660, &first);
    solitaire_compute_layout(&waste, 1120, 660, &second);
    solitaire_compute_layout(&stock, 1120, 660, &third);
    SolitaireAnimation animation;
    solitaire_animation_reset(&animation);
    solitaire_animation_transition(&animation, &first, &second, 0, 0, 1);
    SolitaireVisual in_flight = solitaire_animation_sample(&animation, solitaire_find_placement(&second, 2), 0.05);
    solitaire_animation_transition(&animation, &second, &third, 0.05, 0, 1);
    const SolitaireMotion *motion = &animation.motions[2];
    CHECK(motion->active);
    CHECK(close_enough(motion->from_x, in_flight.x));
    CHECK(close_enough(motion->from_y, in_flight.y));
    SolitaireVisual resumed = solitaire_animation_sample(&animation, solitaire_find_placement(&third, 2), 0.05);
    CHECK(close_enough(resumed.x, in_flight.x));

    solitaire_animation_transition(&animation, &second, &third, 1, 0, 0);
    CHECK(!solitaire_animation_busy(&animation, 1));
}

static void deal_and_recycle_have_card_motion(void) {
    SolitaireBoard dealt = {.down_count[6] = 1};
    dealt.tableau_down[6][0] = 5;
    SolitaireLayout deal_layout;
    solitaire_compute_layout(&dealt, 1120, 660, &deal_layout);
    SolitaireAnimation animation;
    solitaire_animation_reset(&animation);
    solitaire_animation_transition(&animation, NULL, &deal_layout, 3.0, 1, 1);
    const SolitairePlacement *card = solitaire_find_placement(&deal_layout, 5);
    SolitaireVisual visual = solitaire_animation_sample(&animation, card, 3.05);
    CHECK(visual.moving && !visual.face_up);
    CHECK(close_enough(visual.x, deal_layout.origin_x));
    CHECK(animation.motions[5].start > 3.05);

    SolitaireBoard waste = {.waste_count = 3, .waste_fan = 3};
    SolitaireBoard stock = {.stock_count = 3};
    for (int i = 0; i < 3; i++)
        waste.waste[i] = stock.stock[i] = 20 + i;
    SolitaireLayout old_layout, new_layout;
    solitaire_compute_layout(&waste, 1120, 660, &old_layout);
    solitaire_compute_layout(&stock, 1120, 660, &new_layout);
    solitaire_animation_transition(&animation, &old_layout, &new_layout, 4.0, 0, 1);
    for (int code = 20; code < 23; code++) {
        const SolitaireMotion *motion = &animation.motions[code];
        CHECK(motion->active && motion->from_face && !motion->to_face);
        CHECK(motion->from_x >= old_layout.origin_x + old_layout.card_width + old_layout.column_gap);
        CHECK(close_enough(motion->to_x, new_layout.origin_x));
    }
}

int main(void) {
    layout_fills_width();
    long_columns_fit();
    waste_fans_three();
    hits_match_visible_cards();
    animation_tracks_identity_and_flip();
    animation_interrupts_without_jumping();
    deal_and_recycle_have_card_motion();
    puts("Solitaire layout, hit testing, and animation checks passed.");
    return 0;
}
