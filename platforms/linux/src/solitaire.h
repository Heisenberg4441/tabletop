#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define SOLITAIRE_CARD_COUNT 52

typedef enum {
    SOLITAIRE_STOCK,
    SOLITAIRE_WASTE,
    SOLITAIRE_FOUNDATION,
    SOLITAIRE_TABLEAU
} SolitairePile;

typedef struct {
    unsigned char stock[SOLITAIRE_CARD_COUNT];
    unsigned char waste[SOLITAIRE_CARD_COUNT];
    unsigned char tableau_down[7][SOLITAIRE_CARD_COUNT];
    unsigned char tableau_up[7][SOLITAIRE_CARD_COUNT];
    int stock_count, waste_count;
    int foundations[4];
    int down_count[7], up_count[7];
    int waste_fan;
} SolitaireBoard;

typedef struct {
    int code;
    SolitairePile pile;
    int pile_index, index_in_pile;
    double x, y;
    int face_up, z;
} SolitairePlacement;

typedef struct {
    double width, height;
    double card_width, card_height, corner_radius;
    double column_gap, row_gap, waste_fan;
    double origin_x, top_y, tableau_y, tableau_height;
    double down_step[7], up_step[7];
    SolitairePlacement placements[SOLITAIRE_CARD_COUNT];
    int placement_count;
} SolitaireLayout;

typedef enum {
    SOLITAIRE_HIT_NONE,
    SOLITAIRE_HIT_STOCK,
    SOLITAIRE_HIT_WASTE,
    SOLITAIRE_HIT_TABLEAU
} SolitaireHitKind;

typedef struct {
    SolitaireHitKind kind;
    int column, depth;
} SolitaireHit;

void solitaire_compute_layout(const SolitaireBoard *board, double width, double height, SolitaireLayout *layout);
SolitaireHit solitaire_hit_test(const SolitaireBoard *board, const SolitaireLayout *layout, double x, double y);
const SolitairePlacement *solitaire_find_placement(const SolitaireLayout *layout, int code);

typedef struct {
    int active;
    double from_x, from_y, to_x, to_y;
    double start, duration;
    int from_face, to_face;
} SolitaireMotion;

typedef struct {
    SolitaireMotion motions[SOLITAIRE_CARD_COUNT];
    unsigned int generation;
} SolitaireAnimation;

typedef struct {
    double x, y, scale_x;
    int face_up, moving;
    double lift;
} SolitaireVisual;

void solitaire_animation_reset(SolitaireAnimation *animation);
void solitaire_animation_transition(SolitaireAnimation *animation, const SolitaireLayout *previous,
                                    const SolitaireLayout *next, double now, int deal, int enabled);
SolitaireVisual solitaire_animation_sample(const SolitaireAnimation *animation,
                                           const SolitairePlacement *placement, double now);
int solitaire_animation_tick(SolitaireAnimation *animation, double now);
int solitaire_animation_busy(const SolitaireAnimation *animation, double now);

#ifdef __cplusplus
}
#endif
